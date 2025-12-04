#include "HardwareInfoManager.h"
#include <iostream>
#include <stdio.h>

HardwareInfoManager::HardwareInfoManager() : infoDetected(false) {
    ZeroMemory(&localInfo, sizeof(HardwareInfo));
    ZeroMemory(&localPacket, sizeof(HardwareInfoPacket));
}

HardwareInfoManager::~HardwareInfoManager() {
}

bool HardwareInfoManager::GetLocalHardwareInfo(HardwareInfoPacket& outPacket) {
    if (!infoDetected) {
        if (!detector.DetectHardware(localInfo)) {
            return false;
        }
        infoDetected = true;
    }

    // 填充数据包
    ZeroMemory(&outPacket, sizeof(HardwareInfoPacket));
    outPacket.type = 2001; // PKT_HARDWARE_INFO
    outPacket.gpuType = (uint8_t)localInfo.gpuType;
    outPacket.encodingType = (uint8_t)localInfo.recommendedEncoding;
    outPacket.isWin7 = localInfo.isWin7 ? 1 : 0;
    outPacket.isWin10Plus = localInfo.isWin10Plus ? 1 : 0;
    outPacket.gpuMemory = (uint32_t)(localInfo.gpuMemory / (1024 * 1024));
    outPacket.cpuCount = (uint32_t)localInfo.processorCount;
    outPacket.totalMemory = (uint32_t)(localInfo.totalMemory / (1024 * 1024));
    outPacket.supportsNVENC = localInfo.supportsNVENC ? 1 : 0;
    outPacket.supportsVCE = localInfo.supportsVCE ? 1 : 0;
    outPacket.supportsQSV = localInfo.supportsQSV ? 1 : 0;

    strncpy_s(outPacket.gpuName, sizeof(outPacket.gpuName), localInfo.gpuName.c_str(), _TRUNCATE);
    strncpy_s(outPacket.processorName, sizeof(outPacket.processorName), localInfo.processorName.c_str(), _TRUNCATE);

    localPacket = outPacket;
    return true;
}

bool HardwareInfoManager::GetRemoteHardwareInfo(const HardwareInfoPacket& packet) {
    // 记录远程硬件信息
    // 这个函数可以扩展用于远程硬件跟踪
    return true;
}

void HardwareInfoManager::LogHardwareInfo(const HardwareInfoPacket& packet) {
    printf("========== Remote Hardware Info ==========\n");
    printf("GPU Type: ");
    switch (packet.gpuType) {
        case 1: printf("NVIDIA\n"); break;
        case 2: printf("AMD\n"); break;
        case 3: printf("Intel\n"); break;
        default: printf("Unknown\n");
    }

    printf("GPU Name: %s\n", packet.gpuName);
    printf("GPU Memory: %u MB\n", packet.gpuMemory);
    printf("CPU Name: %s\n", packet.processorName);
    printf("CPU Count: %u\n", packet.cpuCount);
    printf("Total Memory: %u MB\n", packet.totalMemory);

    printf("Operating System: %s\n", packet.isWin7 ? "Windows 7" : "Windows 8+");
    printf("Supports NVENC: %s\n", packet.supportsNVENC ? "Yes" : "No");
    printf("Supports VCE: %s\n", packet.supportsVCE ? "Yes" : "No");
    printf("Supports QSV: %s\n", packet.supportsQSV ? "Yes" : "No");

    printf("Recommended Encoding: ");
    switch (packet.encodingType) {
        case 0: printf("CPU H.264\n"); break;
        case 1: printf("CPU JPEG (Win7)\n"); break;
        case 2: printf("NVIDIA NVENC\n"); break;
        case 3: printf("AMD VCE\n"); break;
        case 4: printf("Intel QSV\n"); break;
        default: printf("Unknown\n");
    }
    printf("=========================================\n");
}

void HardwareInfoManager::LogLocalHardwareInfo() {
    LogHardwareInfo(localPacket);
}
