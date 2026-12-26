#pragma once

#include "common/Ids.h"
#include "messages.pb.h"
#include <QSqlDatabase>

namespace qm {
QString identityError(QSqlDatabase db, const QString &handle, const QString &title,
                      qint64 chat = 0, qint64 multiGroup = 0);
QString profilePicture(const std::string &data,bool emoji=false);
// Called exclusively on the StorageManager database thread.
proto::SpaceList manageChatSpaces(QSqlDatabase db, UserId user, const proto::SpaceRequest &req, bool admin);
bool chatAccess(QSqlDatabase db, ConversationId id, UserId user, bool writing, QString *spaceTitle = nullptr, bool reacting = false);
}
