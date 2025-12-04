#pragma once

#include <stdint.h>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
}

// 控制端 JPEG 解码器
class JPEGDecoder {
public:
    JPEGDecoder();
    ~JPEGDecoder();

    // 初始化解码器
    bool Initialize(int maxWidth, int maxHeight);

    // 关闭解码器
    void Shutdown();

    // 解码 JPEG 数据为 RGB32
    bool DecodeFrame(const uint8_t* data, int size, uint8_t* outRGB32);

    // 获取解码器名称
    const char* GetName() const { return "JPEG Decoder"; }

private:
    AVCodecContext* ctx;
    AVFrame* frameYUV;
    AVFrame* frameRGB;
    AVPacket* pkt;
    SwsContext* sws_ctx;
    int width;
    int height;
    bool initialized;
};
