#pragma once

#include "BandwidthProfile.h"
#include "VideoBudget.h"

#include <QElapsedTimer>
#include <QObject>
#include <QThread>

namespace qm {

// Keep the whole codec lifetime on one worker. In particular, Windows
// Media Foundation cannot initialize on Qt's STA GUI thread.
class VideoSender final : public QObject
{
    Q_OBJECT
public:
    VideoSender();
    ~VideoSender() override;

    bool configure(const BandwidthProfile &profile);
    int updateLimit(bool highLoad);
    QString encoderName() const { return m_name; }
    int averageUs() const { return m_budget.averageUs(); }
    void requestKeyFrame();
    void discardPending();
    void submit(const FrameRef &frame, bool screen = false);

Q_SIGNALS:
    void encoded(const QByteArray &annexB, quint32 rtpTimestamp);

private:
    struct Worker;
    QThread m_thread;
    Worker *m_worker;
    QElapsedTimer m_clock;
    qint64 m_intervalUs = 0;
    qint64 m_nextUs = 0;
    quint64 m_generation = 0;
    bool m_busy = false;
    bool m_keyFrame = false;
    VideoBudget m_budget;
    BandwidthProfile m_profile;
    QString m_name;
    QStringList m_rejected;
    int m_emptyFrames = 0;
    bool m_ranked = false;
};

} // namespace qm
