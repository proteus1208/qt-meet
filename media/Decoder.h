#pragma once

#include "MediaTypes.h"

extern "C" {
#include <libavutil/pixfmt.h>
}

namespace qm {

/// Aim: audio / video decoding with optional hardware frames (D3D11VA, CUDA, VAAPI, QSV)
/// and automatic software fallback.
class Decoder
{
    Q_DISABLE_COPY_MOVE(Decoder)

public:
    Decoder();
    ~Decoder();

    bool open(const AVCodecParameters *parameters, HwPolicy policy = HwPolicy::Auto);
    bool open(VideoCodec codec, HwPolicy policy = HwPolicy::Auto);   // raw RTP streams, no container
    bool openH264(HwDevice device);
    bool open(AudioCodec codec, int sampleRate, int channels);
    void close();

    MediaResult send(const AVPacket *packet);     // nullptr = drain
    MediaResult receive(AVFrame *frame);
    void        flush();

    bool      isOpen() const;
    bool      isHardware() const;
    HwDevice  device() const;
    MediaType type() const;

private:
    bool openStream(const AVCodecParameters *parameters, HwPolicy policy, bool live, HwDevice preferred = HwDevice::None);
    bool setupHardware(HwDevice device);
    static enum AVPixelFormat getHwFormat(AVCodecContext *ctx, const enum AVPixelFormat *pix_fmts);

    AVCodecContext *m_context = nullptr;
    AVBufferRef    *m_hwDevice = nullptr;
    HwDevice        m_device = HwDevice::None;
    MediaType       m_type = MediaType::Other;
    int             m_hwPixFmt = -1; // AVPixelFormat
};

} // namespace qm
