#pragma once

#include "media/MediaTypes.h"
#include <QElapsedTimer>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>

namespace qm {

// One recorder per call window. A channel supplies compressed access units.
// A call supplies its rendered stage and the audio for this session only.
class SessionRecorder final : public QObject
{
    Q_OBJECT
public:
    explicit SessionRecorder(QObject *parent=nullptr);
    ~SessionRecorder() override;
    bool start(QQuickItem *stage, const QString &kind, bool video, bool audio,
               const QString &directory={});
    void stop();
    bool active() const { return m_active; }
    bool stream() const { return m_active && !m_stage; }
    bool busy() const { return m_job!=nullptr; }
    void receive(bool video, const QByteArray &data, quint32 rtp, bool key, QSize size);
    void mix(quint64 source, const AVFrame *frame);
Q_SIGNALS:
    void changed();
    void saved(const QString &path);
    void failed(const QString &reason);
private:
    class Job;
    void grab();
    Job *m_job=nullptr;
    QPointer<QQuickItem> m_stage;
    QSharedPointer<QQuickItemGrabResult> m_grab;
    QTimer m_timer;
    QElapsedTimer m_clock;
    bool m_active=false;
};
}
