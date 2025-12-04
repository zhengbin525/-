#include "GPUDecoder.h"
#include <string.h>
#include <iostream>

#pragma comment(lib, "avcodec.lib")
#pragma comment(lib, "avutil.lib")
#pragma comment(lib, "swscale.lib")

// ==================== CPU Decoder ====================

CPUDecoder::CPUDecoder() : ctx(nullptr), frame(nullptr), frameRGB(nullptr), pkt(nullptr),
    sws_ctx(nullptr), width(0), height(0), initialized(false), conversionNeeded(false) {
}

CPUDecoder::~CPUDecoder() {
    Shutdown();
}

bool CPUDecoder::Initialize(int maxWidth, int maxHeight) {
    width = maxWidth;
    height = maxHeight;

    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    if (!codec) {
        std::cerr << "Could not find H.264 decoder" << std::endl;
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

    av_opt_set_int(ctx, "refcounted_frames", 1, 0);

    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        std::cerr << "Could not open codec" << std::endl;
        avcodec_free_context(&ctx);
        return false;
    }

    frame = av_frame_alloc();
    frameRGB = av_frame_alloc();
    pkt = av_packet_alloc();

    if (!frame || !frameRGB || !pkt) {
        std::cerr << "Could not allocate frame or packet" << std::endl;
        av_frame_free(&frame);
        av_frame_free(&frameRGB);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    sws_ctx = sws_getContext(width, height, AV_PIX_FMT_YUV420P,
        width, height, AV_PIX_FMT_BGR0,
        SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);

    if (!sws_ctx) {
        std::cerr << "Could not create color conversion context" << std::endl;
        av_frame_free(&frame);
        av_frame_free(&frameRGB);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    initialized = true;
    return true;
}

void CPUDecoder::Shutdown() {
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
    if (frame) {
        av_frame_free(&frame);
        frame = nullptr;
    }
    if (ctx) {
        avcodec_free_context(&ctx);
        ctx = nullptr;
    }
    initialized = false;
}

void CPUDecoder::ConvertYUVToRGB32(uint8_t* outRGB32) {
    if (!sws_ctx || !frame || !outRGB32) {
        return;
    }

    frameRGB->data[0] = outRGB32;
    frameRGB->linesize[0] = width * 4;

    sws_scale(sws_ctx,
        (const uint8_t* const*)frame->data, frame->linesize, 0, height,
        frameRGB->data, frameRGB->linesize);
}

bool CPUDecoder::DecodeFrame(const uint8_t* data, int size, uint8_t* outRGB32) {
    if (!initialized || !data || !outRGB32) {
        return false;
    }

    pkt->data = (uint8_t*)data;
    pkt->size = size;

    int ret = avcodec_send_packet(ctx, pkt);
    if (ret < 0) {
        std::cerr << "Error sending packet to decoder" << std::endl;
        return false;
    }

    ret = avcodec_receive_frame(ctx, frame);
    if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
        return false;
    } else if (ret < 0) {
        std::cerr << "Error receiving frame from decoder" << std::endl;
        return false;
    }

    if (frame->format != AV_PIX_FMT_YUV420P) {
        std::cerr << "Unexpected pixel format: " << frame->format << std::endl;
        return false;
    }

    ConvertYUVToRGB32(outRGB32);
    return true;
}

// ==================== NVIDIA NVDEC Decoder ====================

NVDECDecoder::NVDECDecoder() : ctx(nullptr), frame(nullptr), pkt(nullptr),
    sws_ctx(nullptr), width(0), height(0), initialized(false) {
}

NVDECDecoder::~NVDECDecoder() {
    Shutdown();
}

bool NVDECDecoder::Initialize(int maxWidth, int maxHeight) {
    width = maxWidth;
    height = maxHeight;

    // 尝试使用 NVIDIA CUVID H.264 解码器
    const AVCodec* codec = avcodec_find_decoder_by_name("h264_cuvid");
    if (!codec) {
        std::cerr << "NVIDIA CUVID decoder not available, falling back to CPU" << std::endl;
        return false;
    }

    ctx = avcodec_alloc_context3(codec);
    if (!ctx) return false;

    ctx->width = width;
    ctx->height = height;

    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        avcodec_free_context(&ctx);
        return false;
    }

    frame = av_frame_alloc();
    pkt = av_packet_alloc();
    if (!frame || !pkt) {
        av_frame_free(&frame);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    sws_ctx = sws_getContext(width, height, AV_PIX_FMT_NV12,
        width, height, AV_PIX_FMT_BGR0,
        SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);

    if (!sws_ctx) {
        av_frame_free(&frame);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    initialized = true;
    return true;
}

void NVDECDecoder::Shutdown() {
    if (sws_ctx) {
        sws_freeContext(sws_ctx);
        sws_ctx = nullptr;
    }
    if (pkt) {
        av_packet_free(&pkt);
        pkt = nullptr;
    }
    if (frame) {
        av_frame_free(&frame);
        frame = nullptr;
    }
    if (ctx) {
        avcodec_free_context(&ctx);
        ctx = nullptr;
    }
    initialized = false;
}

bool NVDECDecoder::DecodeFrame(const uint8_t* data, int size, uint8_t* outRGB32) {
    if (!initialized || !data || !outRGB32) {
        return false;
    }

    pkt->data = (uint8_t*)data;
    pkt->size = size;

    if (avcodec_send_packet(ctx, pkt) < 0) {
        return false;
    }

    if (avcodec_receive_frame(ctx, frame) < 0) {
        return false;
    }

    // 转换 NV12 到 RGB32
    AVFrame outFrame;
    outFrame.data[0] = outRGB32;
    outFrame.linesize[0] = width * 4;

    sws_scale(sws_ctx,
        (const uint8_t* const*)frame->data, frame->linesize, 0, height,
        outFrame.data, outFrame.linesize);

    return true;
}

// ==================== AMD AMFVD Decoder ====================

AMFVDDecoder::AMFVDDecoder() : ctx(nullptr), frame(nullptr), pkt(nullptr),
    sws_ctx(nullptr), width(0), height(0), initialized(false) {
}

AMFVDDecoder::~AMFVDDecoder() {
    Shutdown();
}

bool AMFVDDecoder::Initialize(int maxWidth, int maxHeight) {
    width = maxWidth;
    height = maxHeight;

    const AVCodec* codec = avcodec_find_decoder_by_name("h264_amf");
    if (!codec) {
        std::cerr << "AMD AMF decoder not available" << std::endl;
        return false;
    }

    ctx = avcodec_alloc_context3(codec);
    if (!ctx) return false;

    ctx->width = width;
    ctx->height = height;

    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        avcodec_free_context(&ctx);
        return false;
    }

    frame = av_frame_alloc();
    pkt = av_packet_alloc();
    if (!frame || !pkt) {
        av_frame_free(&frame);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    sws_ctx = sws_getContext(width, height, AV_PIX_FMT_NV12,
        width, height, AV_PIX_FMT_BGR0,
        SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);

    initialized = true;
    return true;
}

void AMFVDDecoder::Shutdown() {
    if (sws_ctx) {
        sws_freeContext(sws_ctx);
        sws_ctx = nullptr;
    }
    if (pkt) {
        av_packet_free(&pkt);
        pkt = nullptr;
    }
    if (frame) {
        av_frame_free(&frame);
        frame = nullptr;
    }
    if (ctx) {
        avcodec_free_context(&ctx);
        ctx = nullptr;
    }
    initialized = false;
}

bool AMFVDDecoder::DecodeFrame(const uint8_t* data, int size, uint8_t* outRGB32) {
    if (!initialized || !data || !outRGB32) {
        return false;
    }

    pkt->data = (uint8_t*)data;
    pkt->size = size;

    if (avcodec_send_packet(ctx, pkt) < 0) {
        return false;
    }

    if (avcodec_receive_frame(ctx, frame) < 0) {
        return false;
    }

    AVFrame outFrame;
    outFrame.data[0] = outRGB32;
    outFrame.linesize[0] = width * 4;

    sws_scale(sws_ctx,
        (const uint8_t* const*)frame->data, frame->linesize, 0, height,
        outFrame.data, outFrame.linesize);

    return true;
}

// ==================== Intel QSV Decoder ====================

IntelQSVDecoder::IntelQSVDecoder() : ctx(nullptr), frame(nullptr), pkt(nullptr),
    sws_ctx(nullptr), width(0), height(0), initialized(false) {
}

IntelQSVDecoder::~IntelQSVDecoder() {
    Shutdown();
}

bool IntelQSVDecoder::Initialize(int maxWidth, int maxHeight) {
    width = maxWidth;
    height = maxHeight;

    const AVCodec* codec = avcodec_find_decoder_by_name("h264_qsv");
    if (!codec) {
        std::cerr << "Intel QSV decoder not available" << std::endl;
        return false;
    }

    ctx = avcodec_alloc_context3(codec);
    if (!ctx) return false;

    ctx->width = width;
    ctx->height = height;

    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        avcodec_free_context(&ctx);
        return false;
    }

    frame = av_frame_alloc();
    pkt = av_packet_alloc();
    if (!frame || !pkt) {
        av_frame_free(&frame);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    sws_ctx = sws_getContext(width, height, AV_PIX_FMT_NV12,
        width, height, AV_PIX_FMT_BGR0,
        SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);

    initialized = true;
    return true;
}

void IntelQSVDecoder::Shutdown() {
    if (sws_ctx) {
        sws_freeContext(sws_ctx);
        sws_ctx = nullptr;
    }
    if (pkt) {
        av_packet_free(&pkt);
        pkt = nullptr;
    }
    if (frame) {
        av_frame_free(&frame);
        frame = nullptr;
    }
    if (ctx) {
        avcodec_free_context(&ctx);
        ctx = nullptr;
    }
    initialized = false;
}

bool IntelQSVDecoder::DecodeFrame(const uint8_t* data, int size, uint8_t* outRGB32) {
    if (!initialized || !data || !outRGB32) {
        return false;
    }

    pkt->data = (uint8_t*)data;
    pkt->size = size;

    if (avcodec_send_packet(ctx, pkt) < 0) {
        return false;
    }

    if (avcodec_receive_frame(ctx, frame) < 0) {
        return false;
    }

    AVFrame outFrame;
    outFrame.data[0] = outRGB32;
    outFrame.linesize[0] = width * 4;

    sws_scale(sws_ctx,
        (const uint8_t* const*)frame->data, frame->linesize, 0, height,
        outFrame.data, outFrame.linesize);

    return true;
}

// ==================== Decoder Factory ====================

IGPUDecoder* DecoderFactory::CreateDecoder(int decoderType) {
    // 0 = CPU, 1 = NVIDIA, 2 = AMD, 3 = Intel
    switch (decoderType) {
        case 0:  // CPU
            return new CPUDecoder();
        case 1:  // NVIDIA
        {
            NVDECDecoder* nvdec = new NVDECDecoder();
            if (!nvdec->Initialize(1920, 1080)) {
                delete nvdec;
                return new CPUDecoder(); // 降级到 CPU
            }
            return nvdec;
        }
        case 2:  // AMD
        {
            AMFVDDecoder* amf = new AMFVDDecoder();
            if (!amf->Initialize(1920, 1080)) {
                delete amf;
                return new CPUDecoder();
            }
            return amf;
        }
        case 3:  // Intel
        {
            IntelQSVDecoder* qsv = new IntelQSVDecoder();
            if (!qsv->Initialize(1920, 1080)) {
                delete qsv;
                return new CPUDecoder();
            }
            return qsv;
        }
        default:
            return new CPUDecoder();
    }
}

void DecoderFactory::DestroyDecoder(IGPUDecoder* decoder) {
    if (decoder) {
        delete decoder;
    }
}
