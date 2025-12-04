#pragma once

#include <stdint.h>
#include <string>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
}

// GPU 解码器基类
class IGPUDecoder {
public:
    virtual ~IGPUDecoder() {}
    virtual bool Initialize(int maxWidth, int maxHeight) = 0;
    virtual void Shutdown() = 0;
    virtual bool DecodeFrame(const uint8_t* data, int size, uint8_t* outRGB32) = 0;
    virtual const char* GetName() const = 0;
};

// CPU H.264 解码器
class CPUDecoder : public IGPUDecoder {
public:
    CPUDecoder();
    ~CPUDecoder();

    bool Initialize(int maxWidth, int maxHeight) override;
    void Shutdown() override;
    bool DecodeFrame(const uint8_t* data, int size, uint8_t* outRGB32) override;
    const char* GetName() const override { return "CPU H.264 Decoder"; }

private:
    AVCodecContext* ctx;
    AVFrame* frame;
    AVFrame* frameRGB;
    AVPacket* pkt;
    SwsContext* sws_ctx;
    int width, height;
    bool initialized;
    bool conversionNeeded;

    void ConvertYUVToRGB32(uint8_t* outRGB32);
};

// NVIDIA CUVID/NVDEC 解码器
class NVDECDecoder : public IGPUDecoder {
public:
    NVDECDecoder();
    ~NVDECDecoder();

    bool Initialize(int maxWidth, int maxHeight) override;
    void Shutdown() override;
    bool DecodeFrame(const uint8_t* data, int size, uint8_t* outRGB32) override;
    const char* GetName() const override { return "NVIDIA NVDEC"; }

private:
    AVCodecContext* ctx;
    AVFrame* frame;
    AVPacket* pkt;
    SwsContext* sws_ctx;
    int width, height;
    bool initialized;
};

// AMD AMFVD 解码器
class AMFVDDecoder : public IGPUDecoder {
public:
    AMFVDDecoder();
    ~AMFVDDecoder();

    bool Initialize(int maxWidth, int maxHeight) override;
    void Shutdown() override;
    bool DecodeFrame(const uint8_t* data, int size, uint8_t* outRGB32) override;
    const char* GetName() const override { return "AMD AMFVD"; }

private:
    AVCodecContext* ctx;
    AVFrame* frame;
    AVPacket* pkt;
    SwsContext* sws_ctx;
    int width, height;
    bool initialized;
};

// Intel MSDK/QSV 解码器
class IntelQSVDecoder : public IGPUDecoder {
public:
    IntelQSVDecoder();
    ~IntelQSVDecoder();

    bool Initialize(int maxWidth, int maxHeight) override;
    void Shutdown() override;
    bool DecodeFrame(const uint8_t* data, int size, uint8_t* outRGB32) override;
    const char* GetName() const override { return "Intel QSV"; }

private:
    AVCodecContext* ctx;
    AVFrame* frame;
    AVPacket* pkt;
    SwsContext* sws_ctx;
    int width, height;
    bool initialized;
};

// 解码器工厂
class DecoderFactory {
public:
    static IGPUDecoder* CreateDecoder(int decoderType);
    static void DestroyDecoder(IGPUDecoder* decoder);
};
