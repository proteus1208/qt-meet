#include "VideoSender.h"

#include "Encoder.h"
#include "H264Headers.h"
#include "HwDetector.h"
#include "Scaler.h"
#include <utility>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
}

namespace qm {

struct VideoSender::Worker : QObject
{
    std::unique_ptr<Encoder> encoder;
    Scaler scaler;
    H264Headers headers;
    qint64 pts = 0;
    FrameRef lastScreen;
    qint64 lastRefresh = 0;
    qint64 lastScreenKey = 0;
    bool unchanged(const FrameRef &src, qint64 now)
    {
        // GDI and X11 deliver packed RGB. Compare visible rows, ignoring stride
        // padding. Never sample just a few pixels: a single caret can change.
        const auto format = src->format;
        if (format != AV_PIX_FMT_BGRA && format != AV_PIX_FMT_BGR0 &&
            format != AV_PIX_FMT_RGB0 && format != AV_PIX_FMT_RGBA) return false;
        const auto *old = lastScreen.get();
        if (!old || now - lastRefresh >= 1000000 || old->width != src->width
            || old->height != src->height || old->format != format) return false;
        for (int y = 0; y < src->height; ++y) {
            if (std::memcmp(old->data[0] + y * old->linesize[0], src->data[0] + y * src->linesize[0],
                            size_t(src->width) * 4)) return false;
        }
        return true;
    }

    QList<QByteArray> encode(const FrameRef &src, bool keyFrame)
    {
        const auto &cfg = encoder->config();
        FrameRef frame;
        if (src->width == cfg.width && src->height == cfg.height && src->format == encoder->pixelFormat()) {
            frame = cloneFrame(src.get());
        } else {
            frame = makeFrame();
            if (!frame || !scaler.convert(src.get(), frame.get()))
                return {};
        }
        if (!frame)
            return {};
        frame->pts = pts++;
        frame->pict_type = AV_PICTURE_TYPE_NONE;
        if (keyFrame)
            encoder->requestKeyFrame();
        if (encoder->send(frame.get()) != MediaResult::Ok)
            return {};

        QList<QByteArray> output;
        auto packet = makePacket();
        while (packet && encoder->receive(packet.get()) == MediaResult::Ok) {
            QByteArray unit(reinterpret_cast<const char *>(packet->data), packet->size);
            headers.prepare(unit);
            output.append(std::move(unit));
        }
        return output;
    }
};

VideoSender::VideoSender() : m_worker(new Worker)
{
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
    m_clock.start();
}

VideoSender::~VideoSender()
{
    m_thread.quit();
    m_thread.wait();
}

bool VideoSender::configure(const BandwidthProfile &profile)
{
    QString selected;
    const auto perf = HwDetector::performance();
    QMetaObject::invokeMethod(m_worker, [this, &selected, profile] {
        // Many codecs read bit_rate only at open. Keep the previous encoder
        // usable until the replacement is ready.
        auto next = std::make_unique<Encoder>();
        for (const auto &name : HwDetector::encoderOrder()) {
            if (!m_rejected.contains(name) && next->openNamed(profile.videoConfig(), name)) {
                selected = name;
                break;
            }
        }
        if (selected.isEmpty())
            return;
        m_worker->encoder = std::move(next);
        m_worker->scaler.configure(profile.width, profile.height, m_worker->encoder->pixelFormat());
        m_worker->pts = 0;
        m_worker->headers = {};
        m_worker->lastScreen.reset();
    }, Qt::BlockingQueuedConnection);
    if (selected.isEmpty())
        return false;
    m_ranked = perf.ready;
    m_profile = profile;
    m_emptyFrames = 0;
    m_name = selected;
    m_budget.seed(perf.encodeUs.value(m_name));
    m_intervalUs = 1000000 / qMax(1, profile.fps);
    discardPending();
    return true;
}

int VideoSender::updateLimit(bool highLoad)
{
    const auto perf = HwDetector::performance();
    const bool slow = m_budget.tick(m_profile.height, m_profile.fps, highLoad);
    // A session can begin before the asynchronous benchmark finishes.
    if (!m_ranked && perf.ready) {
        m_ranked = true;
        if (!perf.encoders.isEmpty() && perf.encoders.first() != m_name)
            configure(m_profile);
        m_budget.seed(perf.encodeUs.value(m_name));
    }
    // A driver can stop delivering even after open succeeded. Only retire it
    // if a replacement opens. Avoid cycling back to a failed implementation.
    if (m_emptyFrames >= 12 || slow) {
        for (const auto &alternative : perf.encoders) {
            if (alternative == m_name || m_rejected.contains(alternative))
                continue;
            if (m_emptyFrames < 12 && perf.encodeUs.value(alternative) >= m_budget.averageUs())
                continue;
            const auto old = m_name;
            m_rejected.append(old);
            if (!configure(m_profile))
                m_rejected.removeAll(old);
            break;
        }
    }
    return m_budget.limitKbps();
}

void VideoSender::discardPending()
{
    ++m_generation;
    m_nextUs = 0;
    requestKeyFrame();
}

void VideoSender::requestKeyFrame()
{
    m_keyFrame = true;
}

void VideoSender::submit(const FrameRef &frame, bool screen)
{
    // Limit the queue to one frame. A slow encoder should drop stale video,
    // never delay the call controls, feedback or audio.
    const auto now = m_clock.nsecsElapsed() / 1000;
    if (!frame || m_busy || !m_intervalUs || now < m_nextUs)
        return;
    m_nextUs = qMax(m_nextUs + m_intervalUs, now + m_intervalUs / 2);
    m_busy = true;
    const bool keyFrame = std::exchange(m_keyFrame, false);
    // Keep the 90 kHz RTP clock continuous across fps and geometry changes.
    const quint32 timestamp = quint32(now * 9 / 100);
    QMetaObject::invokeMethod(m_worker, [this, frame, keyFrame, timestamp, screen, now, generation = m_generation] {
        // A static screen may only send once a second. Bound keyframe
        // spacing by time as well as the encoder's frame-count GOP.
        const bool forceKey = keyFrame || (screen && now - m_worker->lastScreenKey >= 3000000);
        if (screen && !forceKey && m_worker->unchanged(frame, now)) {
            QMetaObject::invokeMethod(this, [this] { m_busy = false; }, Qt::QueuedConnection);
            return;
        }
        if (!screen) m_worker->lastScreen.reset();
        QElapsedTimer work;
        work.start();
        const auto packets = m_worker->encode(frame, forceKey);
        if (screen) {
            if (forceKey && !packets.isEmpty()) m_worker->lastScreenKey = now;
            m_worker->lastScreen = packets.isEmpty() ? FrameRef{} : frame;
            m_worker->lastRefresh = now;
        }
        const auto workUs = work.nsecsElapsed() / 1000;
        QMetaObject::invokeMethod(this, [this, generation, packets, timestamp, workUs] {
            m_busy = false;
            if (generation != m_generation)
                return;
            m_budget.record(workUs);
            m_emptyFrames = packets.isEmpty() ? m_emptyFrames + 1 : 0;
            for (const auto &packet : packets)
                Q_EMIT encoded(packet, timestamp);
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

} // namespace qm
