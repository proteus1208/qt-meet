#pragma once
#include <QMutex>
#include <QHash>

#include "dispatch/IHandler.h"
#include "storage/StorageTypes.h"

namespace qm {

class SessionRegistry;
class StorageManager;

/// Aim: direct and meeting chat: persist message, then deliver ChatEvt to every member's
/// connections (sender's other devices included). Attachments reference FileService file ids.
/// Handles: ChatSend, ChatHistoryReq.
class ChatService : public IHandler
{
public:
    ChatService(StorageManager *storage, SessionRegistry *sessions);

    MessageRecord publish(UserId author, ConversationId room, const QString &text, const FileRecord &file, MessageId replyTo = 0);
    void handle(const RequestContext &context, const proto::Envelope &envelope) override;

private:
    QMutex m_unlockMutex;
    QHash<UserId,qint64> m_unlockAfter;
    void onSend(const RequestContext &context, const proto::Envelope &envelope);
    void onHistory(const RequestContext &context, const proto::Envelope &envelope);

    StorageManager  *m_storage = nullptr;
    SessionRegistry *m_sessions = nullptr;
};

} // namespace qm
