#pragma once

#include <QAbstractItemModel>
#include <QObject>
#include <QSet>
#include <QUrl>

#include "messages.pb.h"

namespace qm {

class FileTransfer;
class NetworkClient;
class RemoteFsModel;
class SessionController;

/// Aim: browse the server's hosted folder; playback URL is consumed by PlayerPage
/// (Qt Multimedia MediaPlayer + VideoOutput).
class ExplorerController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *files READ files CONSTANT)
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY currentPathChanged)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY currentPathChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QVariantList folderTree READ folderTree NOTIFY treeChanged)
    Q_PROPERTY(QVariantMap selection READ selection NOTIFY selectionChanged)
    Q_PROPERTY(QUrl mediaUrl READ mediaUrl NOTIFY mediaUrlChanged)

public:
    ExplorerController(NetworkClient *network, SessionController *session, FileTransfer *transfers,
                       RemoteFsModel *files, QObject *parent = nullptr);

    QAbstractItemModel *files() const;
    QString             currentPath() const;
    bool                canGoUp() const;
    bool                busy() const;
    QUrl                mediaUrl() const;

    QVariantList folderTree() const;
    QVariantMap selection() const { return m_selection; }
    Q_INVOKABLE void selectFolder(const QString &path);
    Q_INVOKABLE void toggleFolder(const QString &path);
    Q_INVOKABLE QVariantList folderRows(const QString &query) const;
    Q_INVOKABLE QUrl thumbnail(int row);
    Q_INVOKABLE void viewImage(const QUrl &url,const QString &name);
    Q_INVOKABLE void viewEntry(int row);
    Q_INVOKABLE void selectEntry(int row);
    Q_INVOKABLE void startPlayback(QObject *player,const QUrl &url);
    Q_INVOKABLE void stopPlayback(QObject *player);
    Q_INVOKABLE QVariantList bufferedRanges(QObject *player) const;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void openPath(const QString &path);
    Q_INVOKABLE QObject *openPdf(QObject *viewer, const QUrl &url);
    Q_INVOKABLE QVariantList folderMedia(const QUrl &current, bool images) const;
    Q_INVOKABLE void openEntry(int row);           // folder: navigate, file: set mediaUrl
    Q_INVOKABLE void downloadEntry(int row);       // save hosted file to Downloads
    Q_INVOKABLE void goUp();
    Q_INVOKABLE void openMedia(const QUrl &url, const QString &title = {});   // local file, http
    Q_INVOKABLE void clearMedia();

Q_SIGNALS:
    void treeChanged();
    void folderChanged();
    void thumbnailReady(const QString &key,const QUrl &url);
    void selectionChanged();
    void currentPathChanged();
    void busyChanged();
    void mediaUrlChanged();
    void imageRequested(const QUrl &url, const QString &name);
    void playRequested(const QString &name);
    void downloadStarted(const QString &name);
    void downloadFinished(const QString &localPath);
    void errorOccurred(const QString &message);

private:
    void requestListing(const QString &path, bool treeOnly = false, bool expand = true);
    void updateTree(const proto::DirListRes &listing, bool expand);
    void onListing(const proto::DirListRes &listing);

    NetworkClient     *m_network = nullptr;
    SessionController *m_session = nullptr;
    FileTransfer      *m_transfers = nullptr;
    RemoteFsModel     *m_files = nullptr;
    QUrl               m_mediaUrl;
    QString            m_currentPath;
    bool               m_busy = false;
    quint64            m_latestListSeq = 0;
    QSet<QString>      m_pendingDownloads;
    QSet<QString> m_expanded;
    QHash<QString,QStringList> m_folders;
    QSet<QString> m_branches;
    QHash<QString,quint64> m_treeRequests;
    QString previewKey(int row) const;
    QString m_previewKey;
    QVariantMap m_selection;
};

} // namespace qm
