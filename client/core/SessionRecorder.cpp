#include "SessionRecorder.h"
#include "media/Encoder.h"
#include "media/Resampler.h"
#include "media/Scaler.h"
#include <QDateTime>
#include <QDir>
#include <QImage>
#include <QFile>
#include <QMutex>
#include <QQueue>
#include <QQuickItemGrabResult>
#include <QStandardPaths>
#include <QThread>
#include <QUuid>
#include <QWaitCondition>
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
}

namespace qm {
namespace {
struct Sample {
    qint64 ms=0;
    quint64 source=0;
    FrameRef pcm;
    QImage image;
    QSize size;
    QByteArray bytes;
    quint32 rtp=0;
    bool video=false, key=false;
};

struct TrackClock {
    qint64 first=-1, last=-1;
    quint32 base=0;
    qint64 stamp(quint32 rtp, int ticks, qint64 now) {
        // Separate RTP clocks. Use elapsed time to recover from a track
        // switch, timestamp reset or wrap without carrying jitter into A/V.
        qint64 value=first+qint32(rtp-base)/ticks;
        if (first<0 || qAbs(value-now)>600) {
            base=rtp;
            first=value=now;
        }
        return last=qMax(last+1,value);
    }
};

// Store the keyframe's parameter sets as Matroska codec private data.
QByteArray parameterSets(const QByteArray &bytes)
{
    static const QByteArray marker=QByteArray::fromHex("000001");
    QByteArray extra;
    int offset=bytes.indexOf(marker);
    while (offset>=0 && offset+3<bytes.size()) {
        const int next=bytes.indexOf(marker,offset+3);
        const int type=uchar(bytes[offset+3]) & 31;
        if (type==7 || type==8) {
            int end=next<0 ? bytes.size() : next;
            while (end>offset+4 && !bytes[end-1]) --end;
            extra.append('\0');
            extra.append(bytes.constData()+offset,end-offset);
        }
        offset=next;
    }
    return extra;
}

bool setExtra(AVCodecParameters *p,const QByteArray &bytes)
{
    p->extradata=static_cast<uint8_t *>(av_mallocz(bytes.size()+AV_INPUT_BUFFER_PADDING_SIZE));
    if (!p->extradata) return false;
    memcpy(p->extradata,bytes.constData(),bytes.size());
    p->extradata_size=int(bytes.size());
    return true;
}

class Writer
{
public:
    Writer(bool live,bool video,bool audio,const QString &path)
        : stream(live), wantVideo(video), wantAudio(audio), file(path.toUtf8()) {}
    ~Writer() {
        if (mux) {
            avio_closep(&mux->pb);
            avformat_free_context(mux);
        }
    }
    bool append(const Sample &s) {
        if (stream) {
            if ((s.video && !wantVideo) || (!s.video && !wantAudio)) return true;
            if (!mux) {
                // Never start a recording on a dependent P frame.
                if (wantVideo && (!s.video || !s.key)) return true;
                if (!open(s.bytes,s.size)) return false;
                origin=s.ms;
            }
            auto &clock=s.video ? videoTime : audioTime;
            const auto time=clock.stamp(s.rtp,s.video ? 90 : 48,s.ms-origin);
            return packet(s.video,s.bytes,time,s.key);
        }
        if (s.pcm) {
            auto &voice=inputs[s.source];
            if (!voice) {
                voice=std::make_shared<Input>();
                voice->converter.configure(48000,1,AV_SAMPLE_FMT_S16);
            }
            QByteArray samples;
            if (voice->converter.convert(s.pcm.get(),samples)) {
                voice->buffer.append(samples);
                if (voice->buffer.size()>19200) voice->buffer=voice->buffer.right(19200);
            }
            // Keep sound running while the window is obscured or rendering
            // slowly. Leave room for other participants in this audio block.
            return !mux || mixUntil(s.ms-origin-100);
        }
        if (s.image.isNull()) return false;
        if (!videoEncoder.isOpen()) {
            EncoderConfig c;
            c.width=s.image.width() & ~1;
            c.height=s.image.height() & ~1;
            c.fps=15;
            c.gopFrames=30;
            c.bitrate=2400000;
            if (!videoEncoder.open(c)) return false;
            scaler.configure(c.width,c.height,videoEncoder.pixelFormat());
            EncoderConfig audio;
            audio.type=MediaType::Audio;
            audio.bitrate=64000;
            if (!audioEncoder.open(audio)) return false;
            origin=s.ms;
        }
        const QImage pixels=s.image.convertToFormat(QImage::Format_RGB32);
        AVFrame rgb{};
        rgb.width=pixels.width();
        rgb.height=pixels.height();
        rgb.format=AV_PIX_FMT_BGRA;
        rgb.data[0]=const_cast<uchar *>(pixels.constBits());
        rgb.linesize[0]=int(pixels.bytesPerLine());
        auto frame=makeFrame();
        if (!frame || !scaler.convert(&rgb,frame.get())) return false;
        frame->pts=nextFrame++;
        frameTimes.enqueue(s.ms-origin);
        if (videoEncoder.send(frame.get())!=MediaResult::Ok || !flushVideo()) return false;
        return !mux || mixUntil(s.ms-origin);
    }
    bool finish(qint64 ms) {
        if (!stream && videoEncoder.isOpen()) {
            if (videoEncoder.send(nullptr)!=MediaResult::Ok || !flushVideo() || !mux || !mixUntil(ms-origin))
                return false;
            if (audioEncoder.send(nullptr)!=MediaResult::Ok) return false;
            auto p=makePacket();
            while (p && audioEncoder.receive(p.get())==MediaResult::Ok)
                if (!audioPacket(p.get())) return false;
        }
        if (!mux || !started || !packets) return false;
        const int status=av_write_trailer(mux);
        const int error=mux->pb->error;
        return avio_closep(&mux->pb)>=0 && status>=0 && error>=0;
    }
private:
    bool open(const QByteArray &first,QSize size) {
        if (avformat_alloc_output_context2(&mux,nullptr,"matroska",file.constData())<0 || !mux) return false;
        mux->max_interleave_delta=500000;
        if (wantVideo) {
            auto *v=avformat_new_stream(mux,nullptr);
            if (!v) return false;
            auto *p=v->codecpar;
            p->codec_type=AVMEDIA_TYPE_VIDEO;
            p->codec_id=AV_CODEC_ID_H264;
            const auto extra=parameterSets(first);
            if (extra.isEmpty() || !setExtra(p,extra)) return false;
            if (!size.isValid()) {
                // The first frame may arrive before the playback decoder
                // publishes its size. Read only the H.264 headers.
                auto *parser=av_parser_init(AV_CODEC_ID_H264);
                auto *ctx=avcodec_alloc_context3(nullptr);
                if (parser && ctx) {
                    parser->flags|=PARSER_FLAG_COMPLETE_FRAMES;
                    auto padded=first+QByteArray(AV_INPUT_BUFFER_PADDING_SIZE,0);
                    uint8_t *out=nullptr;
                    int length=0;
                    av_parser_parse2(parser,ctx,&out,&length,reinterpret_cast<uint8_t *>(padded.data()),
                                     int(first.size()),0,0,0);
                    size=QSize(parser->width,parser->height);
                }
                if (parser) av_parser_close(parser);
                avcodec_free_context(&ctx);
            }
            if (size.isEmpty()) return false;
            p->width=size.width(); p->height=size.height();
            v->time_base={1,1000};
        }
        if (wantAudio) {
            auto *a=avformat_new_stream(mux,nullptr);
            if (!a) return false;
            a->time_base={1,1000};
            auto *p=a->codecpar;
            p->codec_type=AVMEDIA_TYPE_AUDIO;
            p->codec_id=AV_CODEC_ID_OPUS;
            p->sample_rate=48000;
            av_channel_layout_default(&p->ch_layout,1);
            if (!setExtra(p,QByteArray::fromHex("4f707573486561640101000080bb0000000000"))) return false;
        }
        if (avio_open(&mux->pb,file.constData(),AVIO_FLAG_WRITE)<0 || avformat_write_header(mux,nullptr)<0) return false;
        started=true;
        return true;
    }
    bool packet(bool video,const QByteArray &bytes,qint64 ms,bool key) {
        auto p=makePacket();
        if (!p || av_new_packet(p.get(),int(bytes.size()))<0) return false;
        memcpy(p->data,bytes.constData(),bytes.size());
        p->stream_index=video || !wantVideo ? 0 : 1;
        p->pts=p->dts=av_rescale_q(ms,{1,1000},mux->streams[p->stream_index]->time_base);
        if (!video || key) p->flags|=AV_PKT_FLAG_KEY;
        ++packets;
        return av_interleaved_write_frame(mux,p.get())>=0 && mux->pb->error>=0;
    }
    bool flushVideo() {
        auto p=makePacket();
        if (!p) return false;
        while (true) {
            auto result=videoEncoder.receive(p.get());
            if (result==MediaResult::Again || result==MediaResult::Eof) return true;
            if (result!=MediaResult::Ok || frameTimes.isEmpty()) return false;
            const auto bytes=QByteArray::fromRawData(reinterpret_cast<char *>(p->data),p->size);
            const auto &cfg=videoEncoder.config();
            if (!mux && !open(bytes,{cfg.width,cfg.height})) return false;
            if (!packet(true,bytes,frameTimes.dequeue(),p->flags & AV_PKT_FLAG_KEY)) return false;
        }
    }
    bool audioPacket(const AVPacket *p) {
        const auto data=QByteArray::fromRawData(reinterpret_cast<const char *>(p->data),p->size);
        const auto when=audioSamples/48;
        audioSamples+=p->duration>0 ? p->duration : audioEncoder.frameSize();
        return packet(false,data,when,true);
    }
    bool mixUntil(qint64 ms) {
        // Feed 20 ms samples, including silence. Network bursts and camera
        // stalls cannot speed up the mixed soundtrack.
        if (ms-mixed>1000) { mixed=ms-200; audioSamples=mixed*48; }
        while (mixed+20<=ms) {
            int sum[960]{};
            for (auto &voice : inputs) {
                const int n=qMin(960,int(voice->buffer.size()/2));
                auto *src=reinterpret_cast<const qint16 *>(voice->buffer.constData());
                for (int i=0;i<n;i++) sum[i]+=src[i];
                voice->buffer.remove(0,n*2);
            }
            auto frame=makeFrame();
            if (!frame) return false;
            frame->format=AV_SAMPLE_FMT_S16;
            frame->sample_rate=48000;
            frame->nb_samples=960;
            av_channel_layout_default(&frame->ch_layout,1);
            if (av_frame_get_buffer(frame.get(),0)<0) return false;
            auto *samples=reinterpret_cast<qint16 *>(frame->data[0]);
            for (int i=0;i<960;i++) samples[i]=qBound(-32768,sum[i],32767);
            for (const auto &encoded : audioEncoder.encodeAudio(frame.get()))
                if (!audioPacket(encoded.get())) return false;
            mixed+=20;
        }
        return true;
    }
    struct Input { Resampler converter; QByteArray buffer; };
    QHash<quint64,std::shared_ptr<Input>> inputs;
    AVFormatContext *mux=nullptr;
    bool stream,wantVideo,wantAudio,started=false;
    QByteArray file;
    int packets=0;
    qint64 origin=0,mixed=0,audioSamples=0,nextFrame=0;
    TrackClock audioTime,videoTime;
    QQueue<qint64> frameTimes;
    Encoder videoEncoder,audioEncoder;
    Scaler scaler;
};
}

class SessionRecorder::Job final : public QThread {
public:
    QString path,error;
    bool live=false,video=false,audio=false;
    QMutex lock;
    QWaitCondition ready;
    QQueue<Sample> inputs;
    bool done=false;
    qint64 duration=0;
    int images=0;
    qsizetype queued=0;

    bool stageReady() {
        QMutexLocker guard(&lock);
        return !done && images<2;
    }
    void add(Sample s) {
        QMutexLocker guard(&lock);
        if (done) return;
        if (!s.image.isNull() && images>=2) return; // discard stale stage grabs, never block rendering
        if (inputs.size()>=1024 || queued+s.bytes.size()>24*1024*1024) {
            error=tr("The recording disk could not keep up.");
            done=true;
        } else {
            if (!s.image.isNull()) ++images;
            queued+=s.bytes.size();
            inputs.enqueue(std::move(s));
        }
        ready.wakeOne();
    }
    void finish(qint64 ms) {
        QMutexLocker guard(&lock);
        if (done) return;
        duration=ms;
        done=true;
        ready.wakeOne();
    }
    void run() override {
        const QString partial=path+".part";
        bool ok=true;
        {
            Writer writer(live,video,audio,partial);
            for (;;) {
                Sample sample;
                {
                    QMutexLocker guard(&lock);
                    while (!done && inputs.isEmpty()) ready.wait(&lock);
                    if (inputs.isEmpty()) break;
                    sample=inputs.dequeue();
                    if (!sample.image.isNull()) --images;
                    queued-=sample.bytes.size();
                }
                if (!writer.append(sample)) {
                    QMutexLocker guard(&lock);
                    done=true;
                    ok=false;
                    break;
                }
            }
            ok=ok && writer.finish(duration);
        }
        if (!ok) {
            QFile::remove(partial);
            if (error.isEmpty()) error=tr("Could not save the recording. Check for a live signal, available codecs and free disk space.");
        } else if (!QFile::rename(partial,path)) {
            error=tr("The recording could not be renamed. The completed file is at %1").arg(partial);
        } else if (!error.isEmpty()) {
            error+=tr(" Saved the available part at %1").arg(path);
        }
    }
};

SessionRecorder::SessionRecorder(QObject *parent) : QObject(parent)
{
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.setInterval(67);
    connect(&m_timer,&QTimer::timeout,this,&SessionRecorder::grab);
}

SessionRecorder::~SessionRecorder()
{
    // Do not publish state changes into a controller being destroyed.
    if (m_job) {
        m_job->finish(m_clock.elapsed());
        m_job->wait();
        delete m_job;
    }
}

bool SessionRecorder::start(QQuickItem *stage,const QString &kind,bool video,bool audio,const QString &directory)
{
    if (m_job || (!video && !audio)) return false;
    const auto root=directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) : directory;
    if (root.isEmpty() || !QDir(root).mkpath("QtMeet")) {
        Q_EMIT failed(tr("Cannot create the recording folder in Videos."));
        return false;
    }
    auto *job=new Job;
    m_job=job;
    job->live=!stage;
    job->video=video;
    job->audio=audio;
    job->path=QDir(root).filePath("QtMeet/"+kind+"-"+QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss-zzz")
                            +"-"+QUuid::createUuid().toString(QUuid::Id128).left(8)+".mkv");
    connect(job,&QThread::finished,this,[this,job] {
        if (m_active) stop();
        m_job=nullptr;
        job->wait();
        if (job->error.isEmpty()) Q_EMIT saved(job->path);
        else Q_EMIT failed(job->error);
        delete job;
        Q_EMIT changed();
    },Qt::QueuedConnection);
    m_active=true;
    m_stage=stage;
    m_clock.start();
    job->start();
    if (stage) { m_timer.start(); grab(); }
    Q_EMIT changed();
    return true;
}

void SessionRecorder::stop()
{
    if (!m_active) return;
    m_active=false;
    m_timer.stop();
    m_grab.reset();
    m_stage.clear();
    m_job->finish(m_clock.elapsed());
    Q_EMIT changed();
}

void SessionRecorder::grab()
{
    if (!m_stage || !m_stage->window()) { stop(); return; }
    if (m_grab || !m_job->stageReady() || m_stage->width()<2 || m_stage->height()<2) return;
    QSize size=m_stage->size().toSize();
    if (size.width()>1280 || size.height()>720) size.scale(1280,720,Qt::KeepAspectRatio);
    m_grab=m_stage->grabToImage(size);
    if (!m_grab) { stop(); return; }
    connect(m_grab.data(),&QQuickItemGrabResult::ready,this,[this] {
        if (!m_active || !m_grab) return;
        Sample s;
        s.ms=m_clock.elapsed();
        s.image=m_grab->image();
        m_grab.reset();
        m_job->add(std::move(s));
    });
}

void SessionRecorder::receive(bool video,const QByteArray &data,quint32 rtp,bool key,QSize size)
{
    if (!stream()) return;
    Sample s;
    s.ms=m_clock.elapsed();
    s.video=video;
    s.bytes=data;
    s.rtp=rtp;
    s.key=key;
    s.size=size;
    m_job->add(std::move(s));
}

void SessionRecorder::mix(quint64 source,const AVFrame *frame)
{
    if (!m_active || !m_stage || !frame) return;
    Sample s;
    s.ms=m_clock.elapsed();
    s.source=source;
    s.pcm=cloneFrame(frame);
    if (s.pcm) m_job->add(std::move(s));
}
} // namespace qm
