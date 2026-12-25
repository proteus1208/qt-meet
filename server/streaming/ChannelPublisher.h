#pragma once

#include <QElapsedTimer>
#include <QMutex>
#include <QObject>
#include <QTimer>
#include <QSet>
#include <atomic>
#include "rtc/AdaptiveBitrate.h"

#include <memory>

#include "common/Ids.h"
#include "common/ResourceMonitor.h"
#include "media/BandwidthProfile.h"
#include "media/MediaTypes.h"

namespace qm {

class CaptureSource;
class Encoder;
class VideoSender;
class Sfu;
class NetworkFeed;

/// Aim: capture video+audio on the server and publish encoded frames into an SFU room
/// as a synthetic IPTV publisher (no client PeerConnection). Adapts geometry/fps/bitrate
/// from BandwidthProfile when viewers request limited bandwidth.
class ChannelPublisher : public QObject
{
    Q_OBJECT

public:
    ChannelPublisher(Sfu *sfu, const QString &channelId, UserId publisherId,
                     const SourceSpec &video, const SourceSpec &audio,
                     QObject *parent = nullptr);
    ~ChannelPublisher() override;

    bool start();
    void stop();
    bool isRunning() const;
    QString inputStatus() const { return m_inputStatus; }

    // Worker threads only read the bounded JPEG cache. Capture and input
    // subscription changes always run on the publisher thread.
    QByteArray preview();
    void setVideoBitrate(int bitsPerSecond);
    void setAudioChoices(const QSet<int> &choices);
    bool replaceInput(const SourceSpec &video, const SourceSpec &audio);
    void setAudienceActive(bool active);
    int  videoBitrate() const;
    BandwidthProfile profile() const;

    QString  channelId() const;
    UserId   publisherId() const;
    QString  videoLabel() const;
    QString  audioLabel() const;

Q_SIGNALS:
    void inputChanged();
    void runningChanged(bool running);
    void errorOccurred(const QString &message);

private:
    void beginPreview();
    void endProbe();
    void capturePreview(const FrameRef &frame);
    QMutex m_previewLock;
    QByteArray m_poster;
    QElapsedTimer m_posterAge;
    bool m_requested=false;
    bool m_takeFrame=false;
    quint64 m_previewGeneration=0;
    std::shared_ptr<NetworkFeed> m_probe;
    QMetaObject::Connection m_probeLink;
    int m_probeIndex=-1;
    bool startInput();
    void stopInput();
    void onVideo(const FrameRef &frame);
    void onAudio(const FrameRef &frame);
    void encodeAudio(Encoder *encoder, int choice, const FrameRef &frame);
    void applyProfile(const BandwidthProfile &profile);
    bool openVideoEncoder(const BandwidthProfile &profile);
    bool openAudioEncoder(const BandwidthProfile &profile);

    Sfu                         *m_sfu = nullptr;
    QString                      m_channelId;
    UserId                       m_publisherId = 0;
    SourceSpec                   m_video;
    SourceSpec                   m_audio;
    BandwidthProfile             m_profile;
    std::shared_ptr<NetworkFeed> m_feed;
    int m_videoTrack = -1;
    QList<int> m_audioTracks;
    QSet<int> m_choices{0}, m_selected;
    QHash<int, std::shared_ptr<Encoder>> m_alternates;
    QString m_inputStatus;
    void inputState(const QString &status);
    std::unique_ptr<CaptureSource> m_capture;
    std::unique_ptr<VideoSender>   m_videoEncoder;
    std::unique_ptr<Encoder>       m_audioEncoder;
    bool                         m_running = false;
    bool                         m_active = true;
    QTimer                       m_qualityTimer;
    AdaptiveBitrate              m_bitrate;
    ResourceMonitor              m_resources;
    std::atomic<int>             m_activeBitrate{1200000};
};

} // namespace qm
