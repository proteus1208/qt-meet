#pragma once

#include <QDeadlineTimer>
#include <QTimer>

namespace qm {

// The first delay starts after a failed attempt. No timer runs while a request is in flight.
class RetryCountdown : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int seconds READ seconds NOTIFY changed)
public:
    RetryCountdown()
    {
        m_timer.setTimerType(Qt::PreciseTimer);
        m_timer.setInterval(1000);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            m_seconds = int((m_deadline.remainingTime() + 999) / 1000);
            if (!m_seconds) m_timer.stop();
            Q_EMIT changed();
            if (!m_seconds) Q_EMIT elapsed();
        });
    }

    int seconds() const { return m_seconds; }
    static int nextDelay(int previous) { return qMin(60, previous + 5); }

    Q_INVOKABLE void schedule()
    {
        if (m_timer.isActive()) return;
        m_delay = nextDelay(m_delay);
        m_seconds = m_delay;
        m_deadline = QDeadlineTimer(m_delay * 1000, Qt::PreciseTimer);
        m_timer.start();
        Q_EMIT changed();
    }

    Q_INVOKABLE void reset()
    {
        m_delay = 0;
        skip();
    }

    Q_INVOKABLE void skip()
    {
        m_timer.stop();
        if (!m_seconds) return;
        m_seconds = 0;
        Q_EMIT changed();
    }

Q_SIGNALS:
    void changed();
    void elapsed();

private:
    QTimer m_timer;
    QDeadlineTimer m_deadline;
    int m_delay = 0;
    int m_seconds = 0;
};

} // namespace qm
