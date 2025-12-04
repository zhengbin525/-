#pragma once
#include <stdint.h>

// 服务器配置
#define SERVER_IP       "192.140.161.52" 
#define SERVER_PORT     9527

// 视频配置
#define VIDEO_BITRATE   2500000 // 2.5Mbps
#define FPS             30

// 协议包定义
#pragma pack(push, 1)

enum PacketType {
    // TCP 信令
    PKT_LOGIN_REQ = 1000,
    PKT_LOGIN_RESP,
    PKT_CONN_REQ,       // 控制端请求连接
    PKT_P2P_INFO,       // 服务器下发打洞信息

    // UDP 信令 (直接走 Socket)
    PKT_UDP_REGISTER,   // 向服务器汇报 UDP 端口
    PKT_PUNCH,          // 打洞包

    // ENet 业务数据
    PKT_VIDEO_STREAM,
    PKT_INPUT_EVENT,
    PKT_KEYFRAME_REQ    // 请求关键帧
};

struct PacketHeader {
    uint16_t type;
    int fromId;
    int toId;
};

// P2P 地址信息
struct P2PInfo {
    uint32_t ip;        // 网络字节序
    uint16_t port;      // 网络字节序
};

// 视频头
struct VideoHeader {
    uint16_t type;      // PKT_VIDEO_STREAM
    uint32_t size;      // H264 数据大小
    uint16_t width;
    uint16_t height;
};

// 输入事件
struct InputPacket {
    uint16_t type;      // PKT_INPUT_EVENT
    uint8_t eventType;  // 1=Move, 2=LDown, 3=LUp...
    float x;            // 0.0-1.0
    float y;            // 0.0-1.0
    int extra;
};

#pragma pack(pop)
