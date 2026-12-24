#include "ChannelPreview.h"
#include "streaming/NetworkFeed.h"
#include "media/CaptureSource.h"
#include "media/FrameConverter.h"
#include "media/Scaler.h"
#include <QtConcurrentRun>
#include <QFutureWatcher>
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/samplefmt.h>
}

namespace qm {
ChannelPreview::ChannelPreview(QObject *parent) : QObject(parent)
{
    m_idle.setSingleShot(true);
    connect(&m_idle,&QTimer::timeout,this,[this] {
        stop();
        setStatus(tr("Preview ended after 90 seconds"));
    });
}
ChannelPreview::~ChannelPreview() { stop(); }

void ChannelPreview::setStatus(const QString &message)
{
    if (message == m_status) return;
    m_status = message;
    Q_EMIT changed();
}

void ChannelPreview::stop()
{
    ++m_generation;
    m_idle.stop();
    m_output.close();
    m_audible = false;
    if (m_feed) {
        disconnect(m_feed.get(),nullptr,this,nullptr);
        m_feed->select(m_video,false);
        m_feed->select(m_audio,false);
        m_feed.reset();
    }
    if (m_capture) {
        m_capture->stop();
        m_capture.reset();
    }
    if (m_sink) m_sink->setVideoFrame({});
    m_sink = nullptr;
    m_level = 0;
    m_status.clear();
    Q_EMIT changed();
    Q_EMIT levelChanged();
}

void ChannelPreview::begin(QVideoSink *sink, bool video)
{
    m_hasVideo = video;
    m_sink = sink;
    m_lastVideo = m_lastLevel = -100;
    m_clock.start();
    m_idle.start(90000);
    m_converter.configure(48000,2,AV_SAMPLE_FMT_S16);
    setStatus(tr("Connecting…"));
}

void ChannelPreview::play(const QString &url, const QString &format, int video, int audio, QVideoSink *sink)
{
    const auto spec = NetworkFeed::source(url,format);
    if (spec.location.isEmpty() || (video < 0 && audio < 0)) {
        stop();
        setStatus(tr("Choose a valid input and a track"));
        return;
    }
    // Retain the shared reader across rapid channel changes on the same feed.
    auto reader = NetworkFeed::acquire(spec);
    stop();
    m_feed = reader;
    m_video = video;
    m_audio = audio;
    begin(sink,video >= 0);
    reader->select(video,true);
    reader->select(audio,true);
    connect(reader.get(),&NetworkFeed::status,this,&ChannelPreview::setStatus);
    connect(reader.get(),&NetworkFeed::frame,this,[this](int key, const FrameRef &frame) {
        if (key == m_video && frame->width > 0) videoFrame(frame);
        if (key == m_audio && frame->nb_samples > 0) audioFrame(frame);
    });
    if (!reader->isRunning()) reader->start();
}

void ChannelPreview::capture(const SourceSpec &video, const SourceSpec &audio, QVideoSink *sink)
{
    stop();
    m_capture = std::make_unique<CaptureSource>();
    begin(sink,!video.location.isEmpty());
    connect(m_capture.get(),&CaptureSource::videoFrame,this,&ChannelPreview::videoFrame);
    connect(m_capture.get(),&CaptureSource::audioFrame,this,&ChannelPreview::audioFrame);
    connect(m_capture.get(),&CaptureSource::errorOccurred,this,&ChannelPreview::setStatus);
    m_capture->setOutputSize(640,360,10);
    if (!m_capture->open(video,audio)) {
        stop();
        setStatus(tr("Cannot open capture device"));
        return;
    }
    m_capture->setVideoEnabled(!video.location.isEmpty());
    m_capture->setAudioEnabled(!audio.location.isEmpty());
    m_capture->start();
}

void ChannelPreview::listen(bool enabled)
{
    m_output.close();
    m_audible = enabled && active() && m_output.open(48000,2);
    if (enabled && !m_audible) setStatus(tr("No audio output available"));
    m_converter.configure(m_audible ? m_output.sampleRate() : 48000,
                          m_audible ? m_output.channels() : 2,AV_SAMPLE_FMT_S16);
    Q_EMIT changed();
}

void ChannelPreview::audioFrame(const FrameRef &frame)
{
    if (!frame || !active()) return;
    QByteArray pcm;
    if (!m_converter.convert(frame.get(),pcm) || pcm.isEmpty()) return;
    if (m_audible) m_output.write(pcm);
    if (m_clock.elapsed()-m_lastLevel < 80) return;
    m_lastLevel = m_clock.elapsed();
    const auto *samples = reinterpret_cast<const qint16 *>(pcm.constData());
    int peak = 0;
    for (qsizetype i = 0; i < pcm.size()/2; ++i) peak = qMax(peak,qAbs(int(samples[i])));
    m_level = peak / 32768.0;
    if (!m_hasVideo && m_status == tr("Connecting…")) setStatus(tr("Audio only"));
    Q_EMIT levelChanged();
    Q_EMIT audioReceived();
}

void ChannelPreview::videoFrame(const FrameRef &frame)
{
    if (!frame || !m_sink || m_busy || m_clock.elapsed()-m_lastVideo < 100) return;
    m_lastVideo = m_clock.elapsed();
    m_busy = true;
    auto *watch = new QFutureWatcher<QVideoFrame>(this);
    connect(watch,&QFutureWatcher<QVideoFrame>::finished,this,[this,watch,gen=m_generation] {
        m_busy = false;
        watch->deleteLater();
        if (gen != m_generation || !m_sink) return;
        const auto video = watch->result();
        if (!video.isValid()) { setStatus(tr("Cannot display video")); return; }
        m_sink->setVideoFrame(video);
        if (m_status != tr("No audio output available")) setStatus(tr("Live preview"));
    });
    // Never queue a second conversion. Large inputs are downscaled off the UI thread.
    watch->setFuture(QtConcurrent::run([frame] {
        Scaler scale;
        scale.configure(480,270,AV_PIX_FMT_YUV420P,true);
        auto small = makeFrame();
        if (!scale.convert(frame.get(),small.get())) return QVideoFrame{};
        return FrameConverter().toVideoFrame(small.get());
    }));
}
} // namespace qm
