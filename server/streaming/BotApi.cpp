#include "HttpMediaServer.h"
#include "common/EnvelopeFactory.h"
#include "net/SessionRegistry.h"
#include "services/ChatService.h"
#include "storage/StorageManager.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QSaveFile>
#include <QTcpSocket>
#include <QTimer>

namespace qm {
void HttpMediaServer::apiReply(QTcpSocket *socket, int code, const QJsonValue &value)
{
    const bool ok = code==200;
    QJsonObject data{{"ok",ok},{ok ? "result" : "error",value}};
    writeResponse(socket,code,ok ? "OK" : "Error","application/json",
                  QJsonDocument(data).toJson(QJsonDocument::Compact),{{"Cache-Control","no-store"}});
    socket->disconnectFromHost();
}

void HttpMediaServer::beginBotRequest(QTcpSocket *socket, const HttpRequest &req)
{
    // The media listener speaks cleartext HTTP. Never accept bot keys over the LAN.
    if (!m_chat || !m_sessions || !socket->peerAddress().isLoopback())
        return apiReply(socket,403,"local_only");
    const auto auth = req.headers.value("authorization");
    const auto key = auth.startsWith("Bearer ") ? auth.mid(7) : QByteArray{};
    const auto id = key.size()==67 ? m_storage->botByKey(key).result() : 0;
    if (!id) return apiReply(socket,401,"invalid_or_restricted_bot");
    if (m_sessions->activity(id,true)>120) return apiReply(socket,429,"rate_limit");
    if (req.method=="GET") return serveBotRequest(socket,req,id,{});
    if (req.method!="POST") return apiReply(socket,405,"method");
    bool valid = false;
    const qint64 length = req.headers.value("content-length").toLongLong(&valid);
    if (!valid || length<1 || req.headers.contains("transfer-encoding"))
        return apiReply(socket,400,"content_length_required");
    if (length > (req.path=="/api/v1/sendFile" ? 8*1024*1024 : 65536))
        return apiReply(socket,413,"body_too_large");
    if (m_uploads>=4) return apiReply(socket,429,"busy");
    ++m_uploads;
    connect(socket,&QObject::destroyed,this,[this] { --m_uploads; });
    auto read = [this,socket,req,key,id,length] {
        if (socket->property("apiComplete").toBool() || socket->bytesAvailable()<length) return;
        socket->setProperty("apiComplete",true);
        if (m_storage->botByKey(key).result()!=id) return apiReply(socket,401,"invalid_or_restricted_bot");
        serveBotRequest(socket,req,id,socket->read(length));
    };
    socket->setReadBufferSize(length);
    if (req.headers.value("expect").toLower()=="100-continue")
        socket->write("HTTP/1.1 100 Continue\r\n\r\n");
    connect(socket,&QTcpSocket::readyRead,this,read);
    QTimer::singleShot(30000,socket,[socket] { if (!socket->property("apiComplete").toBool()) socket->abort(); });
    read();
}

void HttpMediaServer::serveBotRequest(QTcpSocket *socket, const HttpRequest &req, UserId id, const QByteArray &body)
{
    auto param = [&](const QString &key){return req.query.queryItemValue(key,QUrl::FullyDecoded);};
    const auto method = req.path.mid(8);
    const bool post = req.method=="POST";
    const auto json = post && method!="sendFile" ? QJsonDocument::fromJson(body).object() : QJsonObject{};
    auto chatId = param("chat_id").toULongLong();
    if (post && method!="sendFile") chatId = json["chat_id"].toVariant().toULongLong();
    const auto chats = m_storage->spaces(id,{}).result();
    if (!chats.error().empty()) return apiReply(socket,500,"storage");
    const proto::ChatSpace *room = nullptr;
    if (!post && method=="getMe") {
        const auto user = m_storage->userById(id).result();
        if (!user) return apiReply(socket,401,"invalid_bot");
        return apiReply(socket,200,QJsonObject{{"id",QString::number(id)},{"name",user->displayName}});
    }
    QJsonArray rows;
    for (const auto &s : chats.spaces()) {
        if (s.news()) continue;
        if (s.id()==chatId) room=&s;
        if (!post && method=="getChats")
            rows.append(QJsonObject{{"id",QString::number(s.id())},{"name",QString::fromStdString(s.title())},
                {"channel",s.channel()},{"member",s.member()},{"pending",s.pending()},{"writable",s.writable()}});
    }
    if (!post && method=="getChats") return apiReply(socket,200,rows);
    if (post && method=="requestJoin" && room) {
        proto::SpaceRequest request;
        request.set_id(chatId);
        request.set_action(proto::SpaceRequest::APPLY);
        const auto result = m_storage->spaces(id,request).result();
        if (!result.error().empty()) return apiReply(socket,400,"cannot_apply");
        auto event=EnvelopeFactory::event();
        event.mutable_spaces_changed();
        m_sessions->sendTo(room->owner(),event);
        return apiReply(socket,200,"pending");
    }
    if (!post && method=="getFile") {
        const auto fileId = param("file_id");
        const auto file = m_storage->fileById(fileId).result();
        if (!file || !file->complete || !m_storage->canReadFile(fileId,id).result())
            return apiReply(socket,404,"file_unavailable");
        serveFileRange(socket,file->blobPath,req);
        if (!socket->property("qm_streaming").toBool()) socket->disconnectFromHost();
        return;
    }
    if (!room || !room->member()) return apiReply(socket,403,"membership_required");
    if (!post && method=="getHistory") {
        const int limit = qBound(1,param("limit").isEmpty()?50:param("limit").toInt(),100);
        const auto messages=m_storage->history(chatId,param("before").toULongLong(),limit).result();
        for (const auto &m : messages) {
            QJsonObject row{{"id",QString::number(m.id)},{"sender_id",QString::number(m.fromUser)},
                            {"name",m.fromName},{"timestamp_ms",m.timestampMs},{"deleted",m.deleted}};
            if (!m.deleted) {
                row["text"]=m.text;
                if (!m.fileId.isEmpty()) row["file_id"]=m.fileId;
            }
            rows.append(row);
        }
        return apiReply(socket,200,rows);
    }
    if (!post || (method!="sendMessage" && method!="sendFile")) return apiReply(socket,404,"unknown_method");
    if (!room->writable()) return apiReply(socket,403,"writer_required");
    QString text = json["text"].toString().trimmed();
    FileRecord file;
    if (method=="sendFile") {
        file.name = QFileInfo(param("name")).fileName().trimmed();
        if (file.name.isEmpty() || file.name.size()>200 || file.name=="." || file.name=="..")
            return apiReply(socket,400,"invalid_name");
        file.owner=id;
        file.fileId=Ids::uuid();
        file.sha256=QString::fromLatin1(QCryptographicHash::hash(body,QCryptographicHash::Sha256).toHex());
        file.size=file.received=body.size();
        file.mime=QMimeDatabase().mimeTypeForFileNameAndData(file.name,body.left(8192)).name();
        const auto root=m_storage->attachmentRoot(file.size,file.sha256).result();
        if (root.isEmpty()) return apiReply(socket,507,"storage_full");
        const auto dir=root+"/"+file.sha256.left(2);
        file.blobPath=dir+"/"+file.sha256.mid(2);
        if (!QDir().mkpath(dir)) return apiReply(socket,500,"storage");
        if (!QFileInfo::exists(file.blobPath)) {
            QSaveFile out(file.blobPath);
            if (!out.open(QIODevice::WriteOnly) || out.write(body)!=body.size() || !out.commit())
                return apiReply(socket,500,"storage");
        }
        file.complete=true;
        if (!m_storage->saveFile(file).result()) return apiReply(socket,500,"storage");
    } else if (text.isEmpty() || text.size()>8192) return apiReply(socket,400,"invalid_text");
    const auto saved = m_chat->publish(id,chatId,text,file);
    if (!saved.id) return apiReply(socket,403,"cannot_publish");
    apiReply(socket,200,QJsonObject{{"message_id",QString::number(saved.id)},{"file_id",saved.fileId}});
}
} // namespace qm
