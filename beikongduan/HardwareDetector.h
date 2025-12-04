#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include <dxgi.h>

#pragma comment(lib, "dxgi.lib")

// GPU 类型枚举
enum GPUType {
    GPU_TYPE_UNKNOWN = 0,
    GPU_TYPE_NVIDIA = 1,
    GPU_TYPE_AMD = 2,
    GPU_TYPE_INTEL = 3,
    GPU_TYPE_CPU = 4  // 仅 CPU
};

// 编码类型枚举
enum EncodingType {
    ENCODING_CPU_H264 = 0,      // CPU H.264
    ENCODING_CPU_JPEG = 1,      // CPU JPEG (Win7)
    ENCODING_NVIDIA_NVENC = 2,  // NVIDIA NVENC
    ENCODING_AMD_VCE = 3,       // AMD VCE
    ENCODING_INTEL_QSV = 4      // Intel QuickSync
};

// 硬件信息结构
struct HardwareInfo {
    bool isWin7;
    bool isWin10Plus;
    GPUType gpuType;
    EncodingType recommendedEncoding;
    std::string gpuName;
    std::string gpuVendor;
    uint64_t gpuMemory;
    bool supportsNVENC;
    bool supportsVCE;
    bool supportsQSV;
    int processorCount;
    std::string processorName;
    uint64_t totalMemory;
};

class HardwareDetector {
public:
    HardwareDetector();
    ~HardwareDetector();

    // 主检测函数
    bool DetectHardware(HardwareInfo& outInfo);

private:
    // 检测函数
    bool IsWindows7OrLower();
    bool DetectGPU(HardwareInfo& info);
    bool DetectNVENCSupport(HardwareInfo& info);
    bool DetectVCESupport(HardwareInfo& info);
    bool DetectQSVSupport(HardwareInfo& info);
    bool DetectCPU(HardwareInfo& info);

    // GPU 信息获取
    void GetGPUInfoFromDXGI(HardwareInfo& info);
    GPUType IdentifyGPUVendor(const std::string& deviceName);
    EncodingType SelectBestEncoding(const HardwareInfo& info);
};
