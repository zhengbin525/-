#include "HardwareDetector.h"
#include <stdio.h>
#include <iostream>
#include <algorithm>
#include <cctype>
#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
}

#pragma warning(disable:4996)  // 禁用 GetVersionEx 弃用警告
#pragma comment(lib, "kernel32.lib")

HardwareDetector::HardwareDetector() {
}

HardwareDetector::~HardwareDetector() {
}

bool HardwareDetector::DetectHardware(HardwareInfo& outInfo) {
    ZeroMemory(&outInfo, sizeof(HardwareInfo));
    
    // 1. 检测操作系统版本
    outInfo.isWin7 = IsWindows7OrLower();
    outInfo.isWin10Plus = !outInfo.isWin7;

    // 2. 检测 CPU 信息
    DetectCPU(outInfo);

    // 3. 检测 GPU 信息
    bool hasGPU = DetectGPU(outInfo);

    // 4. 如果检测到 GPU，检测硬件加速支持
    if (hasGPU) {
        DetectNVENCSupport(outInfo);
        DetectVCESupport(outInfo);
        DetectQSVSupport(outInfo);
    }

    // 5. 选择最佳编码方案
    outInfo.recommendedEncoding = SelectBestEncoding(outInfo);

    return true;
}

bool HardwareDetector::IsWindows7OrLower() {
    OSVERSIONINFOEX osvi;
    ZeroMemory(&osvi, sizeof(OSVERSIONINFOEX));
    osvi.dwOSVersionInfoSize = sizeof(OSVERSIONINFOEX);

    if (GetVersionEx((OSVERSIONINFO*)&osvi)) {
        // Windows 7 = 6.1, Windows 8 = 6.2, Windows 10 = 10.0
        if (osvi.dwMajorVersion < 6 ||
            (osvi.dwMajorVersion == 6 && osvi.dwMinorVersion <= 1)) {
            return true;
        }
    }
    return false;
}

bool HardwareDetector::DetectGPU(HardwareInfo& info) {
    info.gpuType = GPU_TYPE_CPU;
    info.gpuName = "No GPU Detected";
    info.gpuVendor = "CPU Only";
    info.gpuMemory = 0;

    GetGPUInfoFromDXGI(info);
    return (info.gpuType != GPU_TYPE_CPU);
}

void HardwareDetector::GetGPUInfoFromDXGI(HardwareInfo& info) {
    IDXGIFactory* pFactory = nullptr;
    IDXGIAdapter* pAdapter = nullptr;

    HRESULT hr = CreateDXGIFactory(__uuidof(IDXGIFactory), (void**)&pFactory);
    if (FAILED(hr)) {
        return;
    }

    UINT adapterIndex = 0;
    while (SUCCEEDED(pFactory->EnumAdapters(adapterIndex, &pAdapter))) {
        DXGI_ADAPTER_DESC desc;
        pAdapter->GetDesc(&desc);

        // 转换设备名称
        char deviceName[256];
        WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, deviceName, sizeof(deviceName), nullptr, nullptr);

        // 识别 GPU 厂商
        info.gpuType = IdentifyGPUVendor(deviceName);
        info.gpuName = std::string(deviceName);
        info.gpuMemory = desc.DedicatedVideoMemory;

        // 设置供应商名称
        if (info.gpuType == GPU_TYPE_NVIDIA) {
            info.gpuVendor = "NVIDIA";
        } else if (info.gpuType == GPU_TYPE_AMD) {
            info.gpuVendor = "AMD";
        } else if (info.gpuType == GPU_TYPE_INTEL) {
            info.gpuVendor = "Intel";
        }

        pAdapter->Release();
        break; // 只获取第一个 GPU
    }

    if (pFactory) {
        pFactory->Release();
    }
}

GPUType HardwareDetector::IdentifyGPUVendor(const std::string& deviceName) {
    std::string lowerName = deviceName;
    std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), ::tolower);

    if (lowerName.find("nvidia") != std::string::npos ||
        lowerName.find("nvdia") != std::string::npos) {
        return GPU_TYPE_NVIDIA;
    } else if (lowerName.find("amd") != std::string::npos ||
               lowerName.find("radeon") != std::string::npos ||
               lowerName.find("ryzen") != std::string::npos) {
        return GPU_TYPE_AMD;
    } else if (lowerName.find("intel") != std::string::npos) {
        return GPU_TYPE_INTEL;
    }

    return GPU_TYPE_UNKNOWN;
}

bool HardwareDetector::DetectNVENCSupport(HardwareInfo& info) {
    // NVIDIA NVENC 在 GeForce GTX 750 及以上版本的卡上可用
    // 检查是否有 NVIDIA GPU
    info.supportsNVENC = (info.gpuType == GPU_TYPE_NVIDIA && info.isWin10Plus);

    // 可以通过 FFmpeg 检查是否编译了 NVENC 支持
    const AVCodec* codec = avcodec_find_encoder_by_name("hevc_nvenc");
    if (!codec) {
        codec = avcodec_find_encoder_by_name("h264_nvenc");
    }
    info.supportsNVENC = info.supportsNVENC && (codec != nullptr);

    return info.supportsNVENC;
}

bool HardwareDetector::DetectVCESupport(HardwareInfo& info) {
    // AMD VCE 在 GCN 架构的卡上可用 (Radeon R7 260 及以上)
    info.supportsVCE = (info.gpuType == GPU_TYPE_AMD && info.isWin10Plus);

    const AVCodec* codec = avcodec_find_encoder_by_name("hevc_amf");
    if (!codec) {
        codec = avcodec_find_encoder_by_name("h264_amf");
    }
    info.supportsVCE = info.supportsVCE && (codec != nullptr);

    return info.supportsVCE;
}

bool HardwareDetector::DetectQSVSupport(HardwareInfo& info) {
    // Intel QuickSync 在 2nd Gen Core (Sandy Bridge) 及以上可用
    info.supportsQSV = (info.gpuType == GPU_TYPE_INTEL && info.isWin10Plus);

    const AVCodec* codec = avcodec_find_encoder_by_name("hevc_qsv");
    if (!codec) {
        codec = avcodec_find_encoder_by_name("h264_qsv");
    }
    info.supportsQSV = info.supportsQSV && (codec != nullptr);

    return info.supportsQSV;
}

bool HardwareDetector::DetectCPU(HardwareInfo& info) {
    // 获取处理器信息
    SYSTEM_INFO sysInfo;
    GetSystemInfo(&sysInfo);
    info.processorCount = sysInfo.dwNumberOfProcessors;

    // 从注册表获取处理器名称
    HKEY hKey;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
        "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
        0, KEY_READ, &hKey) == ERROR_SUCCESS) {

        char processorName[256];
        DWORD size = sizeof(processorName);
        if (RegQueryValueExA(hKey, "ProcessorNameString", nullptr, nullptr,
            (LPBYTE)processorName, &size) == ERROR_SUCCESS) {
            info.processorName = std::string(processorName);
        }
        RegCloseKey(hKey);
    }

    // 获取总内存
    MEMORYSTATUSEX memStatus;
    memStatus.dwLength = sizeof(memStatus);
    if (GlobalMemoryStatusEx(&memStatus)) {
        info.totalMemory = memStatus.ullTotalPhys;
    }

    return true;
}

EncodingType HardwareDetector::SelectBestEncoding(const HardwareInfo& info) {
    // Windows 7 强制使用 JPEG
    if (info.isWin7) {
        return ENCODING_CPU_JPEG;
    }

    // 优先级：NVENC > VCE > QSV > CPU H.264
    if (info.supportsNVENC) {
        return ENCODING_NVIDIA_NVENC;
    }
    if (info.supportsVCE) {
        return ENCODING_AMD_VCE;
    }
    if (info.supportsQSV) {
        return ENCODING_INTEL_QSV;
    }

    // 默认使用 CPU H.264
    return ENCODING_CPU_H264;
}

// 导出函数供外部使用
extern "C" {
    __declspec(dllexport) bool DetectSystemHardware(HardwareInfo* pInfo) {
        if (!pInfo) return false;
        HardwareDetector detector;
        return detector.DetectHardware(*pInfo);
    }

    __declspec(dllexport) const char* GetEncodingTypeName(EncodingType type) {
        switch (type) {
            case ENCODING_CPU_H264:         return "CPU H.264";
            case ENCODING_CPU_JPEG:         return "CPU JPEG (Win7)";
            case ENCODING_NVIDIA_NVENC:     return "NVIDIA NVENC";
            case ENCODING_AMD_VCE:          return "AMD VCE";
            case ENCODING_INTEL_QSV:        return "Intel QuickSync";
            default:                        return "Unknown";
        }
    }

    __declspec(dllexport) const char* GetGPUTypeName(GPUType type) {
        switch (type) {
            case GPU_TYPE_NVIDIA: return "NVIDIA";
            case GPU_TYPE_AMD:    return "AMD";
            case GPU_TYPE_INTEL:  return "Intel";
            case GPU_TYPE_CPU:    return "CPU Only";
            default:              return "Unknown";
        }
    }
}
