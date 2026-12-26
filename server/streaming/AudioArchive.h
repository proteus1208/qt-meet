#pragma once
#include <QObject>
#include <QThread>
#include <QVariantList>
#include <memory>

namespace qm {
class Sfu;
class AudioArchive final : public QObject {
    Q_OBJECT
public:
    AudioArchive(const QString &folder,Sfu *sfu);
    ~AudioArchive() override;
    static QVariantList recordings(const QString &folder);
    static void expire(const QString &folder);
Q_SIGNALS:
    void speaking(const QString &room,int level);
private:
    QThread m_thread;
    QObject *m_worker;
    struct State;
    std::unique_ptr<State> m_state;
};
}
