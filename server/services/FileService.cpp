#include "FileService.h"
#include <QMimeDatabase>

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

#include <string>

#include "common/EnvelopeFactory.h"
#include "common/Ids.h"
#include "common/Logger.h"
#include "net/SessionRegistry.h"
#include "storage/StorageManager.h"
#include "storage/Accounts.h"

namespace qm {

FileService::FileService(StorageManager *storage, SessionRegistry *sessions)
    : m_storage(storage)
    , m_sessions(sessions)
    , m_blobDir(storage->defaultAttachmentRoot())
{
    if (m_blobDir.isEmpty()) return;
    QDir().mkpath(m_blobDir);
    QDir().mkpath(m_blobDir + QStringLiteral("/.partial"));
}

void FileService::handle(const RequestContext &context, const proto::Envelope &envelope)
{
    switch (envelope.body_case()) {
    case proto::Envelope::kFileOffer:
        onOffer(context, envelope);
        break;
    case proto::Envelope::kFileDone: {
        const auto &done = envelope.file_done();
        const auto id = QString::fromStdString(done.transfer_id());
        QMutexLocker locker(&m_mutex);
        const auto upload = m_uploads.value(id);
        if (!done.ok() && upload && upload->conn == context.conn)
            m_uploads.remove(id);
        break;
    }
    case proto::Envelope::kFileChunk:
        onChunk(context, envelope);
        break;
    default:
        break;
    }
}

QString FileService::blobPathFor(const QString &sha256) const
{
    const QString hex = sha256.trimmed().toLower();
    if (hex.size() < 4)
        return m_blobDir + QLatin1Char('/') + hex;
    return m_blobDir + QLatin1Char('/') + hex.left(2) + QLatin1Char('/') + hex.mid(2);
}

void FileService::abortUploadsOf(ConnId conn)
{
    QMutexLocker locker(&m_mutex);
    for (auto it = m_uploads.begin(); it != m_uploads.end();) {
        if (it.value()->conn != conn) {
            ++it;
            continue;
        }
        it = m_uploads.erase(it);
    }
}

void FileService::onOffer(const RequestContext &context, const proto::Envelope &envelope)
{
    const auto &offer = envelope.file_offer();
    const QString transferId = QString::fromStdString(offer.transfer_id());
    const QString name = QString::fromStdString(offer.name());
    const QString sha = QString::fromStdString(offer.sha256()).trimmed().toLower();
    const QString mime = QString::fromStdString(offer.mime());
    const quint64 size = offer.size();

    if (offer.conversation_id() && !m_storage->isMember(offer.conversation_id(),context.user,true).result()) {
        m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_FORBIDDEN,
            QObject::tr("You do not have permission to upload to this conversation.")));
        return;
    }

    static const QRegularExpression hex("^[a-f0-9]{64}$");
    if (transferId.isEmpty() || name.isEmpty() || sha.size() != 64 || !hex.match(sha).hasMatch() || size == 0) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_INVALID,
                                                      QStringLiteral("Invalid file offer")));
        return;
    }

    const auto limit=m_storage->storageLimit(context.user).result();
    if (limit<=0 || size>quint64(limit)) {
        m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_FORBIDDEN,
            limit<=0 ? QObject::tr("Storage is currently unavailable.") :
                       QObject::tr("This file exceeds your %1 GB storage limit. Choose a smaller file.").arg(limit/1e9,0,'g',9)));
        return;
    }
    const auto adminRoom=m_storage->adminDirect(context.user,offer.conversation_id(),offer.to_user_id()).result();
    if (size>quint64(std::numeric_limits<qint64>::max()) || (!adminRoom && (!m_storage->meter(context.user,accounts::attachmentTraffic(mime),1,size,true).result()
        || (mime.startsWith("video/") && !m_storage->meter(context.user,"videos",1,size,true).result())
        || (mime.startsWith("image/") && !m_storage->meter(context.user,"images",1,size,true).result())))) {
        m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_FORBIDDEN,
            QObject::tr("Not enough network allowance for this file. Check Wallet.")));
        return;
    }
    const QString fileId = Ids::uuid();
    const QString folder=m_storage->attachmentRoot(qint64(size),sha).result();
    if (folder.isEmpty()) {
        m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_FORBIDDEN,
            QObject::tr("No server attachment folder has enough space. Contact the administrator.")));
        return;
    }
    const QString finalPath=folder+"/"+sha.left(2)+"/"+sha.mid(2);
    FileRecord record;
    record.fileId = fileId;
    record.name = name;
    record.mime = mime;
    record.sha256 = sha;
    record.blobPath = finalPath;
    record.size = size;
    record.owner = context.user;
    record.adminRoom = adminRoom;
    record.uploadRoom = offer.conversation_id();

    // Reuse verified content for this owner, keeping each attachment's name and id separate.
    if (auto existing = m_storage->fileBySha(sha).result();
        existing && existing->complete && existing->owner == context.user && existing->size == size
        && QFileInfo(finalPath).size() == qint64(size)) {
        record.received = size;
        record.complete = true;
        proto::Envelope done = EnvelopeFactory::reply(envelope);
        auto *body = done.mutable_file_done();
        body->set_transfer_id(transferId.toStdString());
        body->set_file_id(fileId.toStdString());
        const auto detected=QMimeDatabase().mimeTypeForFile(finalPath,QMimeDatabase::MatchContent).name();
        if (detected.startsWith("image/") || detected.startsWith("video/")) record.mime=detected;
        body->set_ok(m_storage->saveFile(record,true).result());
        body->set_error(body->ok() ? proto::ERR_NONE : proto::ERR_INTERNAL);
        m_sessions->sendToConn(context.conn, done);
        return;
    }

    auto upload = std::make_shared<Upload>();
    upload->record = record;
    upload->conn = context.conn;
    upload->size = size;
    upload->received = 0;
    upload->expectedSha = sha;
    upload->file = std::make_unique<QTemporaryFile>(folder + "/.partial/" + fileId + "-XXXXXX");
    upload->hash = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);

    if (!upload->file->open()) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_INTERNAL,
                                                      QStringLiteral("Cannot open temp file")));
        return;
    }

    {
        QMutexLocker locker(&m_mutex);
        if (m_uploads.contains(transferId)) {
            m_sessions->sendToConn(context.conn, EnvelopeFactory::error(
                envelope, proto::ERR_CONFLICT, QStringLiteral("Transfer id already in use")));
            return;
        }
        m_uploads.insert(transferId, upload);
    }

    proto::Envelope accept = EnvelopeFactory::reply(envelope);
    auto *body = accept.mutable_file_accept();
    body->set_transfer_id(transferId.toStdString());
    body->set_file_id(fileId.toStdString());
    body->set_resume_offset(0);
    body->set_chunk_size(ChunkSize);
    m_sessions->sendToConn(context.conn, accept);
}

void FileService::onChunk(const RequestContext &context, const proto::Envelope &envelope)
{
    const auto &chunk = envelope.file_chunk();
    const QString transferId = QString::fromStdString(chunk.transfer_id());
    const quint64 offset = chunk.offset();
    const std::string &bytes = chunk.data();
    const QByteArray data(bytes.data(), int(bytes.size()));

    std::shared_ptr<Upload> upload;
    {
        QMutexLocker locker(&m_mutex);
        upload = m_uploads.value(transferId);
    }
    if (!upload || upload->conn != context.conn) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_NOT_FOUND,
                                                      QStringLiteral("Unknown transfer")));
        return;
    }

    QMutexLocker uploadLock(&upload->lock);
    if (offset != upload->received) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_INVALID,
                                                      QStringLiteral("Unexpected chunk offset")));
        return;
    }
    if (upload->received + quint64(data.size()) > upload->size) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_INVALID,
                                                      QStringLiteral("Chunk past end of file")));
        return;
    }

    if (upload->file->write(data) != data.size()) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_INTERNAL,
                                                      QStringLiteral("Write failed")));
        return;
    }
    upload->hash->addData(data);
    upload->received += quint64(data.size());

    if (upload->received < upload->size) {
        proto::Envelope ack = EnvelopeFactory::reply(envelope);
        auto *body = ack.mutable_file_ack();
        body->set_transfer_id(transferId.toStdString());
        body->set_received(upload->received);
        m_sessions->sendToConn(context.conn, ack);
        return;
    }

    const bool ok = finish(transferId, *upload);
    proto::Envelope done = EnvelopeFactory::reply(envelope);
    auto *body = done.mutable_file_done();
    body->set_transfer_id(transferId.toStdString());
    body->set_file_id(upload->record.fileId.toStdString());
    body->set_ok(ok);
    body->set_error(ok ? proto::ERR_NONE : proto::ERR_INVALID);
    m_sessions->sendToConn(context.conn, done);
}

bool FileService::finish(const QString &transferId, Upload &upload)
{
    {
        QMutexLocker locker(&m_mutex);
        if (m_uploads.value(transferId).get() != &upload) return false;
        m_uploads.remove(transferId);
    }
    if (!upload.file->flush()) return false;
    upload.file->close();
    const auto digest = QString::fromLatin1(upload.hash->result().toHex());
    if (digest != upload.expectedSha) return false;

    // Temporary files are on the same volume. Never publish a partial copy.
    const QString finalPath = upload.record.blobPath;
    if (!QDir().mkpath(QFileInfo(finalPath).absolutePath())) return false;
    if (!QFile::exists(finalPath) && upload.file->rename(finalPath))
        upload.file->setAutoRemove(false);
    if (QFileInfo(finalPath).size() != qint64(upload.size)) return false;
    upload.record.complete = true;
    upload.record.received = upload.size;
    const auto detected=QMimeDatabase().mimeTypeForFile(finalPath,QMimeDatabase::MatchContent).name();
    if (detected.startsWith("image/") || detected.startsWith("video/")) upload.record.mime=detected;
    return m_storage->saveFile(upload.record,true).result();
}

} // namespace qm
