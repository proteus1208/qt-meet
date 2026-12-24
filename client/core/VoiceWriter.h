#pragma once

#include <QAudioFormat>
#include <QVariantList>
#include "media/Encoder.h"

namespace qm {

// Use the same sample conversion and Opus encoder as calls. No device or
// recorder is required to test the file writer.
class VoiceWriter final
{
    Q_DISABLE_COPY_MOVE(VoiceWriter)
public:
    VoiceWriter() = default;
    ~VoiceWriter();
    bool open(const QString &path, const QAudioFormat &format);
    bool append(const QByteArray &pcm);
    bool finish();
    int duration() const;
    QVariantList waveform() const;
    static constexpr int limitMs=300000;
private:
    bool packet(AVPacket *packet);
    void close();
    Encoder m_encoder;
    AVFormatContext *m_container=nullptr;
    QAudioFormat m_format;
    QByteArray m_tail;
    qint64 m_frames=0;
    int m_packets=0;
    QList<float> m_peaks;
};

} // namespace qm
