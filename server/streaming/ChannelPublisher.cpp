#include "ChannelPublisher.h"

#include <QtGlobal>
#include <QBuffer>
#include <QImage>
#include <QScopeGuard>
#include <QSemaphore>
#include <QFutureWatcher>
#include <QtConcurrent>
#include "media/Scaler.h"
#include "media/FrameConverter.h"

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

    m_sfu->openRoom(m_channelId,"channels");
    m_sfu->addLocalPublisher(m_channelId, m_publisherId);

    if (m_active && !startInput()) {
        stop();
        return false;
    }
    if (!m_active) inputState(tr("Waiting for viewers"));
    m_running = true;
    Q_EMIT runningChanged(true);
    return true;
}

bool ChannelPublisher::startInput()
{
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
        return false;
    }
    const auto &input = m_video.location.isEmpty() ? m_audio : m_video;
    if (input.kind == SourceKind::Url || (input.kind==SourceKind::File && input.options.contains("qt_stream"))) {
        m_videoTrack = m_video.options.value("qt_stream", "-1").toInt();
        m_audioTracks.clear();
        for (const auto &track : NetworkFeed::audioTracks(m_audio))
            m_audioTracks.append(track.toMap()["index"].toInt());
        inputState(tr("Connecting…"));
        m_feed = NetworkFeed::acquire(input);
        m_feed->select(m_videoTrack, true);
        setAudioChoices(m_choices);
        connect(m_feed.get(), &NetworkFeed::status, this, &ChannelPublisher::inputState);
        connect(m_feed.get(), &NetworkFeed::frame, this, [this](int id, const FrameRef &frame) {
            if (!m_active) return;
            if (id == m_videoTrack && frame->width > 0) onVideo(frame);
            else if (frame->nb_samples > 0) {
                const auto choice = m_audioTracks.indexOf(id);
                if (!m_selected.contains(choice)) return;
                encodeAudio(choice ? m_alternates.value(choice).get() : m_audioEncoder.get(),choice,frame);
            } else return;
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
            return false;
        }
        m_capture->setVideoEnabled(!m_video.location.isEmpty());
        m_capture->setAudioEnabled(!m_audio.location.isEmpty());
        m_capture->start();

    }
    m_resources.start();
    m_qualityTimer.start();
    qCInfo(lcRtc) << "ChannelPublisher started" << m_channelId
                   << m_profile.width << "x" << m_profile.height << "@" << m_profile.fps
                   << "vbr" << m_profile.videoBitrate
                   << "video" << m_video.displayName << "audio" << m_audio.displayName;
    return true;
}

bool ChannelPublisher::replaceInput(const SourceSpec &video, const SourceSpec &audio)
{
    // Keep the publisher, its SFU room and the viewers' negotiated tracks.
    stopInput();
    endProbe();
    {
        QMutexLocker guard(&m_previewLock);
        ++m_previewGeneration;
        m_takeFrame=m_requested=false;
        m_poster.clear();
        m_posterAge.invalidate();
    }
    m_video = video;
    m_audio = audio;
    return !m_active || startInput();
}

void ChannelPublisher::setAudioChoices(const QSet<int> &choices)
{
    m_choices = choices;
    if (!m_feed) return;
    for (int i : m_selected - choices) {
        m_feed->select(m_audioTracks.at(i),false);
        m_alternates.remove(i);
        m_selected.remove(i);
    }
    for (int i : choices - m_selected) {
        if (i < 0 || i >= m_audioTracks.size()) continue;
        if (i) {
            auto encoder = std::make_shared<Encoder>();
            if (!encoder->open(m_profile.audioConfig())) {
                Q_EMIT errorOccurred(tr("Could not open alternate audio encoder"));
                continue;
            }
            m_alternates.insert(i,encoder);
        }
        m_selected.insert(i);
        m_feed->select(m_audioTracks.at(i),true);
    }
}

void ChannelPublisher::setAudienceActive(bool active)
{
    if (m_active == active) return;
    m_active = active;
    if (!m_running) return;
    // The SFU room and its announced tracks survive an idle period. Release
    // the decoder, encoder session, capture device and last input socket.
    if (!active) {
        stopInput();
        inputState(tr("Waiting for viewers"));
    } else if (!startInput()) {
        stopInput();
        m_active = false;
        inputState(tr("Could not start channel processing"));
    }
}

void ChannelPublisher::inputState(const QString &status)
{
    if (m_inputStatus == status) return;
    m_inputStatus = status;
    Q_EMIT inputChanged();
}

void ChannelPublisher::stopInput()
{
    if (m_feed) {
        disconnect(m_feed.get(), nullptr, this, nullptr);
        m_feed->select(m_videoTrack, false);
        for (int i : std::as_const(m_selected)) m_feed->select(m_audioTracks.at(i),false);
        m_selected.clear();
        m_alternates.clear();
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
}

void ChannelPublisher::stop()
{
    endProbe();
    stopInput();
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
    if (m_running && m_active && !m_video.location.isEmpty()) {
        if (!openVideoEncoder(profile)) {
            Q_EMIT errorOccurred(tr("Could not update the channel video encoder."));
            return;
        }
    }
    if (m_audioEncoder && profile.audioBitrate != m_profile.audioBitrate) {
        openAudioEncoder(profile);
        for (auto &encoder : m_alternates) {
            auto next = std::make_shared<Encoder>();
            if (next->open(profile.audioConfig())) encoder = next;
        }
    }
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

namespace {
// Do not wake an entire bouquet of idle streams when a grid opens.
QSemaphore probeBudget(1);
QSemaphore jpegBudget(2);
}

QByteArray ChannelPublisher::preview()
{
    QMutexLocker guard(&m_previewLock);
    if (!m_requested && (!m_posterAge.isValid() || m_posterAge.elapsed()>12000)) {
        m_requested=true;
        QMetaObject::invokeMethod(this,&ChannelPublisher::beginPreview,Qt::QueuedConnection);
    }
    return m_poster;
}

void ChannelPublisher::beginPreview()
{
    const auto generation=++m_previewGeneration;
    if (m_running && m_active && !m_video.location.isEmpty()) {
        m_takeFrame=true;
    } else if (m_running && !m_active && m_video.options.contains("qt_stream") &&
               (m_video.kind==SourceKind::File || m_video.kind==SourceKind::Url) &&
               m_video.options.value("qt_stream").toInt()>=0 && probeBudget.tryAcquire()) {
        // Reuse the same demuxer as viewers. No audio, encoder or SFU viewer.
        m_probe=NetworkFeed::acquire(m_video);
        m_probeIndex=m_video.options.value("qt_stream").toInt();
        m_probe->select(m_probeIndex,true);
        m_takeFrame=true;
        m_probeLink=connect(m_probe.get(),&NetworkFeed::frame,this,[this,generation](int index,const FrameRef &frame) {
            if (generation==m_previewGeneration && m_takeFrame && index==m_probeIndex && frame && frame->width>0)
                capturePreview(frame);
        });
        if (!m_probe->isRunning()) m_probe->start();
    } else {
        QMutexLocker guard(&m_previewLock);
        m_requested=false;
        return;
    }
    QTimer::singleShot(4000,this,[this,generation] {
        if (generation!=m_previewGeneration || !m_takeFrame) return;
        endProbe();
        m_takeFrame=false;
        QMutexLocker guard(&m_previewLock);
        m_requested=false;
        m_posterAge.restart();
    });
}

void ChannelPublisher::endProbe()
{
    if (!m_probe) return;
    disconnect(m_probeLink);
    m_probe->select(m_probeIndex,false);
    m_probe.reset();
    probeBudget.release();
}

void ChannelPublisher::capturePreview(const FrameRef &frame)
{
    if (!jpegBudget.tryAcquire()) return;
    m_takeFrame=false;
    auto *task=new QFutureWatcher<QByteArray>(this);
    connect(task,&QFutureWatcherBase::finished,this,[this,task,generation=m_previewGeneration] {
        task->deleteLater();
        if (generation!=m_previewGeneration) return;
        endProbe();
        QMutexLocker guard(&m_previewLock);
        m_poster=task->result();
        m_posterAge.restart();
        m_requested=false;
    });
    task->setFuture(QtConcurrent::run([frame] {
        const auto guard=qScopeGuard([]{ jpegBudget.release(); });
        Scaler scale;
        scale.configure(320,180,AV_PIX_FMT_YUV420P,true);
        auto out=makeFrame();
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        if (scale.convert(frame.get(),out.get()) && buffer.open(QIODevice::WriteOnly))
            FrameConverter().toVideoFrame(out.get()).toImage().save(&buffer,"JPEG",66);
        return jpeg.size()<=65536 ? jpeg : QByteArray{};
    }));
}

void ChannelPublisher::onVideo(const FrameRef &frame)
{
    if (!m_running || !m_active || !m_videoEncoder || !frame || !m_sfu)
        return;
    if (m_takeFrame) capturePreview(frame);
    m_videoEncoder->submit(frame, m_video.kind == SourceKind::Screen);
}

void ChannelPublisher::onAudio(const FrameRef &frame)
{
    encodeAudio(m_audioEncoder.get(),0,frame);
}

void ChannelPublisher::encodeAudio(Encoder *encoder, int choice, const FrameRef &frame)
{
    if (!m_running || !m_active || !encoder || !frame || !m_sfu) return;
    for (const auto &packet : encoder->encodeAudio(frame.get())) {
        const QByteArray opus(reinterpret_cast<const char *>(packet->data), int(packet->size));
        const quint32 duration = quint32(packet->duration > 0 ? packet->duration : encoder->frameSize());
        m_sfu->publishFrame(m_channelId, m_publisherId, false, opus, 0, choice, duration);
    }
}

} // namespace qm
