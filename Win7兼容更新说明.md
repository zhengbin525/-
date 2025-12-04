# Windows 7 兼容性更新说明

## 更新概述
实现了被控端和控制端的Windows 7兼容功能。当被控端运行在Windows 7系统时，自动切换到JPEG编码模式；控制端会智能检测对方系统并使用相应的解码器。

---

## 主要功能

### 1. 被控端 (beikongduan.cpp)

#### 新增功能：
- **系统版本检测**：启动时自动检测是否为Windows 7或更早版本
- **双编码器支持**：
  - Windows 8+系统：使用H.264编码（高效、高质量）
  - Windows 7系统：使用JPEG编码（兼容性好、稳定）
- **自动降帧**：Win7模式下帧率降至15 FPS，减少系统负担
- **系统信息上报**：P2P连接建立后自动向控制端发送系统信息

#### 关键修改：

**1. 添加协议定义**
```cpp
enum VideoCodecType {
    CODEC_H264 = 0,
    CODEC_JPEG = 1
};

struct SystemInfoPacket {
    uint16_t type; 
    uint8_t codecType; 
    uint8_t isWin7;
};
```

**2. 系统检测函数**
```cpp
bool IsWindows7OrLower() {
    OSVERSIONINFOEX osvi;
    ZeroMemory(&osvi, sizeof(OSVERSIONINFOEX));
    osvi.dwOSVersionInfoSize = sizeof(OSVERSIONINFOEX);
    
    if (GetVersionEx((OSVERSIONINFO*)&osvi)) {
        // Windows 7 = 6.1, Windows 8 = 6.2, Windows 10 = 10.0
        if (osvi.dwMajorVersion < 6 || 
            (osvi.dwMajorVersion == 6 && osvi.dwMinorVersion <= 1)) {
            return true;
        }
    }
    return false;
}
```

**3. JPEG编码器类**
- 使用FFmpeg的MJPEG编码器
- 质量参数设置为10（较高质量）
- 使用YUVJ420P像素格式（JPEG标准格式）

**4. 启动时检测和初始化**
```cpp
g_IsWin7 = IsWindows7OrLower();
if (g_IsWin7) {
    g_CodecType = CODEC_JPEG;
    Log("检测到 Windows 7 或更早版本，将使用 JPEG 编码模式");
} else {
    g_CodecType = CODEC_H264;
    Log("检测到 Windows 8 或更高版本，将使用 H.264 编码模式");
}
```

**5. 系统信息上报**
- P2P连接成功后立即发送
- 包含编码类型和系统版本信息

---

### 2. 控制端 (kongzhiduan.cpp)

#### 新增功能：
- **双解码器支持**：同时初始化H.264和JPEG解码器
- **智能解码切换**：根据接收到的系统信息包自动选择正确的解码器
- **实时状态显示**：日志中显示远程系统的编码模式

#### 关键修改：

**1. 添加全局变量**
```cpp
std::atomic<uint8_t> g_RemoteCodecType(CODEC_H264);
std::atomic<bool> g_RemoteIsWin7(false);
```

**2. JPEG解码器类**
- 使用FFmpeg的MJPEG解码器
- 低延迟标志设置
- 自动适配JPEG格式的YUV数据

**3. NetworkEngine类修改**
```cpp
Decoder dec;        // H.264解码器
JPEGDecoder jpegDec; // JPEG解码器
```

**4. 智能解码逻辑**
```cpp
if (fb.count >= fb.total) {
    // 根据远程系统类型选择解码器
    if (g_RemoteCodecType == CODEC_JPEG) {
        jpegDec.Decode(fb.data.data(), (int)fb.data.size());
    } else {
        dec.Decode(fb.data.data(), (int)fb.data.size());
    }
    // ...
}
```

**5. 系统信息包处理**
```cpp
if (type == PKT_SYSTEM_INFO && len >= sizeof(SystemInfoPacket)) {
    SystemInfoPacket* sysInfo = (SystemInfoPacket*)udp_buf;
    g_RemoteCodecType = sysInfo->codecType;
    g_RemoteIsWin7 = (sysInfo->isWin7 == 1);
    Log("收到远程系统信息: " + 
        std::string(g_RemoteIsWin7 ? "Windows 7 (JPEG)" : "Windows 8+ (H.264)"));
}
```

---

## 协议扩展

### 新增包类型
- `PKT_SYSTEM_INFO` = 1010：系统信息包

### 新增结构体
```cpp
struct SystemInfoPacket {
    uint16_t type;      // PKT_SYSTEM_INFO
    uint8_t codecType;  // CODEC_H264 或 CODEC_JPEG
    uint8_t isWin7;     // 1=Win7, 0=Win8+
};
```

---

## 工作流程

### 连接建立流程：

1. **被控端启动**
   - 检测系统版本
   - 根据版本选择编码器（H.264或JPEG）
   - 初始化网络引擎

2. **P2P连接建立**
   - 完成打洞
   - 被控端发送`SystemInfoPacket`到控制端
   - 控制端接收并记录远程系统信息

3. **视频传输**
   - 被控端：使用选定的编码器编码屏幕画面
   - 控制端：根据`g_RemoteCodecType`选择对应解码器解码

4. **帧率调整**
   - Win7模式：15 FPS（降低系统负担）
   - Win8+模式：30-60 FPS（根据设置）

---

## 性能优化

### Windows 7 模式优化：
- **降低帧率**：15 FPS vs 30-60 FPS
- **JPEG质量**：quality=10，在质量和性能间取得平衡
- **无B帧**：JPEG为帧内编码，无预测帧
- **低延迟**：每帧独立编码，无GOP概念

### Windows 8+ 模式：
- **H.264编码**：ultrafast预设 + zerolatency调优
- **GOP大小**：2倍帧率（减少I帧开销）
- **多线程解码**：4线程 + slice级并行

---

## 测试建议

### Windows 7 系统测试：
1. 在Windows 7虚拟机或实体机上运行被控端
2. 检查启动日志是否显示"JPEG编码模式"
3. 连接后观察画质和流畅度
4. 验证帧率是否约为15 FPS

### Windows 10/11 系统测试：
1. 在现代系统上运行被控端
2. 检查启动日志是否显示"H.264编码模式"
3. 验证高帧率模式（60 FPS）是否正常工作
4. 对比画质和延迟

### 混合测试：
1. Win7被控端 + Win10控制端
2. Win10被控端 + Win7控制端
3. 验证智能切换是否工作正常

---

## 已知限制

1. **JPEG模式画质**：相比H.264略低，但对于远程控制足够
2. **带宽占用**：JPEG模式可能比H.264占用更多带宽
3. **帧率限制**：Win7模式固定15 FPS
4. **系统检测**：仅在启动时检测一次，不支持运行时切换

---

## 文件修改清单

### beikongduan.cpp：
- ✅ 添加系统检测函数 `IsWindows7OrLower()`
- ✅ 添加JPEG编码器类 `JPEGEncoder`
- ✅ 添加全局变量 `g_IsWin7`, `g_CodecType`
- ✅ 修改截屏循环 `CaptureLoop()` 支持双编码器
- ✅ 添加系统信息上报逻辑
- ✅ 添加协议定义 `PKT_SYSTEM_INFO`

### kongzhiduan.cpp：
- ✅ 添加JPEG解码器类 `JPEGDecoder`
- ✅ 添加全局变量 `g_RemoteCodecType`, `g_RemoteIsWin7`
- ✅ 修改 `ReceiveUdp()` 处理系统信息包
- ✅ 实现智能解码切换逻辑
- ✅ 添加协议定义 `PKT_SYSTEM_INFO`

---

## 编译注意事项

确保链接以下库：
- `avcodec` (FFmpeg)
- `avutil` (FFmpeg)
- 已有的其他依赖库

JPEG编解码器是FFmpeg标准组件，无需额外依赖。

---

## 更新日期
2025年12月3日

## 版本
v2.0 - Win7兼容版
