#include "NetworkFeed.h"
#include <QRandomGenerator>
#include <algorithm>

#include <QFileInfo>
#include <QJsonDocument>
#include <QUrl>
#include <QElapsedTimer>
#include "media/Decoder.h"
extern "C" {
#include <libavcodec/avcodec.h>
}

namespace qm {
namespace {
QMutex registryLock;
QHash<QString, QVariantMap> descriptions;
QHash<QString, std::weak_ptr<NetworkFeed>> registry;

QString key(const SourceSpec &spec)
{
    return QString::number(int(spec.kind)) + "|" + spec.format + '|' + spec.location
        + '|' + spec.options.value("qt_playlist") + '|' + spec.options.value("qt_shuffle");
}

// FFmpeg can assign different indices after reconnecting mid-broadcast.
// Keep MPEG-TS PIDs separate from legacy stream index selections.
int trackKey(const MediaSource &source, int index)
{
    const int pid = source.streamPid(index);
    return pid < 0 ? index : 0x10000 + pid;
}

QVariantMap describe(MediaSource &source)
{
    QVariantList tracks;
    for (const auto &s : source.streams()) {
        if (s.type == MediaType::Other) continue;
        const auto *codec = source.codecParameters(s.index);
        const bool video = s.type == MediaType::Video;
        const auto details = video ? QString("%1×%2 · %3 fps").arg(s.width).arg(s.height).arg(s.fps, 0, 'f', 1)
                                   : QString("%1 Hz · %2 ch").arg(s.sampleRate).arg(s.channels);
        const auto metadata = source.streamLabel(s.index);
        const auto label = QString("#%1 · %2%3 · %4").arg(s.index)
            .arg(metadata.isEmpty() ? QString() : metadata + " · ",s.codecName,details);
        tracks.append(QVariantMap{{"index",trackKey(source,s.index)},{"video",video},{"label",label},
                                   {"supported",codec && avcodec_find_decoder(codec->codec_id) != nullptr}});
    }
    // Programs may share audio PIDs. Resolve all memberships, never guess
    // pairs from adjacent stream numbers in a multiplex.
    QVariantList programs;
    for (const auto &value : source.programs()) {
        const auto program = value.toMap();
        QVariantList videos, audios;
        for (const auto &idx : program["indices"].toList()) {
            const int id = trackKey(source,idx.toInt());
            for (const auto &t : tracks) {
                const auto row = t.toMap();
                if (row["index"].toInt() == id && row["supported"].toBool())
                    (row["video"].toBool() ? videos : audios).append(id);
            }
        }
        if (!videos.isEmpty() || !audios.isEmpty())
            programs.append(QVariantMap{{"name",program["name"]},{"id",program["id"]},
                                        {"videos",videos},{"audios",audios}});
    }
    return {{"format",source.container()},{"tracks",tracks},{"programs",programs}};
}
}

SourceSpec NetworkFeed::source(const QString &location, const QString &format)
{
    const auto url = QUrl(location.trimmed());
    if (format=="file") {
        const QFileInfo file(url.isLocalFile() ? url.toLocalFile() : location.trimmed());
        static const QStringList types{"mp4","mov","mkv","webm","m4v","avi","ts","m2ts","mpg","mpeg","flv","wmv"};
        if (!file.isAbsolute() || !types.contains(file.suffix().toLower()) || !file.isFile() || !file.isReadable()) return {};
        SourceSpec local;
        local.kind=SourceKind::File;
        local.location=file.canonicalFilePath();
        local.options={{"protocol_whitelist","file"},{"format_whitelist","mov,matroska,webm,avi,mpegts,mpeg,flv,asf"}};
        return local;
    }
    static const QStringList allowed{"udp","rtp","tcp","rtsp","rtmp","rtmps","http","https"};
    static const QStringList formats{"","sdp","mpegts","mov","flv","hls"};
    if (!formats.contains(format)) return {};
    SourceSpec s;
    s.kind = SourceKind::Url;
    s.format = format;
    s.location = location.trimmed();
    QString protocols = "udp,rtp,tcp,tls,http,https,rtmp,rtmps,crypto";
    if (format == "sdp" && (url.isLocalFile() || QFileInfo(s.location).isAbsolute())) {
        if (url.isLocalFile()) s.location = url.toLocalFile();
        if (!s.location.endsWith(".sdp", Qt::CaseInsensitive) || !QFileInfo(s.location).isFile()) return {};
        protocols = "file,rtp,udp,tcp";
    } else if (!url.isValid() || !allowed.contains(url.scheme()) || !url.userInfo().isEmpty()
               || (url.host().isEmpty() && url.scheme() != "udp")) {
        return {};
    }
    s.options = {{"protocol_whitelist",protocols},{"rw_timeout","6000000"},
                 {"probesize","16777216"},{"analyzeduration","6000000"}};
    if (url.scheme() == "udp") {
        s.options["fifo_size"] = "65536";
        s.options["overrun_nonfatal"] = "1";
        s.options["reuse"] = "1";
    }
    return s;
}

QVariantList NetworkFeed::audioTracks(const SourceSpec &spec)
{
    if (spec.location.isEmpty()) return {};
    auto tracks = QJsonDocument::fromJson(spec.options.value("qt_audio").toUtf8()).toVariant().toList();
    if (tracks.isEmpty())
        tracks.append(QVariantMap{{"index", spec.options.value("qt_stream","-1").toInt()},
                                  {"label", spec.displayName}});
    return tracks;
}

QVariantMap NetworkFeed::probe(const SourceSpec &spec)
{
    if (spec.location.isEmpty())
        return {{"error",tr("Choose a readable video or SDP file, or enter a network URL without credentials.")}};
    {
        QMutexLocker lock(&registryLock);
        // Do not bind another socket while the live reader owns this feed.
        if (!registry.value(key(spec)).expired()) {
            if (descriptions.contains(key(spec))) return descriptions.value(key(spec));
            return {{"error",tr("The live input is connecting. Try again shortly.")}};
        }
    }
    MediaSource input;
    input.setTimeout(10000);
    if (!input.open(spec))
        return {{"error",tr("No readable stream. %1. Check the address, format and initialization data.").arg(input.lastError())}};
    return describe(input);
}

std::shared_ptr<NetworkFeed> NetworkFeed::acquire(const SourceSpec &spec)
{
    QMutexLocker lock(&registryLock);
    for (auto it = registry.begin(); it != registry.end(); ) {
        if (it.value().expired()) it = registry.erase(it);
        else ++it;
    }
    auto &slot = registry[key(spec)];
    auto feed = slot.lock();
    if (!feed) {
        feed.reset(new NetworkFeed(spec));
        slot = feed;
    }
    return feed;
}

NetworkFeed::NetworkFeed(const SourceSpec &spec) : m_spec(spec)
{
    m_spec.options.remove("qt_stream");
    m_spec.options.remove("qt_audio");
    m_source.setTimeout(9000);
}

NetworkFeed::~NetworkFeed()
{
    requestInterruption();
    m_source.interrupt();
    wait();
    QMutexLocker lock(&registryLock);
    descriptions.remove(key(m_spec));
}

void NetworkFeed::select(int index, bool add)
{
    if (index < 0) return;
    QMutexLocker lock(&m_lock);
    if (add) ++m_wanted[index];
    else if (--m_wanted[index] <= 0) m_wanted.remove(index);
}

void NetworkFeed::run()
{
    auto list=QJsonDocument::fromJson(m_spec.options.value("qt_playlist").toUtf8()).toVariant().toStringList();
    const bool playlist=m_spec.kind==SourceKind::File && list.size()>1;
    const bool shuffle=m_spec.options.value("qt_shuffle")=="1";
    int cursor=0;
    // Keep the first video's stream keys stable across files and codecs.
    if (playlist && shuffle) std::shuffle(list.begin()+1,list.end(),*QRandomGenerator::global());
    while (!isInterruptionRequested()) {
        const auto spec=playlist ? source(list.at(cursor),"file") : m_spec;
        m_advanced=false;
        if (!spec.location.isEmpty() && m_source.open(spec)) {
            {
                QMutexLocker lock(&registryLock);
                descriptions.insert(key(m_spec), describe(m_source));
            }
            readStreams();
            m_source.close();
        }
        if (isInterruptionRequested()) break;
        if (playlist) {
            if (++cursor>=list.size()) {
                cursor=0;
                if (shuffle) {
                    const auto previous=list.last();
                    std::shuffle(list.begin(),list.end(),*QRandomGenerator::global());
                    if (previous==list.first()) list.swapItemsAt(0,1);
                }
            }
            if (m_advanced) continue;
            Q_EMIT status(tr("Skipping an unavailable playlist file…"));
        } else Q_EMIT status(tr("Input interrupted. Reconnecting…"));
        for (int i = 0; i < 20 && !isInterruptionRequested(); ++i) msleep(100);
    }
}

void NetworkFeed::deliver(int index, bool video, const FrameRef &frameRef)
{
    QMutexLocker lock(&m_lock);
    if (m_pending.value(index) >= (video ? 1 : 16)) return;
    ++m_pending[index];
    QMetaObject::invokeMethod(this, [this,index,frameRef] {
        {
            QMutexLocker guard(&m_lock);
            --m_pending[index];
        }
        Q_EMIT frame(index,frameRef);
    }, Qt::QueuedConnection);
}

void NetworkFeed::readStreams()
{
    QHash<int, std::shared_ptr<Decoder>> decoders;
    const auto streams = m_source.streams();
    QHash<int, StreamInfo> info;
    QHash<int, int> keys;
    const bool playlist=m_spec.options.contains("qt_playlist");
    const bool initial=m_videoKeys.isEmpty() && m_audioKeys.isEmpty();
    int vi=0,ai=0;
    for (const auto &s : streams) {
        if (s.type==MediaType::Other) continue;
        auto &mapped=s.type==MediaType::Video ? m_videoKeys : m_audioKeys;
        const int nth=s.type==MediaType::Video ? vi++ : ai++;
        const int key=trackKey(m_source,s.index);
        if (initial) mapped.append(key);
        if (playlist && nth>=mapped.size()) continue;
        info.insert(s.index,s);
        keys.insert(s.index,playlist ? mapped.at(nth) : key);
    }
    auto packet = makePacket();
    QElapsedTimer clock;
    clock.start();
    qint64 origin = AV_NOPTS_VALUE;
    bool hasPackets=false;
    while (!isInterruptionRequested()) {
        const auto result = m_source.readPacket(packet.get());
        if (result == MediaResult::Again) { msleep(2); continue; }
        if (result==MediaResult::Eof && m_spec.kind==SourceKind::File && hasPackets) {
            // Keep publisher, RTP timestamps and subscriptions alive across loops.
            // Drain delayed B-frames before rewinding the shared demuxer.
            for (auto it=decoders.begin();it!=decoders.end();++it) {
                auto &decoder=*it.value();
                if (!decoder.isOpen()) continue;
                const int id=it.key();
                const int track=keys.value(id);
                const bool video=info.value(id).type==MediaType::Video;
                decoder.send(nullptr);
                auto frame=makeFrame();
                while (frame && decoder.receive(frame.get())==MediaResult::Ok) {
                    bool native,legacy;
                    {
                        QMutexLocker lock(&m_lock);
                        native=m_wanted.contains(track);
                        legacy=!playlist && track!=id && m_wanted.contains(id);
                    }
                    if (native) deliver(track,video,frame);
                    if (legacy) deliver(id,video,frame);
                    frame=makeFrame();
                }
                decoder.flush();
            }
            const auto remaining=m_source.durationUs()/1000-clock.elapsed();
            if (remaining>0 && remaining<1500)
                for (int ms=0;ms<remaining && !isInterruptionRequested();ms+=4) msleep(4);
            if (playlist) { m_advanced=true; return; }
            if (isInterruptionRequested() || !m_source.seek(0)) return;
            if (clock.elapsed()<10) msleep(10);
            clock.restart();
            origin=AV_NOPTS_VALUE;
            hasPackets=false;
            continue;
        }
        if (result != MediaResult::Ok) return;
        hasPackets=true;
        const int id = packet->stream_index;
        if (!info.contains(id)) continue;
        const auto &s = info[id];
        const bool video = s.type == MediaType::Video;
        // Pace buffered HTTP/file-like inputs by decode time. Live reads already block.
        if (packet->dts != AV_NOPTS_VALUE && s.timeBaseDen > 0) {
            const auto stamp = av_rescale_q(packet->dts, {s.timeBaseNum,s.timeBaseDen}, {1,1000});
            if (origin == AV_NOPTS_VALUE || qAbs(stamp-origin-clock.elapsed()) > 1500)
                origin = stamp-clock.elapsed();
            while (!isInterruptionRequested() && stamp-origin > clock.elapsed()+3) msleep(3);
        }
        const int track = keys.value(id);
        bool byIndex, byTrack;
        {
            QMutexLocker guard(&m_lock);
            byTrack = m_wanted.contains(track);
            byIndex = !playlist && track != id && m_wanted.contains(id);
        }
        if (!byTrack && !byIndex) { decoders.remove(id); continue; }
        auto &decoder = decoders[id];
        if (!decoder) {
            decoder = std::make_shared<Decoder>();
            const auto *par = m_source.codecParameters(id);
            if (!par || !decoder->open(par, video ? HwPolicy::Auto : HwPolicy::SoftwareOnly))
                Q_EMIT status(tr("Cannot decode track %1").arg(id));
        }
        if (!decoder->isOpen() || decoder->send(packet.get()) != MediaResult::Ok) continue;
        auto frameRef = makeFrame();
        while (frameRef && decoder->receive(frameRef.get()) == MediaResult::Ok) {
            if (byTrack) deliver(track,video,frameRef);
            if (byIndex) deliver(id,video,frameRef);
            frameRef = makeFrame();
        }
    }
}
} // namespace qm
