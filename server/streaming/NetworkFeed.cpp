#include "NetworkFeed.h"

#include <QFileInfo>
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
    return spec.format + '|' + spec.location;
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
        const auto label = QString("#%1 · %2 · %3  %4").arg(s.index).arg(s.codecName, details, source.streamLabel(s.index));
        tracks.append(QVariantMap{{"index",s.index},{"video",video},{"label",label},
                                   {"supported",codec && avcodec_find_decoder(codec->codec_id) != nullptr}});
    }
    return {{"format",source.container()},{"tracks",tracks}};
}
}

SourceSpec NetworkFeed::source(const QString &location, const QString &format)
{
    const auto url = QUrl(location.trimmed());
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

QVariantMap NetworkFeed::probe(const SourceSpec &spec)
{
    if (spec.location.isEmpty())
        return {{"error",tr("Enter a network URL without credentials or choose a local .sdp file.")}};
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
    while (!isInterruptionRequested()) {
        if (m_source.open(m_spec)) {
            {
                QMutexLocker lock(&registryLock);
                descriptions.insert(key(m_spec), describe(m_source));
            }
            readStreams();
            m_source.close();
        }
        if (isInterruptionRequested()) break;
        Q_EMIT status(tr("Input interrupted. Reconnecting…"));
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
    for (const auto &s : streams) info.insert(s.index,s);
    auto packet = makePacket();
    QElapsedTimer clock;
    clock.start();
    qint64 origin = AV_NOPTS_VALUE;
    while (!isInterruptionRequested()) {
        const auto result = m_source.readPacket(packet.get());
        if (result == MediaResult::Again) { msleep(2); continue; }
        if (result != MediaResult::Ok) return;
        const int id = packet->stream_index;
        {
            QMutexLocker guard(&m_lock);
            if (!m_wanted.contains(id)) { decoders.remove(id); continue; }
        }
        const auto &s = info[id];
        const bool video = s.type == MediaType::Video;
        // Pace buffered HTTP/file-like inputs by decode time. Live reads already block.
        if (packet->dts != AV_NOPTS_VALUE && s.timeBaseDen > 0) {
            const auto stamp = av_rescale_q(packet->dts, {s.timeBaseNum,s.timeBaseDen}, {1,1000});
            if (origin == AV_NOPTS_VALUE || qAbs(stamp-origin-clock.elapsed()) > 1500)
                origin = stamp-clock.elapsed();
            while (!isInterruptionRequested() && stamp-origin > clock.elapsed()+3) msleep(3);
        }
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
            deliver(id,video,frameRef);
            frameRef = makeFrame();
        }
    }
}
} // namespace qm
