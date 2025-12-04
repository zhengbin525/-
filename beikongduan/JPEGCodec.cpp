#include "JPEGCodec.h"
#include <libyuv.h>
#include <string.h>
#include <iostream>

extern "C" {
#include <libavutil/opt.h>
}

#pragma comment(lib, "avcodec.lib")
#pragma comment(lib, "avutil.lib")
#pragma comment(lib, "swscale.lib")

// ==================== JPEG 编码器已移至 GPUEncoder.cpp ====================
// 此文件仅保留 JPEG 解码器实现

// ==================== JPEG 解码器 ====================

JPEGDecoder::JPEGDecoder()
    : ctx(nullptr), frameYUV(nullptr), frameRGB(nullptr), pkt(nullptr),
    sws_ctx(nullptr), width(0), height(0), initialized(false) {
}

JPEGDecoder::~JPEGDecoder() {
    Shutdown();
}

bool JPEGDecoder::Initialize(int maxWidth, int maxHeight) {
    width = maxWidth;
    height = maxHeight;

    // 查找 MJPEG 解码器
    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_MJPEG);
    if (!codec) {
        std::cerr << "JPEG decoder not found" << std::endl;
        return false;
    }

    ctx = avcodec_alloc_context3(codec);
    if (!ctx) {
        std::cerr << "Could not allocate codec context" << std::endl;
        return false;
    }

    ctx->width = width;
    ctx->height = height;
    ctx->thread_count = 4;

    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        std::cerr << "Could not open JPEG codec" << std::endl;
        avcodec_free_context(&ctx);
        return false;
    }

    frameYUV = av_frame_alloc();
    frameRGB = av_frame_alloc();
    pkt = av_packet_alloc();

    if (!frameYUV || !frameRGB || !pkt) {
        std::cerr << "Could not allocate frames" << std::endl;
        av_frame_free(&frameYUV);
        av_frame_free(&frameRGB);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    // 创建色彩空间转换上下文 YUVJ420P → BGRA
    sws_ctx = sws_getContext(
        width, height, AV_PIX_FMT_YUVJ420P,
        width, height, AV_PIX_FMT_BGR0,
        SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);

    if (!sws_ctx) {
        std::cerr << "Could not create color conversion context" << std::endl;
        av_frame_free(&frameYUV);
        av_frame_free(&frameRGB);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    initialized = true;
    return true;
}

void JPEGDecoder::Shutdown() {
    if (sws_ctx) {
        sws_freeContext(sws_ctx);
        sws_ctx = nullptr;
    }
    if (pkt) {
        av_packet_free(&pkt);
        pkt = nullptr;
    }
    if (frameRGB) {
        av_frame_free(&frameRGB);
        frameRGB = nullptr;
    }
    if (frameYUV) {
        av_frame_free(&frameYUV);
        frameYUV = nullptr;
    }
    if (ctx) {
        avcodec_free_context(&ctx);
        ctx = nullptr;
    }
    initialized = false;
}

void JPEGDecoder::ConvertYUVToRGB32(const AVFrame* yuvFrame, uint8_t* outRGB32) {
    if (!sws_ctx || !yuvFrame || !outRGB32) {
        return;
    }

    frameRGB->data[0] = outRGB32;
    frameRGB->linesize[0] = width * 4;

    sws_scale(sws_ctx,
        (const uint8_t* const*)yuvFrame->data, yuvFrame->linesize, 0, height,
        frameRGB->data, frameRGB->linesize);
}

bool JPEGDecoder::DecodeFrame(const uint8_t* data, int size, uint8_t* outRGB32) {
    if (!initialized || !data || !outRGB32) {
        return false;
    }

    pkt->data = (uint8_t*)data;
    pkt->size = size;

    int ret = avcodec_send_packet(ctx, pkt);
    if (ret < 0) {
        std::cerr << "Error sending packet to JPEG decoder" << std::endl;
        return false;
    }

    ret = avcodec_receive_frame(ctx, frameYUV);
    if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
        return false;
    } else if (ret < 0) {
        std::cerr << "Error receiving frame from JPEG decoder" << std::endl;
        return false;
    }

    // 检查解码后的分辨率
    if (frameYUV->width != width || frameYUV->height != height) {
        width = frameYUV->width;
        height = frameYUV->height;
        // 可能需要重新创建 sws_ctx
    }

    ConvertYUVToRGB32(frameYUV, outRGB32);
    return true;
}
