#pragma once

#include <stdint.h>
#include "HardwareDetector.h"

#pragma pack(push, 1)

// ★ 注意：以下定义已移至 ProtocolExtension.h
// 请通过 #include "ProtocolExtension.h" 访问这些定义
// （本文件保留用于向后兼容）

// 硬件信息包结构（从被控端发送到控制端）
struct HardwareInfoPacket {
    uint16_t type;                  // PKT_HARDWARE_INFO
    uint8_t gpuType;                // GPUType enum
    uint8_t encodingType;           // EncodingType enum
    uint8_t isWin7;                 // 是否为 Windows 7
    uint8_t isWin10Plus;            // 是否为 Windows 10+
    uint32_t gpuMemory;             // GPU 内存（MB）
    uint32_t cpuCount;              // CPU 核心数
    uint32_t totalMemory;           // 系统内存（MB）
    uint8_t supportsNVENC;          // 支持 NVIDIA NVENC
    uint8_t supportsVCE;            // 支持 AMD VCE
    uint8_t supportsQSV;            // 支持 Intel QSV
    char gpuName[64];               // GPU 名称
    char processorName[64];         // CPU 名称
};

// 系统能力信息包（从控制端发送给被控端）
struct SystemCapabilityPacket {
    uint16_t type;                  // PKT_SYSTEM_CAPABILITY
    uint8_t remoteGpuType;          // 远程控制端 GPU 类型
    uint8_t remoteEncodingType;     // 远程控制端推荐编码类型
    uint8_t supportsHardwareDecode; // 是否支持硬件解码
};

// 编码方式切换通知
struct EncodingSwitchPacket {
    uint16_t type;                  // PKT_ENCODING_SWITCH
    uint8_t newEncodingType;        // 新的编码类型
    uint32_t newBitrate;            // 新的比特率
    uint16_t newFps;                // 新的帧率
    uint8_t reason;                 // 切换原因 (0=性能, 1=质量, 2=带宽, 3=错误恢复)
};

#pragma pack(pop)

// 硬件信息管理器
class HardwareInfoManager {
public:
    HardwareInfoManager();
    ~HardwareInfoManager();

    // 获取硬件信息
    bool GetLocalHardwareInfo(HardwareInfoPacket& outPacket);
    bool GetRemoteHardwareInfo(const HardwareInfoPacket& packet);

    // 日志输出
    void LogHardwareInfo(const HardwareInfoPacket& packet);
    void LogLocalHardwareInfo();

private:
    HardwareDetector detector;
    HardwareInfo localInfo;
    HardwareInfoPacket localPacket;
    bool infoDetected;
};
