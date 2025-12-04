// ==================== GPU 编码集成示例 (beikongduan.cpp 中的使用) ====================

/*
在 beikongduan.cpp 中添加以下头文件：

#include "HardwareDetector.h"
#include "HardwareInfoManager.h"
#include "GPUEncoder.h"
#include "ProtocolExtension.h"

在全局变量部分添加：

// GPU 硬件相关全局变量
std::unique_ptr<HardwareInfoManager> g_hardwareInfoManager;
std::unique_ptr<IGPUEncoder> g_encoder;
HardwareInfo g_systemHardware;
PerformanceMonitor g_performanceMonitor;
EncodingType g_activeEncodingType = ENCODING_CPU_H264;
*/

// ==================== 初始化函数 ====================

/*
// 在程序启动时调用此函数初始化 GPU
bool InitializeGPUSupport() {
    // 1. 检测硬件
    HardwareDetector detector;
    if (!detector.DetectHardware(g_systemHardware)) {
        Log("Failed to detect hardware");
        return false;
    }

    // 2. 创建硬件信息管理器
    g_hardwareInfoManager = std::make_unique<HardwareInfoManager>();

    // 3. 输出检测结果
    HardwareInfoPacket hwPacket;
    if (g_hardwareInfoManager->GetLocalHardwareInfo(hwPacket)) {
        Log("========== Local Hardware Detected ==========");
        Log(std::string("GPU Type: ") + GetGPUTypeName((GPUType)hwPacket.gpuType));
        Log(std::string("GPU Name: ") + hwPacket.gpuName);
        Log(std::string("GPU Memory: ") + std::to_string(hwPacket.gpuMemory) + " MB");
        Log(std::string("CPU: ") + hwPacket.processorName);
        Log(std::string("CPU Cores: ") + std::to_string(hwPacket.cpuCount));
        Log(std::string("System Memory: ") + std::to_string(hwPacket.totalMemory) + " MB");
        Log(std::string("OS: ") + (hwPacket.isWin7 ? "Windows 7" : "Windows 8+"));
        Log(std::string("Supports NVENC: ") + (hwPacket.supportsNVENC ? "Yes" : "No"));
        Log(std::string("Supports VCE: ") + (hwPacket.supportsVCE ? "Yes" : "No"));
        Log(std::string("Supports QSV: ") + (hwPacket.supportsQSV ? "Yes" : "No"));
        Log(std::string("Recommended Encoding: ") + GetEncodingTypeName((EncodingType)hwPacket.encodingType));
    }

    // 4. 创建编码器
    g_activeEncodingType = g_systemHardware.recommendedEncoding;
    g_encoder = std::unique_ptr<IGPUEncoder>(EncoderFactory::CreateEncoder(g_activeEncodingType));

    if (!g_encoder) {
        Log("Failed to create encoder");
        return false;
    }

    // 5. 初始化编码器
    int targetBitrate = DEFAULT_BITRATE;
    int targetFps = g_systemHardware.isWin7 ? 15 : 60;
    
    if (!g_encoder->Initialize(g_TargetW, g_TargetH, targetBitrate, targetFps)) {
        Log("Failed to initialize encoder: " + std::string(g_encoder->GetName()));
        g_encoder.reset();
        return false;
    }

    Log("Encoder initialized successfully: " + std::string(g_encoder->GetName()));
    return true;
}

// ==================== 截屏和编码循环中的使用 ====================

void CaptureAndEncodeLoop() {
    // ... 原有的截屏代码 ...

    // 使用新的 GPU 编码器编码
    std::vector<uint8_t> encodedData;
    
    g_performanceMonitor.StartFrameEncoding();
    
    if (g_encoder && g_encoder->EncodeFrame(screenData, encodedData)) {
        g_performanceMonitor.EndFrameEncoding();
        g_performanceMonitor.RecordFrameSize(encodedData.size());
        
        // 发送编码后的数据到控制端
        SendEncodedFrame(encodedData);
    } else {
        g_performanceMonitor.RecordFrameDropped();
    }
}

// ==================== P2P 连接建立后发送硬件信息 ====================

void OnP2PConnectionEstablished(int controlId) {
    Log("P2P connection established with controller " + std::to_string(controlId));
    
    // 发送硬件信息包
    HardwareInfoPacket hwPacket;
    if (g_hardwareInfoManager && g_hardwareInfoManager->GetLocalHardwareInfo(hwPacket)) {
        // 发送数据包给控制端
        SendPacket(controlId, (uint8_t*)&hwPacket, sizeof(HardwareInfoPacket));
        Log("Hardware info sent to controller");
    }
    
    // 定期发送性能统计信息
    // 可以在心跳循环中每 5 秒发送一次
}

// ==================== 编码器切换函数（用于动态适应） ====================

bool SwitchEncoder(EncodingType newType) {
    if (newType == g_activeEncodingType) {
        return true; // 已经是该编码方式
    }

    Log("Switching encoder from " + std::string(GetEncodingTypeName(g_activeEncodingType)) +
        " to " + GetEncodingTypeName(newType));

    // 销毁旧编码器
    g_encoder.reset();

    // 创建新编码器
    g_activeEncodingType = newType;
    g_encoder = std::unique_ptr<IGPUEncoder>(EncoderFactory::CreateEncoder(newType));

    if (!g_encoder) {
        Log("Failed to create new encoder");
        // 回退到 CPU
        g_activeEncodingType = ENCODING_CPU_H264;
        g_encoder = std::unique_ptr<IGPUEncoder>(EncoderFactory::CreateEncoder(ENCODING_CPU_H264));
        return false;
    }

    int targetBitrate = DEFAULT_BITRATE;
    int targetFps = g_systemHardware.isWin7 ? 15 : 60;

    if (!g_encoder->Initialize(g_TargetW, g_TargetH, targetBitrate, targetFps)) {
        Log("Failed to initialize new encoder");
        // 回退到之前的编码器
        return false;
    }

    Log("Encoder switched successfully to " + std::string(g_encoder->GetName()));

    // 发送编码方式切换通知
    EncodingSwitchPacket switchPkt;
    switchPkt.type = 2003; // PKT_ENCODING_SWITCH
    switchPkt.newEncodingType = (uint8_t)newType;
    switchPkt.newBitrate = targetBitrate;
    switchPkt.newFps = targetFps;
    switchPkt.reason = 0; // 0 = 性能

    // 发送通知
    // SendPacket(controlId, (uint8_t*)&switchPkt, sizeof(EncodingSwitchPacket));

    return true;
}

// ==================== 清理函数 ====================

void ShutdownGPUSupport() {
    if (g_encoder) {
        g_encoder->Shutdown();
        g_encoder.reset();
    }
    g_hardwareInfoManager.reset();
}
*/

// ==================== 完整集成指南 ====================

/*
集成步骤：

1. 在 beikongduan.vcxproj 中添加新文件：
   - HardwareDetector.h/cpp
   - GPUEncoder.h/cpp
   - HardwareInfoManager.h/cpp
   - ProtocolExtension.h/cpp

2. 在 beikongduan.cpp 头部添加上述头文件包含

3. 在全局变量部分添加 GPU 相关全局变量

4. 在 main() 函数中调用 InitializeGPUSupport()

5. 在截屏循环中使用 g_encoder->EncodeFrame()

6. 在 P2P 连接建立时发送硬件信息

7. 在程序退出时调用 ShutdownGPUSupport()

8. 对于 Windows 7，系统将自动选择 JPEG 编码或 CPU H.264

性能指标：
- CPU H.264: 30-60 FPS (依系统)
- GPU NVENC: 60-120 FPS (NVIDIA)
- GPU VCE: 60-120 FPS (AMD)
- GPU QSV: 30-60 FPS (Intel)
- JPEG (Win7): 15 FPS

编码延迟：
- CPU H.264: 1-5ms
- GPU NVENC: 1-3ms
- GPU VCE: 2-5ms
- GPU QSV: 3-8ms
*/
