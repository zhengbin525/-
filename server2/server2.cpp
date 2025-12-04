// Server.cpp : 商业级 P2P 信令服务器 (Boost.Asio 修复版)
//
// ★★★ 商业级核心功能升级 ★★★
// 1. 新增心跳处理逻辑：
//    - 服务器现在能够正确识别并处理来自客户端的 PKT_HEARTBEAT 包。
//    - 每次收到心跳，服务器会更新该客户端的公网 UDP 地址，这是实现断线重连和维持 P2P 链路稳定的关键。
// 2. 新增线程安全保护：
//    - 引入 std::mutex (g_ClientsMutex) 来保护对全局客户端列表 g_Clients 的所有访问（增、删、查、改）。
//    - 彻底解决了在高并发下可能因多线程访问冲突导致的服务器崩溃或数据错乱问题。
// 3. 协议同步：
//    - 与最新的客户端协议完全同步，包含了所有必要的 PacketType 定义。
//
#define _CRT_SECURE_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS

// 链接 Windows 网络库
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "mswsock.lib")

#include <boost/asio.hpp>
#include <iostream>
#include <map>
#include <string>
#include <ctime>
#include <vector>
#include <memory>
#include <mutex> // ★ 新增头文件，用于线程安全

using boost::asio::ip::tcp;
using boost::asio::ip::udp;

// ==========================================
// ★ 1. 协议定义 (与客户端完全同步) ★
// ==========================================
#define SERVER_PORT 9527

#pragma pack(push, 1)

enum PacketType {
    PKT_LOGIN_RESP = 1001, PKT_CONN_REQ, PKT_P2P_INFO, PKT_UDP_REGISTER, PKT_PUNCH,
    PKT_VIDEO_STREAM, PKT_INPUT_EVENT, PKT_QUALITY_REQ, PKT_KEYBOARD_EVENT,
    PKT_HEARTBEAT, // ★ 同步心跳包协议
    PKT_SYSTEM_INFO, // ★ 新增: 系统信息包
    PKT_LIST_HOSTS_REQ, // ★ 新增: 控制端请求被控端列表
    PKT_LIST_HOSTS_RESP // ★ 新增: 服务端响应被控端列表
};

struct PacketHeader {
    uint16_t type;
    int fromId;
    int toId;
};

struct P2PAddressInfo {
    uint32_t ip;
    uint16_t port;
};

// ★ 新增: 系统信息包结构
struct SystemInfoPacket {
    uint16_t type;
    uint8_t codecType;  // 0=JPEG, 1=H264
    uint8_t isWin7;     // 0=Win8+, 1=Win7
    char computerName[64]; // ★ 新增: 计算机名称
};

// ★ 新增: 被控端信息结构（用于列表响应）
struct HostInfoItem {
    int id;
    uint32_t ip;
    uint16_t port;
    uint8_t codecType;
    uint8_t isWin7;
    char computerName[64]; // ★ 新增: 计算机名称
};

#pragma pack(pop)

// ==========================================
// ★ 2. 全局状态 ★
// ==========================================

struct ClientSession {
    std::shared_ptr<tcp::socket> socket;
    int id;
    udp::endpoint udp_ep;
    bool has_udp;
    
    // ★ 新增: 系统信息字段
    uint8_t codecType;      // 0=JPEG, 1=H264
    uint8_t isWin7;         // 0=Win8+, 1=Win7
    bool hasSystemInfo;     // 是否已收到系统信息
    bool isController;      // 是否是控制端(boss)
    std::string computerName; // ★ 新增: 计算机名称
    
    ClientSession() : id(0), has_udp(false), codecType(1), isWin7(0), 
                      hasSystemInfo(false), isController(false), computerName("Unknown") {}
};

// ★ 核心升级: 使用互斥锁保护全局客户端列表
std::map<int, std::shared_ptr<ClientSession>> g_Clients;
std::mutex g_ClientsMutex;

void Log(const std::string& msg) {
    time_t now = time(0);
    char buf[64];
    ctime_s(buf, 64, &now);
    buf[strlen(buf) - 1] = 0;
    std::cout << "[" << buf << "] " << msg << std::endl;
}

int GenerateId() {
    int id;
    // 加锁以安全地检查ID是否已存在
    std::lock_guard<std::mutex> lock(g_ClientsMutex);
    do {
        id = 100000 + rand() % 900000;
    } while (g_Clients.count(id));
    return id;
}

// ==========================================
// ★ 3. 服务器核心 ★
// ==========================================
class Server {
    boost::asio::io_context io_context;
    tcp::acceptor acceptor;
    udp::socket udp_socket;
    char udp_buf[1024];
    udp::endpoint remote_udp_ep;

public:
    Server()
        : acceptor(io_context, tcp::endpoint(tcp::v4(), SERVER_PORT)),
        udp_socket(io_context, udp::endpoint(udp::v4(), SERVER_PORT))
    {
        DoAccept();
        DoReceiveUdp();
    }

    void Run() {
        Log("========================================");
        Log("   商业级 P2P 协助服务器已启动 (v2.0)");
        Log("   功能: 心跳保活 | 线程安全");
        Log("   监听端口: " + std::to_string(SERVER_PORT));
        Log("========================================");
        io_context.run();
    }

private:
    void DoAccept() {
        auto socket = std::make_shared<tcp::socket>(io_context);
        acceptor.async_accept(*socket, [this, socket](boost::system::error_code ec) {
            if (!ec) {
                int id = GenerateId();
                auto session = std::make_shared<ClientSession>();
                session->socket = socket;
                session->id = id;
                session->has_udp = false;

                { // ★ 加锁以安全地插入新客户端
                    std::lock_guard<std::mutex> lock(g_ClientsMutex);
                    g_Clients[id] = session;
                }

                Log("客户端 TCP 登录 | ID: " + std::to_string(id) +
                    " | IP: " + socket->remote_endpoint().address().to_string());

                auto resp = std::make_shared<PacketHeader>();
                resp->type = PKT_LOGIN_RESP;
                resp->fromId = 0;
                resp->toId = id;

                boost::asio::async_write(*socket, boost::asio::buffer(resp.get(), sizeof(PacketHeader)),
                    [resp](boost::system::error_code, size_t) {});

                DoReadTcp(session);
            }
            DoAccept();
            });
    }

    void DoReadTcp(std::shared_ptr<ClientSession> session) {
        auto buf = std::make_shared<std::vector<char>>(2048);  // ★ 增大缓冲区

        session->socket->async_read_some(boost::asio::buffer(*buf),
            [this, session, buf](boost::system::error_code ec, size_t len) {
                if (!ec && len > 0) {
                    if (len >= sizeof(PacketHeader)) {
                        PacketHeader* h = (PacketHeader*)buf->data();
                        
                        if (h->type == PKT_CONN_REQ) {
                            HandleConnectReq(session->id, h->toId);
                        }
                        // ★ 新增: 处理系统信息包
                        else if (h->type == PKT_SYSTEM_INFO && len >= sizeof(SystemInfoPacket)) {
                            SystemInfoPacket* sysInfo = (SystemInfoPacket*)buf->data();
                            
                            {
                                std::lock_guard<std::mutex> lock(g_ClientsMutex);
                                session->codecType = sysInfo->codecType;
                                session->isWin7 = sysInfo->isWin7;
                                session->computerName = std::string(sysInfo->computerName, 
                                    strnlen(sysInfo->computerName, sizeof(sysInfo->computerName)));
                                session->hasSystemInfo = true;
                                session->isController = false; // 发送系统信息的是被控端
                            }
                            
                            Log("收到系统信息 | ID: " + std::to_string(session->id) + 
                                " | 计算机: " + session->computerName +
                                " | OS: " + std::string(sysInfo->isWin7 ? "Win7" : "Win8+") +
                                " | Codec: " + std::string(sysInfo->codecType == 0 ? "JPEG" : "H264"));
                        }
                        // ★ 新增: 处理控制端的列表请求
                        else if (h->type == PKT_LIST_HOSTS_REQ) {
                            HandleListHostsRequest(session);
                        }
                    }
                    DoReadTcp(session);
                }
                else {
                    Log("客户端断开 | ID: " + std::to_string(session->id));
                    // ★ 加锁以安全地移除客户端
                    std::lock_guard<std::mutex> lock(g_ClientsMutex);
                    g_Clients.erase(session->id);
                }
            });
    }

    void HandleConnectReq(int srcId, int dstId) {
        Log("收到连接请求: " + std::to_string(srcId) + " -> " + std::to_string(dstId));

        // ★ 加锁以安全地读取客户端信息
        std::lock_guard<std::mutex> lock(g_ClientsMutex);

        if (g_Clients.count(srcId) && g_Clients.count(dstId)) {
            auto src = g_Clients[srcId];
            auto dst = g_Clients[dstId];

            if (src->has_udp && dst->has_udp) {
                char payload[128];
                PacketHeader* ph = (PacketHeader*)payload;
                P2PAddressInfo* info = (P2PAddressInfo*)(payload + sizeof(PacketHeader));

                // 1. 发给控制端 (告诉它被控端的地址)
                ph->type = PKT_P2P_INFO; ph->toId = srcId;
                info->ip = htonl(dst->udp_ep.address().to_v4().to_uint());
                info->port = htons(dst->udp_ep.port());
                boost::asio::write(*src->socket, boost::asio::buffer(payload, sizeof(PacketHeader) + sizeof(P2PAddressInfo)));

                // 2. 发给被控端 (告诉它控制端的地址)
                ph->type = PKT_P2P_INFO; ph->toId = dstId;
                info->ip = htonl(src->udp_ep.address().to_v4().to_uint());
                info->port = htons(src->udp_ep.port());
                boost::asio::write(*dst->socket, boost::asio::buffer(payload, sizeof(PacketHeader) + sizeof(P2PAddressInfo)));

                Log(">>> P2P 地址已下发 (" + src->udp_ep.address().to_string() + " <-> " + dst->udp_ep.address().to_string() + ")");
            }
            else {
                Log("错误: 连接双方的 UDP 地址未完全注册 (Src UDP: " + std::string(src->has_udp ? "Yes" : "No") + ", Dst UDP: " + std::string(dst->has_udp ? "Yes" : "No") + ")");
            }
        }
        else {
            Log("错误: 源 ID 或目标 ID 不在线");
        }
    }

    // ★ 新增: 处理控制端请求被控端列表
    void HandleListHostsRequest(std::shared_ptr<ClientSession> requester) {
        Log("收到被控端列表请求 | 来自 ID: " + std::to_string(requester->id));
        
        std::lock_guard<std::mutex> lock(g_ClientsMutex);
        
        // 标记该客户端为控制端
        requester->isController = true;
        
        // 收集所有被控端信息（排除控制端自己）
        std::vector<HostInfoItem> hosts;
        for (const auto& pair : g_Clients) {
            auto client = pair.second;
            // 只返回有UDP地址且有系统信息的被控端(非控制端)
            if (client->has_udp && client->hasSystemInfo && !client->isController && client->id != requester->id) {
                HostInfoItem item;
                item.id = client->id;
                item.ip = htonl(client->udp_ep.address().to_v4().to_uint());
                item.port = htons(client->udp_ep.port());
                item.codecType = client->codecType;
                item.isWin7 = client->isWin7;
                memset(item.computerName, 0, sizeof(item.computerName));
                strncpy(item.computerName, client->computerName.c_str(), sizeof(item.computerName) - 1);
                hosts.push_back(item);
            }
        }
        
        // 构造响应包
        size_t responseSize = sizeof(PacketHeader) + sizeof(uint16_t) + hosts.size() * sizeof(HostInfoItem);
        std::vector<char> responseBuffer(responseSize);
        
        PacketHeader* header = (PacketHeader*)responseBuffer.data();
        header->type = PKT_LIST_HOSTS_RESP;
        header->fromId = 0;  // 服务端
        header->toId = requester->id;
        
        uint16_t* count = (uint16_t*)(responseBuffer.data() + sizeof(PacketHeader));
        *count = (uint16_t)hosts.size();
        
        if (!hosts.empty()) {
            memcpy(responseBuffer.data() + sizeof(PacketHeader) + sizeof(uint16_t), 
                   hosts.data(), hosts.size() * sizeof(HostInfoItem));
        }
        
        // 发送响应
        boost::asio::async_write(*requester->socket, boost::asio::buffer(responseBuffer),
            [hosts](boost::system::error_code ec, size_t) {
                if (!ec) {
                    Log("已发送被控端列表，共 " + std::to_string(hosts.size()) + " 个被控端");
                } else {
                    Log("发送被控端列表失败: " + ec.message());
                }
            });
    }

    void DoReceiveUdp() {
        udp_socket.async_receive_from(boost::asio::buffer(udp_buf), remote_udp_ep,
            [this](boost::system::error_code ec, size_t len) {
                if (!ec && len >= sizeof(PacketHeader)) {
                    PacketHeader* h = (PacketHeader*)udp_buf;

                    // ★ 加锁以安全地访问客户端列表
                    std::lock_guard<std::mutex> lock(g_ClientsMutex);

                    if (g_Clients.count(h->fromId)) {
                        auto client = g_Clients[h->fromId];
                        if (h->type == PKT_UDP_REGISTER) {
                            client->udp_ep = remote_udp_ep;
                            client->has_udp = true;
                            Log("UDP 注册成功 | ID: " + std::to_string(h->fromId) +
                                " | 地址: " + remote_udp_ep.address().to_string() +
                                ":" + std::to_string(remote_udp_ep.port()));
                        }
                        // ★ 核心升级: 处理心跳包
                        else if (h->type == PKT_HEARTBEAT) {
                            // 收到心跳，更新客户端的公网地址
                            client->udp_ep = remote_udp_ep;
                            if (!client->has_udp) {
                                client->has_udp = true; // 如果之前注册失败，心跳也可以作为一种注册方式
                                Log("通过心跳注册UDP | ID: " + std::to_string(h->fromId));
                            }
                        }
                    }
                }
                DoReceiveUdp();
            });
    }
};

int main() {
    srand((unsigned)time(0));

    try {
        Server s;
        s.Run();
    }
    catch (std::exception& e) {
        std::cerr << "Exception: " << e.what() << std::endl;
    }
    return 0;
}