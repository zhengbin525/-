#include "GPUEncoder.h"
#include <libyuv.h>
#include <string.h>
#include <iostream>

#pragma comment(lib, "avcodec.lib")
#pragma comment(lib, "avutil.lib")

// ==================== CPU Encoder ====================

CPUEncoder::CPUEncoder() : ctx(nullptr), frame(nullptr), pkt(nullptr), width(0), height(0), frameCounter(0), initialized(false) {
}

CPUEncoder::~CPUEncoder() {
    Shutdown();
}

bool CPUEncoder::Initialize(int w, int h, int targetBitrate, int targetFps) {
    width = w;
    height = h;

    // 查找 H.264 编码器
    const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_H264);
    if (!codec) {
        std::cerr << "Could not find H.264 encoder" << std::endl;
        return false;
    }

    ctx = avcodec_alloc_context3(codec);
    if (!ctx) {
        std::cerr << "Could not allocate codec context" << std::endl;
        return false;
    }

    // 配置编码器
    ctx->width = width;
    ctx->height = height;
    ctx->pix_fmt = AV_PIX_FMT_YUV420P;
    ctx->bit_rate = targetBitrate;
    ctx->time_base = { 1, targetFps };
    ctx->framerate = { targetFps, 1 };
    ctx->gop_size = targetFps * 2; // GOP 大小 = 2 秒
    ctx->max_b_frames = 0; // 没有 B 帧以降低延迟

    // 设置优先级为超快速和零延迟
    av_opt_set(ctx->priv_data, "preset", "ultrafast", 0);
    av_opt_set(ctx->priv_data, "tune", "zerolatency", 0);
    av_opt_set_int(ctx->priv_data, "threads", 4, 0);

    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        std::cerr << "Could not open codec" << std::endl;
        avcodec_free_context(&ctx);
        return false;
    }

    // 分配帧和数据包
    frame = av_frame_alloc();
    pkt = av_packet_alloc();
    if (!frame || !pkt) {
        std::cerr << "Could not allocate frame or packet" << std::endl;
        av_frame_free(&frame);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    frame->width = width;
    frame->height = height;
    frame->format = AV_PIX_FMT_YUV420P;

    if (av_frame_get_buffer(frame, 0) < 0) {
        std::cerr << "Could not allocate frame buffer" << std::endl;
        av_frame_free(&frame);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    initialized = true;
    return true;
}

void CPUEncoder::Shutdown() {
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

bool CPUEncoder::EncodeFrame(const uint8_t* rgb32Data, std::vector<uint8_t>& outData) {
    if (!initialized || !rgb32Data) {
        return false;
    }

    outData.clear();

    // RGB32 到 YUV420P 的转换
    libyuv::ARGBToI420(
        rgb32Data, width * 4,
        frame->data[0], frame->linesize[0],
        frame->data[1], frame->linesize[1],
        frame->data[2], frame->linesize[2],
        width, height);

    // 正确设置 pts
    frame->pts = frameCounter++;

    // 发送帧到编码器
    if (avcodec_send_frame(ctx, frame) < 0) {
        std::cerr << "Error sending frame to encoder" << std::endl;
        return false;
    }

    // 接收编码后的数据包
    while (avcodec_receive_packet(ctx, pkt) == 0) {
        outData.insert(outData.end(), pkt->data, pkt->data + pkt->size);
        av_packet_unref(pkt);
    }

    return !outData.empty();
}

// ==================== JPEG Encoder (Win7兼容) ====================

JPEGEncoder::JPEGEncoder() 
    : ctx(nullptr), frame(nullptr), pkt(nullptr), 
      width(0), height(0), quality(10), frameCounter(0), initialized(false) {
}

JPEGEncoder::~JPEGEncoder() {
    Shutdown();
}

bool JPEGEncoder::Initialize(int w, int h, int targetBitrate, int targetFps) {
    width = w;
    height = h;
    // JPEG 质量设置: 2-31, 数值越小质量越高
    quality = 10;

    // 查找 MJPEG 编码器
    const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_MJPEG);
    if (!codec) {
        std::cerr << "JPEG encoder not found" << std::endl;
        return false;
    }

    ctx = avcodec_alloc_context3(codec);
    if (!ctx) {
        std::cerr << "Could not allocate JPEG codec context" << std::endl;
        return false;
    }

    ctx->width = width;
    ctx->height = height;
    ctx->pix_fmt = AV_PIX_FMT_YUVJ420P;  // JPEG 标准格式
    ctx->time_base = { 1, 15 };           // 15 FPS (Win7性能考虑)
    ctx->framerate = { 15, 1 };
    ctx->flags |= AV_CODEC_FLAG_QSCALE;
    ctx->global_quality = FF_QP2LAMBDA * quality;

    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        std::cerr << "Could not open JPEG codec" << std::endl;
        avcodec_free_context(&ctx);
        return false;
    }

    frame = av_frame_alloc();
    pkt = av_packet_alloc();

    if (!frame || !pkt) {
        std::cerr << "Could not allocate JPEG frame or packet" << std::endl;
        av_frame_free(&frame);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    frame->width = width;
    frame->height = height;
    frame->format = AV_PIX_FMT_YUVJ420P;

    if (av_frame_get_buffer(frame, 0) < 0) {
        std::cerr << "Could not allocate JPEG frame buffer" << std::endl;
        av_frame_free(&frame);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    initialized = true;
    std::cerr << "JPEG Encoder initialized: " << width << "x" << height 
              << " quality=" << quality << " (Win7 Compatible Mode)" << std::endl;
    return true;
}

void JPEGEncoder::Shutdown() {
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

bool JPEGEncoder::EncodeFrame(const uint8_t* rgb32Data, std::vector<uint8_t>& outData) {
    if (!initialized || !rgb32Data) {
        return false;
    }

    outData.clear();

    // RGB32 (ARGB) → YUVJ420P 转换
    libyuv::ARGBToJ420(
        rgb32Data, width * 4,
        frame->data[0], frame->linesize[0],
        frame->data[1], frame->linesize[1],
        frame->data[2], frame->linesize[2],
        width, height);

    // 正确设置 pts
    frame->pts = frameCounter++;

    // 发送帧到编码器
    if (avcodec_send_frame(ctx, frame) < 0) {
        std::cerr << "Error sending frame to JPEG encoder" << std::endl;
        return false;
    }

    // 接收编码数据
    while (avcodec_receive_packet(ctx, pkt) == 0) {
        outData.insert(outData.end(), pkt->data, pkt->data + pkt->size);
        av_packet_unref(pkt);
    }

    return !outData.empty();
}

// ==================== NVIDIA NVENC Encoder ====================

NVENCEncoder::NVENCEncoder() : ctx(nullptr), frame(nullptr), pkt(nullptr), width(0), height(0), initialized(false) {
}

NVENCEncoder::~NVENCEncoder() {
    Shutdown();
}

bool NVENCEncoder::Initialize(int w, int h, int targetBitrate, int targetFps) {
    width = w;
    height = h;

    // 尝试 H.264 NVENC
    const AVCodec* codec = avcodec_find_encoder_by_name("h264_nvenc");
    if (!codec) {
        std::cerr << "NVIDIA NVENC H.264 encoder not found" << std::endl;
        return false;
    }

    ctx = avcodec_alloc_context3(codec);
    if (!ctx) {
        std::cerr << "Could not allocate codec context" << std::endl;
        return false;
    }

    ctx->width = width;
    ctx->height = height;
    ctx->pix_fmt = AV_PIX_FMT_NV12; // NVENC 使用 NV12
    ctx->bit_rate = targetBitrate;
    ctx->time_base = { 1, targetFps };
    ctx->framerate = { targetFps, 1 };
    ctx->gop_size = targetFps * 2;
    ctx->max_b_frames = 0;

    // NVENC 特定设置
    av_opt_set(ctx->priv_data, "preset", "fast", 0); // fast/default/slow
    av_opt_set(ctx->priv_data, "tune", "ull", 0);    // ull (ultra-low latency)
    av_opt_set_int(ctx->priv_data, "rc", 2, 0);      // VBR mode

    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        std::cerr << "Could not open NVENC codec" << std::endl;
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

    frame->width = width;
    frame->height = height;
    frame->format = AV_PIX_FMT_NV12;

    if (av_frame_get_buffer(frame, 0) < 0) {
        av_frame_free(&frame);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    initialized = true;
    return true;
}

void NVENCEncoder::Shutdown() {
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

bool NVENCEncoder::EncodeFrame(const uint8_t* rgb32Data, std::vector<uint8_t>& outData) {
    if (!initialized || !rgb32Data) {
        return false;
    }

    outData.clear();

    // RGB32 到 NV12 的转换（NVIDIA 格式）
    libyuv::ARGBToNV12(
        rgb32Data, width * 4,
        frame->data[0], frame->linesize[0],
        frame->data[1], frame->linesize[1],
        width, height);

    frame->pts = av_rescale_q(frame->pkt_dts, { 1, 1000000000 }, ctx->time_base);

    if (avcodec_send_frame(ctx, frame) < 0) {
        std::cerr << "Error sending frame to NVENC" << std::endl;
        return false;
    }

    while (avcodec_receive_packet(ctx, pkt) == 0) {
        outData.insert(outData.end(), pkt->data, pkt->data + pkt->size);
        av_packet_unref(pkt);
    }

    return !outData.empty();
}

// ==================== AMD VCE Encoder ====================

AMDVCEEncoder::AMDVCEEncoder() : ctx(nullptr), frame(nullptr), pkt(nullptr), width(0), height(0), initialized(false) {
}

AMDVCEEncoder::~AMDVCEEncoder() {
    Shutdown();
}

bool AMDVCEEncoder::Initialize(int w, int h, int targetBitrate, int targetFps) {
    width = w;
    height = h;

    const AVCodec* codec = avcodec_find_encoder_by_name("h264_amf");
    if (!codec) {
        std::cerr << "AMD VCE H.264 encoder not found" << std::endl;
        return false;
    }

    ctx = avcodec_alloc_context3(codec);
    if (!ctx) {
        std::cerr << "Could not allocate codec context" << std::endl;
        return false;
    }

    ctx->width = width;
    ctx->height = height;
    ctx->pix_fmt = AV_PIX_FMT_NV12;
    ctx->bit_rate = targetBitrate;
    ctx->time_base = { 1, targetFps };
    ctx->framerate = { targetFps, 1 };
    ctx->gop_size = targetFps * 2;
    ctx->max_b_frames = 0;

    // AMD VCE 特定设置
    av_opt_set(ctx->priv_data, "usage", "lowlatency", 0);
    av_opt_set_int(ctx->priv_data, "quality", 0, 0); // Speed

    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        std::cerr << "Could not open AMF codec" << std::endl;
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

    frame->width = width;
    frame->height = height;
    frame->format = AV_PIX_FMT_NV12;

    if (av_frame_get_buffer(frame, 0) < 0) {
        av_frame_free(&frame);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    initialized = true;
    return true;
}

void AMDVCEEncoder::Shutdown() {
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

bool AMDVCEEncoder::EncodeFrame(const uint8_t* rgb32Data, std::vector<uint8_t>& outData) {
    if (!initialized || !rgb32Data) {
        return false;
    }

    outData.clear();

    libyuv::ARGBToNV12(
        rgb32Data, width * 4,
        frame->data[0], frame->linesize[0],
        frame->data[1], frame->linesize[1],
        width, height);

    frame->pts = av_rescale_q(frame->pkt_dts, { 1, 1000000000 }, ctx->time_base);

    if (avcodec_send_frame(ctx, frame) < 0) {
        std::cerr << "Error sending frame to AMD VCE" << std::endl;
        return false;
    }

    while (avcodec_receive_packet(ctx, pkt) == 0) {
        outData.insert(outData.end(), pkt->data, pkt->data + pkt->size);
        av_packet_unref(pkt);
    }

    return !outData.empty();
}

// ==================== Intel QuickSync Encoder ====================

IntelQSVEncoder::IntelQSVEncoder() : ctx(nullptr), frame(nullptr), pkt(nullptr), width(0), height(0), initialized(false) {
}

IntelQSVEncoder::~IntelQSVEncoder() {
    Shutdown();
}

bool IntelQSVEncoder::Initialize(int w, int h, int targetBitrate, int targetFps) {
    width = w;
    height = h;

    const AVCodec* codec = avcodec_find_encoder_by_name("h264_qsv");
    if (!codec) {
        std::cerr << "Intel QuickSync encoder not found" << std::endl;
        return false;
    }

    ctx = avcodec_alloc_context3(codec);
    if (!ctx) {
        std::cerr << "Could not allocate codec context" << std::endl;
        return false;
    }

    ctx->width = width;
    ctx->height = height;
    ctx->pix_fmt = AV_PIX_FMT_NV12;
    ctx->bit_rate = targetBitrate;
    ctx->time_base = { 1, targetFps };
    ctx->framerate = { targetFps, 1 };
    ctx->gop_size = targetFps * 2;
    ctx->max_b_frames = 0;

    // Intel QSV 特定设置
    av_opt_set(ctx->priv_data, "preset", "fast", 0); // ultrafast/fast/medium
    av_opt_set_int(ctx->priv_data, "load_plugin", 2, 0); // 0=none, 1=sw, 2=hw

    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        std::cerr << "Could not open QSV codec" << std::endl;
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

    frame->width = width;
    frame->height = height;
    frame->format = AV_PIX_FMT_NV12;

    if (av_frame_get_buffer(frame, 0) < 0) {
        av_frame_free(&frame);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
        return false;
    }

    initialized = true;
    return true;
}

void IntelQSVEncoder::Shutdown() {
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

bool IntelQSVEncoder::EncodeFrame(const uint8_t* rgb32Data, std::vector<uint8_t>& outData) {
    if (!initialized || !rgb32Data) {
        return false;
    }

    outData.clear();

    libyuv::ARGBToNV12(
        rgb32Data, width * 4,
        frame->data[0], frame->linesize[0],
        frame->data[1], frame->linesize[1],
        width, height);

    frame->pts = av_rescale_q(frame->pkt_dts, { 1, 1000000000 }, ctx->time_base);

    if (avcodec_send_frame(ctx, frame) < 0) {
        std::cerr << "Error sending frame to QSV" << std::endl;
        return false;
    }

    while (avcodec_receive_packet(ctx, pkt) == 0) {
        outData.insert(outData.end(), pkt->data, pkt->data + pkt->size);
        av_packet_unref(pkt);
    }

    return !outData.empty();
}

// ==================== Encoder Factory ====================

IGPUEncoder* EncoderFactory::CreateEncoder(EncodingType type) {
    switch (type) {
        case ENCODING_CPU_H264:
            return new CPUEncoder();
        case ENCODING_CPU_JPEG:
            return new JPEGEncoder();
        case ENCODING_NVIDIA_NVENC:
            return new NVENCEncoder();
        case ENCODING_AMD_VCE:
            return new AMDVCEEncoder();
        case ENCODING_INTEL_QSV:
            return new IntelQSVEncoder();
        default:
            return new CPUEncoder(); // 默认回退到 CPU
    }
}

void EncoderFactory::DestroyEncoder(IGPUEncoder* encoder) {
    if (encoder) {
        delete encoder;
    }
}
