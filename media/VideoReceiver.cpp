#include "VideoReceiver.h"

#include "Decoder.h"
#include "FrameConverter.h"
#include "HwDetector.h"

#include <QElapsedTimer>
#include <utility>

extern "C" {
#include <libavcodec/avcodec.h>
}

namespace qm {

struct VideoReceiver::Worker : QObject
{
    Decoder decoder;
    FrameConverter converter;

    MediaResult decode(const QByteArray &bytes, QVideoFrame &out)
    {
        auto packet = makePacket();
        auto frame = makeFrame();
        if (!packet || !frame || av_new_packet(packet.get(), int(bytes.size())) < 0)
            return MediaResult::Error;
        memcpy(packet->data, bytes.constData(), size_t(bytes.size()));
        if (decoder.send(packet.get()) != MediaResult::Ok)
            return MediaResult::Error;
        MediaResult status;
        while ((status = decoder.receive(frame.get())) == MediaResult::Ok) {
            out = converter.toVideoFrame(frame.get());
            if (!out.isValid())
                return MediaResult::Error;
        }
        if (status == MediaResult::Error)
            return status;
        return out.isValid() ? MediaResult::Ok : MediaResult::Again;
    }
};

VideoReceiver::VideoReceiver() = default;

VideoReceiver::~VideoReceiver()
{
    m_thread.quit();
    m_thread.wait();
}

QString VideoReceiver::decoderName() const
{
    if (m_unavailable)
        return tr("Unavailable");
    if (!m_height || !m_budget.averageUs())
        return {};
    return m_device == HwDevice::None ? QStringLiteral("CPU") : HwDetector::deviceName(m_device);
}

void VideoReceiver::submit(const QByteArray &bytes, quint32 timestamp, bool keyFrame)
{
    if (m_unavailable || bytes.isEmpty())
        return;
    if (m_pending >= 3) {
        // A discarded reference can invalidate all subsequent delta frames.
        m_waitForKey = m_requestKey = m_overflow = true;
        return;
    }
    // A new subscriber may receive a delta frame, or even the tail of a
    // key frame, before the SPS/PPS. Keep requesting a refresh until the
    // decoder has a complete starting point, including after a GPU switch.
    QByteArray unit = bytes;
    if (m_waitForKey || keyFrame) {
        if (!m_headers.prepare(unit) || !keyFrame) {
            m_waitForKey = m_requestKey = true;
            return;
        }
        m_waitForKey = m_requestKey = false;
    }

    if (!m_worker) {
        m_worker = new Worker;
        m_worker->moveToThread(&m_thread);
        connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
        m_thread.start();
        QMetaObject::invokeMethod(m_worker, [this] {
            m_worker->decoder.open(VideoCodec::H264);
        }, Qt::QueuedConnection);
    }

    const auto ticks = timestamp - m_timestamp;
    if (m_timestamp && ticks >= 1500 && ticks < 18000)
        m_fps = (m_fps * 3 + int(90000 / ticks) + 2) / 4;
    m_timestamp = timestamp;
    ++m_pending;
    QMetaObject::invokeMethod(m_worker, [this, bytes = std::move(unit)] {
        QVideoFrame frame;
        QElapsedTimer timer;
        timer.start();
        const bool opened = m_worker->decoder.isOpen();
        const auto result = m_worker->decode(bytes, frame);
        const auto cost = timer.nsecsElapsed() / 1000;
        const auto device = m_worker->decoder.device();
        QMetaObject::invokeMethod(this, [this, opened, result, frame, cost, device] {
            --m_pending;
            m_device = device;
            if (!opened) {
                if (!std::exchange(m_unavailable, true))
                    Q_EMIT errorOccurred(tr("H.264 decoding is unavailable. Audio can continue."));
                return;
            }
            if (result == MediaResult::Error) {
                ++m_errors;
                m_requestKey = true;
                return;
            }
            if (result == MediaResult::Ok) {
                m_errors = 0;
                m_height = frame.height();
                m_budget.record(cost);
                Q_EMIT frameReady(frame);
            }
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

void VideoReceiver::updateLimit(bool highLoad)
{
    const auto perf = HwDetector::performance();
    if (m_height)
        m_budget.seed(perf.decodeUs.value(m_device));
    const bool overloaded = std::exchange(m_overflow, false);
    const bool slow = m_budget.tick(m_height, m_fps, highLoad || overloaded);
    if (!m_worker || m_unavailable)
        return;
    const bool failed = m_errors >= 3 && m_device != HwDevice::None;
    if (!failed && (m_switched || (!slow && !overloaded)))
        return;

    // Prefer a measured faster alternative. A broken GPU always gets a CPU retry.
    HwDevice next = m_device;
    int best = m_budget.averageUs();
    if (failed) {
        next = HwDevice::None;
    } else {
        for (auto it = perf.decodeUs.cbegin(); it != perf.decodeUs.cend(); ++it) {
            if (it.key() != m_device && it.value() < best) {
                next = it.key();
                best = it.value();
            }
        }
    }
    if (next == m_device)
        return;
    m_switched = m_requestKey = m_waitForKey = true;
    m_errors = 0;
    QMetaObject::invokeMethod(m_worker, [this, next] {
        if (!m_worker->decoder.openH264(next))
            m_worker->decoder.openH264(HwDevice::None);
    }, Qt::QueuedConnection);
}

bool VideoReceiver::takeKeyFrameRequest()
{
    return std::exchange(m_requestKey, false) || m_waitForKey;
}

} // namespace qm
