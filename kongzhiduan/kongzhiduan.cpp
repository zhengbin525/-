// Controller_Full_Stable.cpp : 商业级电竞控制端 (网络与UI双重稳定版)
//
// ★★★ 变更日志 ★★★
// 1. [已保留] 修复了因 Disconnect 函数设计不当导致的无限递归调用和UI线程死锁问题。(来自您的修复)
// 2. [新整合] 增加了P2P连接后的双向心跳机制 (HeartbeatLoop)，每2秒发送一次心跳包，作为连接保活和NAT穿透保活。
// 3. [新整合] 在 ReceiveUdp 中增加了对心跳包的处理，收到任何包（视频或心跳）都会刷新最后接收时间。
// 4. [新整合] 重构了超时逻辑 (ConnectionTimeoutLoop)，采用更长的超时时间(20秒)，并增加了超时前的探测机制，极大提高了对网络波动的抵抗力。
// 5. [已保留] 统一了所有断开场景的入口，全部导向安全的 Disconnect() 函数。

#define _CRT_SECURE_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN

// === 1. 链接库 ===
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "Bcrypt.lib")
#pragma comment(lib, "Secur32.lib")
#pragma comment(lib, "Shlwapi.lib")
#pragma comment(lib, "Mfplat.lib")
#pragma comment(lib, "Mfuuid.lib")
#pragma comment(lib, "Strmiids.lib")

// === 2. 头文件 ===
#include <windows.h>
#include <commctrl.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <directxmath.h>
#include <boost/asio.hpp>
#include <iostream>
#include <thread>
#include <vector>
#include <atomic>
#include <mutex>
#include <string>
#include <map>
#include <memory>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libavutil/imgutils.h>
}

using namespace DirectX;
using boost::asio::ip::udp;
using boost::asio::ip::tcp;

#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

// === 3. 协议定义 ===
#define SERVER_IP "192.140.161.52"
#define SERVER_PORT_STR "9527"
#define LOCAL_UDP_PORT 50000
#define MTU_SIZE 1400

// UI ID
#define IDM_DISCONNECT 2000
#define IDM_QUALITY_1080P 2001
#define IDM_QUALITY_2K 2002
#define IDM_QUALITY_4K 2003
#define IDM_CONTROL_KEYBOARD 2004
#define IDM_CONTROL_MOUSE 2005
#define IDM_FPS_30 2006
#define IDM_FPS_60 2007
#define WM_UPDATE_LOG (WM_USER + 100)
#define WM_CONNECTION_SUCCESSFUL (WM_USER + 101)
#define WM_CONNECTION_TIMEOUT (WM_USER + 102)

#pragma pack(push, 1)

#define MOD_SHIFT 0x01
#define MOD_CTRL  0x02
#define MOD_ALT   0x04
#define MOD_META  0x08

enum PacketType {
    PKT_LOGIN_RESP = 1001, PKT_CONN_REQ, PKT_P2P_INFO, PKT_UDP_REGISTER, PKT_PUNCH,
    PKT_VIDEO_STREAM, PKT_INPUT_EVENT, PKT_QUALITY_REQ, PKT_KEYBOARD_EVENT,
    PKT_HEARTBEAT, PKT_SYSTEM_INFO,
    PKT_LIST_HOSTS_REQ, // ★ 新增: 请求被控端列表
    PKT_LIST_HOSTS_RESP // ★ 新增: 被控端列表响应
};

enum VideoCodecType {
    CODEC_H264 = 0,
    CODEC_JPEG = 1
};
struct PacketHeader { uint16_t type; int fromId; int toId; };
struct P2PAddressInfo { uint32_t ip; uint16_t port; };
struct VideoFrameHeader {
    uint16_t type; uint32_t frameId; uint32_t totalSize; uint16_t totalPackets;
    uint16_t packetIndex; uint16_t dataSize; uint16_t width; uint16_t height;
};
struct InputPacket { uint16_t type; uint8_t eventType; float x; float y; int extra; };
struct KeyboardEventPacket {
    uint16_t type; uint16_t vk_code; uint16_t scan_code;
    uint8_t is_down; uint8_t modifiers;
};
struct QualityPacket {
    uint16_t type; int width; int height; int bitrate; int fps;
};
struct SystemInfoPacket {
    uint16_t type; uint8_t codecType; uint8_t isWin7;
    char computerName[64]; // ★ 新增: 计算机名称
};

// ★ 新增: 被控端信息结构
struct HostInfoItem {
    int id;
    uint32_t ip;
    uint16_t port;
    uint8_t codecType;
    uint8_t isWin7;
    char computerName[64]; // ★ 新增: 计算机名称
};

#pragma pack(pop)

// === 4. 全局变量 ===
HWND hMainWnd, hViewWnd, hLogList, hEditTarget, hBtnConnect, hStatic, hHostList;
std::atomic<bool> g_Running(true);
int g_MyId = 0;
std::mutex g_D3DLock;
std::atomic<uint8_t> g_modifier_state(0);
std::atomic<bool> g_ControlMouse(true);
std::atomic<bool> g_ControlKeyboard(true);
std::atomic<uint8_t> g_RemoteCodecType(CODEC_H264);
std::atomic<bool> g_RemoteIsWin7(false);

// ★ 新增: 被控端列表存储
std::vector<HostInfoItem> g_HostList;
std::mutex g_HostListMutex;

struct QualitySettings { int w, h, bitrate; };
QualitySettings g_CurrentQuality = { 1920, 1080, 6000000 };
std::atomic<int> g_CurrentFPS = 60;

void Log(const std::string& msg) {
    if (!hMainWnd) return;
    time_t now = time(0); char tbuf[64]; ctime_s(tbuf, 64, &now); tbuf[strlen(tbuf) - 1] = 0;
    std::string fullMsg = "[" + std::string(tbuf + 11, 8) + "] " + msg;
    int len = MultiByteToWideChar(CP_UTF8, 0, fullMsg.c_str(), -1, NULL, 0);
    wchar_t* wBuf = new wchar_t[len + 1];
    MultiByteToWideChar(CP_UTF8, 0, fullMsg.c_str(), -1, wBuf, len); wBuf[len] = 0;
    PostMessage(hMainWnd, WM_UPDATE_LOG, 0, (LPARAM)wBuf);
}

// ==========================================
// ★ 5. D3D11 渲染引擎 (无修改) ★
// ==========================================
class D3D11Renderer {
public:
    ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr; IDXGISwapChain* swapChain = nullptr;
    ID3D11RenderTargetView* rtv = nullptr; ID3D11Texture2D* texY = nullptr; ID3D11ShaderResourceView* srvY = nullptr;
    ID3D11Texture2D* texU = nullptr; ID3D11ShaderResourceView* srvU = nullptr; ID3D11Texture2D* texV = nullptr;
    ID3D11ShaderResourceView* srvV = nullptr; ID3D11VertexShader* vs = nullptr; ID3D11PixelShader* ps = nullptr;
    ID3D11InputLayout* layout = nullptr; ID3D11Buffer* vertexBuffer = nullptr; ID3D11SamplerState* sampler = nullptr;
    int curW = 0, curH = 0;
    const char* shaderCode = R"(
        struct VS_INPUT { float4 pos : POSITION; float2 uv : TEXCOORD; };
        struct PS_INPUT { float4 pos : SV_POSITION; float2 uv : TEXCOORD; };
        PS_INPUT VS(VS_INPUT input) { return input; }
        Texture2D tY : register(t0); Texture2D tU : register(t1); Texture2D tV : register(t2); SamplerState s : register(s0);
        float4 PS(PS_INPUT i) : SV_Target {
            float y = tY.Sample(s, i.uv).r, u = tU.Sample(s, i.uv).r-0.5, v = tV.Sample(s, i.uv).r-0.5;
            return float4(y+1.402*v, y-0.34414*u-0.71414*v, y+1.772*u, 1.0);
        })";
    ~D3D11Renderer() { Cleanup(); }
    void Cleanup() {
        std::lock_guard<std::mutex> lock(g_D3DLock);
        if (sampler) sampler->Release(); sampler = nullptr; if (vertexBuffer) vertexBuffer->Release(); vertexBuffer = nullptr;
        if (layout) layout->Release(); layout = nullptr; if (vs) vs->Release(); vs = nullptr; if (ps) ps->Release(); ps = nullptr;
        if (srvY) srvY->Release(); srvY = nullptr; if (srvU) srvU->Release(); srvU = nullptr; if (srvV) srvV->Release(); srvV = nullptr;
        if (texY) texY->Release(); texY = nullptr; if (texU) texU->Release(); texU = nullptr; if (texV) texV->Release(); texV = nullptr;
        if (rtv) rtv->Release(); rtv = nullptr; if (swapChain) swapChain->Release(); swapChain = nullptr;
        if (ctx) ctx->Release(); ctx = nullptr; if (dev) dev->Release(); dev = nullptr;
    }
    bool Init(HWND hwnd) {
        std::lock_guard<std::mutex> lock(g_D3DLock);
        DXGI_SWAP_CHAIN_DESC scd = { 0 };
        scd.BufferCount = 2; scd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        scd.OutputWindow = hwnd; scd.SampleDesc.Count = 1; scd.Windowed = TRUE; scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0 };
        HRESULT hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, levels, 1, D3D11_SDK_VERSION, &scd, &swapChain, &dev, NULL, &ctx);
        if (FAILED(hr)) { Log("D3D11CreateDeviceAndSwapChain failed."); return false; }
        ID3DBlob* vsBlob = nullptr, * psBlob = nullptr;
        D3DCompile(shaderCode, strlen(shaderCode), NULL, NULL, NULL, "VS", "vs_4_0", 0, 0, &vsBlob, NULL);
        D3DCompile(shaderCode, strlen(shaderCode), NULL, NULL, NULL, "PS", "ps_4_0", 0, 0, &psBlob, NULL);
        dev->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), NULL, &vs);
        dev->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), NULL, &ps);
        D3D11_INPUT_ELEMENT_DESC ied[] = { {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}, {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0} };
        dev->CreateInputLayout(ied, 2, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout);
        vsBlob->Release(); psBlob->Release();
        float vertices[] = { -1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f, 0.0f, -1.0f, -1.0f, 0.0f, 0.0f, 1.0f, 1.0f, -1.0f, 0.0f, 1.0f, 1.0f };
        D3D11_BUFFER_DESC bd = { 0 }; bd.ByteWidth = sizeof(vertices); bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA sd = { vertices }; dev->CreateBuffer(&bd, &sd, &vertexBuffer);
        D3D11_SAMPLER_DESC sampDesc = {}; sampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; sampDesc.AddressU = sampDesc.AddressV = sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        dev->CreateSamplerState(&sampDesc, &sampler);
        ResizeNoLock(hwnd);
        return true;
    }
    void ResizeNoLock(HWND hwnd) {
        if (!swapChain) return;
        if (rtv) rtv->Release(); rtv = nullptr; RECT rc; GetClientRect(hwnd, &rc); int w = rc.right - rc.left, h = rc.bottom - rc.top; if (w == 0 || h == 0) return;
        swapChain->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0); ID3D11Texture2D* backBuffer;
        swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&backBuffer); dev->CreateRenderTargetView(backBuffer, NULL, &rtv); backBuffer->Release();
        D3D11_VIEWPORT vp = { 0, 0, (float)w, (float)h, 0.0f, 1.0f }; ctx->RSSetViewports(1, &vp);
    }
    void Resize(HWND hwnd) { std::lock_guard<std::mutex> lock(g_D3DLock); if (!dev) return; ResizeNoLock(hwnd); }
    void UpdateTexture(ID3D11Texture2D*& tex, ID3D11ShaderResourceView*& srv, int w, int h, uint8_t* data, int pitch) {
        if (!tex || curW != w || curH != h) {
            if (tex) { tex->Release(); srv->Release(); } D3D11_TEXTURE2D_DESC desc = { 0 };
            desc.Width = w; desc.Height = h; desc.MipLevels = 1; desc.ArraySize = 1; desc.Format = DXGI_FORMAT_R8_UNORM;
            desc.SampleDesc.Count = 1; desc.Usage = D3D11_USAGE_DYNAMIC; desc.BindFlags = D3D11_BIND_SHADER_RESOURCE; desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            dev->CreateTexture2D(&desc, NULL, &tex); dev->CreateShaderResourceView(tex, NULL, &srv);
        } D3D11_MAPPED_SUBRESOURCE map; ctx->Map(tex, 0, D3D11_MAP_WRITE_DISCARD, 0, &map);
        for (int i = 0; i < h; i++) memcpy((uint8_t*)map.pData + i * map.RowPitch, data + i * pitch, pitch); ctx->Unmap(tex, 0);
    }
    void Render(AVFrame* frame) {
        std::lock_guard<std::mutex> lock(g_D3DLock); if (!dev || !ctx || !swapChain || !frame) return; int w = frame->width, h = frame->height;
        UpdateTexture(texY, srvY, w, h, frame->data[0], frame->linesize[0]); UpdateTexture(texU, srvU, w / 2, h / 2, frame->data[1], frame->linesize[1]);
        UpdateTexture(texV, srvV, w / 2, h / 2, frame->data[2], frame->linesize[2]); curW = w; curH = h;
        float clearColor[] = { 0,0,0,1 }; ctx->ClearRenderTargetView(rtv, clearColor); ctx->OMSetRenderTargets(1, &rtv, NULL);
        UINT stride = 5 * sizeof(float), offset = 0; ctx->IASetVertexBuffers(0, 1, &vertexBuffer, &stride, &offset);
        ctx->IASetInputLayout(layout); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        ctx->VSSetShader(vs, NULL, 0); ctx->PSSetShader(ps, NULL, 0); ID3D11ShaderResourceView* views[] = { srvY, srvU, srvV };
        ctx->PSSetShaderResources(0, 3, views); ctx->PSSetSamplers(0, 1, &sampler); ctx->Draw(4, 0); swapChain->Present(0, 0);
    }
};
D3D11Renderer g_Renderer;

// ==========================================
// ★ 6. 视频解码器 (无修改) ★
// ==========================================
class Decoder {
    AVCodecContext* c = nullptr; AVFrame* frame = nullptr; AVPacket* pkt = nullptr;
public:
    Decoder() {
        const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_H264); c = avcodec_alloc_context3(codec);
        c->flags |= AV_CODEC_FLAG_LOW_DELAY; c->thread_count = 4; c->thread_type = FF_THREAD_SLICE;
        avcodec_open2(c, codec, NULL); frame = av_frame_alloc(); pkt = av_packet_alloc();
    }
    ~Decoder() { if (c)avcodec_free_context(&c); if (frame)av_frame_free(&frame); av_packet_free(&pkt); }
    void Decode(uint8_t* data, int size) {
        pkt->data = data; pkt->size = size; if (avcodec_send_packet(c, pkt) < 0) return;
        while (avcodec_receive_frame(c, frame) >= 0) {
            if (hViewWnd) g_Renderer.Render(frame);
        }
    }
};

// ==========================================
// ★ 6.5 JPEG 解码器 (Win7兼容) ★
// ==========================================
class JPEGDecoder {
    AVCodecContext* c = nullptr; AVFrame* frame = nullptr; AVPacket* pkt = nullptr;
    int frameCount = 0;
public:
    JPEGDecoder() {
        const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_MJPEG); 
        if (!codec) {
            Log("ERROR: MJPEG decoder not found!");
            return;
        }
        c = avcodec_alloc_context3(codec);
        c->flags |= AV_CODEC_FLAG_LOW_DELAY;
        c->flags2 |= AV_CODEC_FLAG2_FAST;
        
        if (avcodec_open2(c, codec, NULL) < 0) {
            Log("ERROR: Failed to open JPEG decoder!");
            return;
        }
        
        frame = av_frame_alloc(); 
        pkt = av_packet_alloc();
        Log("JPEG Decoder initialized (Win7 compatible mode)");
    }
    ~JPEGDecoder() { 
        if (c) avcodec_free_context(&c); 
        if (frame) av_frame_free(&frame); 
        av_packet_free(&pkt); 
    }
    void Decode(uint8_t* data, int size) {
        if (!c || !pkt || !frame) {
            Log("JPEG decoder not initialized!");
            return;
        }
        
        if (!data || size <= 0) {
            Log("Invalid JPEG data: size=" + std::to_string(size));
            return;
        }
        
        // 验证 JPEG 文件头 (应该以 0xFF 0xD8 开头)
        if (size < 2 || data[0] != 0xFF || data[1] != 0xD8) {
            static int headerErrorCount = 0;
            if (++headerErrorCount % 30 == 1) {
                Log("Invalid JPEG header: " + std::to_string(data[0]) + " " + std::to_string(data[1]) + 
                    " size=" + std::to_string(size));
            }
            return;
        }
        
        pkt->data = data; 
        pkt->size = size;
        
        int ret = avcodec_send_packet(c, pkt);
        if (ret < 0) {
            static int sendErrorCount = 0;
            if (++sendErrorCount % 30 == 1) {
                Log("JPEG decode send_packet failed: " + std::to_string(ret) + 
                    " size=" + std::to_string(size) + " header=" + std::to_string(data[0]) + " " + std::to_string(data[1]));
            }
            return;
        }
        
        while ((ret = avcodec_receive_frame(c, frame)) >= 0) {
            frameCount++;
            if (frameCount % 30 == 1) { // 每30帧输出一次调试信息
                Log("JPEG frame decoded successfully: " + std::to_string(frame->width) + "x" + std::to_string(frame->height) + 
                    " format=" + std::to_string(frame->format));
            }
            
            // JPEG解码后可能是YUVJ420P格式，需要转换为YUV420P供D3D渲染
            if (frame->format == AV_PIX_FMT_YUVJ420P) {
                frame->format = AV_PIX_FMT_YUV420P;
                frame->color_range = AVCOL_RANGE_MPEG;
            }
            
            if (hViewWnd) {
                g_Renderer.Render(frame);
            }
        }
        
        if (ret != AVERROR(EAGAIN) && ret != AVERROR_EOF && ret < 0) {
            static int receiveErrorCount = 0;
            if (++receiveErrorCount % 30 == 1) {
                Log("JPEG decode receive_frame error: " + std::to_string(ret));
            }
        }
    }
};

// ==========================================
// ★ 7. 网络引擎 (Boost.Asio) - 核心修改区域 ★
// ==========================================
class NetworkEngine {
public:
    boost::asio::io_context io_context; udp::socket udp_socket; tcp::socket tcp_socket;
    udp::endpoint server_ep, peer_ep; 
    Decoder dec; 
    JPEGDecoder jpegDec;
    std::atomic<bool> connected = false;
    std::atomic<time_t> last_receive{ 0 };
    struct FrameBuffer { std::vector<uint8_t> data; int count = 0; int total = 0; };
    std::map<uint32_t, FrameBuffer> cache;
    NetworkEngine() : udp_socket(io_context), tcp_socket(io_context) {}
    void Start(); void RequestConnect(int id); void Disconnect();
    void RequestQuality(int w, int h, int br, int fps); void SendUdpData(const void* data, size_t size);
    void SendTcpData(const void* data, size_t size); // ★ 新增: TCP数据发送方法
private:
    char tcp_buf[1024], udp_buf[4096]; udp::endpoint remote_ep;
    void ReadTcp(); void StartPunch(); void ReceiveUdp();
    void ConnectionTimeoutLoop();
    void HeartbeatLoop(); // ★★★ FIX 1: 声明心跳循环函数 ★★★
};
NetworkEngine* g_Net = nullptr;

LRESULT CALLBACK ViewWndProc(HWND, UINT, WPARAM, LPARAM);

void NetworkEngine::Start() {
    try {
        udp_socket.open(udp::v4()); udp_socket.set_option(udp::socket::reuse_address(true));
        udp_socket.bind(udp::endpoint(udp::v4(), LOCAL_UDP_PORT)); tcp::resolver r(io_context);
        auto eps = r.resolve(SERVER_IP, SERVER_PORT_STR);
        server_ep = udp::endpoint(boost::asio::ip::make_address(SERVER_IP), std::stoi(SERVER_PORT_STR));
        boost::asio::async_connect(tcp_socket, eps, [this](auto ec, auto) { if (!ec) ReadTcp(); });
        ReceiveUdp();
        std::thread([this]() { io_context.run(); }).detach();
        // ★★★ FIX 1 & 3: 启动所有后台维护线程 ★★★
        std::thread(&NetworkEngine::ConnectionTimeoutLoop, this).detach();
        std::thread(&NetworkEngine::HeartbeatLoop, this).detach();
    }
    catch (...) { Log("Network exception"); }
}

// ★★★ FIX 1 & 2: 实现双向心跳和NAT保活循环 ★★★
void NetworkEngine::HeartbeatLoop() {
    while (g_Running) {
        if (connected) {
            PacketHeader hb = { PKT_HEARTBEAT, g_MyId, 0 };
            SendUdpData(&hb, sizeof(hb));
        }
        // 每2秒发送一次心跳，既能检测连接存活性，又能维持NAT映射
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }
}


// ★★★ FIX 3: 实现更具弹性的超时逻辑 ★★★
void NetworkEngine::ConnectionTimeoutLoop() {
    while (g_Running) {
        if (connected) {
            time_t now = time(NULL);
            time_t elapsed = now - last_receive.load();

            // 如果超过20秒完全没有收到任何包（视频或心跳），则判断为超时
            if (elapsed > 20) {
                Log("Connection timeout (>20s no response), disconnecting...");
                PostMessage(hMainWnd, WM_CONNECTION_TIMEOUT, 0, 0);
            }
            // 如果超过5秒没有包，主动发一个心跳包进行探测
            else if (elapsed > 5) {
                Log("Connection idle " + std::to_string(elapsed) + "s, sending probe...");
                PacketHeader probe = { PKT_HEARTBEAT, g_MyId, 0 };
                SendUdpData(&probe, sizeof(probe));
            }
        }
        // 每秒检查一次
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}


void NetworkEngine::RequestConnect(int id) {
    PacketHeader req = { PKT_CONN_REQ, g_MyId, id };
    boost::asio::write(tcp_socket, boost::asio::buffer(&req, sizeof(req)));
}

// ★★★ 核心修复: 重构 Disconnect 函数，使其安全、无递归 (来自您的修复，予以保留) ★★★
void NetworkEngine::Disconnect() {
    // 1. 使用状态锁，防止函数重入导致循环和崩溃
    if (!connected.exchange(false)) {
        return; // 如果已经处于断开状态，直接返回
    }

    Log("Executing disconnect cleanup...");

    // 2. 直接销毁视图窗口，而不是发送异步消息
    //    这会触发视图窗口的 WM_DESTROY，从而安全地清理渲染器
    if (hViewWnd) {
        DestroyWindow(hViewWnd);
    }

    // 3. 重置网络状态
    peer_ep = udp::endpoint();
    cache.clear();

    // 4. 在主UI线程上恢复主窗口的控件
    ShowWindow(hStatic, SW_SHOW);
    ShowWindow(hEditTarget, SW_SHOW);
    ShowWindow(hBtnConnect, SW_SHOW);
    ShowWindow(hLogList, SW_SHOW);

    Log("Disconnected.");
}


void NetworkEngine::RequestQuality(int w, int h, int br, int fps) {
    if (!connected) return;
    QualityPacket q = { PKT_QUALITY_REQ, w, h, br, fps };
    SendUdpData(&q, sizeof(q));
    Log("Quality request: " + std::to_string(h) + "P @ " + std::to_string(fps) + "FPS");
}

void NetworkEngine::SendUdpData(const void* data, size_t size) {
    if (connected) udp_socket.async_send_to(boost::asio::buffer(data, size), peer_ep, [](auto, auto) {});
}

void NetworkEngine::SendTcpData(const void* data, size_t size) {
    try {
        boost::asio::async_write(tcp_socket, boost::asio::buffer(data, size), [](auto ec, auto) {
            if (ec) {
                Log("TCP send failed: " + ec.message());
            }
        });
    } catch (...) {
        Log("TCP send exception");
    }
}

void NetworkEngine::ReadTcp() {
    tcp_socket.async_read_some(boost::asio::buffer(tcp_buf), [this](auto ec, size_t len) {
        if (!ec && len >= sizeof(PacketHeader)) {
            PacketHeader* h = (PacketHeader*)tcp_buf;
            if (h->type == PKT_LOGIN_RESP) {
                g_MyId = h->toId;
                Log("Login success! ID: " + std::to_string(g_MyId));
                SetWindowTextA(hMainWnd, ("Controller ID: " + std::to_string(g_MyId)).c_str());
                
                // UDP注册
                PacketHeader reg = { PKT_UDP_REGISTER, g_MyId, 0 };
                udp_socket.async_send_to(boost::asio::buffer(&reg, sizeof(reg)), server_ep, [](auto, auto) {});
                
                // ★ 改进: 延迟2秒后请求被控端列表，给被控端时间发送系统信息
                std::thread([this]() {
                    std::this_thread::sleep_for(std::chrono::seconds(2));
                    PacketHeader listReq = { PKT_LIST_HOSTS_REQ, g_MyId, 0 };
                    boost::asio::async_write(tcp_socket, boost::asio::buffer(&listReq, sizeof(listReq)),
                        [](auto ec, auto) {
                            if (!ec) {
                                Log("已发送被控端列表请求 (延迟2秒)");
                            }
                        });
                }).detach();
            }
            else if (h->type == PKT_P2P_INFO) {
                P2PAddressInfo* info = (P2PAddressInfo*)(tcp_buf + sizeof(PacketHeader));
                peer_ep = udp::endpoint(boost::asio::ip::address_v4(ntohl(info->ip)), ntohs(info->port));
                StartPunch();
            }
            // ★ 新增: 处理被控端列表响应
            else if (h->type == PKT_LIST_HOSTS_RESP && len >= sizeof(PacketHeader) + sizeof(uint16_t)) {
                uint16_t count = *(uint16_t*)(tcp_buf + sizeof(PacketHeader));
                Log("收到被控端列表，共 " + std::to_string(count) + " 个被控端");
                
                std::lock_guard<std::mutex> lock(g_HostListMutex);
                g_HostList.clear();
                
                if (count > 0 && len >= sizeof(PacketHeader) + sizeof(uint16_t) + count * sizeof(HostInfoItem)) {
                    HostInfoItem* items = (HostInfoItem*)(tcp_buf + sizeof(PacketHeader) + sizeof(uint16_t));
                    for (int i = 0; i < count; i++) {
                        g_HostList.push_back(items[i]);
                    }
                }
                
                // 更新UI显示列表
                PostMessage(hMainWnd, WM_USER + 200, 0, 0); // 自定义消息更新列表
            }
        }
        if (ec) {
            Disconnect();
        }
        else {
            ReadTcp();
        }
        });
}

void NetworkEngine::StartPunch() {
    Log("Start punching...");
    for (int i = 0; i < 15; i++) {
        PacketHeader p = { PKT_PUNCH, g_MyId, 0 };
        udp_socket.async_send_to(boost::asio::buffer(&p, sizeof(p)), peer_ep, [](auto, auto) {});
        Sleep(20);
    }

    // 在打洞成功后才设置连接状态和启动UI
    if (!connected.exchange(true)) {
        last_receive = time(NULL);
        Log("P2P connected, creating view...");
        ShowWindow(hStatic, SW_HIDE);
        ShowWindow(hEditTarget, SW_HIDE);
        ShowWindow(hBtnConnect, SW_HIDE);
        ShowWindow(hLogList, SW_HIDE);
        PostMessage(hMainWnd, WM_CONNECTION_SUCCESSFUL, 0, 0);
    }
}

void NetworkEngine::ReceiveUdp() {
    udp_socket.async_receive_from(boost::asio::buffer(udp_buf), remote_ep, [this](auto ec, size_t len) {
        // 收到任何UDP包都意味着连接是活跃的
        if (!ec && len > 0) {
            last_receive = time(NULL); // ★★★ 核心: 收到任何数据包都更新时间戳 ★★★

            uint16_t type = *(uint16_t*)udp_buf;

            // ★★★ FIX 1: 处理心跳包 ★★★
            if (type == PKT_HEARTBEAT) {
                // 收到心跳包，说明连接正常，直接返回，继续接收下一个包
                ReceiveUdp();
                return;
            }

            // ★★★ 新增: 处理系统信息包 ★★★
            if (type == PKT_SYSTEM_INFO && len >= sizeof(SystemInfoPacket)) {
                SystemInfoPacket* sysInfo = (SystemInfoPacket*)udp_buf;
                g_RemoteCodecType = sysInfo->codecType;
                g_RemoteIsWin7 = (sysInfo->isWin7 == 1);
                Log("Received remote system info: " + std::string(g_RemoteIsWin7 ? "Windows 7 (JPEG)" : "Windows 8+ (H.264)"));
                ReceiveUdp();
                return;
            }

            if (type == PKT_VIDEO_STREAM && len >= sizeof(VideoFrameHeader)) {
                VideoFrameHeader* vh = (VideoFrameHeader*)udp_buf;
                uint8_t* pl = (uint8_t*)(udp_buf + sizeof(VideoFrameHeader));
                FrameBuffer& fb = cache[vh->frameId];
                if (fb.data.empty()) { 
                    fb.data.resize(vh->totalSize); 
                    fb.total = vh->totalPackets;
                    // 每30帧记录一次帧接收开始
                    static int receiveLogCount = 0;
                    if (++receiveLogCount % 30 == 1) {
                        Log("Receiving frame " + std::to_string(vh->frameId) + ", total size=" + std::to_string(vh->totalSize) + 
                            " packets=" + std::to_string(vh->totalPackets) + " codec=" + std::to_string(g_RemoteCodecType));
                    }
                }
                int offset = vh->packetIndex * (MTU_SIZE - sizeof(VideoFrameHeader));
                if (offset + vh->dataSize <= fb.data.size()) {
                    memcpy(fb.data.data() + offset, pl, vh->dataSize); fb.count++;
                } 
                if (fb.count >= fb.total) {
                    // ★★★ 智能解码: 根据远程系统类型选择解码器 ★★★
                    if (g_RemoteCodecType == CODEC_JPEG) {
                        static int jpegFrameCount = 0;
                        if (++jpegFrameCount % 30 == 1) {
                            Log("JPEG frame complete: id=" + std::to_string(vh->frameId) + 
                                " size=" + std::to_string(fb.data.size()) + " packets=" + std::to_string(fb.count));
                        }
                        jpegDec.Decode(fb.data.data(), (int)fb.data.size());
                    } else {
                        dec.Decode(fb.data.data(), (int)fb.data.size());
                    }
                    cache.erase(vh->frameId);
                    for (auto it = cache.begin(); it != cache.end();) {
                        if (it->first < vh->frameId - 10) it = cache.erase(it); else ++it;
                    }
                }
            }
        }
        ReceiveUdp();
        });
}

// ==========================================
// ★ 8. 输入事件发送 (无修改) ★
// ==========================================
void SendMouseEvent(uint8_t type, int x, int y, int extra) {
    if (!g_Net || !g_Net->connected || !g_ControlMouse || !hViewWnd) return;
    RECT r; GetClientRect(hViewWnd, &r); if (r.right == 0 || r.bottom == 0) return;
    InputPacket p = { PKT_INPUT_EVENT, type, (float)x / r.right, (float)y / r.bottom, extra };
    g_Net->SendUdpData(&p, sizeof(p));
}
void SendKeyboardEvent(uint16_t vk_code, uint16_t scan_code, bool is_down) {
    if (!g_Net || !g_Net->connected || !g_ControlKeyboard) return;
    KeyboardEventPacket p = { PKT_KEYBOARD_EVENT, vk_code, scan_code, (uint8_t)(is_down ? 1 : 0), g_modifier_state.load() };
    g_Net->SendUdpData(&p, sizeof(p));
}
void UpdateModifierState(UINT vk, bool is_down) {
    uint8_t mod_mask = 0;
    switch (vk) {
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: mod_mask = MOD_SHIFT; break;
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: mod_mask = MOD_CTRL; break;
    case VK_MENU: case VK_LMENU: case VK_RMENU: mod_mask = MOD_ALT; break;
    case VK_LWIN: case VK_RWIN: mod_mask = MOD_META; break;
    }
    if (mod_mask != 0) {
        if (is_down) g_modifier_state |= mod_mask;
        else g_modifier_state &= ~mod_mask;
    }
}

// ==========================================
// ★ 9. 窗口过程 (无功能修改，仅确认逻辑正确) ★
// ==========================================

LRESULT CALLBACK ViewWndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CLOSE:
        // ★ 核心修复: 用户关闭窗口时，统一调用 Disconnect
        if (g_Net) g_Net->Disconnect();
        break;
    case WM_DESTROY:
        g_Renderer.Cleanup();
        hViewWnd = NULL;
        break;
    case WM_SIZE:
        if (g_Net && g_Net->connected) g_Renderer.Resize(h);
        break;
    case WM_MOUSEMOVE:   SendMouseEvent(1, LOWORD(l), HIWORD(l), 0); break;
    case WM_LBUTTONDOWN: SendMouseEvent(2, LOWORD(l), HIWORD(l), 0); break;
    case WM_LBUTTONUP:   SendMouseEvent(3, LOWORD(l), HIWORD(l), 0); break;
    case WM_RBUTTONDOWN: SendMouseEvent(4, LOWORD(l), HIWORD(l), 0); break;
    case WM_RBUTTONUP:   SendMouseEvent(5, LOWORD(l), HIWORD(l), 0); break;
    case WM_MBUTTONDOWN: SendMouseEvent(6, LOWORD(l), HIWORD(l), 0); break;
    case WM_MBUTTONUP:   SendMouseEvent(7, LOWORD(l), HIWORD(l), 0); break;
    case WM_MOUSEWHEEL: {
        // 垂直滚轮事件需要发送当前鼠标位置
        POINT pt;
        GetCursorPos(&pt);
        ScreenToClient(hViewWnd, &pt);
        SendMouseEvent(8, pt.x, pt.y, GET_WHEEL_DELTA_WPARAM(w));
        break;
    }
    case WM_MOUSEHWHEEL: {
        // 水平滚轮事件
        POINT pt;
        GetCursorPos(&pt);
        ScreenToClient(hViewWnd, &pt);
        SendMouseEvent(9, pt.x, pt.y, GET_WHEEL_DELTA_WPARAM(w));
        break;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        UINT vk = (UINT)w;
        UINT scanCode = (l >> 16) & 0xFF;
        if ((l & (1 << 30)) == 0) { UpdateModifierState(vk, true); }
        SendKeyboardEvent(vk, scanCode, true);
        break;
    }
    case WM_KEYUP:
    case WM_SYSKEYUP: {
        UINT vk = (UINT)w;
        UINT scanCode = (l >> 16) & 0xFF;
        UpdateModifierState(vk, false);
        SendKeyboardEvent(vk, scanCode, false);
        break;
    }
    case WM_KILLFOCUS:
        g_modifier_state = 0;
        break;
    default:
        return DefWindowProc(h, m, w, l);
    }
    return 0;
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_DESTROY:
        g_Running = false;
        PostQuitMessage(0);
        break;
    case WM_CREATE: {
        HMENU hMenu = CreateMenu();
        HMENU hQualitySub = CreatePopupMenu();
        AppendMenu(hQualitySub, MF_STRING, IDM_QUALITY_1080P, L"标准 (1080P)");
        AppendMenu(hQualitySub, MF_STRING, IDM_QUALITY_2K, L"高清 (2K)");
        AppendMenu(hQualitySub, MF_STRING, IDM_QUALITY_4K, L"超清 (4K)");
        CheckMenuRadioItem(hQualitySub, IDM_QUALITY_1080P, IDM_QUALITY_4K, IDM_QUALITY_1080P, MF_BYCOMMAND);
        HMENU hFpsSub = CreatePopupMenu();
        AppendMenu(hFpsSub, MF_STRING, IDM_FPS_30, L"30 FPS");
        AppendMenu(hFpsSub, MF_STRING, IDM_FPS_60, L"60 FPS");
        CheckMenuRadioItem(hFpsSub, IDM_FPS_30, IDM_FPS_60, IDM_FPS_60, MF_BYCOMMAND);
        HMENU hControlSub = CreatePopupMenu();
        AppendMenu(hControlSub, MF_CHECKED | MF_STRING, IDM_CONTROL_KEYBOARD, L"控制键盘");
        AppendMenu(hControlSub, MF_CHECKED | MF_STRING, IDM_CONTROL_MOUSE, L"控制鼠标");
        AppendMenu(hMenu, MF_POPUP, (UINT_PTR)hQualitySub, L"画质设置");
        AppendMenu(hMenu, MF_POPUP, (UINT_PTR)hFpsSub, L"FPS设置");
        AppendMenu(hMenu, MF_POPUP, (UINT_PTR)hControlSub, L"控制");
        AppendMenu(hMenu, MF_STRING, IDM_DISCONNECT, L"断开连接");
        SetMenu(h, hMenu);
        
        // ★ 改进UI布局: 添加被控端列表
        CreateWindow(L"STATIC", L"在线被控端:", WS_CHILD | WS_VISIBLE, 10, 10, 100, 20, h, 0, 0, 0);
        
        // 创建ListView显示被控端列表
        hHostList = CreateWindowEx(0, WC_LISTVIEW, L"", 
            WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_SINGLESEL, 
            10, 35, 760, 200, h, (HMENU)101, 0, 0);
        
        // 设置ListView列
        LVCOLUMN lvc;
        lvc.mask = LVCF_TEXT | LVCF_WIDTH;
        lvc.cx = 80;
        lvc.pszText = (LPWSTR)L"ID";
        ListView_InsertColumn(hHostList, 0, &lvc);
        lvc.cx = 120;
        lvc.pszText = (LPWSTR)L"计算机名";
        ListView_InsertColumn(hHostList, 1, &lvc);
        lvc.cx = 130;
        lvc.pszText = (LPWSTR)L"IP地址";
        ListView_InsertColumn(hHostList, 2, &lvc);
        lvc.cx = 60;
        lvc.pszText = (LPWSTR)L"端口";
        ListView_InsertColumn(hHostList, 3, &lvc);
        lvc.cx = 80;
        lvc.pszText = (LPWSTR)L"操作系统";
        ListView_InsertColumn(hHostList, 4, &lvc);
        lvc.cx = 100;
        lvc.pszText = (LPWSTR)L"编码方式";
        ListView_InsertColumn(hHostList, 5, &lvc);
        
        // 原有的手动输入连接控件
        hStatic = CreateWindow(L"STATIC", L"或手动输入ID:", WS_CHILD | WS_VISIBLE, 10, 245, 100, 20, h, 0, 0, 0);
        hEditTarget = CreateWindow(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_NUMBER, 120, 245, 100, 20, h, 0, 0, 0);
        hBtnConnect = CreateWindow(L"BUTTON", L"连接", WS_CHILD | WS_VISIBLE, 230, 245, 60, 20, h, (HMENU)100, 0, 0);
        CreateWindow(L"BUTTON", L"刷新列表", WS_CHILD | WS_VISIBLE, 300, 245, 80, 20, h, (HMENU)102, 0, 0);
        
        // 日志列表
        CreateWindow(L"STATIC", L"日志:", WS_CHILD | WS_VISIBLE, 10, 275, 60, 20, h, 0, 0, 0);
        hLogList = CreateWindow(L"LISTBOX", 0, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL, 10, 300, 760, 250, h, 0, 0, 0);
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(w);
        HMENU hMenu = GetMenu(h);
        if (id == 100) { char buf[32]; GetWindowTextA(hEditTarget, buf, 32); if (strlen(buf) > 0) g_Net->RequestConnect(atoi(buf)); }
        else if (id == 102) { // 刷新列表按钮
            if (g_Net && g_MyId != 0) {
                PacketHeader listReq = { PKT_LIST_HOSTS_REQ, g_MyId, 0 };
                g_Net->SendTcpData(&listReq, sizeof(listReq));
                Log("手动刷新被控端列表");
            }
        }
        else if (id == IDM_DISCONNECT) { if (g_Net) g_Net->Disconnect(); }
        else if (id >= IDM_QUALITY_1080P && id <= IDM_QUALITY_4K) {
            HMENU hSub = GetSubMenu(hMenu, 0); CheckMenuRadioItem(hSub, IDM_QUALITY_1080P, IDM_QUALITY_4K, id, MF_BYCOMMAND);
            if (id == IDM_QUALITY_1080P) g_CurrentQuality = { 1920, 1080, 6000000 };
            else if (id == IDM_QUALITY_2K) g_CurrentQuality = { 2560, 1440, 12000000 };
            else if (id == IDM_QUALITY_4K) g_CurrentQuality = { 3840, 2160, 25000000 };
            g_Net->RequestQuality(g_CurrentQuality.w, g_CurrentQuality.h, g_CurrentQuality.bitrate, g_CurrentFPS);
        }
        else if (id == IDM_FPS_30 || id == IDM_FPS_60) {
            HMENU hSub = GetSubMenu(hMenu, 1); CheckMenuRadioItem(hSub, IDM_FPS_30, IDM_FPS_60, id, MF_BYCOMMAND);
            g_CurrentFPS = (id == IDM_FPS_30) ? 30 : 60;
            g_Net->RequestQuality(g_CurrentQuality.w, g_CurrentQuality.h, g_CurrentQuality.bitrate, g_CurrentFPS);
        }
        else if (id == IDM_CONTROL_KEYBOARD) {
            g_ControlKeyboard = !g_ControlKeyboard; CheckMenuItem(GetMenu(h), id, g_ControlKeyboard ? MF_CHECKED : MF_UNCHECKED);
        }
        else if (id == IDM_CONTROL_MOUSE) {
            g_ControlMouse = !g_ControlMouse; CheckMenuItem(GetMenu(h), id, g_ControlMouse ? MF_CHECKED : MF_UNCHECKED);
        }
        break;
    }
    case WM_UPDATE_LOG: {
        wchar_t* s = (wchar_t*)l;
        SendMessage(hLogList, LB_SETTOPINDEX, SendMessage(hLogList, LB_ADDSTRING, 0, (LPARAM)s), 0);
        delete[] s;
        break;
    }
    // ★ 新增: 更新被控端列表显示
    case WM_USER + 200: {
        ListView_DeleteAllItems(hHostList);
        std::lock_guard<std::mutex> lock(g_HostListMutex);
        
        for (size_t i = 0; i < g_HostList.size(); i++) {
            const auto& host = g_HostList[i];
            
            LVITEM item = {};
            item.mask = LVIF_TEXT;
            item.iItem = (int)i;
            
            // ID
            wchar_t idBuf[32];
            swprintf_s(idBuf, L"%d", host.id);
            item.iSubItem = 0;
            item.pszText = idBuf;
            ListView_InsertItem(hHostList, &item);
            
            // 计算机名
            wchar_t computerNameBuf[64] = { 0 };
            MultiByteToWideChar(CP_ACP, 0, host.computerName, -1, computerNameBuf, 64);
            ListView_SetItemText(hHostList, (int)i, 1, computerNameBuf);
            
            // IP地址
            uint32_t ip = ntohl(host.ip);
            wchar_t ipBuf[32];
            swprintf_s(ipBuf, L"%d.%d.%d.%d", 
                (ip >> 24) & 0xFF, (ip >> 16) & 0xFF, 
                (ip >> 8) & 0xFF, ip & 0xFF);
            ListView_SetItemText(hHostList, (int)i, 2, ipBuf);
            
            // 端口
            wchar_t portBuf[16];
            swprintf_s(portBuf, L"%d", ntohs(host.port));
            ListView_SetItemText(hHostList, (int)i, 3, portBuf);
            
            // 操作系统
            wchar_t osBuf[16];
            wcscpy_s(osBuf, host.isWin7 ? L"Windows 7" : L"Windows 8+");
            ListView_SetItemText(hHostList, (int)i, 4, osBuf);
            
            // 编码方式
            wchar_t codecBuf[32];
            wcscpy_s(codecBuf, (host.codecType == CODEC_JPEG) ? L"JPEG (软件)" : L"H264 (GPU)");
            ListView_SetItemText(hHostList, (int)i, 5, codecBuf);
        }
        break;
    }
    // ★ 新增: 处理ListView通知(双击连接)
    case WM_NOTIFY: {
        LPNMHDR nmhdr = (LPNMHDR)l;
        if (nmhdr->idFrom == 101 && nmhdr->code == NM_DBLCLK) {
            LPNMITEMACTIVATE lpnmitem = (LPNMITEMACTIVATE)l;
            int selIndex = lpnmitem->iItem;
            
            if (selIndex >= 0) {
                std::lock_guard<std::mutex> lock(g_HostListMutex);
                if (selIndex < (int)g_HostList.size()) {
                    int targetId = g_HostList[selIndex].id;
                    
                    // 保存远程系统信息
                    g_RemoteCodecType.store(g_HostList[selIndex].codecType);
                    g_RemoteIsWin7.store(g_HostList[selIndex].isWin7 != 0);
                    
                    Log("双击连接到被控端 ID: " + std::to_string(targetId) + 
                        " (OS: " + std::string(g_HostList[selIndex].isWin7 ? "Win7" : "Win8+") + 
                        ", Codec: " + std::string(g_HostList[selIndex].codecType == CODEC_JPEG ? "JPEG" : "H264") + ")");
                    
                    if (g_Net) {
                        g_Net->RequestConnect(targetId);
                    }
                }
            }
        }
        break;
    }
    case WM_CONNECTION_SUCCESSFUL: {
        if (!hViewWnd) {
            Log("UI thread received signal, creating view window...");
            WNDCLASS wc = { 0, ViewWndProc, 0, 0, GetModuleHandle(NULL), NULL, LoadCursor(0, IDC_ARROW), (HBRUSH)(COLOR_WINDOW), 0, L"VIEW_WND" };
            RegisterClass(&wc);
            hViewWnd = CreateWindow(L"VIEW_WND", L"Remote View", WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 1280, 720, NULL, 0, GetModuleHandle(NULL), 0);
            if (hViewWnd) {
                if (!g_Renderer.Init(hViewWnd)) {
                    Log("FATAL: Failed to initialize renderer for view window."); DestroyWindow(hViewWnd);
                }
                else { SetFocus(hViewWnd); }
            }
            else { Log("FATAL: Failed to create view window."); if (g_Net) g_Net->Disconnect(); }
        }
        break;
    }
    case WM_CONNECTION_TIMEOUT: {
        // ★ 核心修复: 统一调用 Disconnect
        if (g_Net) g_Net->Disconnect();
        break;
    }
    default:
        return DefWindowProc(h, m, w, l);
    }
    return 0;
}

int APIENTRY wWinMain(HINSTANCE h, HINSTANCE, LPWSTR, int) {
    // 初始化CommonControls以支持ListView
    INITCOMMONCONTROLSEX icex;
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC = ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&icex);
    
    WNDCLASS wc = { 0, WndProc, 0, 0, h, 0, LoadCursor(0, IDC_ARROW), (HBRUSH)(COLOR_WINDOW + 1), 0, L"MAIN_WND" };
    RegisterClass(&wc);
    hMainWnd = CreateWindow(L"MAIN_WND", L"Controller Console (Stable)", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 800, 600, 0, 0, h, 0);
    g_Net = new NetworkEngine();
    g_Net->Start();
    MSG msg; while (GetMessage(&msg, 0, 0, 0)) { TranslateMessage(&msg); DispatchMessage(&msg); }
    delete g_Net;
    return 0;
}