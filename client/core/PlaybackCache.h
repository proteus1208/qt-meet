#pragma once
#include <QIODevice>
#include <QMap>
#include <QMutex>
#include <QVariantList>
#include <atomic>
#include <memory>
class QMediaPlayer;
struct AVIOContext;

namespace qm {
// Per-player read-through cache. Time ranges are derived from resident blocks,
// never from the backend's percentage of its target playback buffer.
class PlaybackCache final : public QIODevice
{
public:
    explicit PlaybackCache(QMediaPlayer *player);
    ~PlaybackCache() override;
    void start(const QUrl &url);
    void cancel();
    qint64 size() const override { return m_length; }
    QVariantList ranges() const;
    bool indexed() const { return !m_samples.isEmpty(); }
protected:
    qint64 readData(char *data,qint64 bytes) override;
    qint64 writeData(const char *,qint64) override { return -1; }
private:
    struct Block { QByteArray data; quint64 used; };
    struct Source;
    struct Sample { qint64 position, end; double startTime, endTime; };
    using Samples=QVector<Sample>;
    void indexMovie();
    Samples m_samples;
    bool m_checkedIndex=false;
    std::shared_ptr<Source> m_source;
    mutable QMutex m_lock;
    QMap<qint64,Block> m_cache;
    quint64 m_tick=0;
    qint64 m_length=0;
};
}
