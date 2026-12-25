#pragma once

#include <QNetworkAccessManager>
#include <QSet>
#include <QQueue>
#include <QMediaPlayer>
#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QUrl>
#include <memory>
#include "messages.pb.h"

namespace qm {

// Account-local media index and derived previews. Never persist the authenticated URLs.
struct QueuedMessage {
    proto::ChatSend send;
    qint64 created=0;
    QString failure;
    quint64 sequence=0;
    qint64 nextTry=0;
    int attempts=0;
};

class LocalStore : public QObject
{
    Q_OBJECT
public:
    explicit LocalStore(QObject *parent = nullptr);
    ~LocalStore() override;
    void open(const QString &server, quint64 user);
    void openTemporaryPreviews();
    void close();
    bool saveOutgoing(const QueuedMessage &item);
    QList<QueuedMessage> outgoing() const;
    void removeOutgoing(const QString &id);
    void index(const QList<proto::ChatEvt> &messages);
    QVariantList shared(quint64 conversation, const QString &kind, int limit) const;
    QVariantMap preferences(const QString &key) const;
    bool savePreferences(const QString &key, const QVariantMap &data);
    void clearShared(quint64 conversation, quint64 through);
    QUrl voiceDraft();
    QUrl stage(const QImage &image);
    bool isDraft(const QUrl &url) const;
    void discard(const QUrl &url);
    QUrl voiceNote(const QString &key,const QUrl &source);
    QUrl videoPoster(const QString &key, const QUrl &source);
    QUrl preview(const QString &key, const QUrl &source, bool pdf = false);

Q_SIGNALS:
    void previewReady(const QString &key, const QUrl &url);
    void indexChanged();

private:
    struct Poster { QString key; QUrl source; QString path; };
    void nextPoster();
    QUrl fetchPreview(const QString &key,const QUrl &source,bool pdf,bool voice);
    QQueue<Poster> m_posters;
    QMediaPlayer *m_decoder = nullptr;
    QString m_root;
    QSqlDatabase m_db;
    std::unique_ptr<QTemporaryDir> m_staging;
    QSet<QUrl> m_drafts;
    QNetworkAccessManager m_http;
    QSet<QString> m_pending;
    quint64 m_epoch = 0;
};

} // namespace qm
