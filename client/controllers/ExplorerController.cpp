#include "ExplorerController.h"
#include "../core/PdfPreview.h"

#include <QFutureWatcher>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>
#include <QMediaPlayer>
#include <QMediaTimeRange>
#include "core/LocalStore.h"
#include "core/PlaybackCache.h"

#include "common/EnvelopeFactory.h"
#include "common/Logger.h"
#include "controllers/SessionController.h"
#include "core/FileTransfer.h"
#include "core/NetworkClient.h"
#include "models/RemoteFsModel.h"

namespace qm {

ExplorerController::ExplorerController(NetworkClient *network, SessionController *session,
                                       FileTransfer *transfers, RemoteFsModel *files,
                                       QObject *parent)
    : QObject(parent)
    , m_network(network)
    , m_session(session)
    , m_transfers(transfers)
    , m_files(files)
{
    connect(m_files,&QAbstractItemModel::modelReset,this,&ExplorerController::folderChanged);
    if (m_transfers) {
        connect(m_transfers->store(), &LocalStore::previewReady, this,
                [this](const QString &key, const QUrl &url) {
            if (key.startsWith("hosted:")) Q_EMIT thumbnailReady(key,url);
            if (key != m_previewKey || key.isEmpty()) return;
            m_selection["image"] = url;
            m_selection["loading"] = false;
            Q_EMIT selectionChanged();
        });
        connect(m_transfers, &FileTransfer::downloaded, this,
                [this](const QString &id, const QString &localPath) {
                    if (!m_pendingDownloads.remove(id))
                        return;
                    Q_EMIT downloadFinished(localPath);
                });
        connect(m_transfers, &FileTransfer::failed, this,
                [this](const QString &id, const QString &reason) {
                    if (!id.isEmpty() && !m_pendingDownloads.remove(id))
                        return;
                    Q_EMIT errorOccurred(reason);
                });
    }

    connect(m_session, &SessionController::sessionChanged, this, [this] {
        if (!m_session->loggedIn()) {
            m_latestListSeq = 0;
            m_pendingDownloads.clear();
            m_busy = false;
            Q_EMIT busyChanged();
            m_files->clear();
            m_expanded.clear();
            m_folders.clear();
            m_branches.clear();
            m_treeRequests.clear();
            selectEntry(-1);
            Q_EMIT treeChanged();
            m_currentPath.clear();
            clearMedia();
            Q_EMIT currentPathChanged();
            return;
        }

    });
}

QAbstractItemModel *ExplorerController::files() const
{
    return m_files;
}

QString ExplorerController::currentPath() const
{
    return m_currentPath.isEmpty() ? QStringLiteral("/") : m_currentPath;
}

bool ExplorerController::canGoUp() const
{
    const QString path = currentPath();
    return !path.isEmpty() && path != QLatin1String("/");
}

bool ExplorerController::busy() const
{
    return m_busy;
}

QUrl ExplorerController::mediaUrl() const
{
    return m_mediaUrl;
}

void ExplorerController::refresh()
{
    openPath(currentPath());
}

void ExplorerController::openPath(const QString &path)
{
    QString normalized = path.trimmed();
    if (normalized.isEmpty())
        normalized = QStringLiteral("/");
    if (!normalized.startsWith(QLatin1Char('/')))
        normalized.prepend(QLatin1Char('/'));
    while (normalized.size() > 1 && normalized.endsWith(QLatin1Char('/')))
        normalized.chop(1);

    // Commit navigation only when the matching listing arrives.
    requestListing(normalized);
}

QVariantList ExplorerController::folderTree() const
{
    QVariantList result;
    auto visit = [&](auto &&self, const QString &path, int depth) -> void {
        const auto name = depth ? path.section('/', -1) : tr("Library");
        result.append(QVariantMap{{"name",name},{"path",path},{"depth",depth},
                                  {"expanded",m_expanded.contains(path)},
                                  {"expandable",m_branches.contains(path)}});
        if (!m_expanded.contains(path)) return;
        const auto children = m_folders.value(path);
        for (const auto &child : children) self(self,child,depth + 1);
    };
    visit(visit, "/", 0);
    return result;
}

void ExplorerController::selectFolder(const QString &path)
{
    // One request opens the folder and refreshes its children. A delayed
    // response must never expand a branch the user has already closed.
    if (m_branches.contains(path)) {
        if (!m_expanded.remove(path)) m_expanded.insert(path);
        Q_EMIT treeChanged();
    }
    requestListing(path,false,false);
}

void ExplorerController::toggleFolder(const QString &path)
{
    if (!m_branches.contains(path)) return;
    if (!m_expanded.remove(path)) {
        m_expanded.insert(path);
        requestListing(path, true);
    }
    Q_EMIT treeChanged();
}

void ExplorerController::updateTree(const proto::DirListRes &listing, bool expand)
{
    auto path = QString::fromStdString(listing.path());
    if (path.isEmpty()) path = "/";
    QStringList children;
    for (const auto &entry : listing.entries()) {
        if (!entry.is_dir()) continue;
        const QString child=(path == "/" ? path : path + "/") + QString::fromStdString(entry.name());
        children.append(child);
        // Older servers do not send a hint. Learn the actual value on open.
        if (entry.has_has_subfolders() ? entry.has_subfolders() : !m_folders.value(child).isEmpty())
            m_branches.insert(child);
        else {
            m_branches.remove(child);
            m_expanded.remove(child);
            m_folders.remove(child);
        }
    }
    m_folders[path] = children;
    if (children.isEmpty()) {
        m_branches.remove(path);
        m_expanded.remove(path);
    } else {
        m_branches.insert(path);
        if (expand) m_expanded.insert(path);
    }
    if (expand) {
        while (path != "/") {
            path = path.left(qMax(qsizetype(1),path.lastIndexOf('/')));
            m_expanded.insert(path);
        }
    }
    Q_EMIT treeChanged();
}

void ExplorerController::startPlayback(QObject *object,const QUrl &url)
{
    auto *player=qobject_cast<QMediaPlayer *>(object);
    if (!player || url.isEmpty()) return;
    if ((url.scheme()=="http" || url.scheme()=="https") &&
        (url.path()=="/hosted" || url.path().startsWith("/files/"))) {
        (new PlaybackCache(player))->start(url);
    } else {
        player->setSource(url);
        player->play();
    }
}

void ExplorerController::stopPlayback(QObject *object)
{
    auto *player=qobject_cast<QMediaPlayer *>(object);
    if (!player) return;
    for (auto *child:player->children())
        if (auto *cache=dynamic_cast<PlaybackCache *>(child)) cache->cancel();
    player->stop();
    player->setSource({});
}

QVariantList ExplorerController::bufferedRanges(QObject *object) const
{
    QVariantList result;
    const auto *player = qobject_cast<QMediaPlayer *>(object);
    if (!player || player->duration() <= 0) return result;
    // Only the contiguous playable span ahead of the playhead belongs on
    // the seek bar. Metadata reads and previously visited islands do not.
    const double duration=player->duration();
    const double cursor=qBound(0.,player->position()/duration,1.);
    double end=cursor;
    for (const auto &r:player->bufferedTimeRange().intervals()) {
        if (r.start()<=player->position()+100 && r.end()>player->position())
            end=qMax(end,r.end()/duration);
    }
    if (auto *cache=dynamic_cast<const PlaybackCache *>(player->sourceDevice())) {
        for (const auto &entry:cache->ranges()) {
            const auto range=entry.toMap();
            const double start=range["start"].toDouble();
            if (start<=end+100./duration)
                end=qMax(end,start+range["length"].toDouble());
        }
    }
    if (end>cursor)
        result.append(QVariantMap{{"start",cursor},{"length",qMin(1.,end)-cursor}});
    return result;
}

QString ExplorerController::previewKey(int row) const
{
    const auto index=m_files->index(row);
    return "hosted:" + currentPath() + "/" + m_files->nameOf(row) + ":"
        + index.data(RemoteFsModel::ModifiedRole).toString() + ":" + index.data(RemoteFsModel::SizeRole).toString();
}

QVariantList ExplorerController::folderRows(const QString &query) const
{
    QVariantList results;
    const auto term=query.trimmed();
    for (int row=0;row<m_files->rowCount();++row) {
        const auto name=m_files->nameOf(row);
        if (!name.contains(term,Qt::CaseInsensitive)) continue;
        const auto index=m_files->index(row);
        results.append(QVariantMap{{"row",row},{"key",previewKey(row)},{"name",name},{"isDir",m_files->isDir(row)},
            {"mime",index.data(RemoteFsModel::MimeRole)},{"size",index.data(RemoteFsModel::SizeRole)},
            {"isPlayable",index.data(RemoteFsModel::IsPlayableRole)}});
    }
    return results;
}

QUrl ExplorerController::thumbnail(int row)
{
    if (!m_transfers || row<0 || row>=m_files->rowCount() || m_files->isDir(row)) return {};
    const auto index=m_files->index(row);
    const auto mime=index.data(RemoteFsModel::MimeRole).toString();
    const auto url=m_files->urlOf(row);
    if (mime.startsWith("video/")) return m_transfers->store()->videoPoster(previewKey(row),url);
    const bool pdf=mime=="application/pdf" || m_files->nameOf(row).endsWith(".pdf",Qt::CaseInsensitive);
    if ((pdf || mime.startsWith("image/")) && index.data(RemoteFsModel::SizeRole).toLongLong()<=32*1024*1024)
        return m_transfers->store()->preview(previewKey(row),url,pdf);
    return {};
}

void ExplorerController::viewImage(const QUrl &url,const QString &name)
{
    if (url.isEmpty()) Q_EMIT errorOccurred(tr("The image server is unavailable."));
    else Q_EMIT imageRequested(url,name);
}

void ExplorerController::selectEntry(int row)
{
    m_previewKey.clear();
    m_selection.clear();
    if (row >= 0 && row < m_files->rowCount() && !m_files->isDir(row)) {
        const auto index = m_files->index(row);
        const auto mime = index.data(RemoteFsModel::MimeRole).toString();
        const auto url = m_files->urlOf(row);
        const QString name = m_files->nameOf(row);
        const bool pdf = mime == "application/pdf" || name.endsWith(".pdf", Qt::CaseInsensitive);
        m_selection = {{"row",row}, {"name",name}, {"mime",mime}, {"bytes",index.data(RemoteFsModel::SizeRole)},
                       {"playable",index.data(RemoteFsModel::IsPlayableRole)}, {"pdf",pdf}};
        if (mime.startsWith("video/")) {
            m_selection["video"] = url;
        } else if (m_transfers && (pdf || mime.startsWith("image/")) && !url.isEmpty()
                   && m_selection.value("bytes").toLongLong() <= 32 * 1024 * 1024) {
            m_previewKey = previewKey(row);
            const auto local = m_transfers->store()->preview(m_previewKey, url, pdf);
            m_selection["image"] = local;
            m_selection["loading"] = local.isEmpty();
        }
    }
    Q_EMIT selectionChanged();
}

void ExplorerController::requestListing(const QString &path, bool treeOnly, bool expand)
{
    if (!m_session->loggedIn())
        return;

    proto::Envelope env = EnvelopeFactory::request();
    auto *req = env.mutable_dir_list_req();
    req->set_path(path.toStdString());

    const quint64 seq = env.seq();
    if (treeOnly) m_treeRequests[path] = seq;
    else {
        m_treeRequests.remove(path);
        m_latestListSeq = seq;
        m_busy = true;
        Q_EMIT busyChanged();
    }

    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this, [this, watcher, seq, path, treeOnly, expand] {
        watcher->deleteLater();
        if (treeOnly) {
            if (m_treeRequests.value(path) != seq) return;
            m_treeRequests.remove(path);
        } else if (seq == m_latestListSeq) {
            m_busy = false;
            Q_EMIT busyChanged();
        }
        if (!treeOnly && seq != m_latestListSeq)
            return;

        proto::Envelope reply;
        try {
            reply = watcher->result();
        } catch (const std::exception &ex) {
            qCWarning(lcNet) << "DirList failed:" << ex.what();
            Q_EMIT errorOccurred(QString::fromUtf8(ex.what()));
            return;
        }
        if (reply.has_error()) {
            Q_EMIT errorOccurred(QString::fromStdString(reply.error().message()));
            return;
        }
        if (!reply.has_dir_list_res())
            return;
        updateTree(reply.dir_list_res(), !treeOnly && expand);
        if (!treeOnly) onListing(reply.dir_list_res());
    });
    watcher->setFuture(m_network->request(env, 15000));
}

void ExplorerController::viewEntry(int row)
{
    selectEntry(row);
    if (!m_selection.value("mime").toString().startsWith("image/")) return;
    viewImage(m_files->urlOf(row),m_files->nameOf(row));
}

QObject *ExplorerController::openPdf(QObject *viewer,const QUrl &url)
{
    return new PdfPreview(url,viewer);
}

// Snapshot the visible folder once. A viewer can outlive navigation to a different folder.
QVariantList ExplorerController::folderMedia(const QUrl &current, bool images) const
{
    QVariantList entries;
    if (!m_files || current.isEmpty() || current.isLocalFile()) return entries;
    bool found = false;
    for (int row = 0; row < m_files->rowCount(); ++row) {
        const auto item = m_files->index(row, 0);
        const auto mime = item.data(RemoteFsModel::MimeRole).toString();
        if (m_files->isDir(row) || !mime.startsWith(images ? "image/" : "video/")
            || (!images && !item.data(RemoteFsModel::IsPlayableRole).toBool())) continue;
        const auto url = m_files->urlOf(row);
        if (url.isEmpty()) continue;
        found |= url == current;
        entries.append(QVariantMap{{"url", url}, {"name", m_files->nameOf(row)}});
    }
    return found ? entries : QVariantList{};
}

void ExplorerController::openEntry(int row)
{
    if (!m_files || row < 0 || row >= m_files->rowCount())
        return;

    if (m_files->isDir(row)) {
        const QString name = m_files->nameOf(row);
        const QString base = currentPath();
        const QString next = (base == QLatin1String("/"))
                                 ? (QLatin1Char('/') + name)
                                 : (base + QLatin1Char('/') + name);
        openPath(next);
        return;
    }

    const QModelIndex idx = m_files->index(row, 0);
    const bool playable = idx.isValid()
                          && m_files->data(idx, RemoteFsModel::IsPlayableRole).toBool();
    if (!playable) {
        const auto mime=idx.data(RemoteFsModel::MimeRole).toString();
        const auto name=m_files->nameOf(row);
        if (mime.startsWith("image/") || ((mime=="application/pdf" || name.endsWith(".pdf",Qt::CaseInsensitive))
                && idx.data(RemoteFsModel::SizeRole).toLongLong()<=32*1024*1024)) {
            viewImage(m_files->urlOf(row),name);
            return;
        }
        downloadEntry(row);
        return;
    }

    const QUrl url = m_files->urlOf(row);
    if (url.isEmpty()) {
        Q_EMIT errorOccurred(
            QStringLiteral("Cannot play: HTTP media server is not available on the "
                           "QtMeet server (port 7401). Check the admin window for "
                           "\"HTTP … (DOWN)\" and install Qt HTTP Server if needed."));
        return;
    }
    openMedia(url);
}

void ExplorerController::downloadEntry(int row)
{
    if (!m_files || !m_transfers || row < 0 || row >= m_files->rowCount())
        return;
    if (m_files->isDir(row)) {
        Q_EMIT errorOccurred(QStringLiteral("Cannot download a folder"));
        return;
    }

    const QUrl url = m_files->urlOf(row);
    if (url.isEmpty()) {
        Q_EMIT errorOccurred(
            QStringLiteral("Cannot download: HTTP media server is not available "
                           "(port 7401)."));
        return;
    }

    const QString name = m_files->nameOf(row);
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const QString transferId = m_transfers->downloadUrl(url, name, dir);
    if (transferId.isEmpty())
        return;
    m_pendingDownloads.insert(transferId);
    Q_EMIT downloadStarted(name);
}

void ExplorerController::goUp()
{
    if (!canGoUp())
        return;
    QString path = currentPath();
    while (path.endsWith(QLatin1Char('/')) && path.size() > 1)
        path.chop(1);
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    openPath(slash <= 0 ? QStringLiteral("/") : path.left(slash));
}

void ExplorerController::openMedia(const QUrl &url, const QString &title)
{
    if (url.isEmpty())
        return;
    if (m_mediaUrl == url) {
        // Force PlayerPage to reload the same clip if opened again.
        m_mediaUrl.clear();
        Q_EMIT mediaUrlChanged();
    }
    m_mediaUrl = url;
    Q_EMIT mediaUrlChanged();
    const QString path = url.isLocalFile() ? url.fileName()
        : QUrlQuery(url).queryItemValue(QStringLiteral("path"), QUrl::FullyDecoded);
    Q_EMIT playRequested(title.isEmpty() ? path.section(QLatin1Char('/'), -1) : title);
}

void ExplorerController::clearMedia()
{
    if (m_mediaUrl.isEmpty())
        return;
    m_mediaUrl.clear();
    Q_EMIT mediaUrlChanged();
}

void ExplorerController::onListing(const proto::DirListRes &listing)
{
    proto::DirListRes adjusted = listing;
    const QString rawPrefix = QString::fromStdString(adjusted.http_url_prefix());
    QUrl prefix(rawPrefix);
    const QString host = prefix.host();
    const bool loopback = host == QLatin1String("127.0.0.1") || host == QLatin1String("localhost")
                          || host == QLatin1String("::1");
    if (!rawPrefix.isEmpty() && (host.isEmpty() || loopback)) {
        // Prefer login http base (already rewritten), else the TCP host we connected to.
        QUrl fromSession(m_session->httpBaseUrl());
        if (prefix.scheme().isEmpty())
            prefix.setScheme(fromSession.scheme().isEmpty() ? QStringLiteral("http")
                                                            : fromSession.scheme());
        prefix.setHost(fromSession.host().isEmpty() ? m_session->serverHost() : fromSession.host());
        if (prefix.port() <= 0)
            prefix.setPort(fromSession.port() > 0 ? fromSession.port() : 7401);
        if (prefix.path().isEmpty())
            prefix.setPath(QStringLiteral("/hosted"));
        adjusted.set_http_url_prefix(prefix.toString(QUrl::RemoveQuery).toStdString());
    } else if (rawPrefix.isEmpty()) {
        // Server HTTP media is down — keep empty so openEntry reports a clear error.
        adjusted.clear_http_url_prefix();
    }

    selectEntry(-1);
    m_files->setListing(adjusted, m_session->sessionToken());
    const QString listed = QString::fromStdString(adjusted.path());
    if (!listed.isEmpty() && listed != m_currentPath) {
        m_currentPath = listed;
        Q_EMIT currentPathChanged();
    }
}

} // namespace qm
