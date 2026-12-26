#pragma once

#include "H264Headers.h"
#include "MediaTypes.h"
#include "VideoBudget.h"

#include <QObject>
#include <QThread>
#include <QVideoFrame>

namespace qm {

// A single ordered decoder per incoming H.264 stream. All public methods and
// signals run on the call thread. Only the worker owns FFmpeg objects.
class VideoReceiver final : public QObject
{
    Q_OBJECT
public:
    VideoReceiver();
    ~VideoReceiver() override;

    void submit(const QByteArray &accessUnit, quint32 timestamp, bool keyFrame);
    void discontinuity() { m_waitForKey = m_requestKey = true; }
    void updateLimit(bool highLoad);
    bool takeKeyFrameRequest();
    const VideoBudget &budget() const { return m_budget; }
    QString decoderName() const;

Q_SIGNALS:
    void frameReady(const QVideoFrame &frame);
    void errorOccurred(const QString &message);

private:
    struct Worker;
    Worker *m_worker = nullptr;
    QThread m_thread;
    VideoBudget m_budget;
    HwDevice m_device = HwDevice::None;
    int m_pending = 0;
    int m_errors = 0;
    int m_height = 0;
    int m_fps = 24;
    quint32 m_timestamp = 0;
    H264Headers m_headers;
    bool m_waitForKey = true;
    bool m_requestKey = false;
    bool m_switched = false;
    bool m_overflow = false;
    bool m_unavailable = false;
};

} // namespace qm
