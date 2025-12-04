#pragma once

#include <stdint.h>
#include <string>
#include <vector>
#include "HardwareDetector.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libavutil/opt.h>
}

// GPU 编码器基类
class IGPUEncoder {
public:
    virtual ~IGPUEncoder() {}
    virtual bool Initialize(int width, int height, int targetBitrate, int targetFps) = 0;
    virtual void Shutdown() = 0;
    virtual bool EncodeFrame(const uint8_t* rgb32Data, std::vector<uint8_t>& outData) = 0;
    virtual const char* GetName() const = 0;
    virtual EncodingType GetType() const = 0;
};

// CPU H.264 编码器
class CPUEncoder : public IGPUEncoder {
public:
    CPUEncoder();
    ~CPUEncoder();

    bool Initialize(int width, int height, int targetBitrate, int targetFps) override;
    void Shutdown() override;
    bool EncodeFrame(const uint8_t* rgb32Data, std::vector<uint8_t>& outData) override;
    const char* GetName() const override { return "CPU H.264"; }
    EncodingType GetType() const override { return ENCODING_CPU_H264; }

private:
    AVCodecContext* ctx;
    AVFrame* frame;
    AVPacket* pkt;
    int width, height;
    int64_t frameCounter; // 帧计数器用于 pts
    bool initialized;
};

// CPU JPEG 编码器 (Win7兼容)
class JPEGEncoder : public IGPUEncoder {
public:
    JPEGEncoder();
    ~JPEGEncoder();

    bool Initialize(int width, int height, int targetBitrate, int targetFps) override;
    void Shutdown() override;
    bool EncodeFrame(const uint8_t* rgb32Data, std::vector<uint8_t>& outData) override;
    const char* GetName() const override { return "CPU JPEG (Win7)"; }
    EncodingType GetType() const override { return ENCODING_CPU_JPEG; }

private:
    AVCodecContext* ctx;
    AVFrame* frame;
    AVPacket* pkt;
    int width, height;
    int quality; // JPEG 质量参数
    int64_t frameCounter; // 帧计数器用于 pts
    bool initialized;
};

// NVIDIA NVENC 编码器
class NVENCEncoder : public IGPUEncoder {
public:
    NVENCEncoder();
    ~NVENCEncoder();

    bool Initialize(int width, int height, int targetBitrate, int targetFps) override;
    void Shutdown() override;
    bool EncodeFrame(const uint8_t* rgb32Data, std::vector<uint8_t>& outData) override;
    const char* GetName() const override { return "NVIDIA NVENC H.264"; }
    EncodingType GetType() const override { return ENCODING_NVIDIA_NVENC; }

private:
    AVCodecContext* ctx;
    AVFrame* frame;
    AVPacket* pkt;
    int width, height;
    bool initialized;
};

// AMD VCE 编码器
class AMDVCEEncoder : public IGPUEncoder {
public:
    AMDVCEEncoder();
    ~AMDVCEEncoder();

    bool Initialize(int width, int height, int targetBitrate, int targetFps) override;
    void Shutdown() override;
    bool EncodeFrame(const uint8_t* rgb32Data, std::vector<uint8_t>& outData) override;
    const char* GetName() const override { return "AMD VCE H.264"; }
    EncodingType GetType() const override { return ENCODING_AMD_VCE; }

private:
    AVCodecContext* ctx;
    AVFrame* frame;
    AVPacket* pkt;
    int width, height;
    bool initialized;
};

// Intel QuickSync 编码器
class IntelQSVEncoder : public IGPUEncoder {
public:
    IntelQSVEncoder();
    ~IntelQSVEncoder();

    bool Initialize(int width, int height, int targetBitrate, int targetFps) override;
    void Shutdown() override;
    bool EncodeFrame(const uint8_t* rgb32Data, std::vector<uint8_t>& outData) override;
    const char* GetName() const override { return "Intel QuickSync H.264"; }
    EncodingType GetType() const override { return ENCODING_INTEL_QSV; }

private:
    AVCodecContext* ctx;
    AVFrame* frame;
    AVPacket* pkt;
    int width, height;
    bool initialized;
};

// 编码器工厂
class EncoderFactory {
public:
    static IGPUEncoder* CreateEncoder(EncodingType type);
    static void DestroyEncoder(IGPUEncoder* encoder);
};
