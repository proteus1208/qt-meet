#include "DeviceFeed.h"
#include "media/CaptureSource.h"
#include "media/Encoder.h"
#include "media/FrameConverter.h"
#include "media/Scaler.h"
#include "media/VideoSender.h"
#include <QBuffer>
#include <QFutureWatcher>
#include <QtConcurrent>

extern "C" {
#include <libavcodec/packet.h>
#include <libavutil/pixfmt.h>
#include <libavutil/frame.h>
}

namespace qm {
using Push=proto::StationPush;

DeviceFeed::DeviceFeed() = default;

DeviceFeed::~DeviceFeed()
{
    if (m_capture) m_capture->stop();
}

BandwidthProfile DeviceFeed::profile() const
{
    auto setting=BandwidthProfile::fromVideoBitrateKbps(m_target,m_screen,m_mode);
    if (m_screen && m_mode==BandwidthProfile::ScreenMode::Quality && !m_pixels.isEmpty())
        setting.preserveDetail(m_pixels.width(),m_pixels.height(),m_target);
    return setting;
}

bool DeviceFeed::start(const SourceSpec &camera,const SourceSpec &mic,int limit,int priority,const QCapturableWindow &window)
{
    m_screen=camera.kind==SourceKind::Screen;
    m_mode=BandwidthProfile::ScreenMode(qBound(0,priority,2));
    m_rate.reset(limit);
    m_target=m_rate.targetKbps();
    const auto initial=profile();
    m_capture=std::make_unique<CaptureSource>();
    if (!camera.location.isEmpty() || window.isValid()) {
        m_video=std::make_unique<VideoSender>();
        if (!m_video->configure(initial)) return false;
        connect(m_video.get(),&VideoSender::encoded,this,[this](const QByteArray &bytes,quint32 pts) {
            Q_EMIT packet(Push::VIDEO,bytes,pts);
        });
        connect(m_capture.get(),&CaptureSource::videoFrame,this,[this](const FrameRef &frame) {
            if (!frame) return;
            if (m_screen && m_mode==BandwidthProfile::ScreenMode::Quality) {
                const QSize size(frame->width,frame->height);
                if (size!=m_candidate) { m_candidate=size; m_samples=0; }
                if (size!=m_pixels && (m_pixels.isEmpty() || ++m_samples>=3)) {
                    m_pixels=size;
                    if (!m_video->configure(profile())) m_pixels={};
                    m_capture->setWindowFrameRate(profile().fps);
                }
            }
            m_video->submit(frame,m_screen);
            if (!m_busy && (!m_preview.isValid() || m_preview.elapsed()>8000)) preview(frame);
        });
    }
    if (!mic.location.isEmpty()) {
        m_audio=std::make_unique<Encoder>();
        if (!m_audio->open(initial.audioConfig())) return false;
        connect(m_capture.get(),&CaptureSource::audioFrame,this,[this](const FrameRef &frame) {
            if (!frame) return;
            for (const auto &p:m_audio->encodeAudio(frame.get())) {
                const QByteArray data(reinterpret_cast<const char *>(p->data),int(p->size));
                Q_EMIT packet(Push::AUDIO,data,quint32(p->duration>0 ? p->duration : m_audio->frameSize()));
            }
        });
    }
    connect(m_capture.get(),&CaptureSource::errorOccurred,this,&DeviceFeed::failed);
    connect(m_capture.get(),&CaptureSource::videoFailed,this,&DeviceFeed::failed);
    auto input=camera;
    if (m_screen && !input.location.isEmpty()) input.options["framerate"]=QString::number(initial.fps);
    if (!m_capture->open(input,mic) && !window.isValid()) return false;
    m_capture->setVideoEnabled(bool(m_video));
    m_capture->setAudioEnabled(bool(m_audio));
    m_capture->start();
    return !window.isValid() || m_capture->reopenWindow(window,initial.fps);
}

void DeviceFeed::preview(const FrameRef &frame)
{
    m_preview.restart();
    m_busy=true;
    auto *task=new QFutureWatcher<QByteArray>(this);
    connect(task,&QFutureWatcherBase::finished,this,[this,task] {
        task->deleteLater();
        m_busy=false;
        const auto jpeg=task->result();
        if (!jpeg.isEmpty() && jpeg.size()<=65536) Q_EMIT packet(Push::POSTER,jpeg,0);
    });
    task->setFuture(QtConcurrent::run([frame] {
        Scaler scale;
        scale.configure(320,180,AV_PIX_FMT_YUV420P,true);
        auto out=makeFrame();
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        if (scale.convert(frame.get(),out.get()) && buffer.open(QIODevice::WriteOnly))
            FrameConverter().toVideoFrame(out.get()).toImage().save(&buffer,"JPEG",70);
        return jpeg;
    }));
}

void DeviceFeed::requestKeyFrame()
{
    if (m_video) m_video->requestKeyFrame();
}

void DeviceFeed::feedback(const proto::ReceptionReport &report)
{
    m_rate.observe(report);
}

int DeviceFeed::target() const
{
    return m_video ? m_target : 0;
}

void DeviceFeed::update(int limit,bool highLoad,bool congested)
{
    if (!m_video) return;
    m_rate.setCeiling(limit);
    const int deviceLimit=m_video->updateLimit(highLoad);
    m_rate.setDeviceLimit(congested ? qMin(deviceLimit,qMax(150,m_target*2/3)) : deviceLimit);
    m_rate.tick();
    if (m_rate.last().keyFrame) requestKeyFrame();
    if (m_target==m_rate.targetKbps()) return;
    m_target=m_rate.targetKbps();
    const auto setting=profile();
    if (m_capture->capturingWindow()) m_capture->setWindowFrameRate(setting.fps);
    if (!m_video->configure(setting))
        Q_EMIT failed(tr("Cannot configure the video encoder."));
}
}
