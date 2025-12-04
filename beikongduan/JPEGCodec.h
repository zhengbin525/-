#pragma once

#include <stdint.h>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libswscale/swscale.h>
}

// 注意: JPEGEncoder 已移至 GPUEncoder.h/cpp 作为 IGPUEncoder 的实现
// 此文件仅保留 JPEG 解码器

// JPEG 解码器（用于 Windows 7 兼容性）
class JPEGDecoder {
public:
    JPEGDecoder();
    ~JPEGDecoder();

    // 初始化解码器
    bool Initialize(int maxWidth, int maxHeight);

    // 关闭解码器
    void Shutdown();

    // 解码 JPEG 数据为 RGB32
    // 输入: data - JPEG 编码数据
    // 输出: outRGB32 - RGB32 格式数据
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

    void ConvertYUVToRGB32(const AVFrame* yuvFrame, uint8_t* outRGB32);
};
