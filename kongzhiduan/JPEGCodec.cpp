#include "JPEGCodec.h"
#include <string.h>
#include <iostream>

#pragma comment(lib, "avcodec.lib")
#pragma comment(lib, "avutil.lib")
#pragma comment(lib, "swscale.lib")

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

    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_MJPEG);
    if (!codec) {
        std::cerr << "JPEG decoder not found" << std::endl;
        return false;
    }

    ctx = avcodec_alloc_context3(codec);
    if (!ctx) return false;

    ctx->width = width;
    ctx->height = height;
    ctx->thread_count = 4;

    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        avcodec_free_context(&ctx);
        return false;
    }

    frameYUV = av_frame_alloc();
    frameRGB = av_frame_alloc();
    pkt = av_packet_alloc();

    if (!frameYUV || !frameRGB || !pkt) {
        av_frame_free(&frameYUV);
        av_frame_free(&frameRGB);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    sws_ctx = sws_getContext(
        width, height, AV_PIX_FMT_YUVJ420P,
        width, height, AV_PIX_FMT_BGR0,
        SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);

    if (!sws_ctx) {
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

bool JPEGDecoder::DecodeFrame(const uint8_t* data, int size, uint8_t* outRGB32) {
    if (!initialized || !data || !outRGB32) {
        return false;
    }

    pkt->data = (uint8_t*)data;
    pkt->size = size;

    if (avcodec_send_packet(ctx, pkt) < 0) {
        return false;
    }

    if (avcodec_receive_frame(ctx, frameYUV) < 0) {
        return false;
    }

    AVFrame outFrame;
    outFrame.data[0] = outRGB32;
    outFrame.linesize[0] = width * 4;

    sws_scale(sws_ctx,
        (const uint8_t* const*)frameYUV->data, frameYUV->linesize, 0, height,
        outFrame.data, outFrame.linesize);

    return true;
}
