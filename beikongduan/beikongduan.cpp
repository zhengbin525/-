// Host_Full_Stable.cpp : 商业级被控端 (网络与UI双重稳定版)
//
// ★★★ 变更日志 ★★★
// 1. [已保留] 修复了 wWinMain 的编译错误。
// 2. [新整合] 增强 HeartbeatLoop，在P2P连接后实现向控制端的双向心跳，同时保活连接与NAT。
// 3. [新整合] 在 ReceiveUdp 中增加了对来自控制端心跳包的处理。
// 4. [新整合] 重构了超时逻辑 (ConnectionTimeoutLoop)，采用更长的超时(20秒)和探测机制，大幅提升稳定性。
// 5. [新整合] 优化了超时后的状态重置，使被控端能平滑地回到等待连接的状态。

#define _CRT_SECURE_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN

// === 1. 链接库 ===
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "Bcrypt.lib")
#pragma comment(lib, "Secur32.lib")
#pragma comment(lib, "Shlwapi.lib")
#pragma comment(lib, "Mfplat.lib")
#pragma comment(lib, "Mfuuid.lib")
#pragma comment(lib, "Strmiids.lib")

// === 2. 头文件 ===
#include <boost/asio.hpp>
#include <windows.h>
#include <commctrl.h>
#include <iostream>
#include <thread>
#include <vector>
#include <atomic>
#include <string>
#include <ctime>
#include <algorithm>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libavutil/imgutils.h>
}
#include <libyuv.h>

// GPU 硬件加速模块
#include "HardwareDetector.h"
#include "GPUEncoder.h"
#include "JPEGCodec.h"
#include "HardwareInfoManager.h"
#include "ProtocolExtension.h"

#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

using boost::asio::ip::udp;
using boost::asio::ip::tcp;

// ==========================================
// ★ 3. 协议定义 (必须与控制端一致) ★
// ==========================================
#define SERVER_IP "192.140.161.52"
#define SERVER_PORT_STR "9527"
#define HOST_UDP_PORT 60000
#define MTU_SIZE 1400
#define DEFAULT_BITRATE 4000000
#define WM_UPDATE_LOG (WM_USER + 100)
#define WM_UPDATE_ID (WM_USER + 101)

#pragma pack(push, 1)

#define MOD_SHIFT 0x01
#define MOD_CTRL  0x02
#define MOD_ALT   0x04
#define MOD_META  0x08 

// ★ 注意：PacketType, VideoCodecType 等枚举已在 ProtocolExtension.h 中定义
// 请通过 #include "ProtocolExtension.h" 访问

struct PacketHeader { uint16_t type; int fromId; int toId; };
struct P2PAddressInfo { uint32_t ip; uint16_t port; };
struct VideoFrameHeader {
    uint16_t type; uint32_t frameId; uint32_t totalSize; uint16_t totalPackets;
    uint16_t packetIndex; uint16_t dataSize; uint16_t width; uint16_t height;
};
struct QualityPacket {
    uint16_t type; int width; int height; int bitrate; int fps;
};
struct InputPacket { uint16_t type; uint8_t eventType; float x; float y; int extra; };
struct KeyboardEventPacket {
    uint16_t type; uint16_t vk_code; uint16_t scan_code;
    uint8_t is_down; uint8_t modifiers;
};
struct SystemInfoPacket {
    uint16_t type; uint8_t codecType; uint8_t isWin7;
    char computerName[64]; // ★ 新增: 计算机名称
};

#pragma pack(pop)

// ==========================================
// ★ 4. 全局变量 ★
// ==========================================
HWND hMainWnd = NULL, hLogList = NULL, hIdEdit = NULL;
int g_MyId = 0;
std::atomic<bool> g_Running(true);
uint32_t g_FrameSequence = 0;
std::atomic<bool> g_ForceKeyFrame(false);
bool g_NeedRestart = false;
std::atomic<int> g_TargetW = 1920;
std::atomic<int> g_TargetH = 1080;
std::atomic<int> g_Bitrate = DEFAULT_BITRATE;
std::atomic<int> g_FPS = 60;
std::atomic<bool> g_IsWin7(false);
std::atomic<uint8_t> g_CodecType(CODEC_H264);

// Windows版本检测函数
bool IsWindows7OrLower() {
    OSVERSIONINFOEX osvi;
    ZeroMemory(&osvi, sizeof(OSVERSIONINFOEX));
    osvi.dwOSVersionInfoSize = sizeof(OSVERSIONINFOEX);
    
#pragma warning(push)
#pragma warning(disable: 4996)
    if (GetVersionEx((OSVERSIONINFO*)&osvi)) {
        // Windows 7 = 6.1, Windows 8 = 6.2, Windows 10 = 10.0
        if (osvi.dwMajorVersion < 6 || (osvi.dwMajorVersion == 6 && osvi.dwMinorVersion <= 1)) {
            return true;
        }
    }
#pragma warning(pop)
    return false;
}

void Log(const std::string& msg) {
    time_t now = time(0); char tbuf[64]; ctime_s(tbuf, 64, &now); tbuf[strlen(tbuf) - 1] = 0;
    std::cout << "[" << tbuf << "] " << msg << std::endl;
    if (hMainWnd) {
        std::string fullMsg = "[" + std::string(tbuf + 11, 8) + "] " + msg;
        int len = MultiByteToWideChar(CP_UTF8, 0, fullMsg.c_str(), -1, NULL, 0);
        wchar_t* wBuf = new wchar_t[len + 1];
        MultiByteToWideChar(CP_UTF8, 0, fullMsg.c_str(), -1, wBuf, len); wBuf[len] = 0;
        PostMessage(hMainWnd, WM_UPDATE_LOG, 0, (LPARAM)wBuf);
    }
}
class NetworkEngine;
NetworkEngine* g_Net = nullptr;

// ==========================================
// ★ 5. 输入模拟 (无修改) ★
// ==========================================
void ProcessMouseEvent(const InputPacket& pkt) {
    int screenW = GetSystemMetrics(SM_CXSCREEN); int screenH = GetSystemMetrics(SM_CYSCREEN);
    int x = (int)(pkt.x * screenW); int y = (int)(pkt.y * screenH);
    INPUT input = { 0 }; input.type = INPUT_MOUSE;

    switch (pkt.eventType) {
    case 1: SetCursorPos(x, y); break;
    case 2: SetCursorPos(x, y); input.mi.dwFlags = MOUSEEVENTF_LEFTDOWN; SendInput(1, &input, sizeof(INPUT)); break;
    case 3: SetCursorPos(x, y); input.mi.dwFlags = MOUSEEVENTF_LEFTUP; SendInput(1, &input, sizeof(INPUT)); break;
    case 4: SetCursorPos(x, y); input.mi.dwFlags = MOUSEEVENTF_RIGHTDOWN; SendInput(1, &input, sizeof(INPUT)); break;
    case 5: SetCursorPos(x, y); input.mi.dwFlags = MOUSEEVENTF_RIGHTUP; SendInput(1, &input, sizeof(INPUT)); break;
    case 6: SetCursorPos(x, y); input.mi.dwFlags = MOUSEEVENTF_MIDDLEDOWN; SendInput(1, &input, sizeof(INPUT)); break;
    case 7: SetCursorPos(x, y); input.mi.dwFlags = MOUSEEVENTF_MIDDLEUP; SendInput(1, &input, sizeof(INPUT)); break;
    case 8: 
        // 垂直滚轮事件: 不移动光标,只发送滚轮数据
        input.mi.dwFlags = MOUSEEVENTF_WHEEL; 
        input.mi.mouseData = pkt.extra; 
        SendInput(1, &input, sizeof(INPUT)); 
        break;
    case 9:
        // 水平滚轮事件
        input.mi.dwFlags = MOUSEEVENTF_HWHEEL;
        input.mi.mouseData = pkt.extra;
        SendInput(1, &input, sizeof(INPUT));
        break;
    }
}

void ProcessKeyboardEvent(const KeyboardEventPacket& pkt) {
    struct ModKey { BYTE vk; BYTE mask; };
    ModKey modifiers[] = { {VK_SHIFT, MOD_SHIFT}, {VK_CONTROL, MOD_CTRL}, {VK_MENU, MOD_ALT}, {VK_LWIN, MOD_META} };

    for (const auto& mod : modifiers) {
        bool remote_wants_down = (pkt.modifiers & mod.mask) != 0;
        bool local_is_down = (GetKeyState(mod.vk) & 0x8000) != 0;
        if (remote_wants_down && !local_is_down) {
            keybd_event(mod.vk, MapVirtualKey(mod.vk, MAPVK_VK_TO_VSC), 0, 0);
        }
        else if (!remote_wants_down && local_is_down) {
            keybd_event(mod.vk, MapVirtualKey(mod.vk, MAPVK_VK_TO_VSC), KEYEVENTF_KEYUP, 0);
        }
    }

    BYTE vk = (BYTE)pkt.vk_code; BYTE scan = (BYTE)pkt.scan_code;
    DWORD flags = KEYEVENTF_SCANCODE;
    if (!pkt.is_down) flags |= KEYEVENTF_KEYUP;
    if (MapVirtualKey(vk, MAPVK_VK_TO_VSC) & 0xFF00) flags |= KEYEVENTF_EXTENDEDKEY;

    keybd_event(vk, scan, flags, 0);
}

// ==========================================
// ★ 6. 编码器适配器 (使用GPU硬件加速) ★
// ==========================================
// [旧代码已弃用] 使用新的 GPUEncoder 工厂模式
// 以下旧编码器类已被注释，改为使用 HardwareDetector + EncoderFactory

/*
class H264Encoder {
    AVCodecContext* c = nullptr; AVFrame* frame = nullptr; AVPacket* pkt = nullptr;
    int frameIdx = 0; int currentBitrate = 0, currentFps = 0;
public:
    int width = 0, height = 0;
    H264Encoder() {
        pkt = av_packet_alloc(); const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_H264);
        if (!codec) Log("Error: H.264 encoder not found");
    }
    ~H264Encoder() { if (c) avcodec_free_context(&c); if (frame) av_frame_free(&frame); av_packet_free(&pkt); }
    bool Init(int w, int h, int bitrate, int fps) {
        if (c && width == w && height == h && currentBitrate == bitrate && currentFps == fps) return true;
        if (c) avcodec_free_context(&c); if (frame) av_frame_free(&frame);
        width = w; height = h; currentBitrate = bitrate; currentFps = fps;

        const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_H264);
        c = avcodec_alloc_context3(codec);
        c->bit_rate = bitrate; c->width = w; c->height = h;
        c->time_base = { 1, fps }; c->framerate = { fps, 1 };
        c->gop_size = fps * 2;
        c->max_b_frames = 0; c->pix_fmt = AV_PIX_FMT_YUV420P;
        av_opt_set(c->priv_data, "preset", "ultrafast", 0);
        av_opt_set(c->priv_data, "tune", "zerolatency", 0);
        if (avcodec_open2(c, codec, NULL) < 0) { Log("H264 encoder open failed"); return false; }
        frame = av_frame_alloc(); frame->format = c->pix_fmt; frame->width = w; frame->height = h;
        av_frame_get_buffer(frame, 32);
        Log("H264 Encoder Init: " + std::to_string(w) + "x" + std::to_string(h) + " @" + std::to_string(bitrate / 1000) + "kbps, " + std::to_string(fps) + "FPS");
        return true;
    }
    void EncodeAndSend(uint8_t* bgra, int stride, NetworkEngine* net);
};
*/

// ==========================================
// ★ 6.5 编码器包装类 (新GPU硬件加速支持) ★
// ==========================================
class UnifiedEncoder {
    IGPUEncoder* encoder = nullptr;
    EncodingType encodingType = ENCODING_CPU_H264;
    int width = 0, height = 0;
    HardwareInfo hwInfo;
public:
    bool Initialize(int w, int h, int bitrate, int fps) {
        width = w;
        height = h;

        // 自动检测硬件
        HardwareDetector detector;
        detector.DetectHardware(hwInfo);

        encodingType = hwInfo.recommendedEncoding;
        
        // 根据检测结果选择编码器
        if (encodingType == ENCODING_CPU_JPEG) {
            Log("[GPU] Detected Windows 7 or lower, using JPEG encoder (15 FPS)");
            encoder = EncoderFactory::CreateEncoder(ENCODING_CPU_JPEG);
        } else if (encodingType == ENCODING_NVIDIA_NVENC && hwInfo.supportsNVENC) {
            Log("[GPU] NVIDIA NVENC detected and supported");
            encoder = EncoderFactory::CreateEncoder(ENCODING_NVIDIA_NVENC);
            if (!encoder->Initialize(w, h, bitrate, fps)) {
                Log("[GPU] NVENC initialization failed, falling back to CPU");
                EncoderFactory::DestroyEncoder(encoder);
                encoder = EncoderFactory::CreateEncoder(ENCODING_CPU_H264);
            }
        } else if (encodingType == ENCODING_AMD_VCE && hwInfo.supportsVCE) {
            Log("[GPU] AMD VCE detected and supported");
            encoder = EncoderFactory::CreateEncoder(ENCODING_AMD_VCE);
            if (!encoder->Initialize(w, h, bitrate, fps)) {
                Log("[GPU] AMD VCE initialization failed, falling back to CPU");
                EncoderFactory::DestroyEncoder(encoder);
                encoder = EncoderFactory::CreateEncoder(ENCODING_CPU_H264);
            }
        } else if (encodingType == ENCODING_INTEL_QSV && hwInfo.supportsQSV) {
            Log("[GPU] Intel QuickSync detected and supported");
            encoder = EncoderFactory::CreateEncoder(ENCODING_INTEL_QSV);
            if (!encoder->Initialize(w, h, bitrate, fps)) {
                Log("[GPU] Intel QuickSync initialization failed, falling back to CPU");
                EncoderFactory::DestroyEncoder(encoder);
                encoder = EncoderFactory::CreateEncoder(ENCODING_CPU_H264);
            }
        } else {
            Log("[GPU] Using CPU H.264 encoder");
            encoder = EncoderFactory::CreateEncoder(ENCODING_CPU_H264);
        }

        if (!encoder) {
            Log("[ERROR] Failed to create any encoder");
            return false;
        }

        return encoder->Initialize(w, h, bitrate, fps);
    }

    ~UnifiedEncoder() {
        if (encoder) {
            EncoderFactory::DestroyEncoder(encoder);
            encoder = nullptr;
        }
    }

    bool EncodeFrame(const uint8_t* rgba, std::vector<uint8_t>& output) {
        if (!encoder) return false;
        return encoder->EncodeFrame(rgba, output);
    }
};

// ==========================================
// ★ 6.6 JPEG编码器 (Win7兼容,旧代码已弃用) ★
// ==========================================
/*
class JPEGEncoder {
    AVCodecContext* c = nullptr; AVFrame* frame = nullptr; AVPacket* pkt = nullptr;
    int frameIdx = 0;
public:
    int width = 0, height = 0;
    JPEGEncoder() {
        pkt = av_packet_alloc();
        const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_MJPEG);
        if (!codec) Log("Error: JPEG encoder not found");
    }
    ~JPEGEncoder() { if (c) avcodec_free_context(&c); if (frame) av_frame_free(&frame); av_packet_free(&pkt); }
    bool Init(int w, int h, int quality) {
        if (c && width == w && height == h) return true;
        if (c) avcodec_free_context(&c); if (frame) av_frame_free(&frame);
        width = w; height = h;

        const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_MJPEG);
        c = avcodec_alloc_context3(codec);
        c->width = w; c->height = h;
        c->time_base = { 1, 30 };
        c->pix_fmt = AV_PIX_FMT_YUVJ420P;
        c->flags |= AV_CODEC_FLAG_QSCALE;
        c->global_quality = FF_QP2LAMBDA * quality; // quality: 2-31, lower is better
        
        if (avcodec_open2(c, codec, NULL) < 0) { 
            Log("JPEG encoder init failed"); 
            return false; 
        }
        frame = av_frame_alloc(); 
        frame->format = c->pix_fmt; 
        frame->width = w; 
        frame->height = h;
        av_frame_get_buffer(frame, 32);
        Log("JPEG Encoder Init: " + std::to_string(w) + "x" + std::to_string(h) + " (Win7 Compatible Mode)");
        return true;
    }
    void EncodeAndSend(uint8_t* bgra, int stride, NetworkEngine* net);
};
*/

// ==========================================
// ★ 7. 网络引擎 (核心修改区域) ★
// ==========================================
class NetworkEngine {
public:
    boost::asio::io_context io_context; udp::socket udp_socket; tcp::socket tcp_socket;
    udp::endpoint server_ep, peer_ep;
    std::atomic<bool> p2p_connected = false; // ★★★ 改为 atomic ★★★
    std::atomic<time_t> last_receive{ 0 };
    NetworkEngine() : udp_socket(io_context), tcp_socket(io_context) {}

    void Start() {
        try {
            // ★ 改进: 使用随机端口 (0表示系统自动分配)
            udp_socket.open(udp::v4()); 
            udp_socket.set_option(udp::socket::reuse_address(true));
            udp_socket.bind(udp::endpoint(udp::v4(), 0)); // 0 = 随机端口
            
            // 获取实际绑定的端口
            auto local_ep = udp_socket.local_endpoint();
            int actual_port = local_ep.port();
            Log("UDP bind port: " + std::to_string(actual_port) + " (随机分配)");
            
            ReceiveUdp();
            tcp::resolver resolver(io_context); auto endpoints = resolver.resolve(SERVER_IP, SERVER_PORT_STR);
            server_ep = udp::endpoint(boost::asio::ip::make_address(SERVER_IP), std::stoi(SERVER_PORT_STR));
            boost::asio::async_connect(tcp_socket, endpoints, [this](auto ec, auto) { if (!ec) { Log("TCP connected"); ReadTcp(); } else Log("Connect failed: " + ec.message()); });
            std::thread([this]() { io_context.run(); }).detach();
            // ★★★ 启动所有网络维护线程 ★★★
            std::thread(&NetworkEngine::HeartbeatLoop, this).detach();
            std::thread(&NetworkEngine::ConnectionTimeoutLoop, this).detach();
        }
        catch (...) {}
    }

    void SendVideoFragmented(uint8_t* data, int size, int w, int h, uint32_t frameId);
private:
    char tcp_buf[1024], udp_buf[2048]; udp::endpoint remote_ep;
    void ReadTcp(); void StartPunching(); void ReceiveUdp();
    void HeartbeatLoop();
    void ConnectionTimeoutLoop(); // ★★★ P2PTimeoutLoop 重命名并重构 ★★★
};

// ★★★ FIX 1 & 2: 增强心跳循环，实现对服务器和P2P的双重保活 ★★★
void NetworkEngine::HeartbeatLoop() {
    while (g_Running) {
        // 1. 持续向服务器发送心跳，保持在服务器的注册状态
        if (g_MyId != 0) {
            PacketHeader hb = { PKT_HEARTBEAT, g_MyId, 0 };
            udp_socket.async_send_to(boost::asio::buffer(&hb, sizeof(hb)), server_ep, [](auto, auto) {});
        }

        // 2. 如果P2P已连接，则向对端（控制器）发送心跳，保活P2P连接和NAT映射
        if (p2p_connected) {
            PacketHeader hb_p2p = { PKT_HEARTBEAT, g_MyId, 0 };
            udp_socket.async_send_to(boost::asio::buffer(&hb_p2p, sizeof(hb_p2p)), peer_ep, [](auto, auto) {});
        }

        // P2P心跳频率更高，服务器心跳可以慢一些，这里统一为2秒
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }
}

// ★★★ FIX 3: 重构超时逻辑，使其更具弹性 ★★★
void NetworkEngine::ConnectionTimeoutLoop() {
    while (g_Running) {
        if (p2p_connected) {
            time_t now = time(NULL);
            time_t elapsed = now - last_receive.load();

            // 如果超过20秒完全没有收到任何包（控制或心跳），则判断为超时
            if (elapsed > 20) {
                Log("P2P timeout (>20s no response), reset connection...");
                p2p_connected = false;
                peer_ep = udp::endpoint(); // 清除对端信息
                // 通知UI恢复窗口，等待下一次连接
                PostMessage(hMainWnd, WM_COMMAND, SW_RESTORE, 0);
            }
            // 如果超过5秒没有包，主动发一个心跳包进行探测
            else if (elapsed > 5) {
                Log("P2P idle " + std::to_string(elapsed) + "s, sending probe...");
                PacketHeader probe = { PKT_HEARTBEAT, g_MyId, 0 };
                udp_socket.async_send_to(boost::asio::buffer(&probe, sizeof(probe)), peer_ep, [](auto, auto) {});
            }
        }
        // 每秒检查一次
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}


void NetworkEngine::SendVideoFragmented(uint8_t* data, int size, int w, int h, uint32_t frameId) {
    if (!p2p_connected) return;
    const int MAX_PAYLOAD = MTU_SIZE - sizeof(VideoFrameHeader);
    int totalPackets = (size + MAX_PAYLOAD - 1) / MAX_PAYLOAD;
    for (int i = 0; i < totalPackets; i++) {
        int offset = i * MAX_PAYLOAD; int chunkLen = std::min(MAX_PAYLOAD, size - offset);
        auto buf = std::make_shared<std::vector<uint8_t>>(sizeof(VideoFrameHeader) + chunkLen);
        VideoFrameHeader* vh = (VideoFrameHeader*)buf->data();
        vh->type = PKT_VIDEO_STREAM; vh->frameId = frameId; vh->totalSize = size;
        vh->totalPackets = (uint16_t)totalPackets; vh->packetIndex = (uint16_t)i;
        vh->dataSize = (uint16_t)chunkLen; vh->width = (uint16_t)w; vh->height = (uint16_t)h;
        memcpy(buf->data() + sizeof(VideoFrameHeader), data + offset, chunkLen);
        // ★★★ 关键修复: 捕获 buf 到 lambda，防止提前销毁 ★★★
        udp_socket.async_send_to(boost::asio::buffer(*buf), peer_ep, [buf](auto, auto) {});
    }
}

void NetworkEngine::ReadTcp() {
    tcp_socket.async_read_some(boost::asio::buffer(tcp_buf), [this](auto ec, size_t len) {
        if (!ec && len >= sizeof(PacketHeader)) {
            PacketHeader* h = (PacketHeader*)tcp_buf;
            if (h->type == PKT_LOGIN_RESP) {
                g_MyId = h->toId;
                Log("Login success! ID: " + std::to_string(g_MyId));
                PostMessage(hMainWnd, WM_UPDATE_ID, g_MyId, 0);
                
                // 注册UDP端口
                PacketHeader reg = { PKT_UDP_REGISTER, g_MyId, 0 };
                udp_socket.async_send_to(boost::asio::buffer(&reg, sizeof(reg)), server_ep, [](auto, auto) {});
                
                // ★★★ 新增: 登录成功后立即向服务端发送系统信息 ★★★
                SystemInfoPacket sysInfo;
                sysInfo.type = PKT_SYSTEM_INFO;
                sysInfo.codecType = g_CodecType.load();
                sysInfo.isWin7 = g_IsWin7.load() ? 1 : 0;
                
                // 获取计算机名
                char compName[MAX_COMPUTERNAME_LENGTH + 1];
                DWORD size = sizeof(compName);
                memset(sysInfo.computerName, 0, sizeof(sysInfo.computerName));
                if (GetComputerNameA(compName, &size)) {
                    strncpy_s(sysInfo.computerName, sizeof(sysInfo.computerName), compName, _TRUNCATE);
                } else {
                    strcpy_s(sysInfo.computerName, sizeof(sysInfo.computerName), "Unknown");
                }
                
                boost::asio::async_write(tcp_socket, boost::asio::buffer(&sysInfo, sizeof(sysInfo)),
                    [](auto ec, auto) {
                        if (!ec) {
                            Log("System info sent to server (OS: " + std::string(g_IsWin7 ? "Win7" : "Win8+") + 
                                ", Codec: " + std::string(g_CodecType == CODEC_JPEG ? "JPEG" : "H264") + ")");
                        }
                    });
            }
            else if (h->type == PKT_P2P_INFO) {
                P2PAddressInfo* info = (P2PAddressInfo*)(tcp_buf + sizeof(PacketHeader));
                peer_ep = udp::endpoint(boost::asio::ip::address_v4(ntohl(info->ip)), ntohs(info->port));
                Log("Got target: " + peer_ep.address().to_string() + ":" + std::to_string(peer_ep.port()));
                StartPunching();
            }
        }
        if (!ec) {
            ReadTcp();
        }
        });
}

void NetworkEngine::StartPunching() {
    Log("Start punching...");
    for (int i = 0; i < 20; i++) {
        PacketHeader p = { PKT_PUNCH, g_MyId, 0 };
        udp_socket.async_send_to(boost::asio::buffer(&p, sizeof(p)), peer_ep, [](auto, auto) {});
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

void NetworkEngine::ReceiveUdp() {
    udp_socket.async_receive_from(boost::asio::buffer(udp_buf), remote_ep, [this](auto ec, size_t len) {
        if (!ec && len > 0) {
            // 检查是否是来自我们期望的对端(Controller)的数据
            if (peer_ep.port() != 0 && remote_ep == peer_ep) {
                last_receive = time(NULL); // ★★★ 核心: 收到任何来自对端的数据包都更新时间戳
                if (!p2p_connected) {
                    Log(">>> P2P Connected <<<");
                    p2p_connected = true;
                    g_ForceKeyFrame = true;
                    PostMessage(hMainWnd, WM_COMMAND, SW_MINIMIZE, 0);
                    
                    // ★★★ 新增: P2P连接成功后，发送系统信息给控制端 ★★★
                    SystemInfoPacket sysInfo = { PKT_SYSTEM_INFO, g_CodecType.load(), g_IsWin7.load() ? (uint8_t)1 : (uint8_t)0 };
                    udp_socket.async_send_to(boost::asio::buffer(&sysInfo, sizeof(sysInfo)), peer_ep, [](auto, auto) {});
                    Log("Sent system info to controller (codec:" + std::string(g_IsWin7 ? "JPEG" : "H264") + ")");
                }

                uint16_t type = *(uint16_t*)udp_buf;

                // ★★★ FIX 1: 增加对心跳包的处理 ★★★
                if (type == PKT_HEARTBEAT) {
                    // 收到心跳，连接正常，不做任何事，继续等待下一个包
                }
                else if (type == PKT_QUALITY_REQ && len >= sizeof(QualityPacket)) {
                    QualityPacket* q = (QualityPacket*)udp_buf;
                    g_TargetW = q->width; g_TargetH = q->height; g_Bitrate = q->bitrate; g_FPS = q->fps > 0 ? q->fps : 30;
                    g_NeedRestart = true;
                    Log("Quality change request: " + std::to_string(g_TargetH) + "P " + std::to_string(g_FPS) + "FPS");
                }
                else if (type == PKT_INPUT_EVENT && len >= sizeof(InputPacket)) {
                    ProcessMouseEvent(*(InputPacket*)udp_buf);
                }
                else if (type == PKT_KEYBOARD_EVENT && len >= sizeof(KeyboardEventPacket)) {
                    ProcessKeyboardEvent(*(KeyboardEventPacket*)udp_buf);
                }
            }
        }
        ReceiveUdp();
        });
}


// ==========================================
// ★ 8. 截屏线程 (GPU硬件加速) ★
// ==========================================
void CaptureLoop() {
    int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    HDC scn = GetDC(NULL), mem = CreateCompatibleDC(scn);
    HBITMAP bmp = CreateCompatibleBitmap(scn, w, h); SelectObject(mem, bmp);
    int stride = w * 4; std::vector<uint8_t> data(stride * h); std::vector<uint8_t> scaleBuf;
    BITMAPINFO bmi = { {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB} };
    
    // 使用新的统一编码器（自动选择GPU或CPU）
    UnifiedEncoder encoder;
    if (!encoder.Initialize(g_TargetW, g_TargetH, g_Bitrate, g_FPS)) {
        Log("[ERROR] Failed to initialize encoder");
        ReleaseDC(NULL, scn); DeleteDC(mem); DeleteObject(bmp);
        return;
    }
    
    Log("Capture service started with GPU hardware acceleration");

    while (g_Running) {
        long long frameStartTime = GetTickCount64();
        if (g_NeedRestart) {
            // 编码器将在下次编码时自动适应
            scaleBuf.resize((size_t)g_TargetW * g_TargetH * 4);
            g_ForceKeyFrame = true; g_NeedRestart = false;
        }

        if (g_Net && g_Net->p2p_connected) {
            BitBlt(mem, 0, 0, w, h, scn, 0, 0, SRCCOPY);
            GetDIBits(mem, bmp, 0, h, data.data(), &bmi, DIB_RGB_COLORS);
            
            int targetW = g_TargetW;
            int targetH = g_TargetH;
            
            std::vector<uint8_t> encoded;
            if (w != targetW || h != targetH) {
                if (scaleBuf.empty()) scaleBuf.resize((size_t)targetW * targetH * 4);
                libyuv::ARGBScale(data.data(), stride, w, h, scaleBuf.data(), targetW * 4, targetW, targetH, libyuv::kFilterBilinear);
                encoder.EncodeFrame(scaleBuf.data(), encoded);
            } else {
                encoder.EncodeFrame(data.data(), encoded);
            }
            
            // 发送编码后的数据 (使用现有的 SendVideoFragmented 方法)
            if (!encoded.empty() && g_Net) {
                g_Net->SendVideoFragmented(encoded.data(), (int)encoded.size(), targetW, targetH, ++g_FrameSequence);
            }
        }

        long long frameEndTime = GetTickCount64();
        int frameDuration = (int)(frameEndTime - frameStartTime);
        int targetFPS = g_FPS.load();
        int sleepTime = (1000 / targetFPS) - frameDuration;
        if (sleepTime > 0) {
            Sleep(sleepTime);
        } else if (!g_Net || !g_Net->p2p_connected) {
            Sleep(100);
        }
    }
    ReleaseDC(NULL, scn); DeleteDC(mem); DeleteObject(bmp);
}

// ==========================================
// ★ 9. UI 逻辑 (无修改) ★
// ==========================================
LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_DESTROY) { g_Running = false; PostQuitMessage(0); }
    else if (m == WM_CREATE) {
        HFONT font = CreateFont(16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HFONT bigFont = CreateFont(32, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        CreateWindow(L"STATIC", L"本机 ID:", WS_CHILD | WS_VISIBLE, 20, 20, 100, 20, h, 0, 0, 0);
        hIdEdit = CreateWindow(L"EDIT", L"获取中...", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_CENTER | ES_READONLY, 20, 45, 200, 40, h, 0, 0, 0);
        SendMessage(hIdEdit, WM_SETFONT, (WPARAM)bigFont, 1);
        hLogList = CreateWindow(L"LISTBOX", 0, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL, 20, 100, 540, 340, h, 0, 0, 0);
        SendMessage(hLogList, WM_SETFONT, (WPARAM)font, 1);
    }
    else if (m == WM_COMMAND) {
        if (w == SW_MINIMIZE) ShowWindow(h, SW_MINIMIZE);
        else if (w == SW_RESTORE) ShowWindow(h, SW_RESTORE);
    }
    else if (m == WM_UPDATE_LOG) {
        wchar_t* s = (wchar_t*)l;
        SendMessage(hLogList, LB_SETTOPINDEX, SendMessage(hLogList, LB_ADDSTRING, 0, (LPARAM)s), 0);
        delete[] s;
    }
    else if (m == WM_UPDATE_ID) {
        wchar_t buf[32]; swprintf_s(buf, L"%d", (int)w); SetWindowText(hIdEdit, buf);
    }
    return DefWindowProc(h, m, w, l);
}

int APIENTRY wWinMain(HINSTANCE h, HINSTANCE, LPWSTR, int) {
    AllocConsole(); FILE* f; freopen_s(&f, "CONOUT$", "w", stdout);
    
    // ★★★ 系统初始化 - 检测操作系统版本 ★★★
    Log("Remote Control Host Started");
    Log("GPU Hardware Acceleration Support Enabled");
    
    // 检测操作系统版本并设置编码方式
    bool isWin7 = IsWindows7OrLower();
    g_IsWin7.store(isWin7);
    
    if (isWin7) {
        g_CodecType.store(CODEC_JPEG);
        Log(">>> Detected: Windows 7 or lower - Using JPEG Codec <<<");
    } else {
        g_CodecType.store(CODEC_H264);
        Log(">>> Detected: Windows 8+ - Using H264 GPU Accelerated Codec <<<");
    }
    
    WNDCLASS wc = { 0, WndProc, 0, 0, h, 0, LoadCursor(0, IDC_ARROW), (HBRUSH)(COLOR_WINDOW + 1), 0, L"HOST" };
    RegisterClass(&wc);
    hMainWnd = CreateWindow(L"HOST", L"商业级被控端 (心跳保活)", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 600, 500, 0, 0, h, 0);

    g_Net = new NetworkEngine();
    g_Net->Start();

    std::thread(CaptureLoop).detach();

    MSG msg; while (GetMessage(&msg, 0, 0, 0)) { TranslateMessage(&msg); DispatchMessage(&msg); }
    g_Running = false;
    if (g_Net) {
        delete g_Net;
        g_Net = nullptr;
    }
    return 0;
}