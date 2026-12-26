#include "CallEngine.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <QAudioDevice>
#include <QMediaDevices>
#include <QOperatingSystemVersion>
#include <QtGlobal>
#include <QVideoFrame>

#include "common/EnvelopeFactory.h"
#include "common/Logger.h"
#include "common/ResourceMonitor.h"
#include "core/NetworkClient.h"
#include "media/AudioOutput.h"
#include "media/BandwidthProfile.h"
#include "media/CaptureSource.h"
#include "media/Decoder.h"
#include "media/Encoder.h"
#include "media/VideoReceiver.h"
#include "media/HwDetector.h"
#include "media/MediaSource.h"
#include "media/Resampler.h"
#include "media/VideoSender.h"
#include "rtc/AudioProcessor.h"
#include "rtc/JitterBuffer.h"
#include "rtc/RtcPeer.h"
#include "rtc/MulticastVideo.h"
#include "rtc/RtpDepacketizer.h"
#include "rtc/RtpPacketizer.h"
#include "rtc/RtpUtil.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
#include <libavutil/samplefmt.h>
#include <libavutil/version.h>
}

namespace qm {

struct CallEngine::RemoteStream
{
    UserId                           user = 0;
    quint32                          ssrc = 0;
    proto::MediaKind                 kind = proto::MEDIA_AUDIO;
    std::unique_ptr<JitterBuffer>    jitter;
    std::unique_ptr<RtpDepacketizer> depacketizer;
    std::unique_ptr<Decoder>         decoder;
    Resampler                        resampler;
    QByteArray                       pcm;
    std::unique_ptr<VideoReceiver>   video;
};

CallEngine::CallEngine(NetworkClient *network, ResourceMonitor *monitor, const RtcConfig &config,
                       QObject *parent)
    : QObject(parent)
    , m_network(network)
    , m_monitor(monitor)
    , m_config(config)
{
    m_reception.setAutomatic(false);
    m_qualityTimer.setInterval(1000);
    m_qualityTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_qualityTimer, &QTimer::timeout, this, &CallEngine::updateQuality);
    // One timer per session. Emit only changes for active sources and a final
    // zero for silence. No second capture or additional audio packets.
    m_levelTimer.setInterval(100);
    connect(&m_levelTimer,&QTimer::timeout,this,[this] {
        if (m_localPeak || m_localActive) Q_EMIT voiceLevel(0,m_localPeak,true);
        m_localActive = m_localPeak>0;
        m_localPeak = 0;
        for (auto it=m_levels.begin(); it!=m_levels.end();) {
            Q_EMIT voiceLevel(it.key(),it.value(),false);
            if (!it.value()) it=m_levels.erase(it);
            else { it.value()=0; ++it; }
        }
    });
    m_shareTick.setInterval(20);
    m_shareTick.setTimerType(Qt::PreciseTimer);
    connect(&m_shareTick,&QTimer::timeout,this,[this] {
        if (m_shareMixer) sendAudio(m_shareMixer->take());
    });
    auto *devices=new QMediaDevices(this);
    connect(devices,&QMediaDevices::audioOutputsChanged,this,[this] {
        if (m_audioOutput) reopenOutput();
        // Endpoint loopback is bound to a device for its lifetime. Follow Windows
        // when the default output moves between speakers and a headset.
        if (shareAudio() && !excludesCallAudio()) {
            setShareAudio(false);
            setShareAudio(true);
        }
    });
    m_mixTimer.setInterval(10);
    m_mixTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_mixTimer, &QTimer::timeout, this, &CallEngine::mixAndPlayAudio);
    m_profile = BandwidthProfile::fromTier(1);
}

CallEngine::~CallEngine()
{
    stopSession();
}

void CallEngine::setRtcConfig(const RtcConfig &config)
{
    m_config = config;
}

bool CallEngine::startSession(const QString &sessionId, bool audio, bool video)
{
    // Sharing is an explicit action for each session. Never carry a selected
    // window or desktop into a later call.
    stopSession();
    m_sessionId = sessionId;
    m_wantAudio = audio;
    m_wantVideo = video;

    // Watching a server broadcast needs playback only. Device discovery
    // can block a viewer's first frame on machines without capture hardware.
    if (audio || m_wantVideo) {
        if (m_camera.location.isEmpty())
            m_camera = MediaSource::defaultCamera();
        if (m_microphone.location.isEmpty() && m_microphone.displayName.isEmpty())
            m_microphone = MediaSource::defaultMicrophone();
        if (m_screen.location.isEmpty())
            m_screen = MediaSource::defaultScreen();
    }

    const int kbps = m_targetVideoBitrate > 0 ? m_targetVideoBitrate / 1000
                                             : m_config.videoBitrateMax / 1000;
    m_bitrate.reset(kbps);
    m_reception.reset(kbps);
    m_audioTimestamp = 0;
    m_receivedSize = {};
    if (m_wantVideo) {
        const auto perf = HwDetector::performance();
        VideoBudget initial;
        initial.seed(perf.encodeUs.value(perf.encoders.value(0)));
        m_bitrate.setDeviceLimit(initial.limitKbps());
    }
    m_profile = targetProfile();

    auto route=m_config;
    // A local-only SFU must be paired with a local ICE candidate. Do not
    // advertise unrelated LAN/VPN interfaces for a loopback-only connection.
    if (m_network && route.bindAddress.isEmpty()) {
        const QHostAddress peer(m_network->peerAddress()), local(m_network->localAddress());
        if (peer.isLoopback() && local.isLoopback()) route.bindAddress=local.toString();
    }
    m_peer = std::make_unique<RtcPeer>(route, RtcPeer::Role::Client, sessionId, this);
    connect(m_peer.get(), &RtcPeer::localSignal, this, &CallEngine::onLocalSignal);
    connect(m_peer.get(), &RtcPeer::rtpReceived, this, &CallEngine::onRemoteRtp);
    connect(m_peer.get(), &RtcPeer::stateChanged, this, [this](RtcPeer::State state) {
        Q_EMIT connectedChanged(state == RtcPeer::State::Connected);
    });

    if (audio) {
        m_audioTrack = m_peer->addTrack(RtcPeer::TrackKind::Audio, QStringLiteral("audio"), 0,
                                        RtcPeer::Direction::SendRecv);
        if (!openAudioEncoder(m_profile))
            qCWarning(lcRtc) << "Opus encoder unavailable";
    }
    // Reserve video during negotiation even for audio calls. Camera capture stays
    // off until requested, and screen sharing can start without a second offer.
    if (audio || m_wantVideo) {
        m_videoTrack = m_peer->addTrack(RtcPeer::TrackKind::Video, QStringLiteral("video"), 0,
                                        RtcPeer::Direction::SendRecv);
        if (m_wantVideo && !openVideoEncoder(m_profile))
            Q_EMIT errorOccurred(tr("H.264 encoding is unavailable. Only the local preview will show video."));
        m_screenTrack = m_peer->addTrack(RtcPeer::TrackKind::Video, QStringLiteral("screen"), 0,
                                         RtcPeer::Direction::SendRecv);
    }

    const SourceSpec cam = m_camera;
    const SourceSpec mic = m_microphone;
    if (audio || m_wantVideo) {
        m_capture = std::make_unique<CaptureSource>(this);
        if (m_localPreview)
            m_capture->setPreviewSink(m_localPreview);
        m_capture->setOutputSize(m_profile.width, m_profile.height, m_profile.fps);
        m_capture->setVideoEnabled(m_wantVideo && m_cameraEnabled);
        m_capture->setAudioEnabled(audio && m_micEnabled);
        connect(m_capture.get(), &CaptureSource::videoFrame, this, &CallEngine::onCapturedVideo);
        connect(m_capture.get(), &CaptureSource::audioFrame, this, &CallEngine::onCapturedAudio);
        connect(m_capture.get(), &CaptureSource::errorOccurred, this, &CallEngine::errorOccurred);

        // Start the session even without local devices. No worker opens for
        // an empty or disabled source, but a later screen share can start one.
        m_capture->open(cam, mic);
        m_capture->start();
    }

    m_audioOutput = std::make_unique<AudioOutput>(this);
    reopenOutput();

    m_reportClock.start();
    m_qualityTimer.start();
    m_levelTimer.start();

    qCInfo(lcRtc) << "CallEngine session" << sessionId << "audio" << audio << "video" << video
                   << "profile" << m_profile.width << "x" << m_profile.height << "@" << m_profile.fps
                   << "vbr" << m_profile.videoBitrate << "abr" << m_profile.audioBitrate
                   << "cam" << cam.displayName << "mic" << mic.displayName;
    return true;
}

void CallEngine::stopSession()
{
    stopScreen(false);
    m_groupReceiver.reset();
    m_qualityTimer.stop();
    m_levelTimer.stop();
    m_levels.clear();
    m_localPeak=0;
    m_localActive=false;
    m_mixTimer.stop();
    if (m_capture) {
        m_capture->stop();
        m_capture.reset();
    }
    if (m_peer) {
        m_peer->close();
        m_peer.reset();
    }
    m_videoEncoder.reset();
    m_audioEncoder.reset();
    m_audioProcessor.reset();
    m_audioOutput.reset();
    qDeleteAll(m_remoteByTrack);
    m_remoteByTrack.clear();
    m_videoTrackForSsrc.clear();
    m_remoteSinks.clear();
    m_ssrcToUser.clear();
    m_screenSsrcs.clear();
    m_screenSinks.clear();
    m_audioTrack = m_videoTrack = m_screenTrack = -1;
    m_excludeCallAudio=canExcludeCallAudio();
    m_wantAudio = m_wantVideo = false;
    m_sessionId.clear();
    m_screen = {};
}

bool CallEngine::isActive() const
{
    return m_peer != nullptr;
}

bool CallEngine::receivingMulticast() const
{
    return m_groupReceiver && m_groupReceiver->receiving();
}

void CallEngine::applySignal(const proto::RtcSignal &signal)
{
    if (!m_peer || QString::fromStdString(signal.session_id()) != m_sessionId)
        return;
    if (signal.has_group_video()) {
        m_groupReceiver.reset();
        const auto &offer = signal.group_video();
        if (!offer.address()) return;
        auto receiver = std::make_unique<MulticastVideoReceiver>();
        connect(receiver.get(),&MulticastVideoReceiver::receipt,this,[this](const QByteArray &proof) {
            proto::RtcSignal ack;
            ack.set_group_receipt(proof.toStdString());
            onLocalSignal(ack);
        });
        connect(receiver.get(),&MulticastVideoReceiver::videoPacket,this,
                [this](const QByteArray &rtp,qint64 arrival) { onRemoteRtp(-1,rtp,arrival); });
        if (m_network && receiver->open(offer,QHostAddress(m_network->localAddress()),
                                        QHostAddress(m_network->peerAddress())))
            m_groupReceiver = std::move(receiver);
        return;
    }
    if (signal.has_reception()) {
        m_bitrate.observe(signal.reception());
        return;
    }
    m_peer->applyRemoteSignal(signal);
}

void CallEngine::setRemoteTracks(UserId publisher, const QList<proto::TrackInfo> &tracks)
{
    for (const proto::TrackInfo &track : tracks) {
        if (!track.ssrc()) continue;
        m_ssrcToUser.insert(track.ssrc(),publisher);
        if (track.mid()=="screen") m_screenSsrcs.insert(track.ssrc());
        else m_screenSsrcs.remove(track.ssrc());
        for (auto *stream : std::as_const(m_remoteByTrack))
            if (stream->ssrc==track.ssrc()) stream->user=publisher;
    }
}

void CallEngine::setTargetVideoBitrate(int bitsPerSecond)
{
    m_targetVideoBitrate = bitsPerSecond > 0 ? qBound(200'000, bitsPerSecond, 8'000'000) : 0;
    updateShareCeiling();
    applyBandwidthProfile(targetProfile());
    Q_EMIT qualityChanged();
}

int CallEngine::targetVideoBitrate() const
{
    return m_profile.videoBitrate;
}

BandwidthProfile CallEngine::bandwidthProfile() const
{
    return m_profile;
}

int CallEngine::cpuPercent() const
{
    return m_monitor && m_monitor->hasCpuSample() ? qRound(m_monitor->cpuLoad() * 100) : -1;
}

int CallEngine::encodeUs() const
{
    return qMax(m_screenEncoder ? m_screenEncoder->averageUs() : 0, m_videoEncoder ? m_videoEncoder->averageUs() : 0);
}

int CallEngine::decodeUs() const
{
    int worst = 0;
    for (auto *s : m_remoteByTrack)
        if (s->video)
            worst = qMax(worst, s->video->budget().averageUs());
    return worst;
}

QString CallEngine::encoderName() const
{
    if (m_screenEncoder) return m_screenEncoder->encoderName();
    return m_videoEncoder ? m_videoEncoder->encoderName() : m_wantVideo ? tr("Unavailable") : QString{};
}

QString CallEngine::decoderName() const
{
    QStringList names;
    for (auto *s : m_remoteByTrack) {
        if (!s->video)
            continue;
        const auto name = s->video->decoderName();
        if (name.isEmpty())
            continue;
        if (!names.contains(name))
            names.append(name);
    }
    return names.join(" + ");
}

bool CallEngine::deviceLimited() const
{
    for (auto *s : m_remoteByTrack) {
        if (s->video && s->video->budget().averageUs()
            && s->video->budget().limitKbps() < VideoBudget::Unlimited)
            return true;
    }
    return m_bitrate.deviceLimited();
}

void CallEngine::setAutomaticQuality(bool enabled)
{
    m_bitrate.setAutomatic(enabled);
    updateShareCeiling();
    applyBandwidthProfile(targetProfile());
    Q_EMIT qualityChanged();
}

int CallEngine::cameraShareKbps() const
{
    // One congestion controller and one upload ceiling, even with two pictures.
    return m_screenSharing && m_cameraEnabled ? qMin(550,m_bitrate.targetKbps()/4) : 0;
}

bool CallEngine::applyBandwidthProfile(const BandwidthProfile &profile, bool force)
{
    if (!force && profile.videoBitrate==m_profile.videoBitrate && profile.sameGeometry(m_profile))
        return true;
    auto camera=profile;
    if (m_screenSharing) {
        const int reserved=cameraShareKbps();
        auto screen=profile;
        screen.videoBitrate-=reserved*1000;
        if (!m_screenEncoder || !m_screenEncoder->configure(screen)) {
            if (m_screenMode==BandwidthProfile::ScreenMode::Quality && !m_nativeUnsupported && !m_sourcePixels.isEmpty()) {
                m_nativeUnsupported=true;
                Q_EMIT errorOccurred(tr("The encoder cannot handle this screen size. Using a smaller resolution."));
                return applyBandwidthProfile(targetProfile(),true);
            }
            Q_EMIT errorOccurred(tr("Cannot configure the presentation encoder."));
            return false;
        }
        if (m_screenCapture && m_screenCapture->capturingWindow())
            m_screenCapture->setWindowFrameRate(screen.fps);
        if (reserved) {
            camera=BandwidthProfile::fromVideoBitrateKbps(reserved);
            camera.videoBitrate=reserved*1000;
            camera.fps=qMin(reserved<150 ? 6 : 15,camera.fps);
            camera.gopFrames=camera.fps*2;
        }
    }
    if (m_wantVideo && (!m_screenSharing || m_cameraEnabled) && !openVideoEncoder(camera)) {
        Q_EMIT errorOccurred(tr("Could not change camera quality. Keeping the previous settings."));
        return false;
    }
    if (m_wantAudio && profile.audioBitrate!=m_profile.audioBitrate)
        openAudioEncoder(profile);
    m_profile=profile;
    return true;
}

bool CallEngine::openVideoEncoder(const BandwidthProfile &profile)
{
    if (m_videoEncoder)
        return m_videoEncoder->configure(profile);
    auto sender = std::make_unique<VideoSender>();
    if (!sender->configure(profile))
        return false;
    connect(sender.get(), &VideoSender::encoded, this, [this](const QByteArray &bytes, quint32 timestamp) {
        if (m_peer && m_videoTrack >= 0 && m_cameraEnabled)
            if (!m_peer->sendFrame(m_videoTrack, bytes, timestamp) && m_videoEncoder)
                m_videoEncoder->requestKeyFrame();
    });
    m_videoEncoder = std::move(sender);
    return true;
}

bool CallEngine::openAudioEncoder(const BandwidthProfile &profile)
{
    auto encoder = std::make_unique<Encoder>();
    if (!encoder->open(profile.audioConfig()))
        return false;
    m_audioEncoder = std::move(encoder);
    return true;
}

void CallEngine::setMicEnabled(bool enabled)
{
    m_micEnabled = enabled;
    if (!enabled && m_shareMixer) m_shareMixer->clearMicrophone();
    if (m_capture)
        m_capture->setAudioEnabled(enabled);
}

void CallEngine::setCameraEnabled(bool enabled)
{
    if (m_cameraEnabled==enabled) return;
    if (m_videoEncoder) m_videoEncoder->discardPending();
    m_cameraEnabled=enabled;
    if (m_screenSharing) {
        if (enabled) m_wantVideo=true;
        applyBandwidthProfile(targetProfile(),true);
    } else if (enabled && isActive() && !m_videoEncoder) {
        ensureVideoPipeline();
    }
    if (m_capture) m_capture->setVideoEnabled(enabled);
    if (!enabled && m_localPreview) m_localPreview->setVideoFrame({});
}

void CallEngine::setSpeakerEnabled(bool enabled)
{
    if (m_speakerEnabled == enabled)
        return;
    m_speakerEnabled = enabled;
    applySpeakerMute();
}

bool CallEngine::speakerEnabled() const
{
    return m_speakerEnabled;
}

void CallEngine::setMicVolume(qreal volume)
{
    m_micVolume = qBound(0.0, volume, 1.0);
}

qreal CallEngine::micVolume() const
{
    return m_micVolume;
}

void CallEngine::setSpeakerVolume(qreal volume)
{
    m_speakerVolume = qBound(0.0, volume, 1.0);
    applySpeakerMute();
}

qreal CallEngine::speakerVolume() const
{
    return m_speakerVolume;
}

void CallEngine::setCamera(const SourceSpec &camera)
{
    if (camera.location.isEmpty() && camera.format.isEmpty())
        return;
    if (camera.kind == SourceKind::Screen) {
        if (!isActive() || m_screenSharing) return;
        m_screen=camera;
        setScreenSharing(true);
        return;
    }
    if (m_videoEncoder) m_videoEncoder->discardPending();
    m_camera=camera;
    if (m_capture)
        m_capture->reopenVideo(m_camera);
}

void CallEngine::setMicrophone(const SourceSpec &microphone)
{
    if (m_shareMixer) m_shareMixer->clearMicrophone();
    m_microphone = microphone;
    if (m_capture)
        m_capture->reopenAudio(m_microphone);
}

void CallEngine::setSpeakerId(const QString &deviceId)
{
    if (m_speakerId == deviceId)
        return;
    m_speakerId = deviceId;
    reopenOutput();
}

void CallEngine::reopenOutput()
{
    if (!m_audioOutput)
        return;

    m_mixTimer.stop();
    if (m_audioOutput->open(48000,1)) {
        m_mixTimer.start();
    } else {
        qCWarning(lcRtc)<<"Cannot open speakers, waiting for output device change";
        Q_EMIT errorOccurred(tr("Cannot start audio playback. Check your speaker output."));
    }
    for (auto *stream : std::as_const(m_remoteByTrack)) {
        stream->pcm.clear();
        stream->resampler.configure(m_audioOutput->sampleRate(), m_audioOutput->channels(), AV_SAMPLE_FMT_S16);
    }
    applySpeakerMute();
}

BandwidthProfile CallEngine::targetProfile() const
{
    const int total=m_bitrate.targetKbps();
    auto profile=BandwidthProfile::fromVideoBitrateKbps(total-cameraShareKbps(),m_screenSharing,m_screenMode);
    profile.videoBitrate=total*1000;
    if (m_screenSharing && m_screenMode==BandwidthProfile::ScreenMode::Quality &&
        !m_sourcePixels.isEmpty() && !m_nativeUnsupported) {
        profile.preserveDetail(m_sourcePixels.width(),m_sourcePixels.height(),total-cameraShareKbps());
    }
    return profile;
}

void CallEngine::onVideoFailure(const QString &message)
{
    if (!m_screenSharing) return;
    const bool window = m_screenCapture && m_screenCapture->capturingWindow();
    setScreenSharing(false);
    if (window) Q_EMIT errorOccurred(message);
}

void CallEngine::updateShareCeiling()
{
    const bool detail=m_screenSharing && m_screenMode==BandwidthProfile::ScreenMode::Quality;
    const int configured=m_targetVideoBitrate>0 ? m_targetVideoBitrate : m_config.videoBitrateMax;
    // Automatic mode can spend more on small text. Keep congestion backoff,
    // receiver feedback and an explicitly chosen manual bitrate in force.
    m_bitrate.setCeiling(detail && m_bitrate.automatic() ? 8000 : configured/1000);
}

void CallEngine::updateScreenRate()
{
    using Mode = BandwidthProfile::ScreenMode;
    const int fps = m_screenMode == Mode::Responsive ? 30 : m_screenMode == Mode::Quality ? 12 : 15;
    m_screen.options.insert(QStringLiteral("framerate"),QString::number(fps));
}

void CallEngine::setScreenMode(BandwidthProfile::ScreenMode mode)
{
    if (m_screenMode == mode) return;
    m_screenMode = mode;
    m_nativeUnsupported=false;
    updateShareCeiling();
    if (!m_screenSharing || !m_screenCapture) return;
    if (!applyBandwidthProfile(targetProfile())) return;
    if (!m_screenCapture->capturingWindow()) {
        updateScreenRate();
        if (!m_screenCapture->reopenVideo(m_screen,true)) {
            stopScreen();
            Q_EMIT errorOccurred(tr("Failed to update desktop capture."));
        }
    }
    Q_EMIT qualityChanged();
}

void CallEngine::shareWindow(const QCapturableWindow &window)
{
    if (!m_screenSharing && isActive() && (!window.isValid() || !startScreen(&window)))
        Q_EMIT errorOccurred(tr("Cannot start window sharing. Check the source and video encoder."));
}

ShareAudioMixer::ShareAudioMixer()
{
    m_mic.resampler.configure(48000,1,AV_SAMPLE_FMT_S16);
    m_system.resampler.configure(48000,1,AV_SAMPLE_FMT_S16);
}

void ShareAudioMixer::clearMicrophone()
{
    m_mic.buffer.clear();
    m_mic.resampler.reset();
}

void ShareAudioMixer::append(bool system,const AVFrame *frame)
{
    auto &input=system ? m_system : m_mic;
    QByteArray bytes;
    if (!input.resampler.convert(frame,bytes)) return;
    input.buffer.append(bytes);
    // Bound input latency to 100 ms after stalls.
    constexpr int limit=4800*2;
    if (input.buffer.size()>limit) input.buffer.remove(0,input.buffer.size()-limit);
}

FrameRef ShareAudioMixer::take()
{
    if (m_mic.buffer.isEmpty() && m_system.buffer.isEmpty()) return {};
    auto frame=makeFrame();
    if (!frame) return {};
    frame->format=AV_SAMPLE_FMT_S16;
    frame->sample_rate=48000;
    frame->nb_samples=960;
    av_channel_layout_default(&frame->ch_layout,1);
    if (av_frame_get_buffer(frame.get(),0)<0) return {};
    auto *samples=reinterpret_cast<qint16 *>(frame->data[0]);
    std::fill_n(samples,960,0);
    for (auto *input : {&m_mic,&m_system}) {
        const int count=qMin(960,int(input->buffer.size()/2));
        const auto *src=reinterpret_cast<const qint16 *>(input->buffer.constData());
        for (int i=0;i<count;++i)
            samples[i]=qBound(-32768,int(samples[i])+int(src[i]),32767);
        input->buffer.remove(0,count*2);
    }
    return frame;
}

bool CallEngine::canExcludeCallAudio()
{
#ifdef Q_OS_WIN
    return QOperatingSystemVersion::current().microVersion()>=20348;
#else
    return false;
#endif
}

void CallEngine::setExcludeCallAudio(bool enabled)
{
    enabled=enabled && canExcludeCallAudio();
    if (m_excludeCallAudio==enabled) return;
    const bool restart=shareAudio();
    if (restart) setShareAudio(false);
    m_excludeCallAudio=enabled;
    if (restart) setShareAudio(true);
}

void CallEngine::setShareAudio(bool enabled)
{
    if (enabled==shareAudio()) return;
    if (!enabled) {
        m_shareTick.stop();
        m_shareCapture.reset();
        m_shareMixer.reset();
        Q_EMIT shareAudioChanged();
        return;
    }
#ifdef Q_OS_WIN
    if (!m_screenSharing || !isActive() || !m_wantAudio || !m_audioEncoder || m_audioTrack<0) return;
    SourceSpec output;
    output.kind=SourceKind::Microphone;
    output.format="wasapi";
    output.location=excludesCallAudio() ? "other-apps" : "default";
    m_shareCapture=std::make_unique<CaptureSource>(this);
    m_shareCapture->setVideoEnabled(false);
    m_shareCapture->open({},output);
    m_shareMixer=std::make_unique<ShareAudioMixer>();
    const QPointer<CaptureSource> source(m_shareCapture.get());
    connect(source.data(),&CaptureSource::audioFrame,this,[this,source](const FrameRef &frame) {
        if (source && source==m_shareCapture.get() && m_shareMixer && frame)
            m_shareMixer->append(true,frame.get());
    });
    connect(source.data(),&CaptureSource::errorOccurred,this,[this,source](const QString &message) {
        if (!source || source!=m_shareCapture.get()) return;
        setShareAudio(false);
        Q_EMIT errorOccurred(message);
    },Qt::QueuedConnection);
    m_shareCapture->start();
    m_shareTick.start();
    Q_EMIT shareAudioChanged();
#endif
}

bool CallEngine::startScreen(const QCapturableWindow *window)
{
    if (!m_peer || m_screenTrack<0 || m_screenSharing) return false;
    m_screenEncoder=std::make_unique<VideoSender>();
    auto *encoder=m_screenEncoder.get();
    connect(encoder,&VideoSender::encoded,encoder,[this,encoder](const QByteArray &data,quint32 ts) {
        if (m_screenSharing && m_peer && !m_peer->sendFrame(m_screenTrack,data,ts))
            encoder->requestKeyFrame();
    });
    m_screenSharing=true;
    updateShareCeiling();
    if (!applyBandwidthProfile(targetProfile(),true)) {
        stopScreen();
        return false;
    }
    m_screenCapture=std::make_unique<CaptureSource>(this);
    auto *capture=m_screenCapture.get();
    capture->setObjectName("screenCapture");
    capture->setPreviewSink(m_screenPreview);
    capture->setAudioEnabled(false);
    capture->setVideoEnabled(false);
    capture->start();
    connect(capture,&CaptureSource::videoFrame,encoder,[this,encoder](const FrameRef &frame) {
        if (!frame) return;
        // Window capture can change size on every resize event. Wait for a
        // stable size before reopening the codec, except for the first frame.
        const QSize pixels(frame->width,frame->height);
        if (pixels!=m_candidatePixels) { m_candidatePixels=pixels; m_sizeSamples=0; }
        if (pixels!=m_sourcePixels && (m_sourcePixels.isEmpty() || ++m_sizeSamples>=3)) {
            m_sourcePixels=pixels;
            m_nativeUnsupported=false;
            if (m_screenMode==BandwidthProfile::ScreenMode::Quality) {
                applyBandwidthProfile(targetProfile());
                Q_EMIT qualityChanged();
            }
        }
        encoder->submit(frame,true);
    });
    connect(capture,&CaptureSource::errorOccurred,this,&CallEngine::errorOccurred);
    const QPointer<CaptureSource> source(capture);
    connect(capture,&CaptureSource::videoFailed,this,[this,source](const QString &message) {
        if (source && source==m_screenCapture.get()) onVideoFailure(message);
    },Qt::QueuedConnection);
    if (!window) updateScreenRate();
    if (!(window ? capture->reopenWindow(*window,m_profile.fps) : capture->reopenVideo(m_screen,true))) {
        stopScreen();
        return false;
    }
    Q_EMIT screenSharingChanged(true);
    Q_EMIT qualityChanged();
    return true;
}

void CallEngine::stopScreen(bool restoreCamera)
{
    setShareAudio(false);
    if (!m_screenSharing) return;
    m_screenSharing=false;
    m_sourcePixels={}; m_candidatePixels={}; m_sizeSamples=0; m_nativeUnsupported=false;
    updateShareCeiling();
    m_screenCapture.reset();
    m_screenEncoder.reset();
    if (m_screenPreview) m_screenPreview->setVideoFrame({});
    m_screen={};
    if (restoreCamera && m_peer) applyBandwidthProfile(targetProfile(),true);
    Q_EMIT screenSharingChanged(false);
    Q_EMIT qualityChanged();
}

void CallEngine::setScreenSharing(bool enabled)
{
    if (!enabled) { stopScreen(); return; }
    if (m_screenSharing || !isActive()) return;
    if (m_screen.location.isEmpty()) m_screen=MediaSource::defaultScreen();
    if (m_screen.location.isEmpty() || !startScreen(nullptr))
        Q_EMIT errorOccurred(tr("Cannot start screen sharing. Check the display and video encoder."));
}

bool CallEngine::isScreenSharing() const
{
    return m_screenSharing;
}

SourceSpec CallEngine::camera() const
{
    return m_camera;
}

SourceSpec CallEngine::microphone() const
{
    return m_microphone;
}

QString CallEngine::speakerId() const
{
    return m_speakerId;
}

void CallEngine::setLocalPreview(QVideoSink *sink)
{
    m_localPreview = sink;
    if (m_capture)
        m_capture->setPreviewSink(sink);
}

void CallEngine::attachRemoteSink(UserId user, QVideoSink *sink)
{
    m_remoteSinks.insert(user, sink);
}

void CallEngine::detachRemoteSink(UserId user)
{
    m_remoteSinks.remove(user);
}

void CallEngine::setScreenPreview(QVideoSink *sink)
{
    m_screenPreview=sink;
    if (m_screenCapture) m_screenCapture->setPreviewSink(sink);
}

void CallEngine::attachScreenSink(UserId user,QVideoSink *sink)
{
    if (sink) m_screenSinks.insert(user,sink);
    else m_screenSinks.remove(user);
}

void CallEngine::forgetPublisher(UserId user)
{
    detachRemoteSink(user);
    m_screenSinks.remove(user);
    for (auto it=m_ssrcToUser.begin();it!=m_ssrcToUser.end();) {
        if (it.value()!=user) { ++it; continue; }
        m_screenSsrcs.remove(it.key());
        m_videoTrackForSsrc.remove(it.key());
        it=m_ssrcToUser.erase(it);
    }
    for (auto it=m_remoteByTrack.begin();it!=m_remoteByTrack.end();) {
        if ((*it)->user!=user) { ++it; continue; }
        delete *it;
        it=m_remoteByTrack.erase(it);
    }
}

void CallEngine::applySpeakerMute()
{
    if (!m_audioOutput)
        return;
    if (m_speakerEnabled) {
        m_audioOutput->setVolume(m_speakerVolume);
        m_audioOutput->resume();
    } else {
        m_audioOutput->setVolume(0.0);
        m_audioOutput->suspend();
    }
}

bool CallEngine::ensureVideoPipeline()
{
    if (!m_peer)
        return false;
    m_wantVideo = true;
    if (m_videoTrack < 0) {
        m_videoTrack = m_peer->addTrack(RtcPeer::TrackKind::Video, QStringLiteral("video"), 0,
                                        RtcPeer::Direction::SendRecv);
        if (m_videoTrack < 0)
            qCWarning(lcRtc) << "Video track unavailable (build with DATACHANNEL_DIR for WebRTC send)";
    }
    if (!m_videoEncoder && !openVideoEncoder(m_profile))
        Q_EMIT errorOccurred(tr("H.264 encoding is unavailable. Only the local preview will show video."));

    if (!m_capture) {
        m_capture = std::make_unique<CaptureSource>(this);
        if (m_localPreview)
            m_capture->setPreviewSink(m_localPreview);
        m_capture->setOutputSize(m_profile.width, m_profile.height, m_profile.fps);
        connect(m_capture.get(), &CaptureSource::videoFrame, this, &CallEngine::onCapturedVideo);
        connect(m_capture.get(), &CaptureSource::audioFrame, this, &CallEngine::onCapturedAudio);
        connect(m_capture.get(), &CaptureSource::errorOccurred, this, &CallEngine::errorOccurred);
        m_capture->open(m_camera, m_microphone);
        m_capture->setVideoEnabled(true);
        m_capture->setAudioEnabled(m_wantAudio && m_micEnabled);
        m_capture->start();
    }
    // Allow local screen capture / preview even without WebRTC or a working encoder.
    return true;
}

void CallEngine::applyPcmGain(AVFrame *frame, qreal gain)
{
    if (!frame || gain >= 0.999)
        return;
#if LIBAVUTIL_VERSION_MAJOR >= 57
    const int channels = frame->ch_layout.nb_channels > 0 ? frame->ch_layout.nb_channels : 1;
#else
    const int channels = frame->channels > 0 ? frame->channels : 1;
#endif
    const bool planar = av_sample_fmt_is_planar(AVSampleFormat(frame->format));
    const int planes = planar ? channels : 1;
    if (gain <= 0.001) {
        av_samples_set_silence(frame->extended_data, 0, frame->nb_samples, channels,
                               AVSampleFormat(frame->format));
        return;
    }
    if (frame->format != AV_SAMPLE_FMT_S16 && frame->format != AV_SAMPLE_FMT_S16P)
        return;
    const int samplesPerPlane = planar ? frame->nb_samples : frame->nb_samples * channels;
    for (int p = 0; p < planes; ++p) {
        auto *samples = reinterpret_cast<int16_t *>(frame->data[p]);
        if (!samples)
            continue;
        for (int i = 0; i < samplesPerPlane; ++i) {
            const int v = int(samples[i] * gain);
            samples[i] = int16_t(std::clamp(v, -32768, 32767));
        }
    }
}

void CallEngine::onCapturedVideo(const FrameRef &frame)
{
    if (!m_cameraEnabled || !m_videoEncoder || !m_peer || m_videoTrack < 0 || !frame)
        return;
    m_videoEncoder->submit(frame,false);
}

// Sample at most 48 points per decoded frame. The gate removes low ambient
// noise. Twelve steps avoid constant UI updates for tiny level differences.
int CallEngine::audioMeter(const AVFrame *frame)
{
    if (!frame || !frame->data[0] || frame->nb_samples<1) return 0;
    const auto fmt=AVSampleFormat(frame->format);
    const int channels=av_sample_fmt_is_planar(fmt) ? 1 : qMax(1,frame->ch_layout.nb_channels);
    const int n=qMin(48,frame->nb_samples);
    double sum=0;
    for (int i=0;i<n;++i) {
        const int index=(i*frame->nb_samples/n)*channels;
        double v=0;
        switch (fmt) {
        case AV_SAMPLE_FMT_FLT: case AV_SAMPLE_FMT_FLTP:
            v=reinterpret_cast<const float *>(frame->data[0])[index]; break;
        case AV_SAMPLE_FMT_S16: case AV_SAMPLE_FMT_S16P:
            v=reinterpret_cast<const qint16 *>(frame->data[0])[index]/32768.; break;
        case AV_SAMPLE_FMT_S32: case AV_SAMPLE_FMT_S32P:
            v=reinterpret_cast<const qint32 *>(frame->data[0])[index]/2147483648.; break;
        default: return 0;
        }
        sum+=v*v;
    }
    const double rms=std::sqrt(sum/n);
    return rms>0.008 ? qRound(12*qMin(1.,std::sqrt(rms*4.))) : 0;
}

void CallEngine::onCapturedAudio(const FrameRef &frame)
{
    if (!m_micEnabled || !m_audioEncoder || !m_peer || m_audioTrack < 0 || !frame)
        return;
    applyPcmGain(frame.get(), m_micVolume);

    m_localPeak=qMax(m_localPeak,audioMeter(frame.get()));
    if (m_shareMixer) m_shareMixer->append(false,frame.get());
    else sendAudio(frame);
}

void CallEngine::sendAudio(const FrameRef &frame)
{
    if (!frame || !m_audioEncoder || !m_peer || m_audioTrack<0) return;
    if (m_recorder) m_recorder->mix(0,frame.get());
    for (const auto &packet : m_audioEncoder->encodeAudio(frame.get())) {
        const QByteArray opus(reinterpret_cast<const char *>(packet->data), int(packet->size));
        m_peer->sendFrame(m_audioTrack, opus, m_audioTimestamp);
        m_audioTimestamp += quint32(packet->duration > 0 ? packet->duration : m_audioEncoder->frameSize());
    }
}

void CallEngine::onRemoteRtp(int trackId, const QByteArray &packet, qint64 arrivalUs)
{
    RtpInfo info;
    if (!m_peer || !RtpUtil::parse(packet, info) || info.isRtcp)
        return;
    const bool audio = info.payloadType == RtpPacketizer::OpusPayloadType;
    if (!audio && info.payloadType != RtpPacketizer::H264PayloadType)
        return;
    const UserId publisher = m_ssrcToUser.value(info.ssrc, 0);
    // WebRTC tracks are independent even if they reuse a source identifier.
    // Resolve group video onto the matching track. If multicast arrived first,
    // move that temporary stream to the WebRTC track when it becomes known.
    qint64 key = trackId;
    const qint64 groupKey = -1 - qint64(info.ssrc);
    if (trackId < 0) {
        if (!publisher || audio) return;
        key = m_videoTrackForSsrc.contains(info.ssrc) ? m_videoTrackForSsrc.value(info.ssrc) : groupKey;
    } else if (!audio && m_videoTrackForSsrc.value(info.ssrc,-1) != trackId) {
        m_videoTrackForSsrc.insert(info.ssrc,trackId);
        if (auto *pending = m_remoteByTrack.take(groupKey)) {
            delete m_remoteByTrack.take(key);
            m_remoteByTrack.insert(key,pending);
        }
    }
    RemoteStream *stream = m_remoteByTrack.value(key);
    if (!stream) {
        stream = new RemoteStream;
        stream->user = publisher;
        stream->kind = audio ? proto::MEDIA_AUDIO : proto::MEDIA_VIDEO;
        const auto codec = audio ? RtpCodec::Opus : RtpCodec::H264;
        stream->jitter = std::make_unique<JitterBuffer>(RtpPacketizer::clockRate(codec));
        stream->depacketizer = std::make_unique<RtpDepacketizer>(codec);
        if (audio) {
            stream->decoder = std::make_unique<Decoder>();
            stream->decoder->open(AudioCodec::Opus, m_profile.audioSampleRate, m_profile.audioChannels);
            stream->resampler.configure(m_audioOutput->sampleRate(), m_audioOutput->channels(), AV_SAMPLE_FMT_S16);
        } else {
            stream->video = std::make_unique<VideoReceiver>();
            connect(stream->video.get(), &VideoReceiver::errorOccurred, this, &CallEngine::errorOccurred);
            connect(stream->video.get(), &VideoReceiver::frameReady, this,
                    [this, stream](const QVideoFrame &frame) {
                m_receivedSize = frame.size();
                const bool screen=m_screenSsrcs.contains(stream->ssrc);
                QVideoSink *sink = screen ? m_screenSinks.value(stream->user) : m_remoteSinks.value(stream->user);
                if (!sink && !stream->user && m_ssrcToUser.isEmpty() && m_remoteSinks.size()==1)
                    sink = m_remoteSinks.begin().value();
                if (sink)
                    sink->setVideoFrame(frame);
                Q_EMIT remoteVideoActive(stream->user, true);
            });
        }
        m_remoteByTrack.insert(key, stream);
    } else if (stream->user == 0 && publisher != 0) {
        stream->user = publisher;
    }

    stream->ssrc = info.ssrc;
    stream->jitter->push(packet, arrivalUs);
    if (stream->video) {
        const auto missing = stream->jitter->takeNackList();
        if (trackId >= 0 && !missing.isEmpty()) m_peer->requestPackets(trackId, info.ssrc, missing);
    }
    QByteArray ordered;
    while (stream->jitter->pop(ordered, arrivalUs)) {
        if (stream->video && stream->jitter->takeKeyFrameRequest())
            stream->video->discontinuity();
        stream->depacketizer->push(ordered);
        RtpDepacketizer::Frame frame;
        while (stream->depacketizer->takeFrame(frame)) {
            if (m_recorder && m_recorder->stream())
                m_recorder->receive(!audio,frame.data,frame.timestamp,frame.keyFrame,m_receivedSize);
            if (stream->video) {
                stream->video->submit(frame.data, frame.timestamp, frame.keyFrame);
                continue;
            }
            auto pkt = makePacket();
            if (!pkt || av_new_packet(pkt.get(), int(frame.data.size())) < 0)
                continue;
            memcpy(pkt->data, frame.data.constData(), size_t(frame.data.size()));
            if (stream->decoder->send(pkt.get()) != MediaResult::Ok)
                continue;
            auto decoded = makeFrame();
            while (stream->decoder->receive(decoded.get()) == MediaResult::Ok) {
                if (m_recorder && !m_recorder->stream()) m_recorder->mix(quint64(key)+1,decoded.get());
                const int peak=audioMeter(decoded.get());
                if (peak) m_levels[stream->user]=qMax(peak,m_levels.value(stream->user));
                QByteArray samples;
                if (m_speakerEnabled && m_mixTimer.isActive() && stream->resampler.convert(decoded.get(), samples)) {
                    stream->pcm.append(samples);
                    // Bound latency after a slow render or device stall to 150 ms.
                    const int limit = m_audioOutput->sampleRate() * m_audioOutput->channels() * 2 * 150 / 1000;
                    if (stream->pcm.size() > limit)
                        stream->pcm.remove(0, stream->pcm.size() - limit);
                }
            }
        }
    }
}

void CallEngine::onLocalSignal(const proto::RtcSignal &signal)
{
    if (!m_network)
        return;
    proto::Envelope env = EnvelopeFactory::event();
    *env.mutable_rtc_signal() = signal;
    if (env.rtc_signal().session_id().empty())
        env.mutable_rtc_signal()->set_session_id(m_sessionId.toStdString());
    m_network->post(env);
}

void CallEngine::updateQuality()
{
    if (!m_peer)
        return;
    const auto elapsed = qMax<qint64>(1, m_reportClock.restart());
    const bool highLoad = m_monitor && m_monitor->pressure() == ResourceMonitor::Pressure::High;
    int limit=VideoBudget::Unlimited;
    if (m_videoEncoder && m_cameraEnabled) limit=m_videoEncoder->updateLimit(highLoad);
    if (m_screenEncoder) limit=qMin(limit,m_screenEncoder->updateLimit(highLoad));
    m_bitrate.setDeviceLimit(limit);
    for (auto it=m_remoteByTrack.begin(); it!=m_remoteByTrack.end();) {
        auto *stream=it.value();
        const auto sample = stream->jitter->takeInterval();
        // A presenter can stop sharing and stay in the call for hours. Release
        // the decoder and its worker after a quiet interval without a screen
        // tile. Retain the negotiated SSRC so a new share can start immediately.
        if (stream->video && !sample.received && !sample.lost &&
            m_screenSsrcs.contains(stream->ssrc) && !m_screenSinks.value(stream->user)) {
            it=m_remoteByTrack.erase(it);
            delete stream;
            continue;
        }
        ++it;
        if (stream->video)
            stream->video->updateLimit(highLoad);
        if (!sample.received && !sample.lost)
            continue;
        proto::RtcSignal signal;
        signal.set_session_id(m_sessionId.toStdString());
        auto *r = signal.mutable_reception();
        r->set_ssrc(stream->ssrc);
        r->set_kind(stream->kind);
        r->set_received(quint32(sample.received));
        r->set_lost(quint32(sample.lost));
        r->set_jitter_ms(sample.jitterMs);
        r->set_delay_growth_ms(sample.delayGrowthMs);
        r->set_received_kbps(quint32(sample.bytes * 8 / elapsed));
        if (stream->video) {
            const bool requestKey = stream->video->takeKeyFrameRequest();
            r->set_key_frame(stream->jitter->takeKeyFrameRequest() || requestKey);
            const int limit = stream->video->budget().limitKbps();
            if (limit < VideoBudget::Unlimited)
                r->set_decode_limit_kbps(limit);
        }
        m_reception.observe(*r);
        onLocalSignal(signal);
    }
    m_reception.tick();
    m_bitrate.tick((m_videoEncoder && m_cameraEnabled) || m_screenSharing);
    if (m_bitrate.targetKbps() * 1000 != m_profile.videoBitrate)
        applyBandwidthProfile(targetProfile());
    if (m_bitrate.last().keyFrame) {
        if (m_videoEncoder && m_cameraEnabled) m_videoEncoder->requestKeyFrame();
        if (m_screenEncoder) m_screenEncoder->requestKeyFrame();
    }
    Q_EMIT qualityChanged();
}

void CallEngine::mixAndPlayAudio()
{
    if (!m_audioOutput || !m_speakerEnabled)
        return;
    const int channels = m_audioOutput->channels();
    const int available = int(m_audioOutput->freeBytes() / (2 * channels));
    const int count = qMin(available, m_audioOutput->sampleRate() / 100) * channels;
    if (count<=0)
        return;
    QVector<int> mix(count, 0);
    int used = 0;
    for (auto *stream : std::as_const(m_remoteByTrack)) {
        const int n = qMin(count, int(stream->pcm.size() / 2));
        if (!n)
            continue;
        const auto *samples = reinterpret_cast<const qint16 *>(stream->pcm.constData());
        for (int i = 0; i < n; ++i)
            mix[i] += samples[i];
        used = qMax(used, n);
    }
    if (!used)
        return;
    QByteArray pcm(used * 2, Qt::Uninitialized);
    auto *out = reinterpret_cast<qint16 *>(pcm.data());
    for (int i = 0; i < used; ++i)
        out[i] = qint16(qBound(-32768, mix[i], 32767));
    const auto written=m_audioOutput->write(pcm);
    if (written<0) { reopenOutput(); return; }
    for (auto *stream:std::as_const(m_remoteByTrack))
        stream->pcm.remove(0,written);
}

} // namespace qm
