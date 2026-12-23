#include "ChannelPublisher.h"

#include <QtGlobal>

#include "Sfu.h"
#include "NetworkFeed.h"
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
        m_bitrate.tick(m_active && bool(m_videoEncoder));
        applyProfile(BandwidthProfile::fromVideoBitrateKbps(m_bitrate.targetKbps(), m_video.kind == SourceKind::Screen));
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

    if ((!m_video.location.isEmpty() && !m_videoEncoder) || (!m_audio.location.isEmpty() && !m_audioEncoder)) {
        stop();
        return false;
    }
    const auto &input = m_video.location.isEmpty() ? m_audio : m_video;
    if (input.kind == SourceKind::Url) {
        m_videoTrack = m_video.options.value("qt_stream", "-1").toInt();
        m_audioTrack = m_audio.options.value("qt_stream", "-1").toInt();
        inputState(tr("Connecting…"));
        m_feed = NetworkFeed::acquire(input);
        m_feed->select(m_videoTrack, true);
        m_feed->select(m_audioTrack, true);
        connect(m_feed.get(), &NetworkFeed::status, this, &ChannelPublisher::inputState);
        connect(m_feed.get(), &NetworkFeed::frame, this, [this](int id, const FrameRef &frame) {
            if (!m_active) return;
            if (id == m_videoTrack && frame->width > 0) onVideo(frame);
            else if (id == m_audioTrack && frame->nb_samples > 0) onAudio(frame);
            else return;
            if (id == m_videoTrack || m_videoTrack < 0) inputState(tr("Receiving"));
        });
        if (!m_feed->isRunning()) m_feed->start();
    } else {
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

    }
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

void ChannelPublisher::setAudienceActive(bool active)
{
    if (m_active == active) return;
    m_active = active;
    if (m_feed) {
        m_feed->select(m_videoTrack, active);
        m_feed->select(m_audioTrack, active);
        inputState(active ? tr("Connecting…") : tr("Waiting for viewers"));
    }
    if (m_capture) {
        m_capture->setVideoEnabled(active && !m_video.location.isEmpty());
        m_capture->setAudioEnabled(active && !m_audio.location.isEmpty());
    }
    if (m_videoEncoder) m_videoEncoder->discardPending();
}

void ChannelPublisher::inputState(const QString &status)
{
    if (m_inputStatus == status) return;
    m_inputStatus = status;
    Q_EMIT inputChanged();
}

void ChannelPublisher::stop()
{
    if (m_feed) {
        disconnect(m_feed.get(), nullptr, this, nullptr);
        if (m_active) {
            m_feed->select(m_videoTrack, false);
            m_feed->select(m_audioTrack, false);
        }
        m_feed.reset();
    }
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
    applyProfile(BandwidthProfile::fromVideoBitrateKbps(m_bitrate.targetKbps(), m_video.kind == SourceKind::Screen));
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
    if (profile.videoBitrate == m_profile.videoBitrate && profile.sameGeometry(m_profile))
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
    m_videoEncoder->submit(frame, m_video.kind == SourceKind::Screen);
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
