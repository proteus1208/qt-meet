#pragma once
#include <QSize>

#include <QElapsedTimer>
#include <QCapturableWindow>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QVideoSink>
#include <QSet>
#include <QTimer>

#include <memory>

#include "common/Ids.h"
#include "SessionRecorder.h"
#include "media/BandwidthProfile.h"
#include "media/MediaTypes.h"
#include "media/Resampler.h"
#include "messages.pb.h"
#include "rtc/RtcConfig.h"
#include "rtc/AdaptiveBitrate.h"

struct AVFrame;

namespace qm {

// Two capture clocks, one outgoing Opus stream.
class ShareAudioMixer
{
public:
    ShareAudioMixer();
    void append(bool system,const AVFrame *frame);
    FrameRef take();
    void clearMicrophone();
private:
    struct Input { Resampler resampler; QByteArray buffer; };
    Input m_mic,m_system;
};

class AudioOutput;
class AudioProcessor;
class CaptureSource;
class Encoder;
class NetworkClient;
class ResourceMonitor;
class RtcPeer;
class MulticastVideoReceiver;
class VideoSender;

/// Aim: the media pipeline of one call / meeting session.
///   send:    CaptureSource -> scale/pace/resample -> Encoder -> RtcPeer
///   receive: RtcPeer -> JitterBuffer -> RtpDepacketizer -> Decoder -> QVideoSink / audio mix
/// Adapts resolution / fps / bitrate / audio rate from the selected bandwidth profile.
class CallEngine : public QObject
{
    Q_OBJECT

public:
    static int audioMeter(const AVFrame *frame);
    CallEngine(NetworkClient *network, ResourceMonitor *monitor, const RtcConfig &config,
               QObject *parent = nullptr);
    ~CallEngine() override;

    void setRtcConfig(const RtcConfig &config);

    bool startSession(const QString &sessionId, bool audio, bool video);
    void stopSession();
    bool isActive() const;
    void setRecorder(SessionRecorder *recorder) { m_recorder=recorder; }

    void applySignal(const proto::RtcSignal &signal);
    void setRemoteTracks(UserId publisher, const QList<proto::TrackInfo> &tracks);

    void setMicEnabled(bool enabled);
    void setCameraEnabled(bool enabled);
    void setSpeakerEnabled(bool enabled);
    bool speakerEnabled() const;

    void setTargetVideoBitrate(int bitsPerSecond);
    int  targetVideoBitrate() const;
    BandwidthProfile bandwidthProfile() const;
    void setAutomaticQuality(bool enabled);
    const AdaptiveBitrate::Sample &outgoingQuality() const { return m_bitrate.last(); }
    const AdaptiveBitrate::Sample &incomingQuality() const { return m_reception.last(); }
    int cpuPercent() const;
    int encodeUs() const;
    int decodeUs() const;
    QString encoderName() const;
    QString decoderName() const;
    bool deviceLimited() const;
    bool receiverLimited() const { return m_bitrate.receiverLimited(); }
    QSize receivedSize() const { return m_receivedSize; }

    void  setMicVolume(qreal volume);      // 0..1 send gain
    qreal micVolume() const;
    void  setSpeakerVolume(qreal volume);  // 0..1 playback
    qreal speakerVolume() const;

    void setCamera(const SourceSpec &camera);
    void setMicrophone(const SourceSpec &microphone);
    void setSpeakerId(const QString &deviceId);
    void setScreenSharing(bool enabled);
    void setShareAudio(bool enabled);
    bool shareAudio() const { return bool(m_shareCapture); }
    static bool canExcludeCallAudio();
    void setExcludeCallAudio(bool enabled);
    bool excludesCallAudio() const { return m_excludeCallAudio; }
    void shareWindow(const QCapturableWindow &window);
    void setScreenMode(BandwidthProfile::ScreenMode mode);
    bool isScreenSharing() const;
    bool receivingMulticast() const;

    SourceSpec camera() const;
    SourceSpec microphone() const;
    QString    speakerId() const;

    void setLocalPreview(QVideoSink *sink);
    void setScreenPreview(QVideoSink *sink);
    void attachScreenSink(UserId user, QVideoSink *sink);
    void forgetPublisher(UserId user);
    void attachRemoteSink(UserId user, QVideoSink *sink);
    void detachRemoteSink(UserId user);

Q_SIGNALS:
    void connectedChanged(bool connected);
    void qualityChanged();
    void voiceLevel(qm::UserId user, int level, bool local);
    void remoteVideoActive(qm::UserId user, bool active);
    void audioLevel(qm::UserId user, float level);
    void screenSharingChanged(bool sharing);
    void shareAudioChanged();
    void errorOccurred(const QString &message);

private:
    QPointer<SessionRecorder> m_recorder;
    struct RemoteStream;
    QTimer m_mixTimer;
    QTimer m_levelTimer;
    QHash<UserId,int> m_levels;
    int m_localPeak = 0;
    bool m_localActive = false;
    QTimer m_qualityTimer;
    QElapsedTimer m_reportClock;
    AdaptiveBitrate m_bitrate;
    AdaptiveBitrate m_reception;
    QSize m_receivedSize;
    quint32 m_audioTimestamp = 0;

    void onCapturedVideo(const qm::FrameRef &frame);
    void onCapturedAudio(const qm::FrameRef &frame);
    void sendAudio(const FrameRef &frame);
    bool m_excludeCallAudio=canExcludeCallAudio();
    QTimer m_shareTick;
    std::unique_ptr<CaptureSource> m_shareCapture;
    std::unique_ptr<ShareAudioMixer> m_shareMixer;
    void onRemoteRtp(int trackId, const QByteArray &packet, qint64 arrivalUs);
    void onLocalSignal(const proto::RtcSignal &signal);
    void updateQuality();
    void mixAndPlayAudio();
    void reopenOutput();
    void applySpeakerMute();
    bool ensureVideoPipeline();
    bool applyBandwidthProfile(const BandwidthProfile &profile, bool force=false);
    bool startScreen(const QCapturableWindow *window);
    void stopScreen(bool restoreCamera=true);
    int cameraShareKbps() const;
    bool openVideoEncoder(const BandwidthProfile &profile);
    bool openAudioEncoder(const BandwidthProfile &profile);
    static void applyPcmGain(AVFrame *frame, qreal gain);

    NetworkClient                   *m_network = nullptr;
    ResourceMonitor                 *m_monitor = nullptr;
    RtcConfig                        m_config;
    QString                          m_sessionId;

    std::unique_ptr<CaptureSource>   m_capture;
    std::unique_ptr<VideoSender>     m_videoEncoder;
    std::unique_ptr<Encoder>         m_audioEncoder;
    std::unique_ptr<AudioProcessor>  m_audioProcessor;
    std::unique_ptr<AudioOutput>     m_audioOutput;
    std::unique_ptr<RtcPeer>         m_peer;

    SourceSpec                       m_camera;
    SourceSpec                       m_microphone;
    SourceSpec                       m_screen;
    BandwidthProfile::ScreenMode     m_screenMode = BandwidthProfile::ScreenMode::Balanced;
    BandwidthProfile targetProfile() const;
    void updateShareCeiling();
    QSize m_sourcePixels;
    QSize m_candidatePixels;
    int m_sizeSamples=0;
    bool m_nativeUnsupported=false;
    void onVideoFailure(const QString &message);
    void updateScreenRate();
    QString                          m_speakerId;
    bool                             m_screenSharing = false;
    bool                             m_wantAudio = false;
    bool                             m_wantVideo = false;

    BandwidthProfile                 m_profile;
    int                              m_targetVideoBitrate = 0; // 0 = use RtcConfig max
    int                              m_audioTrack = -1;
    int                              m_videoTrack = -1;
    int                              m_screenTrack = -1;
    std::unique_ptr<CaptureSource> m_screenCapture;
    std::unique_ptr<VideoSender> m_screenEncoder;
    QPointer<QVideoSink> m_screenPreview;
    QSet<quint32> m_screenSsrcs;
    QHash<UserId,QPointer<QVideoSink>> m_screenSinks;
    std::unique_ptr<MulticastVideoReceiver> m_groupReceiver;
    QHash<qint64, RemoteStream *>    m_remoteByTrack;
    QHash<quint32, int>              m_videoTrackForSsrc;
    QHash<quint32, UserId>           m_ssrcToUser;
    QHash<UserId, QPointer<QVideoSink>> m_remoteSinks;
    QPointer<QVideoSink>             m_localPreview;
    bool                             m_micEnabled = true;
    bool                             m_cameraEnabled = true;
    bool                             m_speakerEnabled = true;
    qreal                            m_micVolume = 1.0;
    qreal                            m_speakerVolume = 1.0;
};

} // namespace qm
