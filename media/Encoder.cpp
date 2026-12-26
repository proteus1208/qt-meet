#include "Encoder.h"
#include "Resampler.h"

#include "HwDetector.h"
#include "common/Logger.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libavutil/audio_fifo.h>
}

namespace qm {

Encoder::Encoder() = default;

Encoder::~Encoder()
{
    close();
}

bool Encoder::open(const EncoderConfig &config)
{
    close();
    m_config = config;
    if (config.type == MediaType::Video) {
        if (config.videoCodec == VideoCodec::H264 && config.hwPolicy != HwPolicy::SoftwareOnly) {
            for (const auto &name : HwDetector::encoderOrder()) {
                if (openVideo(name))
                    return true;
            }
            return false;
        }
        return openVideo(HwDetector::bestEncoder(config.videoCodec, config.hwPolicy));
    }
    if (config.type == MediaType::Audio)
        return openAudio();
    return false;
}

bool Encoder::openNamed(const EncoderConfig &config, const QString &name)
{
    close();
    m_config = config;
    return config.type == MediaType::Video && openVideo(name);
}

int Encoder::pixelFormat() const
{
    return m_context ? m_context->pix_fmt : AV_PIX_FMT_NONE;
}

bool Encoder::openVideo(const QString &encoderName)
{
    // Media Foundation exposes hardware and software through one FFmpeg codec.
    const bool forceGpu = encoderName == QLatin1String("h264_mf_hw");
    const auto name = forceGpu ? QByteArray("h264_mf") : encoderName.toUtf8();
    const AVCodec *codec = avcodec_find_encoder_by_name(name.constData());
    if (!codec)
        return false;

    m_context = avcodec_alloc_context3(codec);
    if (!m_context)
        return false;

    m_context->width = m_config.width;
    m_context->height = m_config.height;
    m_context->time_base = {1, m_config.fps > 0 ? m_config.fps : 30};
    m_context->framerate = {m_config.fps > 0 ? m_config.fps : 30, 1};
    m_context->gop_size = m_config.gopFrames;
    m_context->max_b_frames = 0;
    m_context->bit_rate = m_config.bitrate;
    m_context->pix_fmt = forceGpu ? AV_PIX_FMT_NV12 : AV_PIX_FMT_YUV420P;
    if (forceGpu && av_opt_set_int(m_context->priv_data, "hw_encoding", 1, 0) < 0) {
        close();
        return false;
    }
    if (m_config.lowLatency) {
        m_context->flags |= AV_CODEC_FLAG_LOW_DELAY;
        if (qstrcmp(codec->name, "h264_mf") == 0) {
            av_opt_set(m_context->priv_data, "scenario", "video_conference", 0);
            av_opt_set(m_context->priv_data, "rate_control", "cbr", 0);
        } else if (m_context->priv_data) {
            av_opt_set(m_context->priv_data, "tune", "zerolatency", 0);
            av_opt_set(m_context->priv_data, "preset", "veryfast", 0);
        }
    }

    if (avcodec_open2(m_context, codec, nullptr) < 0) {
        close();
        return false;
    }
    m_encoderName = encoderName;
    qCInfo(lcMedia) << "Encoder opened" << m_encoderName;
    return true;
}

bool Encoder::openAudio()
{
    const AVCodec *codec = avcodec_find_encoder_by_name("libopus");
    if (!codec)
        codec = avcodec_find_encoder(AV_CODEC_ID_OPUS);
    if (!codec) {
        qCWarning(lcMedia) << "No Opus encoder available";
        return false;
    }

    m_context = avcodec_alloc_context3(codec);
    if (!m_context)
        return false;

    m_context->sample_rate = m_config.sampleRate;
    m_context->bit_rate = qMax(16'000, m_config.bitrate);
#if LIBAVCODEC_VERSION_MAJOR >= 60
    av_channel_layout_default(&m_context->ch_layout, m_config.channels);
#else
    m_context->channels = m_config.channels;
    m_context->channel_layout =
        (m_config.channels == 1) ? AV_CH_LAYOUT_MONO : AV_CH_LAYOUT_STEREO;
#endif
    // AVCodec::sample_fmts removed in FFmpeg 7.1+ / 8+; prefer first supported format.
    m_context->sample_fmt = AV_SAMPLE_FMT_FLTP;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(61, 13, 100)
    {
        const enum AVSampleFormat *fmts = nullptr;
        if (avcodec_get_supported_config(nullptr, codec, AV_CODEC_CONFIG_SAMPLE_FORMAT, 0,
                                         reinterpret_cast<const void **>(&fmts), nullptr)
                >= 0
            && fmts && fmts[0] != AV_SAMPLE_FMT_NONE) {
            m_context->sample_fmt = fmts[0];
        }
    }
#else
    if (codec->sample_fmts)
        m_context->sample_fmt = codec->sample_fmts[0];
#endif
    m_context->time_base = {1, m_config.sampleRate};
    if (codec->capabilities & AV_CODEC_CAP_EXPERIMENTAL) {
        m_context->strict_std_compliance = FF_COMPLIANCE_EXPERIMENTAL;
        // FFmpeg's native Opus encoder otherwise buffers up to 360 ms.
        av_opt_set_double(m_context->priv_data, "opus_delay", 20.0, 0);
    }

    if (avcodec_open2(m_context, codec, nullptr) < 0) {
        close();
        return false;
    }
    m_encoderName = QString::fromUtf8(codec->name);
    m_resampler = std::make_unique<Resampler>();
    m_resampler->configure(m_config.sampleRate, m_config.channels, m_context->sample_fmt);
    m_fifo = av_audio_fifo_alloc(m_context->sample_fmt, m_config.channels, qMax(1, frameSize()));
    if (!m_fifo || !frameSize()) {
        close();
        return false;
    }
    return true;
}

QList<PacketRef> Encoder::encodeAudio(const AVFrame *samples)
{
    // Device callbacks rarely deliver exactly one Opus frame. Retain the tail
    // between callbacks and timestamp chunks in the encoder's sample clock.
    QList<PacketRef> packets;
    auto converted = makeFrame();
    if (!m_fifo || !converted || !m_resampler->convert(samples, converted.get()))
        return packets;
    if (av_audio_fifo_write(m_fifo, reinterpret_cast<void **>(converted->extended_data),
                            converted->nb_samples) != converted->nb_samples)
        return packets;

    const int count = frameSize();
    while (av_audio_fifo_size(m_fifo) >= count) {
        auto frame = makeFrame();
        if (!frame)
            break;
        frame->format = m_context->sample_fmt;
        frame->sample_rate = m_context->sample_rate;
        frame->nb_samples = count;
        av_channel_layout_default(&frame->ch_layout, m_config.channels);
        if (av_frame_get_buffer(frame.get(), 0) < 0
            || av_audio_fifo_read(m_fifo, reinterpret_cast<void **>(frame->extended_data), count) != count)
            break;
        frame->pts = m_samples;
        m_samples += count;
        if (send(frame.get()) != MediaResult::Ok)
            continue;
        for (auto packet = makePacket(); packet && receive(packet.get()) == MediaResult::Ok;
             packet = makePacket())
            packets.append(packet);
    }
    return packets;
}

void Encoder::close()
{
    if (m_fifo && m_samples && m_context) {
        // Live audio has already stopped. Drain the Opus lookahead without
        // forwarding delayed packets into a closed or replacement session.
        auto tail = makePacket();
        if (tail && avcodec_send_frame(m_context, nullptr) == 0) {
            while (avcodec_receive_packet(m_context, tail.get()) == 0)
                av_packet_unref(tail.get());
        }
    }
    if (m_fifo)
        av_audio_fifo_free(m_fifo);
    m_fifo = nullptr;
    m_samples = 0;
    m_resampler.reset();
    if (m_context) {
        avcodec_free_context(&m_context);
        m_context = nullptr;
    }
    if (m_hwFrames) {
        av_buffer_unref(&m_hwFrames);
        m_hwFrames = nullptr;
    }
    m_encoderName.clear();
    m_forceKeyFrame = false;
}

MediaResult Encoder::send(const AVFrame *frame)
{
    if (!m_context)
        return MediaResult::Error;
    AVFrame *mutableFrame = const_cast<AVFrame *>(frame);
    if (mutableFrame && m_forceKeyFrame) {
        mutableFrame->pict_type = AV_PICTURE_TYPE_I;
        m_forceKeyFrame = false;
    }
    const int err = avcodec_send_frame(m_context, frame);
    if (err == AVERROR(EAGAIN))
        return MediaResult::Again;
    if (err == AVERROR_EOF)
        return MediaResult::Eof;
    if (err < 0)
        return MediaResult::Error;
    return MediaResult::Ok;
}

MediaResult Encoder::receive(AVPacket *packet)
{
    if (!m_context || !packet)
        return MediaResult::Error;
    av_packet_unref(packet);
    const int err = avcodec_receive_packet(m_context, packet);
    if (err == AVERROR(EAGAIN))
        return MediaResult::Again;
    if (err == AVERROR_EOF)
        return MediaResult::Eof;
    if (err < 0)
        return MediaResult::Error;
    return MediaResult::Ok;
}

void Encoder::setBitrate(int bitsPerSecond)
{
    if (!m_context)
        return;
    m_context->bit_rate = bitsPerSecond;
    m_config.bitrate = bitsPerSecond;
}

void Encoder::requestKeyFrame()
{
    m_forceKeyFrame = true;
}

bool Encoder::fillParameters(AVCodecParameters *parameters) const
{
    if (!m_context || !parameters)
        return false;
    return avcodec_parameters_from_context(parameters, m_context) >= 0;
}

int Encoder::frameSize() const
{
    return m_context ? m_context->frame_size : 0;
}

bool Encoder::isOpen() const
{
    return m_context != nullptr;
}

bool Encoder::isHardware() const
{
    return m_encoderName == QLatin1String("h264_mf_hw")
           || m_encoderName.contains(QStringLiteral("nvenc"))
           || m_encoderName.contains(QStringLiteral("qsv"))
           || m_encoderName.contains(QStringLiteral("amf"))
           || m_encoderName.contains(QStringLiteral("vaapi"));
}

QString Encoder::encoderName() const
{
    return m_encoderName;
}

const EncoderConfig &Encoder::config() const
{
    return m_config;
}

} // namespace qm
