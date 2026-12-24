#pragma once

#include "media/MediaTypes.h"
#include "media/Resampler.h"
#include "media/AudioOutput.h"
#include <QElapsedTimer>
#include <QPointer>
#include <QVideoSink>
#include <QTimer>
#include <memory>

namespace qm {
class CaptureSource;
class NetworkFeed;

class ChannelPreview final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool audible READ audible NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(double level READ level NOTIFY levelChanged)
public:
    explicit ChannelPreview(QObject *parent = nullptr);
    ~ChannelPreview() override;
    Q_INVOKABLE void play(const QString &url, const QString &format, int video, int audio, QVideoSink *sink);
    Q_INVOKABLE void listen(bool enabled);
    Q_INVOKABLE void stop();
    void capture(const SourceSpec &video, const SourceSpec &audio, QVideoSink *sink);
    bool active() const { return bool(m_feed) || bool(m_capture); }
    bool audible() const { return m_audible; }
    QString status() const { return m_status; }
    double level() const { return m_level; }
Q_SIGNALS:
    void changed();
    void levelChanged();
    void audioReceived();
private:
    void setStatus(const QString &message);
    void videoFrame(const FrameRef &frame);
    void audioFrame(const FrameRef &frame);
    void begin(QVideoSink *sink, bool video);
    std::shared_ptr<NetworkFeed> m_feed;
    std::unique_ptr<CaptureSource> m_capture;
    QPointer<QVideoSink> m_sink;
    QElapsedTimer m_clock;
    QTimer m_idle;
    AudioOutput m_output;
    Resampler m_converter;
    int m_video = -1, m_audio = -1;
    bool m_audible = false, m_busy = false, m_hasVideo = false;
    double m_level = 0;
    quint64 m_generation = 0;
    qint64 m_lastVideo = -100, m_lastLevel = -100;
    QString m_status;
};
} // namespace qm
