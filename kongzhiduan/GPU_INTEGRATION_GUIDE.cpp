// ==================== GPU 解码集成示例 (kongzhiduan.cpp 中的使用) ====================

/*
在 kongzhiduan.cpp 中添加以下头文件：

#include "GPUDecoder.h"
#include "HardwareDetector.h"

在全局变量部分添加：

// GPU 硬件相关全局变量
std::unique_ptr<IGPUDecoder> g_decoder;
std::unique_ptr<HardwareDetector> g_hardwareDetector;
HardwareInfo g_localHardwareInfo;
uint8_t g_remoteEncodingType = ENCODING_CPU_H264;
std::atomic<bool> g_decoderReady(false);
*/

// ==================== 初始化函数 ====================

/*
// 在程序启动时调用
bool InitializeGPUDecoder() {
    // 1. 检测本地硬件
    g_hardwareDetector = std::make_unique<HardwareDetector>();
    if (!g_hardwareDetector->DetectHardware(g_localHardwareInfo)) {
        Log("Failed to detect local hardware");
        return false;
    }

    Log("========== Local Hardware Detected ==========");
    Log(std::string("GPU: ") + g_localHardwareInfo.gpuName);
    Log(std::string("GPU Vendor: ") + g_localHardwareInfo.gpuVendor);
    
    // 2. 创建默认 CPU 解码器（将根据远程硬件信息进行切换）
    g_decoder = std::unique_ptr<IGPUDecoder>(DecoderFactory::CreateDecoder(0)); // 0 = CPU

    if (!g_decoder || !g_decoder->Initialize(3840, 2160)) {
        Log("Failed to initialize decoder");
        return false;
    }

    g_decoderReady = true;
    Log("Decoder initialized: " + std::string(g_decoder->GetName()));
    return true;
}

// ==================== 处理远程硬件信息包 ====================

void OnReceiveHardwareInfoPacket(const HardwareInfoPacket& hwPacket) {
    Log("========== Remote Hardware Info Received ==========");
    Log(std::string("Remote GPU: ") + hwPacket.gpuName);
    Log(std::string("Remote GPU Type: ") + 
        (hwPacket.gpuType == 1 ? "NVIDIA" : 
         hwPacket.gpuType == 2 ? "AMD" : 
         hwPacket.gpuType == 3 ? "Intel" : "CPU"));
    Log(std::string("Remote GPU Memory: ") + std::to_string(hwPacket.gpuMemory) + " MB");
    Log(std::string("Remote CPU: ") + hwPacket.processorName);
    Log(std::string("Remote Recommended Encoding: ") + 
        (hwPacket.encodingType == 0 ? "CPU H.264" :
         hwPacket.encodingType == 1 ? "CPU JPEG (Win7)" :
         hwPacket.encodingType == 2 ? "NVIDIA NVENC" :
         hwPacket.encodingType == 3 ? "AMD VCE" :
         hwPacket.encodingType == 4 ? "Intel QSV" : "Unknown"));
    
    g_remoteEncodingType = hwPacket.encodingType;

    // 根据远程编码类型选择对应的解码器
    // 对于 H.264 编码类型，我们根据远程 GPU 类型选择相应的解码器
    int decoderType = 0; // 默认 CPU
    
    if (hwPacket.gpuType == 1 && g_localHardwareInfo.supportsNVENC) {
        // 远程是 NVIDIA，本地也支持，使用 NVIDIA 解码
        decoderType = 1;
    } else if (hwPacket.gpuType == 2 && g_localHardwareInfo.supportsVCE) {
        // 远程是 AMD，本地也支持，使用 AMD 解码
        decoderType = 2;
    } else if (hwPacket.gpuType == 3 && g_localHardwareInfo.supportsQSV) {
        // 远程是 Intel，本地也支持，使用 Intel 解码
        decoderType = 3;
    }
    
    // 如果本地支持硬件解码，尝试切换到硬件解码器
    if (decoderType != 0) {
        Log("Attempting to switch to hardware decoder type " + std::to_string(decoderType));
        SwitchDecoder(decoderType);
    }
}

// ==================== 解码循环中的使用 ====================

bool DecodeVideoFrame(const uint8_t* compressedData, int dataSize, uint8_t* outRGB32) {
    if (!g_decoderReady || !g_decoder) {
        return false;
    }

    return g_decoder->DecodeFrame(compressedData, dataSize, outRGB32);
}

// ==================== 解码器切换函数 ====================

bool SwitchDecoder(int decoderType) {
    // 获取旧解码器的名称
    const char* oldName = g_decoder ? g_decoder->GetName() : "Unknown";
    
    // 创建新解码器
    auto newDecoder = std::unique_ptr<IGPUDecoder>(DecoderFactory::CreateDecoder(decoderType));
    
    if (!newDecoder || !newDecoder->Initialize(3840, 2160)) {
        Log("Failed to create or initialize decoder type " + std::to_string(decoderType));
        Log("Keeping current decoder: " + std::string(oldName));
        return false;
    }

    // 销毁旧解码器
    g_decoder = std::move(newDecoder);

    Log("Decoder switched from " + std::string(oldName) + " to " + 
        std::string(g_decoder->GetName()));

    return true;
}

// ==================== 处理编码方式切换通知 ====================

void OnReceiveEncodingSwitchPacket(const EncodingSwitchPacket& switchPkt) {
    Log("Encoding switch notification received");
    Log(std::string("New Encoding Type: ") + 
        (switchPkt.newEncodingType == 0 ? "CPU H.264" :
         switchPkt.newEncodingType == 1 ? "CPU JPEG" :
         switchPkt.newEncodingType == 2 ? "NVIDIA NVENC" :
         switchPkt.newEncodingType == 3 ? "AMD VCE" :
         switchPkt.newEncodingType == 4 ? "Intel QSV" : "Unknown"));
    Log(std::string("New Bitrate: ") + std::to_string(switchPkt.newBitrate) + " bps");
    Log(std::string("New FPS: ") + std::to_string(switchPkt.newFps));
    
    g_remoteEncodingType = switchPkt.newEncodingType;
    
    // 可以根据新的编码类型调整显示参数或解码器
}

// ==================== 清理函数 ====================

void ShutdownGPUDecoder() {
    if (g_decoder) {
        g_decoder->Shutdown();
        g_decoder.reset();
    }
    g_hardwareDetector.reset();
}

// ==================== 在接收网络数据的地方集成 ====================

// 在 ReceiveUdp() 或相应的网络处理函数中添加

void ProcessReceivedPacket(uint16_t packetType, const uint8_t* data, int size) {
    if (packetType == 2001) { // PKT_HARDWARE_INFO
        if (size >= sizeof(HardwareInfoPacket)) {
            const HardwareInfoPacket* hwPacket = (const HardwareInfoPacket*)data;
            OnReceiveHardwareInfoPacket(*hwPacket);
        }
    } else if (packetType == 2003) { // PKT_ENCODING_SWITCH
        if (size >= sizeof(EncodingSwitchPacket)) {
            const EncodingSwitchPacket* switchPkt = (const EncodingSwitchPacket*)data;
            OnReceiveEncodingSwitchPacket(*switchPkt);
        }
    }
    // ... 其他包类型处理 ...
}
*/

// ==================== 完整集成指南 ====================

/*
集成步骤：

1. 在 kongzhiduan.vcxproj 中添加新文件：
   - GPUDecoder.h/cpp
   - HardwareDetector.h/cpp (如果不在公共目录)
   - ProtocolExtension.h/cpp (如果不在公共目录)

2. 在 kongzhiduan.cpp 头部添加上述头文件包含

3. 在全局变量部分添加 GPU 相关全局变量

4. 在初始化时调用 InitializeGPUDecoder()

5. 在接收网络数据时处理硬件信息包和编码切换包

6. 在视频帧解码时使用 g_decoder->DecodeFrame()

7. 程序退出时调用 ShutdownGPUDecoder()

硬件加速效果：
- 使用 GPU 硬件解码可以显著降低 CPU 使用率
- 在 4K 分辨率下效果最明显
- NVIDIA NVDEC: CPU 使用率 < 5%
- AMD AMFVD: CPU 使用率 < 8%
- Intel QSV: CPU 使用率 < 10%
- CPU-only: CPU 使用率 20-50%

建议：
- 在远程硬件信息中检测到 GPU 后自动切换到硬件解码
- 如果硬件解码失败，自动降级到 CPU 解码
- 定期获取远程性能统计信息以优化编码参数
*/
