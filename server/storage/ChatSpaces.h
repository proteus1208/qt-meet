#pragma once

#include "common/Ids.h"
#include "messages.pb.h"
#include <QSqlDatabase>

namespace qm {
QString profilePicture(const std::string &data);
// Called exclusively on the StorageManager database thread.
proto::SpaceList manageChatSpaces(QSqlDatabase db, UserId user, const proto::SpaceRequest &req, bool admin);
bool chatAccess(QSqlDatabase db, ConversationId id, UserId user, bool writing, QString *spaceTitle = nullptr, bool reacting = false);
}
