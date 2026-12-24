#pragma once

#include <atomic>
#include <QVariantList>
#include <QDeadlineTimer>

#include "MediaTypes.h"

namespace qm {

/// Aim: unified demuxer for file, HTTP url, local camera / microphone (dshow, v4l2)
/// and RTSP IP cameras.
class MediaSource
{
    Q_DISABLE_COPY_MOVE(MediaSource)

public:
    MediaSource();
    ~MediaSource();

    bool open(const SourceSpec &spec);
    void setTimeout(int ms) { m_timeout = ms; }
    QString container() const;
    int streamPid(int index) const;
    QVariantList programs() const;
    QString streamLabel(int index) const;
    void close();
    bool isOpen() const;
    bool isLive() const;

    MediaResult readPacket(AVPacket *packet);
    bool        seek(qint64 positionUs);
    void        interrupt();                 // unblocks a pending read (network sources)

    QList<StreamInfo>  streams() const;
    int                bestStream(MediaType type) const;
    const AVCodecParameters *codecParameters(int streamIndex) const;
    qint64             durationUs() const;
    QString            lastError() const;

    static QList<SourceSpec> enumerateCameras();
    static QList<SourceSpec> enumerateMicrophones();
    static QList<SourceSpec> enumerateScreens();
    /// Loopback / "what you hear" style devices for IPTV system-audio capture.
    static QList<SourceSpec> enumerateSystemAudio(const QList<SourceSpec> &inputs = enumerateMicrophones());
    /// Build a default camera / mic pair for the current platform (first device or defaults).
    static SourceSpec defaultCamera();
    static SourceSpec defaultMicrophone();
    static SourceSpec defaultScreen();
    static SourceSpec defaultSystemAudio();

private:
    static int interruptCallback(void *opaque);

    int m_timeout = 0;
    QDeadlineTimer m_deadline;
    AVFormatContext *m_format = nullptr;
    SourceSpec       m_spec;
    QString          m_error;
    std::atomic<bool> m_interrupt{false};
};

} // namespace qm
