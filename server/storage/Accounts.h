#pragma once
#include <QSqlDatabase>
#include <QVariantMap>
#include "StorageTypes.h"
#include "messages.pb.h"

namespace qm::accounts {
QStringList schema();
struct Change {
    QVariantMap state;
    QString error;
    bool broadcast=false;
    QList<QPair<ConversationId,MessageId>> removedPins;
    QList<QPair<UserId,proto::ChatEvt>> notices;
};
Change execute(QSqlDatabase db, UserId user, const QVariantMap &request, bool admin);
// Use one classification for upload offers, committed files and HTTP reads.
QString attachmentTraffic(const QString &mime,bool download=false);
// Called on the serialized storage thread. A negative count is never a refund.
bool meter(QSqlDatabase db,UserId user,const QString &kind,qint64 count,qint64 bytes,bool checkOnly=false);
} // namespace qm::accounts
