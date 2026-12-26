#pragma once

#include "StorageManager.h"
#include <QSqlDatabase>

namespace qm::attachments {
// All calls run on the serialized storage worker. Never issue notifications
// or unlink content until the corresponding SQL changes have committed.
QString selectFolder(QSqlDatabase db,const QString &root,qint64 size,const QString &hash);
QString setFolder(QSqlDatabase db,const QString &root,QString path,qint64 quota,bool create);
void reclaim(QSqlDatabase db,const QString &root,const QStringList &hashes);
qint64 limit(QSqlDatabase db,UserId owner);
bool endMeeting(QSqlDatabase db,const QString &root,StorageManager &store,const QString &meeting);
bool save(QSqlDatabase db,const QString &root,StorageManager &store,const FileRecord &file,bool bill);
QVariantList volumes(QSqlDatabase db,const QString &root);
QVariantMap report(QSqlDatabase db,const QString &root,StorageManager &store,StorageManager::Cleanup mode,qint64 now);
}
