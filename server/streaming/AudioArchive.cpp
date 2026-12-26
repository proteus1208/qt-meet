#include "AudioArchive.h"
#include "Sfu.h"
#include "rtc/RtpUtil.h"
#include "rtc/RtpPacketizer.h"
#include "media/Decoder.h"
#include <QDir>
#include <QDateTime>
#include <QTimer>
#include <QUuid>
#include <QUrl>
#include <QRegularExpression>
#include <QCryptographicHash>
#include <map>
extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/intreadwrite.h>
}
namespace qm {
namespace {
constexpr qint64 retention=30LL*24*3600000;
const QRegularExpression filename(R"(^(\d+)_(calls|meetings)_([a-f0-9]{16})_(\d+)_([a-f0-9-]{36})\.opus$)");

// Keep the sender's Opus packets intact. Each speaker is independently playable.
struct Track {
    AVFormatContext *mux=nullptr;
    QString path;
    qint64 started=0, pts=0, lastMeter=0;
    quint16 seq=0;
    quint32 clock=0;
    bool first=true;
    Decoder decoder;
    ~Track() {
        if (!mux) return;
        av_write_trailer(mux);
        avio_closep(&mux->pb);
        avformat_free_context(mux);
        if (!QFile::rename(path+".part",path)) qWarning()<<"Failed to finalize audio archive"<<path;
    }
    bool open(const QString &file,qint64 now) {
        started=now;
        path=file;
        AVFormatContext *ctx=nullptr;
        if (avformat_alloc_output_context2(&ctx,nullptr,"ogg",nullptr)<0 || !ctx) return false;
        const auto name=(file+".part").toUtf8();
        auto *stream=avformat_new_stream(ctx,nullptr);
        if (stream) {
            auto *p=stream->codecpar;
            p->codec_type=AVMEDIA_TYPE_AUDIO;
            p->codec_id=AV_CODEC_ID_OPUS;
            p->sample_rate=48000;
            av_channel_layout_default(&p->ch_layout,1);
            stream->time_base={1,48000};
            p->extradata=static_cast<uint8_t *>(av_mallocz(19+AV_INPUT_BUFFER_PADDING_SIZE));
            if (p->extradata) {
                p->extradata_size=19;
                memcpy(p->extradata,"OpusHead",8);
                p->extradata[8]=1;
                p->extradata[9]=1;
                AV_WL32(p->extradata+12,48000);
                if (avio_open(&ctx->pb,name.constData(),AVIO_FLAG_WRITE)>=0 && avformat_write_header(ctx,nullptr)>=0) {
                    mux=ctx;
                    return true;
                }
            }
        }
        if (ctx->pb) avio_closep(&ctx->pb);
        avformat_free_context(ctx);
        QFile::remove(file+".part");
        return false;
    }
    int append(const QByteArray &data,const RtpInfo &info,qint64 now,bool meter) {
        if (!first && qint16(info.sequence-seq)<=0) return 0;
        const int padding=(uchar(data.front())&32)?uchar(data.back()):0;
        const int n=data.size()-info.headerSize-padding;
        if (n<=0 || n>4096) return 0;
        auto pkt=makePacket();
        if (!pkt || av_new_packet(pkt.get(),n)<0) return 0;
        memcpy(pkt->data,data.constData()+info.headerSize,n);
        if (!first) pts+=qBound(1,int(info.timestamp-clock),48000);
        clock=info.timestamp;
        seq=info.sequence;
        first=false;
        pkt->pts=pkt->dts=pts;
        pkt->duration=960;
        int level=0;
        if (meter && now-lastMeter>=160) {
            lastMeter=now;
            if (!decoder.isOpen()) decoder.open(AudioCodec::Opus,48000,1);
            auto frame=makeFrame();
            if (decoder.send(pkt.get())==MediaResult::Ok && decoder.receive(frame.get())==MediaResult::Ok) {
                for (int i=0;i<frame->nb_samples;i+=4) {
                    const auto fmt=av_get_packed_sample_fmt(AVSampleFormat(frame->format));
                    if (fmt==AV_SAMPLE_FMT_FLT)
                        level=qMax(level,int(qAbs(reinterpret_cast<float*>(frame->data[0])[i])*100));
                    else if (fmt==AV_SAMPLE_FMT_S16)
                        level=qMax(level,qAbs(int(reinterpret_cast<qint16*>(frame->data[0])[i]))/328);
                }
            }
        }
        if (av_write_frame(mux,pkt.get())<0) return -1;
        return level;
    }
};
}
struct AudioArchive::State {
    std::map<std::pair<QString,quint64>,std::unique_ptr<Track>> tracks;
    qint64 retry=0;
};

AudioArchive::AudioArchive(const QString &folder,Sfu *sfu):m_worker(new QObject),m_state(new State)
{
    m_worker->moveToThread(&m_thread);
    connect(&m_thread,&QThread::finished,m_worker,&QObject::deleteLater);
    m_thread.start();
    QMetaObject::invokeMethod(m_worker,[this,folder] {
        QDir().mkpath(folder);
        expire(folder);
        auto *timer=new QTimer(m_worker);
        connect(timer,&QTimer::timeout,m_worker,[folder]{ expire(folder); });
        timer->start(3600000);
    });
    connect(sfu,&Sfu::auditClosed,m_worker,[this](const QString &room,quint64 uid) {
        auto &tracks=m_state->tracks;
        for (auto it=tracks.begin();it!=tracks.end();) {
            if (it->first.first==room && (!uid || it->first.second==uid)) it=tracks.erase(it);
            else ++it;
        }
    });
    connect(sfu,&Sfu::auditAudio,m_worker,[this,folder](const QString &room,quint64 uid,const QString &kind,const QByteArray &data) {
        RtpInfo info;
        if ((kind!="calls" && kind!="meetings") || !RtpUtil::parse(data,info) || info.isRtcp ||
            info.payloadType!=RtpPacketizer::OpusPayloadType) return;
        const auto now=QDateTime::currentMSecsSinceEpoch();
        auto &track=m_state->tracks[{room,uid}];
        if (!track || now-track->started>=1800000) {
            if (now<m_state->retry) return;
            const auto tag=QCryptographicHash::hash(room.toUtf8(),QCryptographicHash::Sha256).toHex().left(16);
            const auto path=folder+"/"+QString::number(now)+"_"+kind+"_"+tag+"_"+QString::number(uid)+"_"+QUuid::createUuid().toString(QUuid::WithoutBraces)+".opus";
            track=std::make_unique<Track>();
            if (!track->open(path,now)) {
                qWarning()<<"Cannot store audio archive"<<path;
                track.reset();
                m_state->retry=now+10000;
                return;
            }
        }
        const int peak=track->append(data,info,now,kind=="meetings");
        if (peak<0) {
            qWarning()<<"Audio archive write failed";
            track.reset();
            m_state->retry=now+10000;
        } else if (peak>=2) Q_EMIT speaking(room,qMin(12,peak));
    });
}

AudioArchive::~AudioArchive()
{
    QMetaObject::invokeMethod(m_worker,[this]{ m_state->tracks.clear(); },Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
}

void AudioArchive::expire(const QString &folder)
{
    const auto before=QDateTime::currentMSecsSinceEpoch()-retention;
    for (const auto &info:QDir(folder).entryInfoList({"*.opus","*.opus.part"},QDir::Files|QDir::NoSymLinks)) {
        auto base=info.fileName();
        if (base.endsWith(".part")) base.chop(5);
        const auto match=filename.match(base);
        if (match.hasMatch() && match.captured(1).toLongLong()<before && !QFile::remove(info.absoluteFilePath()))
            qWarning()<<"Could not remove expired audio"<<base;
    }
}

QVariantList AudioArchive::recordings(const QString &folder)
{
    QVariantList rows;
    const auto before=QDateTime::currentMSecsSinceEpoch()-retention;
    for (const auto &info:QDir(folder).entryInfoList({"*.opus"},QDir::Files|QDir::NoSymLinks,QDir::Name|QDir::Reversed)) {
        const auto m=filename.match(info.fileName());
        if (!m.hasMatch() || m.captured(1).toLongLong()<before) continue;
        rows.append(QVariantMap{{"date",m.captured(1).toLongLong()},{"kind",m.captured(2)},{"room",m.captured(3)},
            {"user",m.captured(4)},{"url",QUrl::fromLocalFile(info.absoluteFilePath())},{"bytes",info.size()}});
    }
    return rows;
}
}
