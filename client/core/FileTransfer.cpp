#include "FileTransfer.h"
#include "LocalStore.h"

#include <QCryptographicHash>
#include <QtConcurrentRun>
#include <atomic>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QMimeDatabase>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QPointer>
#include <QUrl>
#include <QUrlQuery>

#include <memory>

#include "common/EnvelopeFactory.h"
#include "common/Ids.h"
#include "common/Logger.h"
#include "core/NetworkClient.h"
#include "models/TransferModel.h"

namespace qm {

namespace {
constexpr quint32 kChunkSize = 256 * 1024;
}

struct FileTransfer::Transfer
{
    QString transferId;
    QString fileId;
    QString localPath;
    QString name;
    QString mime;
    QString sha256;
    quint64 size = 0;
    quint64 done = 0;
    quint32 chunkSize = kChunkSize;
    ConversationId conversation = 0;
    UserId toUser = 0;
    bool upload = true;
    std::shared_ptr<std::atomic_bool> cancelled = std::make_shared<std::atomic_bool>(false);
    ~Transfer() {
        cancelled->store(true);
        file.reset();
        if (store) store->discard(QUrl::fromLocalFile(localPath));
    }
    LocalStore *store = nullptr;
    std::unique_ptr<QFile> file;
    std::unique_ptr<QTemporaryFile> download;
    QPointer<QNetworkReply> reply;
};

FileTransfer::FileTransfer(NetworkClient *network, TransferModel *model, QObject *parent)
    : QObject(parent)
    , m_store(new LocalStore(this))
    , m_network(network)
    , m_model(model)
    , m_http(new QNetworkAccessManager(this))
{
    connect(m_network, &NetworkClient::envelopeReceived, this, &FileTransfer::onEvent);
}

FileTransfer::~FileTransfer()
{
    qDeleteAll(m_transfers);
}

void FileTransfer::setHttpAccess(const QString &baseUrl, const QString &token)
{
    if (token != m_token) {
        const auto ids = m_transfers.keys();
        for (const QString &id : ids)
            cancel(id);
        m_model->removeFinished();
    }
    m_baseUrl = baseUrl;
    m_token = token;
}

QString FileTransfer::upload(const QString &localPath, ConversationId conversation, UserId toUser)
{
    QFileInfo info(localPath);
    if (info.size() == 0 && info.isFile()) {
        Q_EMIT failed({}, tr("Empty files cannot be shared."));
        return {};
    }
    if (!info.exists() || !info.isFile()) {
        Q_EMIT failed({}, QStringLiteral("File not found"));
        return {};
    }

    auto *transfer = new Transfer;
    transfer->transferId = Ids::uuid();
    transfer->localPath = info.absoluteFilePath();
    transfer->store = m_store;
    transfer->name = info.fileName();
    transfer->mime = QMimeDatabase().mimeTypeForFile(info).name();
    if (info.fileName().startsWith("Voice-") && info.suffix()=="ogg") transfer->mime="audio/ogg";
    transfer->size = quint64(info.size());
    transfer->conversation = conversation;
    transfer->toUser = toUser;
    transfer->upload = true;
    transfer->file = std::make_unique<QFile>(transfer->localPath);
    if (!transfer->file->open(QIODevice::ReadOnly)) {
        delete transfer;
        Q_EMIT failed({}, QStringLiteral("Cannot open file"));
        return {};
    }

    const auto id = transfer->transferId;
    const auto path = transfer->localPath;
    const auto cancelled = transfer->cancelled;
    m_transfers.insert(id, transfer);
    m_model->add(id, transfer->name, transfer->size, true);
    m_model->setState(id, TransferModel::State::Queued);

    // Hash away from the GUI thread so audio and quality reports keep
    // flowing while a large attachment is being prepared.
    auto *watcher = new QFutureWatcher<QByteArray>(this);
    connect(watcher, &QFutureWatcher<QByteArray>::finished, this, [this, id, watcher] {
        watcher->deleteLater();
        auto *active = m_transfers.value(id);
        if (!active)
            return;
        const auto digest = watcher->result();
        if (digest.isEmpty() || quint64(active->file->size()) != active->size) {
            fail(active, tr("Could not read the file or it changed during preparation."));
            return;
        }
        active->sha256 = QString::fromLatin1(digest);
        startUpload(active);
    });
    watcher->setFuture(QtConcurrent::run([path, cancelled]() -> QByteArray {
        QFile source(path);
        if (!source.open(QIODevice::ReadOnly))
            return {};
        QCryptographicHash hash(QCryptographicHash::Sha256);
        while (!source.atEnd()) {
            if (cancelled->load())
                return {};
            const QByteArray data = source.read(kChunkSize);
            if (data.isEmpty())
                return {};
            hash.addData(data);
        }
        return hash.result().toHex();
    }));
    return id;
}

QString FileTransfer::download(const QString &fileId, const QString &name, const QString &destinationDir)
{
    if (m_baseUrl.isEmpty() || m_token.isEmpty()) {
        Q_EMIT failed({}, QStringLiteral("HTTP session not ready"));
        return {};
    }

    return downloadUrl(attachmentUrl(fileId), name.isEmpty() ? fileId : name, destinationDir);
}

QUrl FileTransfer::attachmentUrl(const QString &fileId) const
{
    if (fileId.isEmpty() || m_baseUrl.isEmpty() || m_token.isEmpty()) return {};
    QUrl url(m_baseUrl + QStringLiteral("/files/") + QString::fromUtf8(QUrl::toPercentEncoding(fileId)));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("t"), m_token);
    url.setQuery(query);
    return url;
}

QString FileTransfer::downloadUrl(const QUrl &url, const QString &name, const QString &destinationDir)
{
    if (!url.isValid() || url.scheme().isEmpty()) {
        Q_EMIT failed({}, QStringLiteral("Invalid download URL"));
        return {};
    }

    QString dir = destinationDir;
    if (dir.isEmpty()) {
        dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        if (dir.isEmpty())
            dir = QDir::homePath();
    }
    QDir().mkpath(dir);

    QString fileName = name;
    if (fileName.isEmpty()) {
        fileName = url.fileName();
        if (fileName.isEmpty())
            fileName = QStringLiteral("download.bin");
    }

    // Only publish a complete file, under a single name inside the selected folder.
    fileName = fileName.replace(QLatin1Char('\\'), QLatin1Char('/')).section(QLatin1Char('/'), -1);
    fileName.replace(QLatin1Char(':'), QLatin1Char('_'));
    if (fileName.isEmpty() || fileName == "." || fileName == "..")
        fileName = QStringLiteral("download.bin");
    auto temp = std::make_unique<QTemporaryFile>(QDir(dir).filePath(".qtmeet-XXXXXX"));
    if (!temp->open()) {
        Q_EMIT failed({}, tr("Cannot write to the Downloads folder."));
        return {};
    }
    auto *transfer = new Transfer;
    transfer->download = std::move(temp);
    transfer->transferId = Ids::uuid();
    transfer->name = fileName;
    transfer->localPath = QDir(dir).filePath(fileName);
    transfer->upload = false;
    m_transfers.insert(transfer->transferId, transfer);
    m_model->add(transfer->transferId, transfer->name, 0, false);

    QNetworkRequest request(url);
    QNetworkReply *reply = m_http->get(request);
    transfer->reply = reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, id = transfer->transferId] {
        auto *t = m_transfers.value(id);
        if (!t)
            return;
        const auto chunk = reply->readAll();
        if (t->download->write(chunk) != chunk.size()) {
            fail(t, tr("Cannot save the download."));
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::downloadProgress, this,
            [this, id = transfer->transferId](qint64 received, qint64 total) {
                if (auto *t = m_transfers.value(id)) {
                    t->done = quint64(received);
                    t->size = total > 0 ? quint64(total) : t->size;
                    m_model->updateProgress(id, t->done, t->size);
                    Q_EMIT progress(id, t->done, t->size);
                }
            });
    connect(reply, &QNetworkReply::finished, this, [this, reply, id = transfer->transferId] {
        reply->deleteLater();
        Transfer *transfer = m_transfers.value(id);
        if (!transfer)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            fail(transfer, reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==429
                ? tr("Network allowance reached. Check Wallet.") : reply->errorString());
            return;
        }
        const auto length = reply->header(QNetworkRequest::ContentLengthHeader);
        if (length.isValid() && reply->rawHeader("Content-Encoding").isEmpty()
            && transfer->download->size() != length.toLongLong()) {
            fail(transfer, tr("The download was interrupted."));
            return;
        }
        const QFileInfo target(transfer->localPath);
        const QString suffix = target.suffix().isEmpty() ? QString() : "." + target.suffix();
        for (int n = 1; QFileInfo::exists(transfer->localPath); ++n) {
            transfer->localPath = target.dir().filePath(target.completeBaseName()
                + QStringLiteral(" (%1)").arg(n) + suffix);
        }
        const quint64 bytes = quint64(transfer->download->size());
        if (!transfer->download->flush() || !transfer->download->rename(transfer->localPath)) {
            fail(transfer, tr("Cannot save the download."));
            return;
        }
        transfer->download->setAutoRemove(false);
        m_transfers.remove(id);
        m_model->updateProgress(id, bytes, bytes);
        m_model->setState(id, TransferModel::State::Finished, transfer->localPath);
        Q_EMIT downloaded(id, transfer->localPath);
        delete transfer;
    });

    return transfer->transferId;
}

void FileTransfer::abortUpload(const QString &id)
{
    auto env = EnvelopeFactory::event();
    auto *body = env.mutable_file_done();
    body->set_transfer_id(id.toStdString());
    body->set_ok(false);
    m_network->post(env);
}

void FileTransfer::cancel(const QString &transferId)
{
    Transfer *transfer = m_transfers.take(transferId);
    if (!transfer)
        return;
    if (transfer->upload && !transfer->fileId.isEmpty()) abortUpload(transferId);
    if (transfer->reply)
        transfer->reply->abort();
    m_model->setState(transferId, TransferModel::State::Cancelled);
    delete transfer;
}

void FileTransfer::fail(Transfer *transfer, const QString &reason)
{
    if (!transfer)
        return;
    const QString id = transfer->transferId;
    qCWarning(lcNet) << "Transfer" << id << "failed:" << reason;
    m_transfers.remove(id);
    if (transfer->upload && !transfer->fileId.isEmpty()) abortUpload(id);
    m_model->setState(id, TransferModel::State::Failed);
    Q_EMIT failed(id, reason);
    delete transfer;
}

void FileTransfer::finishUpload(Transfer *transfer)
{
    const QString id = transfer->transferId;
    m_transfers.remove(id);
    m_model->setState(id, TransferModel::State::Finished);
    proto::ChatAttachment attachment;
    attachment.set_file_id(transfer->fileId.toStdString());
    attachment.set_name(transfer->name.toStdString());
    attachment.set_size(transfer->size);
    attachment.set_mime(transfer->mime.toStdString());
    Q_EMIT uploaded(id, attachment, transfer->conversation, transfer->toUser);
    delete transfer;
}

void FileTransfer::startUpload(Transfer *transfer)
{
    proto::Envelope env = EnvelopeFactory::request();
    auto *offer = env.mutable_file_offer();
    offer->set_transfer_id(transfer->transferId.toStdString());
    offer->set_name(transfer->name.toStdString());
    offer->set_size(transfer->size);
    offer->set_sha256(transfer->sha256.toStdString());
    offer->set_mime(transfer->mime.toStdString());
    offer->set_conversation_id(transfer->conversation);
    offer->set_to_user_id(transfer->toUser);

    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this,
            [this, watcher, id = transfer->transferId] {
                watcher->deleteLater();
                Transfer *transfer = m_transfers.value(id);
                if (!transfer) {
                    // The user may have cancelled while the offer was in flight.
                    try {
                        if (watcher->result().has_file_accept()) abortUpload(id);
                    } catch (const std::exception &) {}
                    return;
                }
                proto::Envelope reply;
                try {
                    reply = watcher->result();
                } catch (const std::exception &ex) {
                    fail(transfer, QString::fromUtf8(ex.what()));
                    return;
                }
                if (reply.has_error()) {
                    fail(transfer, QString::fromStdString(reply.error().message()));
                    return;
                }
                if (reply.has_file_done() && reply.file_done().ok()) {
                    transfer->fileId = QString::fromStdString(reply.file_done().file_id());
                    finishUpload(transfer);
                    return;
                }
                if (!reply.has_file_accept()) {
                    fail(transfer, QStringLiteral("Unexpected offer reply"));
                    return;
                }
                const auto &accept = reply.file_accept();
                transfer->fileId = QString::fromStdString(accept.file_id());
                transfer->done = accept.resume_offset();
                if (accept.chunk_size() > 0)
                    transfer->chunkSize = accept.chunk_size();
                if (!transfer->file->seek(qint64(transfer->done))) {
                    fail(transfer, QStringLiteral("Cannot seek file"));
                    return;
                }
                m_model->updateProgress(id, transfer->done);
                if (transfer->done >= transfer->size) {
                    // Dedup: FileDone arrives as a separate event.
                    return;
                }
                sendNextChunks(m_transfers.value(id));
            });
    watcher->setFuture(m_network->request(env, 30000));
}

void FileTransfer::sendNextChunks(Transfer *transfer)
{
    if (!transfer || transfer->done >= transfer->size)
        return;

    const quint64 remaining = transfer->size - transfer->done;
    const quint64 take = qMin(remaining, quint64(transfer->chunkSize));
    const QByteArray data = transfer->file->read(qint64(take));
    if (quint64(data.size()) != take) {
        fail(transfer, QStringLiteral("Read failed"));
        return;
    }

    proto::Envelope env = EnvelopeFactory::request();
    auto *chunk = env.mutable_file_chunk();
    chunk->set_transfer_id(transfer->transferId.toStdString());
    chunk->set_offset(transfer->done);
    chunk->set_data(data.constData(), data.size());

    const QString id = transfer->transferId;
    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this, [this, watcher, id] {
        watcher->deleteLater();
        Transfer *transfer = m_transfers.value(id);
        if (!transfer)
            return;
        proto::Envelope reply;
        try {
            reply = watcher->result();
        } catch (const std::exception &ex) {
            fail(transfer, QString::fromUtf8(ex.what()));
            return;
        }
        if (reply.has_error()) {
            fail(transfer, QString::fromStdString(reply.error().message()));
            return;
        }
        if (reply.has_file_ack()) {
            transfer->done = reply.file_ack().received();
            m_model->updateProgress(id, transfer->done);
            Q_EMIT progress(id, transfer->done, transfer->size);
            sendNextChunks(m_transfers.value(id));
            return;
        }
        if (reply.has_file_done()) {
            if (!reply.file_done().ok()) {
                fail(transfer, QStringLiteral("Upload rejected"));
                return;
            }
            transfer->fileId = QString::fromStdString(reply.file_done().file_id());
            finishUpload(transfer);
            return;
        }
        fail(transfer, QStringLiteral("Unexpected chunk reply"));
    });
    watcher->setFuture(m_network->request(env, 60000));
}

void FileTransfer::onEvent(const proto::Envelope &envelope)
{
    if (!envelope.has_file_done())
        return;

    const QString id = QString::fromStdString(envelope.file_done().transfer_id());
    Transfer *transfer = m_transfers.value(id);
    if (!transfer || !transfer->upload)
        return;

    if (!envelope.file_done().ok()) {
        fail(transfer, QStringLiteral("Upload failed"));
        return;
    }

    transfer->fileId = QString::fromStdString(envelope.file_done().file_id());
    finishUpload(transfer);
}

} // namespace qm
