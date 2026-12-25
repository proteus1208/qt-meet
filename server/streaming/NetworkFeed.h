#pragma once

#include <QMutex>
#include <QThread>
#include <QVariantMap>
#include "media/MediaSource.h"

namespace qm {

// The server owns one reader per source. Publishers select stable MPEG-TS PIDs or demuxer indices.
class NetworkFeed final : public QThread
{
    Q_OBJECT
public:
    static SourceSpec source(const QString &location, const QString &format);
    static QVariantList audioTracks(const SourceSpec &spec);
    static QVariantMap probe(const SourceSpec &spec);
    static std::shared_ptr<NetworkFeed> acquire(const SourceSpec &spec);
    ~NetworkFeed() override;
    void select(int index, bool add);
Q_SIGNALS:
    void frame(int index, const qm::FrameRef &frame);
    void status(const QString &message);

private:
    explicit NetworkFeed(const SourceSpec &spec);
    void run() override;
    void readStreams();
    QList<int> m_videoKeys,m_audioKeys;
    bool m_advanced=false;
    void deliver(int index, bool video, const FrameRef &frame);
    SourceSpec m_spec;
    MediaSource m_source;
    QMutex m_lock;
    QHash<int, int> m_wanted, m_pending;
};

} // namespace qm
