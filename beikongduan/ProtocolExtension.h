#pragma once

#include <stdint.h>
#include "HardwareDetector.h"

#define PROTOCOL_EXTENSION_DEFINED

#pragma pack(push, 1)

// ==================== 协议扩展 ====================

// 现有包类型
enum PacketType {
    PKT_LOGIN_RESP = 1001,
    PKT_CONN_REQ,
    PKT_P2P_INFO,
    PKT_UDP_REGISTER,
    PKT_PUNCH,
    PKT_VIDEO_STREAM,
    PKT_INPUT_EVENT,
    PKT_QUALITY_REQ,
    PKT_KEYBOARD_EVENT,
    PKT_HEARTBEAT,
    PKT_SYSTEM_INFO,
    
    // 新增硬件加速相关包
    PKT_HARDWARE_INFO = 2001,
    PKT_SYSTEM_CAPABILITY = 2002,
    PKT_ENCODING_SWITCH = 2003,
    PKT_PERFORMANCE_STATS = 2004
};

// 编码类型定义
enum VideoCodecType {
    CODEC_H264 = 0,                // CPU H.264
    CODEC_JPEG = 1,                // CPU JPEG (Win7)
    CODEC_NVIDIA_NVENC = 2,        // NVIDIA NVENC
    CODEC_AMD_VCE = 3,             // AMD VCE
    CODEC_INTEL_QSV = 4            // Intel QuickSync
};

// ★ GPUType 已在 HardwareDetector.h 中定义，不再重复定义

// 性能统计包
struct PerformanceStatsPacket {
    uint16_t type;                  // PKT_PERFORMANCE_STATS
    uint32_t encodedFrames;         // 已编码帧数
    uint32_t droppedFrames;         // 丢弃帧数
    uint32_t avgEncodingTime;       // 平均编码时间（ms）
    uint32_t avgBitrate;            // 平均比特率（bps）
    uint16_t avgFrameRate;          // 平均帧率
    uint8_t gpuUtilization;         // GPU 使用率 (0-100%)
    uint8_t cpuUtilization;         // CPU 使用率 (0-100%)
    uint32_t gpuMemoryUsed;         // 已使用 GPU 内存（MB）
};

#pragma pack(pop)

// 性能统计管理器
class PerformanceMonitor {
public:
    PerformanceMonitor();
    ~PerformanceMonitor();

    void StartFrameEncoding();
    void EndFrameEncoding();
    void RecordFrameSize(uint32_t sizeBytes);
    void RecordFrameDropped();

    PerformanceStatsPacket GetStats();
    void ResetStats();

private:
    uint32_t totalEncodedFrames;
    uint32_t totalDroppedFrames;
    uint64_t totalEncodingTime;
    uint32_t totalBytesEncoded;
    
    uint64_t frameStartTime;
    double gpuUtilization;
    double cpuUtilization;
};
