#include "PlaybackCache.h"
#include <QFutureWatcher>
#include <QMediaPlayer>
#include <QUrl>
#include <QtConcurrent>
#include <cstring>
#include <algorithm>
#include <QScopeGuard>
extern "C" {
#include <libavformat/avformat.h>
}

namespace qm {
namespace {
constexpr int blockSize=256*1024;
constexpr int maxBlocks=64; // 16 MiB per independent viewer
}

struct PlaybackCache::Source {
    AVIOContext *http=nullptr;
    std::atomic_bool stopped=false;
    ~Source() { avio_closep(&http); }
    qint64 open(const QUrl &url) {
        AVIOInterruptCB cb{[](void *s)->int { return static_cast<Source *>(s)->stopped.load(); },this};
        AVDictionary *opts=nullptr;
        av_dict_set(&opts,"rw_timeout","5000000",0);
        av_dict_set(&opts,"protocol_whitelist","http,https,tcp,tls",0);
        const int status=avio_open2(&http,url.toEncoded().constData(),AVIO_FLAG_READ,&cb,&opts);
        av_dict_free(&opts);
        if (status<0 || !http->seekable) return -1;
        return avio_size(http);
    }
};

PlaybackCache::PlaybackCache(QMediaPlayer *player) : QIODevice(player),m_source(std::make_shared<Source>())
{
    connect(player,&QMediaPlayer::durationChanged,this,[this,player](qint64 ms) {
        if (ms>0 && player->sourceDevice()==this && !m_checkedIndex) indexMovie();
    });
}
PlaybackCache::~PlaybackCache() { cancel(); }
void PlaybackCache::cancel() { m_source->stopped=true; }

void PlaybackCache::start(const QUrl &url)
{
    auto *job=new QFutureWatcher<qint64>(this);
    connect(job,&QFutureWatcherBase::finished,this,[this,job,url] {
        job->deleteLater();
        if (m_source->stopped) return;
        auto *player=static_cast<QMediaPlayer *>(parent());
        m_length=job->result();
        if (m_length>0 && open(QIODevice::ReadOnly|QIODevice::Unbuffered))
            player->setSourceDevice(this,url);
        else
            player->setSource(url);
        player->play();
    });
    job->setFuture(QtConcurrent::run([source=m_source,url]{ return source->open(url); }));
}

qint64 PlaybackCache::readData(char *data,qint64 bytes)
{
    const auto offset=pos();
    if (offset<0 || m_source->stopped) return -1;
    if (offset>=m_length || bytes<=0) return 0;
    const qint64 base=offset-offset%blockSize;
    QMutexLocker lock(&m_lock);
    auto found=m_cache.find(base);
    if (found==m_cache.end()) {
        // Only the demuxer's reader touches AVIO. Do not block UI range
        // snapshots on a slow network request.
        lock.unlock();
        auto *io=m_source->http;
        if (avio_tell(io)!=base && avio_seek(io,base,SEEK_SET)!=base) return -1;
        QByteArray block(qMin<qint64>(blockSize,m_length-base),Qt::Uninitialized);
        const auto n=avio_read(io,reinterpret_cast<unsigned char *>(block.data()),int(block.size()));
        if (n!=block.size()) return -1;
        lock.relock();
        if (m_cache.size()>=maxBlocks) {
            auto oldest=m_cache.begin();
            for (auto it=m_cache.begin();it!=m_cache.end();++it)
                if (it->used<oldest->used) oldest=it;
            m_cache.erase(oldest);
        }
        found=m_cache.insert(base,{std::move(block),0});
    }
    found->used=++m_tick;
    const qint64 n=qMin<qint64>(bytes,found->data.size()-(offset-base));
    memcpy(data,found->data.constData()+(offset-base),size_t(n));
    return n;
}

// MP4/MOV can have a highly variable bitrate, interleaved audio and a
// trailing index. Read its packet table from blocks Qt already fetched.
// An absent block must never cause another download or a UI-thread wait.
void PlaybackCache::indexMovie()
{
    m_checkedIndex=true;
    struct Snapshot {
        QMap<qint64,Block> blocks;
        qint64 length,offset=0;
        static int read(void *opaque,uint8_t *dst,int count) {
            auto &s=*static_cast<Snapshot *>(opaque);
            const qint64 base=s.offset-s.offset%blockSize;
            const auto it=s.blocks.constFind(base);
            if (it==s.blocks.cend()) return AVERROR_EOF;
            const auto n=qMin<qint64>(count,it->data.size()-(s.offset-base));
            if (n<=0) return AVERROR_EOF;
            memcpy(dst,it->data.constData()+(s.offset-base),size_t(n));
            s.offset+=n;
            return int(n);
        }
        static int64_t seek(void *opaque,int64_t offset,int mode) {
            auto &s=*static_cast<Snapshot *>(opaque);
            if (mode==AVSEEK_SIZE) return s.length;
            mode &= ~AVSEEK_FORCE;
            const qint64 base=mode==SEEK_SET ? 0 : mode==SEEK_CUR ? s.offset : mode==SEEK_END ? s.length : -1;
            if (base<0 || offset < -base || offset>s.length-base) return AVERROR(EINVAL);
            return s.offset=base+offset;
        }
    };
    QMutexLocker guard(&m_lock);
    if (m_cache.value(0).data.mid(4,4)!="ftyp") return;
    Snapshot snapshot{m_cache,m_length};
    guard.unlock();
    auto *task=new QFutureWatcher<Samples>(this);
    connect(task,&QFutureWatcherBase::finished,this,[this,task] {
        task->deleteLater();
        m_samples=task->result();
    });
    task->setFuture(QtConcurrent::run([snapshot]() mutable -> Samples {
        auto *buf=static_cast<uint8_t *>(av_malloc(32768));
        if (!buf) return {};
        auto *io=avio_alloc_context(buf,32768,0,&snapshot,Snapshot::read,nullptr,Snapshot::seek);
        if (!io) { av_free(buf); return {}; }
        auto *format=avformat_alloc_context();
        const auto cleanup=qScopeGuard([&] {
            avformat_close_input(&format);
            av_freep(&io->buffer);
            avio_context_free(&io);
        });
        if (!format) return {};
        format->pb=io;
        format->flags |= AVFMT_FLAG_CUSTOM_IO;
        format->io_open=[](AVFormatContext *,AVIOContext **,const char *,int,AVDictionary **) { return AVERROR(EACCES); };
        if (avformat_open_input(&format,nullptr,av_find_input_format("mov"),nullptr)<0) return {};
        for (unsigned i=0;i<format->nb_streams;++i) {
            auto *st=format->streams[i];
            if (st->codecpar->codec_type!=AVMEDIA_TYPE_VIDEO || st->duration<=0) continue;
            const int count=avformat_index_get_entries_count(st);
            if (count<2 || count>500000) continue;
            const double origin=double(avformat_index_get_entry(st,0)->timestamp);
            Samples samples;
            samples.reserve(count);
            for (int j=0;j<count;++j) {
                const auto *packet=avformat_index_get_entry(st,j);
                if (packet->pos<0 || packet->size<=0 || packet->pos>snapshot.length-packet->size ||
                    (!samples.isEmpty() && packet->pos<samples.last().end)) return {};
                const double start=(double(packet->timestamp)-origin)/st->duration;
                if (start<0 || start>=1 || (!samples.isEmpty() && start<samples.last().startTime)) return {};
                if (!samples.isEmpty()) samples.last().endTime=start;
                samples.append({packet->pos,packet->pos+packet->size,start,1.0});
            }
            return samples;
        }
        return {};
    }));
}

QVariantList PlaybackCache::ranges() const
{
    QMutexLocker lock(&m_lock);
    QVariantList result;
    qint64 first=-1,end=-1;
    const auto append=[&] {
        if (first<0 || end<=first) return;
        double start=double(first)/m_length,stop=double(end)/m_length;
        if (!m_samples.isEmpty()) {
            const auto a=std::lower_bound(m_samples.cbegin(),m_samples.cend(),first,
                [](const Sample &s,qint64 pos){ return s.position<pos; });
            const auto b=std::upper_bound(a,m_samples.cend(),end,
                [](qint64 pos,const Sample &s){ return pos<s.end; });
            if (a==b) return;
            start=a->startTime;
            stop=std::prev(b)->endTime;
        }
        if (stop>start) result.append(QVariantMap{{"start",start},{"length",stop-start}});
    };
    for (auto it=m_cache.cbegin();it!=m_cache.cend();++it) {
        if (first<0 || it.key()!=end) { append(); first=it.key(); }
        end=it.key()+it->data.size();
    }
    append();
    return result;
}
}
