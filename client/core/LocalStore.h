#pragma once

#include <QNetworkAccessManager>
#include <QSet>
#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QUrl>
#include <memory>
#include "messages.pb.h"

namespace qm {

// Account-local media index and derived previews. Never persist the authenticated URLs.
class LocalStore : public QObject
{
    Q_OBJECT
public:
    explicit LocalStore(QObject *parent = nullptr);
    ~LocalStore() override;
    void open(const QString &server, quint64 user);
    void close();
    void index(const QList<proto::ChatEvt> &messages);
    QVariantList shared(quint64 conversation, const QString &kind, int limit) const;
    QUrl stage(const QImage &image);
    bool isDraft(const QUrl &url) const;
    void discard(const QUrl &url);
    QUrl preview(const QString &key, const QUrl &source, bool pdf = false);

Q_SIGNALS:
    void previewReady(const QString &key, const QUrl &url);
    void indexChanged();

private:
    QString m_root;
    QSqlDatabase m_db;
    std::unique_ptr<QTemporaryDir> m_staging;
    QSet<QUrl> m_drafts;
    QNetworkAccessManager m_http;
    QSet<QString> m_pending;
    quint64 m_epoch = 0;
};

} // namespace qm
