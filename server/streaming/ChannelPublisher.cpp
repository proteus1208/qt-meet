#include "ChannelPublisher.h"

#include <QtGlobal>

#include "Sfu.h"
#include "common/Logger.h"
#include "media/CaptureSource.h"
#include "media/Encoder.h"
#include "media/HwDetector.h"
#include "media/VideoSender.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
#include <libavutil/samplefmt.h>
#include <libavutil/version.h>
}

namespace qm {

ChannelPublisher::ChannelPublisher(Sfu *sfu, const QString &channelId, UserId publisherId,
                                   const SourceSpec &video, const SourceSpec &audio,
                                   QObject *parent)
    : QObject(parent)
    , m_sfu(sfu)
    , m_channelId(channelId)
    , m_publisherId(publisherId)
    , m_video(video)
    , m_audio(audio)
{
    m_profile = BandwidthProfile::fromTier(1);
    m_qualityTimer.setInterval(1000);
    m_qualityTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_qualityTimer, &QTimer::timeout, this, [this] {
        if (m_videoEncoder)
            m_bitrate.setDeviceLimit(m_videoEncoder->updateLimit(
                m_resources.pressure() == ResourceMonitor::Pressure::High));
        m_bitrate.tick(bool(m_videoEncoder));
        applyProfile(BandwidthProfile::fromVideoBitrateKbps(m_bitrate.targetKbps()));
        if (m_videoEncoder && m_bitrate.last().keyFrame)
            m_videoEncoder->requestKeyFrame();
    });
    if (m_sfu) {
        connect(m_sfu, &Sfu::localReception, this, [this](const proto::RtcSignal &signal) {
            if (m_running && QString::fromStdString(signal.session_id()) == m_channelId)
                m_bitrate.observe(signal.reception());
        }, Qt::QueuedConnection);
    }
}

ChannelPublisher::~ChannelPublisher()
{
    stop();
}

bool ChannelPublisher::start()
{
    if (m_running || !m_sfu)
        return m_running;

    m_sfu->openRoom(m_channelId);
    m_sfu->addLocalPublisher(m_channelId, m_publisherId);

    // Ordinary calls are forwarded as RTP. Only a local video broadcast
    // needs an encoder on the server.
    if (!m_video.location.isEmpty()) {
        HwDetector::startBenchmark();
        if (!openVideoEncoder(m_profile))
            Q_EMIT errorOccurred(QStringLiteral("Channel video encoder failed"));
    }

    if (!m_audio.location.isEmpty() && !openAudioEncoder(m_profile)) {
        Q_EMIT errorOccurred(QStringLiteral("Channel audio encoder failed"));
    }

    m_capture = std::make_unique<CaptureSource>(this);
    connect(m_capture.get(), &CaptureSource::videoFrame, this, &ChannelPublisher::onVideo);
    connect(m_capture.get(), &CaptureSource::audioFrame, this, &ChannelPublisher::onAudio);
    connect(m_capture.get(), &CaptureSource::errorOccurred, this, &ChannelPublisher::errorOccurred);

    m_capture->setOutputSize(m_profile.width, m_profile.height, m_profile.fps);
    if (!m_capture->open(m_video, m_audio)) {
        Q_EMIT errorOccurred(QStringLiteral("Cannot open channel capture devices"));
        stop();
        return false;
    }
    m_capture->setVideoEnabled(!m_video.location.isEmpty());
    m_capture->setAudioEnabled(!m_audio.location.isEmpty());
    m_capture->start();

    m_running = true;
    m_resources.start();
    m_qualityTimer.start();
    Q_EMIT runningChanged(true);
    qCInfo(lcRtc) << "ChannelPublisher started" << m_channelId
                   << m_profile.width << "x" << m_profile.height << "@" << m_profile.fps
                   << "vbr" << m_profile.videoBitrate
                   << "video" << m_video.displayName << "audio" << m_audio.displayName;
    return true;
}

void ChannelPublisher::stop()
{
    m_resources.stop();
    m_qualityTimer.stop();
    if (m_capture) {
        m_capture->stop();
        m_capture.reset();
    }
    m_videoEncoder.reset();
    m_audioEncoder.reset();
    if (m_sfu)
        m_sfu->removeLocalPublisher(m_channelId, m_publisherId);
    if (m_running) {
        m_running = false;
        Q_EMIT runningChanged(false);
    }
}

bool ChannelPublisher::isRunning() const
{
    return m_running;
}

void ChannelPublisher::setVideoBitrate(int bitsPerSecond)
{
    m_bitrate.setCeiling(bitsPerSecond / 1000);
    applyProfile(BandwidthProfile::fromVideoBitrateKbps(m_bitrate.targetKbps()));
}

int ChannelPublisher::videoBitrate() const
{
    return m_activeBitrate.load();
}

BandwidthProfile ChannelPublisher::profile() const
{
    return m_profile;
}

void ChannelPublisher::applyProfile(const BandwidthProfile &profile)
{
    if (profile.videoBitrate == m_profile.videoBitrate)
        return;
    if (m_running && !m_video.location.isEmpty()) {
        if (!openVideoEncoder(profile)) {
            Q_EMIT errorOccurred(tr("Could not update the channel video encoder."));
            return;
        }
    }
    if (m_audioEncoder && profile.audioBitrate != m_profile.audioBitrate)
        openAudioEncoder(profile);
    m_profile = profile;
    m_activeBitrate.store(profile.videoBitrate);
}

bool ChannelPublisher::openVideoEncoder(const BandwidthProfile &profile)
{
    if (m_videoEncoder)
        return m_videoEncoder->configure(profile);
    auto sender = std::make_unique<VideoSender>();
    if (!sender->configure(profile))
        return false;
    connect(sender.get(), &VideoSender::encoded, this, [this](const QByteArray &bytes, quint32 timestamp) {
        if (m_running && m_sfu)
            m_sfu->publishFrame(m_channelId, m_publisherId, true, bytes, timestamp);
    });
    m_videoEncoder = std::move(sender);
    return true;
}

bool ChannelPublisher::openAudioEncoder(const BandwidthProfile &profile)
{
    auto encoder = std::make_unique<Encoder>();
    if (!encoder->open(profile.audioConfig()))
        return false;
    m_audioEncoder = std::move(encoder);
    return true;
}

QString ChannelPublisher::channelId() const
{
    return m_channelId;
}

UserId ChannelPublisher::publisherId() const
{
    return m_publisherId;
}

QString ChannelPublisher::videoLabel() const
{
    return m_video.displayName.isEmpty() ? m_video.location : m_video.displayName;
}

QString ChannelPublisher::audioLabel() const
{
    return m_audio.displayName.isEmpty() ? m_audio.location : m_audio.displayName;
}

void ChannelPublisher::onVideo(const FrameRef &frame)
{
    if (!m_running || !m_videoEncoder || !frame || !m_sfu)
        return;
    m_videoEncoder->submit(frame);
}

void ChannelPublisher::onAudio(const FrameRef &frame)
{
    if (!m_running || !m_audioEncoder || !frame || !m_sfu)
        return;

    for (const auto &packet : m_audioEncoder->encodeAudio(frame.get())) {
        const QByteArray opus(reinterpret_cast<const char *>(packet->data), int(packet->size));
        m_sfu->publishFrame(m_channelId, m_publisherId, false, opus, m_audioTs);
        m_audioTs += quint32(packet->duration > 0 ? packet->duration : m_audioEncoder->frameSize());
    }
}

} // namespace qm
