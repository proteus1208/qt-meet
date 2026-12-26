#pragma once
#include "common/Ids.h"
#include "messages.pb.h"
#include <QSqlDatabase>
#include <QVariantMap>
#include <optional>

namespace qm {
// Database worker only. The audit API deliberately has no network message type.
bool archiveMessages(QSqlDatabase db, ConversationId room, MessageId message, UserId author);
std::optional<proto::ChatSearchRes> searchVisible(QSqlDatabase db, UserId viewer,const proto::ChatSearchReq &request);
QVariantMap auditMessages(QSqlDatabase db, ConversationId room, const QString &query, bool removedOnly, MessageId after,int category=0,qint64 fromMs=0,qint64 untilMs=0,bool hideDeleted=false);
} // namespace qm
