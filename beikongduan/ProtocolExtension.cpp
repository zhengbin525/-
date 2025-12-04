#include "ProtocolExtension.h"
#include <windows.h>
#include <chrono>

#pragma comment(lib, "kernel32.lib")

PerformanceMonitor::PerformanceMonitor()
    : totalEncodedFrames(0), totalDroppedFrames(0), totalEncodingTime(0),
    totalBytesEncoded(0), frameStartTime(0), gpuUtilization(0), cpuUtilization(0) {
}

PerformanceMonitor::~PerformanceMonitor() {
}

void PerformanceMonitor::StartFrameEncoding() {
    frameStartTime = GetTickCount64();
}

void PerformanceMonitor::EndFrameEncoding() {
    if (frameStartTime > 0) {
        uint64_t endTime = GetTickCount64();
        totalEncodingTime += (endTime - frameStartTime);
        totalEncodedFrames++;
        frameStartTime = 0;
    }
}

void PerformanceMonitor::RecordFrameSize(uint32_t sizeBytes) {
    totalBytesEncoded += sizeBytes;
}

void PerformanceMonitor::RecordFrameDropped() {
    totalDroppedFrames++;
}

PerformanceStatsPacket PerformanceMonitor::GetStats() {
    PerformanceStatsPacket stats;
    ZeroMemory(&stats, sizeof(PerformanceStatsPacket));
    
    stats.type = 2004; // PKT_PERFORMANCE_STATS
    stats.encodedFrames = totalEncodedFrames;
    stats.droppedFrames = totalDroppedFrames;
    
    if (totalEncodedFrames > 0) {
        stats.avgEncodingTime = (uint32_t)(totalEncodingTime / totalEncodedFrames);
    }
    
    if (totalEncodedFrames > 0 && totalEncodingTime > 0) {
        // 假设 60 FPS 的帧率
        uint32_t seconds = (uint32_t)(totalEncodingTime / 1000);
        if (seconds > 0) {
            stats.avgBitrate = (totalBytesEncoded * 8) / seconds;
            stats.avgFrameRate = totalEncodedFrames / seconds;
        }
    }
    
    stats.gpuUtilization = (uint8_t)gpuUtilization;
    stats.cpuUtilization = (uint8_t)cpuUtilization;
    
    return stats;
}

void PerformanceMonitor::ResetStats() {
    totalEncodedFrames = 0;
    totalDroppedFrames = 0;
    totalEncodingTime = 0;
    totalBytesEncoded = 0;
}
