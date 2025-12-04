// ==================== 核心集成代码示例 ====================
// 这个文件展示了如何在实际项目中集成 GPU 硬件加速功能
// 复制相应代码段到你的 beikongduan.cpp 和 kongzhiduan.cpp 中

// ==================== 被控端集成 (beikongduan.cpp) ====================

/*
========== 步骤 1: 添加头文件 ==========
在 beikongduan.cpp 顶部添加:
*/
#include "HardwareDetector.h"
#include "HardwareInfoManager.h"
#include "GPUEncoder.h"
#include "JPEGCodec.h"
#include "ProtocolExtension.h"

/*
========== 步骤 2: 添加全局变量 ==========
在全局变量部分添加:
*/
// GPU 和硬件相关
std::unique_ptr<HardwareInfoManager> g_hardwareInfoManager = nullptr;
std::unique_ptr<IGPUEncoder> g_encoder = nullptr;
HardwareInfo g_systemHardware = {};
PerformanceMonitor g_performanceMonitor;
EncodingType g_activeEncodingType = ENCODING_CPU_H264;

// 用于跟踪编码性能
struct {
    uint32_t totalFrames = 0;
    uint32_t droppedFrames = 0;
    uint32_t totalBytes = 0;
    uint64_t totalEncodingTime = 0;
} g_encodingStats;

/*
========== 步骤 3: 初始化函数 ==========
在 main() 或初始化代码中调用此函数:
*/
bool InitializeGPUSupport() {
    Log("========== Initializing GPU Support ==========");
    
    // 1. 创建硬件信息管理器
    g_hardwareInfoManager = std::make_unique<HardwareInfoManager>();
    if (!g_hardwareInfoManager) {
        Log("ERROR: Failed to create HardwareInfoManager");
        return false;
    }
    
    // 2. 检测本地硬件
    HardwareDetector detector;
    if (!detector.DetectHardware(g_systemHardware)) {
        Log("ERROR: Failed to detect hardware");
        return false;
    }
    
    // 3. 输出硬件信息
    Log("----------------------------------------");
    Log("Hardware Detection Results:");
    Log("----------------------------------------");
    
    if (g_systemHardware.isWin7) {
        Log("OS: Windows 7 - Will use JPEG encoding (15 FPS)");
    } else {
        Log("OS: Windows 8+ - GPU acceleration enabled");
    }
    
    Log(std::string("GPU Type: ") + g_systemHardware.gpuVendor);
    Log(std::string("GPU Name: ") + g_systemHardware.gpuName);
    Log(std::string("GPU Memory: ") + std::to_string(g_systemHardware.gpuMemory / (1024*1024)) + " MB");
    Log(std::string("CPU: ") + g_systemHardware.processorName);
    Log(std::string("CPU Cores: ") + std::to_string(g_systemHardware.processorCount));
    Log(std::string("System Memory: ") + std::to_string(g_systemHardware.totalMemory / (1024*1024)) + " MB");
    
    Log(std::string("Supports NVENC: ") + (g_systemHardware.supportsNVENC ? "Yes" : "No"));
    Log(std::string("Supports VCE: ") + (g_systemHardware.supportsVCE ? "Yes" : "No"));
    Log(std::string("Supports QSV: ") + (g_systemHardware.supportsQSV ? "Yes" : "No"));
    
    Log(std::string("Recommended Encoding: ") + GetEncodingTypeName(g_systemHardware.recommendedEncoding));
    Log("----------------------------------------");
    
    // 4. 创建编码器
    g_activeEncodingType = g_systemHardware.recommendedEncoding;
    g_encoder = std::unique_ptr<IGPUEncoder>(
        EncoderFactory::CreateEncoder(g_activeEncodingType));
    
    if (!g_encoder) {
        Log("ERROR: Failed to create encoder");
        return false;
    }
    
    Log(std::string("Encoder created: ") + g_encoder->GetName());
    
    // 5. 初始化编码器
    int targetBitrate = DEFAULT_BITRATE; // 通常为 4000000 (4 Mbps)
    int targetFps = g_systemHardware.isWin7 ? 15 : 60;
    
    if (!g_encoder->Initialize(g_TargetW, g_TargetH, targetBitrate, targetFps)) {
        Log("ERROR: Failed to initialize encoder");
        g_encoder.reset();
        return false;
    }
    
    Log(std::string("Encoder initialized: ") + std::to_string(g_TargetW) + "x" + 
        std::to_string(g_TargetH) + " @ " + std::to_string(targetFps) + " FPS");
    Log("GPU support initialized successfully!\n");
    
    return true;
}

/*
========== 步骤 4: 在截屏循环中替换编码代码 ==========
在主截屏循环中替换原有的编码代码:
*/
void ScreenCaptureEncodingLoop() {
    while (g_Running) {
        // ... 现有的截屏代码 ...
        // uint8_t* screenData = CaptureScreenToRGBA32();
        
        if (!g_encoder) {
            std::this_thread::sleep_for(std::chrono::milliseconds(33));
            continue;
        }
        
        std::vector<uint8_t> encodedData;
        
        // 记录编码性能
        g_performanceMonitor.StartFrameEncoding();
        uint64_t encodeStartTime = GetTickCount64();
        
        // 使用新的编码器进行编码
        bool encodeSuccess = g_encoder->EncodeFrame(screenData, encodedData);
        
        uint64_t encodeEndTime = GetTickCount64();
        g_performanceMonitor.EndFrameEncoding();
        
        if (encodeSuccess && !encodedData.empty()) {
            // 记录编码统计
            g_performanceMonitor.RecordFrameSize(encodedData.size());
            g_encodingStats.totalFrames++;
            g_encodingStats.totalBytes += encodedData.size();
            g_encodingStats.totalEncodingTime += (encodeEndTime - encodeStartTime);
            
            // 发送编码后的视频流到控制端
            SendVideoFrame(encodedData);
            
            // 每 300 帧 (10 秒 @ 30 FPS) 输出性能统计
            if (g_encodingStats.totalFrames % 300 == 0) {
                double avgEncodingTime = (double)g_encodingStats.totalEncodingTime / 
                                        g_encodingStats.totalFrames;
                double avgBitrate = (g_encodingStats.totalBytes * 8) / 
                                   (g_encodingStats.totalFrames / 30.0); // 假设 30 FPS
                
                Log(std::string("Encoding Stats - Frames: ") + 
                    std::to_string(g_encodingStats.totalFrames) +
                    ", Dropped: " + std::to_string(g_encodingStats.droppedFrames) +
                    ", Avg Time: " + std::to_string((int)avgEncodingTime) + "ms" +
                    ", Avg Bitrate: " + std::to_string((int)(avgBitrate/1000)) + "kbps");
            }
        } else {
            g_performanceMonitor.RecordFrameDropped();
            g_encodingStats.droppedFrames++;
            Log("WARNING: Frame encoding failed");
        }
        
        // 控制帧率
        std::this_thread::sleep_for(std::chrono::milliseconds(16)); // ~60 FPS
    }
}

/*
========== 步骤 5: P2P 连接建立后发送硬件信息 ==========
在 P2P 连接成功时调用此函数:
*/
void OnP2PConnectionEstablished(int controlId) {
    Log(std::string("P2P connection established with controller ID: ") + 
        std::to_string(controlId));
    
    // 获取硬件信息包
    HardwareInfoPacket hwPacket;
    if (g_hardwareInfoManager && 
        g_hardwareInfoManager->GetLocalHardwareInfo(hwPacket)) {
        
        // 发送硬件信息包到控制端
        // 这里假设有一个 SendPacketToController 函数
        SendPacketToController(controlId, (uint8_t*)&hwPacket, sizeof(HardwareInfoPacket));
        
        Log("Hardware info packet sent to controller");
        g_hardwareInfoManager->LogLocalHardwareInfo();
    } else {
        Log("WARNING: Could not get hardware info");
    }
    
    // 定期发送性能统计信息 (可以在心跳循环中进行)
    // 例如每 5 秒发送一次
}

/*
========== 步骤 6: 编码器切换函数 (可选) ==========
用于动态适应网络条件或性能变化:
*/
bool SwitchEncoder(EncodingType newType) {
    if (newType == g_activeEncodingType) {
        return true; // 已经是该类型
    }
    
    Log(std::string("Attempting encoder switch: ") + 
        GetEncodingTypeName(g_activeEncodingType) + " -> " + 
        GetEncodingTypeName(newType));
    
    // 销毁旧编码器
    if (g_encoder) {
        g_encoder->Shutdown();
        g_encoder.reset();
    }
    
    // 创建新编码器
    g_activeEncodingType = newType;
    g_encoder = std::unique_ptr<IGPUEncoder>(
        EncoderFactory::CreateEncoder(newType));
    
    if (!g_encoder) {
        Log("ERROR: Failed to create new encoder, falling back to CPU");
        g_activeEncodingType = ENCODING_CPU_H264;
        g_encoder = std::unique_ptr<IGPUEncoder>(
            EncoderFactory::CreateEncoder(ENCODING_CPU_H264));
        return false;
    }
    
    // 初始化新编码器
    int targetBitrate = 4000000;
    int targetFps = 60;
    
    if (!g_encoder->Initialize(g_TargetW, g_TargetH, targetBitrate, targetFps)) {
        Log("ERROR: Failed to initialize new encoder");
        return false;
    }
    
    Log(std::string("Encoder switched successfully to: ") + g_encoder->GetName());
    
    // 通知控制端编码方式已切换
    // EncodingSwitchPacket switchPkt;
    // switchPkt.type = 2003;
    // switchPkt.newEncodingType = (uint8_t)newType;
    // switchPkt.newBitrate = targetBitrate;
    // switchPkt.newFps = targetFps;
    // SendPacketToController(controlId, (uint8_t*)&switchPkt, sizeof(EncodingSwitchPacket));
    
    return true;
}

/*
========== 步骤 7: 清理函数 ==========
在程序退出时调用:
*/
void ShutdownGPUSupport() {
    Log("Shutting down GPU support...");
    
    // 关闭编码器
    if (g_encoder) {
        g_encoder->Shutdown();
        g_encoder.reset();
    }
    
    // 清理硬件信息管理器
    g_hardwareInfoManager.reset();
    
    Log("GPU support shutdown complete");
}

// ==================== 控制端集成 (kongzhiduan.cpp) ====================

/*
========== 控制端步骤 1: 添加头文件 ==========
*/
#include "GPUDecoder.h"
#include "HardwareDetector.h"
#include "JPEGCodec.h"

/*
========== 控制端步骤 2: 全局变量 ==========
*/
std::unique_ptr<IGPUDecoder> g_decoder = nullptr;
std::unique_ptr<HardwareDetector> g_hardwareDetector = nullptr;
HardwareInfo g_localHardwareInfo = {};
uint8_t g_remoteEncodingType = ENCODING_CPU_H264;
uint8_t g_remoteGPUType = GPU_TYPE_CPU;

/*
========== 控制端步骤 3: 初始化函数 ==========
*/
bool InitializeGPUDecoder() {
    Log("========== Initializing GPU Decoder ==========");
    
    // 1. 检测本地硬件
    g_hardwareDetector = std::make_unique<HardwareDetector>();
    if (!g_hardwareDetector->DetectHardware(g_localHardwareInfo)) {
        Log("WARNING: Could not detect local hardware");
    } else {
        Log(std::string("Local GPU: ") + g_localHardwareInfo.gpuName);
    }
    
    // 2. 创建默认解码器 (CPU)
    g_decoder = std::unique_ptr<IGPUDecoder>(
        DecoderFactory::CreateDecoder(0)); // 0 = CPU decoder
    
    if (!g_decoder || !g_decoder->Initialize(3840, 2160)) {
        Log("ERROR: Failed to initialize decoder");
        return false;
    }
    
    Log(std::string("Decoder initialized: ") + g_decoder->GetName());
    Log("GPU decoder initialization complete\n");
    
    return true;
}

/*
========== 控制端步骤 4: 处理远程硬件信息包 ==========
在接收网络数据时调用此函数:
*/
void OnReceiveHardwareInfoPacket(const HardwareInfoPacket& hwPacket) {
    Log("========== Remote Hardware Info Received ==========");
    Log(std::string("Remote GPU: ") + hwPacket.gpuName);
    Log(std::string("Remote GPU Type: ") + GetGPUTypeName((GPUType)hwPacket.gpuType));
    Log(std::string("Remote GPU Memory: ") + std::to_string(hwPacket.gpuMemory) + " MB");
    Log(std::string("Remote CPU: ") + hwPacket.processorName);
    Log(std::string("Remote Encoding: ") + GetEncodingTypeName((EncodingType)hwPacket.encodingType));
    Log("=========================================");
    
    // 保存远程编码类型
    g_remoteEncodingType = hwPacket.encodingType;
    g_remoteGPUType = hwPacket.gpuType;
    
    // 根据远程 GPU 类型和本地能力选择解码器
    int decoderType = 0; // 默认 CPU
    
    // 如果远程也是 GPU 编码，我们尝试使用匹配的 GPU 解码
    if (hwPacket.gpuType == GPU_TYPE_NVIDIA && g_localHardwareInfo.supportsNVENC) {
        Log("Both remote and local are NVIDIA, using NVIDIA decoder");
        decoderType = 1;
    } else if (hwPacket.gpuType == GPU_TYPE_AMD && g_localHardwareInfo.supportsVCE) {
        Log("Both remote and local are AMD, using AMD decoder");
        decoderType = 2;
    } else if (hwPacket.gpuType == GPU_TYPE_INTEL && g_localHardwareInfo.supportsQSV) {
        Log("Both remote and local are Intel, using Intel decoder");
        decoderType = 3;
    } else {
        Log("Using CPU decoder (no matching GPU or CPU-only remote)");
    }
    
    // 如果需要切换解码器
    if (decoderType != 0) {
        SwitchDecoder(decoderType);
    }
}

/*
========== 控制端步骤 5: 解码器切换函数 ==========
*/
bool SwitchDecoder(int decoderType) {
    const char* oldName = g_decoder ? g_decoder->GetName() : "None";
    
    Log(std::string("Attempting decoder switch to type: ") + std::to_string(decoderType));
    
    // 创建新解码器
    auto newDecoder = std::unique_ptr<IGPUDecoder>(
        DecoderFactory::CreateDecoder(decoderType));
    
    if (!newDecoder || !newDecoder->Initialize(3840, 2160)) {
        Log("WARNING: Failed to initialize new decoder, keeping current");
        return false;
    }
    
    // 销毁旧解码器
    g_decoder = std::move(newDecoder);
    
    Log(std::string("Decoder switched: ") + oldName + " -> " + g_decoder->GetName());
    return true;
}

/*
========== 控制端步骤 6: 解码循环代码 ==========
在显示循环中替换原有的解码代码:
*/
bool DecodeAndDisplayFrame(const uint8_t* compressedData, int dataSize, 
                           uint8_t* rgbDisplayBuffer) {
    if (!g_decoder || !compressedData || !rgbDisplayBuffer) {
        return false;
    }
    
    // 使用当前解码器解码
    if (!g_decoder->DecodeFrame(compressedData, dataSize, rgbDisplayBuffer)) {
        Log("WARNING: Frame decoding failed");
        return false;
    }
    
    // 在这里可以将 rgbDisplayBuffer 显示到屏幕上
    return true;
}

/*
========== 控制端步骤 7: 网络数据处理 ==========
在 ReceiveUdp() 或类似函数中处理新的包类型:
*/
void ProcessUDPPacket(const uint8_t* data, int size) {
    if (size < 2) return;
    
    uint16_t packetType = *(uint16_t*)data;
    
    switch (packetType) {
        case 2001: // PKT_HARDWARE_INFO
            if (size >= sizeof(HardwareInfoPacket)) {
                OnReceiveHardwareInfoPacket(*(HardwareInfoPacket*)data);
            }
            break;
            
        case 2003: // PKT_ENCODING_SWITCH
            if (size >= sizeof(EncodingSwitchPacket)) {
                EncodingSwitchPacket* pkt = (EncodingSwitchPacket*)data;
                Log(std::string("Remote encoding switched to: ") + 
                    GetEncodingTypeName((EncodingType)pkt->newEncodingType));
                g_remoteEncodingType = pkt->newEncodingType;
            }
            break;
            
        case PKT_VIDEO_STREAM: // 原有的视频流包
            // ... 原有的视频处理代码 ...
            break;
            
        default:
            // ... 其他包类型处理 ...
            break;
    }
}

/*
========== 控制端步骤 8: 清理函数 ==========
*/
void ShutdownGPUDecoder() {
    Log("Shutting down GPU decoder...");
    
    if (g_decoder) {
        g_decoder->Shutdown();
        g_decoder.reset();
    }
    
    g_hardwareDetector.reset();
    
    Log("GPU decoder shutdown complete");
}

// ==================== 使用提示 ====================

/*
1. 复制上面的代码到相应的文件中

2. 在 main() 中调用:
   if (!InitializeGPUSupport()) return 1;
   if (!InitializeGPUDecoder()) return 1;

3. 在程序退出前调用:
   ShutdownGPUSupport();
   ShutdownGPUDecoder();

4. 在 P2P 连接成功时调用:
   OnP2PConnectionEstablished(controlId);

5. 在网络数据处理中集成:
   ProcessUDPPacket(data, size);

6. 根据具体项目调整函数名称和接口

更多详细信息请查阅:
- GPU_ACCELERATION_DEPLOYMENT_GUIDE.md
- GPU_HARDWARE_QUICK_START.md
*/
