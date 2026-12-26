#include "MeetingService.h"

#include <QDateTime>
#include <QFutureWatcher>

#include "common/EnvelopeFactory.h"
#include "common/Ids.h"
#include "common/Logger.h"
#include "net/SessionRegistry.h"
#include "storage/StorageManager.h"
#include "streaming/Sfu.h"

namespace qm {

MeetingService::MeetingService(StorageManager *storage, SessionRegistry *sessions, Sfu *sfu,
                               QObject *parent)
    : QObject(parent)
    , m_storage(storage)
    , m_sessions(sessions)
    , m_sfu(sfu)
{
    if (m_sfu) {
        connect(m_sfu, &Sfu::signalForUser, this, &MeetingService::onSfuSignal);
        connect(m_sfu,&Sfu::mediaUsage,this,[this](const QString &room,quint64 user,const QString &kind,qint64 bytes) {
            if (kind=="channels") return;
            auto *watcher=new QFutureWatcher<bool>(this);
            connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,room,user] {
                watcher->deleteLater();
                if (watcher->result()) return;
                {
                    QMutexLocker lock(&m_mutex);
                    if (!m_rooms.contains(room) || !m_rooms[room].members.contains(user)) return;
                }
                leaveRoom(room,user,true);
                auto e=EnvelopeFactory::event();
                e.mutable_call_hangup()->set_call_id(room.toStdString());
                e.mutable_call_hangup()->set_reason("Network allowance reached.");
                m_sessions->sendTo(user,e);
            });
            watcher->setFuture(m_storage->meter(user,kind,0,bytes));
        });
    }
}

void MeetingService::handle(const RequestContext &context, const proto::Envelope &envelope)
{
    switch (envelope.body_case()) {
    case proto::Envelope::kCallInvite:
        onCallInvite(context, envelope);
        break;
    case proto::Envelope::kCallAnswer:
        onCallAnswer(context, envelope);
        break;
    case proto::Envelope::kCallHangup:
        onCallHangup(context, envelope);
        break;
    case proto::Envelope::kRtcSignal:
        onRtcSignal(context, envelope);
        break;
    case proto::Envelope::kMediaState:
        onMediaState(context, envelope);
        break;
    case proto::Envelope::kHuddle: {
        const auto id=envelope.huddle().group_id();
        if (!id || !context.user || !m_storage->isMember(id,context.user).result()) break;
        QList<Room> rooms;
        {
            QMutexLocker guard(&m_mutex);
            for (const auto &room:std::as_const(m_rooms)) if (room.group==id) rooms.append(room);
        }
        for (const auto &room:rooms) updateHuddle(room,0,context.user);
        break;
    }
    case proto::Envelope::kMeetingCreate:
        onMeetingCreate(context, envelope);
        break;
    case proto::Envelope::kMeetingJoin:
        onMeetingJoin(context, envelope);
        break;
    case proto::Envelope::kMeetingLeave:
        onMeetingLeave(context, envelope);
        break;
    default:
        break;
    }
}

void MeetingService::onUserOffline(UserId user)
{
    if (m_sfu)
        m_sfu->removeEverywhere(user);

    QMutexLocker locker(&m_mutex);
    QStringList toLeave;
    for (auto it = m_rooms.begin(); it != m_rooms.end(); ++it) {
        if (it->members.contains(user))
            toLeave.append(it.key());
    }
    locker.unlock();
    for (const QString &roomId : toLeave)
        leaveRoom(roomId, user, true);
}

void MeetingService::onSfuSignal(UserId user, const proto::RtcSignal &signal)
{
    proto::Envelope env = EnvelopeFactory::event();
    *env.mutable_rtc_signal() = signal;
    m_sessions->sendTo(user, env);
}

void MeetingService::onCallInvite(const RequestContext &context, const proto::Envelope &envelope)
{
    const auto &inv = envelope.call_invite();
    const UserId to = inv.to_user_id();
    if (to == 0 || to == context.user) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_INVALID,
                                                      QStringLiteral("Invalid callee")));
        return;
    }
    if (!m_sessions->isOnline(to) || m_storage->blocked(context.user,to).result()) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_NOT_FOUND,
                                                      QStringLiteral("User offline")));
        return;
    }

    if (!m_storage->meter(context.user,"calls",1,0,true).result() || !m_storage->meter(to,"calls",1,0,true).result()) {
        m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_FORBIDDEN,
            QStringLiteral("A participant has reached their network allowance.")));
        return;
    }
    QString callId = QString::fromStdString(inv.call_id());
    if (callId.isEmpty())
        callId = Ids::uuid();

    {
        QMutexLocker locker(&m_mutex);
        if (m_rooms.contains(callId)) {
            m_sessions->sendToConn(context.conn, EnvelopeFactory::error(envelope, proto::ERR_BUSY,
                                      QStringLiteral("Call already exists")));
            return;
        }
        Room room;
        room.roomId = callId;
        room.host = context.user;
        room.members = {context.user, to};
        room.isCall = true;
        const bool video = inv.kind() == proto::CALL_VIDEO;
        room.media.insert(context.user, {true, video});
        room.media.insert(to, {true, video});
        m_rooms.insert(callId, room);
    }

    proto::Envelope forward = EnvelopeFactory::event();
    auto *out = forward.mutable_call_invite();
    out->set_call_id(callId.toStdString());
    out->set_from_user_id(context.user);
    out->set_to_user_id(to);
    out->set_kind(inv.kind());
    out->set_from_display_name(m_sessions->displayName(context.user).toStdString());
    m_sessions->sendTo(to, forward);

    proto::Envelope ack = EnvelopeFactory::reply(envelope);
    *ack.mutable_call_invite() = *out;
    m_sessions->sendToConn(context.conn, ack);

    qCInfo(lcApp) << "Call invite" << callId << "from" << context.user << "to" << to;
}

void MeetingService::onCallAnswer(const RequestContext &context, const proto::Envelope &envelope)
{
    const auto &ans = envelope.call_answer();
    const QString callId = QString::fromStdString(ans.call_id());

    Room room;
    {
        QMutexLocker locker(&m_mutex);
        if (!m_rooms.contains(callId)) {
            m_sessions->sendToConn(context.conn,
                                   EnvelopeFactory::error(envelope, proto::ERR_NOT_FOUND,
                                                          QStringLiteral("Unknown call")));
            return;
        }
        room = m_rooms.value(callId);
        if (!room.isCall || room.host==context.user || room.accepted) return;
        if (!room.members.contains(context.user)) {
            m_sessions->sendToConn(context.conn,
                                   EnvelopeFactory::error(envelope, proto::ERR_FORBIDDEN,
                                                          QStringLiteral("Not a participant")));
            return;
        }
        if (ans.accepted()) {
            if (!m_storage->admitCall(room.host,context.user).result()) {
                locker.unlock();
                leaveRoom(callId,context.user,true);
                auto event=EnvelopeFactory::event();
                event.mutable_call_hangup()->set_call_id(ans.call_id());
                event.mutable_call_hangup()->set_reason("Network allowance reached.");
                m_sessions->sendTo(context.user,event);
                return;
            }
            m_rooms[callId].accepted=true;
        }
    }

    for (UserId member : room.members) {
        if (member == context.user)
            continue;
        proto::Envelope forward = EnvelopeFactory::event();
        *forward.mutable_call_answer() = ans;
        m_sessions->sendTo(member, forward);
    }

    if (!ans.accepted()) {
        leaveRoom(callId, context.user, false);
        return;
    }

    if (m_sfu) {
        m_sfu->openRoom(callId,"calls");
        for (UserId member : room.members)
            m_sfu->addParticipant(callId, member);
    }
    qCInfo(lcApp) << "Call accepted" << callId;
}

void MeetingService::onCallHangup(const RequestContext &context, const proto::Envelope &envelope)
{
    const QString callId = QString::fromStdString(envelope.call_hangup().call_id());
    Room room;
    {
        QMutexLocker locker(&m_mutex);
        room = m_rooms.value(callId);
    }
    for (UserId member : room.members) {
        if (member == context.user)
            continue;
        proto::Envelope forward = EnvelopeFactory::event();
        *forward.mutable_call_hangup() = envelope.call_hangup();
        m_sessions->sendTo(member, forward);
    }
    leaveRoom(callId, context.user, false);
}

void MeetingService::onRtcSignal(const RequestContext &context, const proto::Envelope &envelope)
{
    if (m_sfu)
        m_sfu->applySignal(context.user, envelope.rtc_signal());
}

void MeetingService::onMediaState(const RequestContext &context, const proto::Envelope &envelope)
{
    const auto &state = envelope.media_state();
    const QString roomId = QString::fromStdString(state.session_id());

    Room room;
    {
        QMutexLocker locker(&m_mutex);
        if (!m_rooms.contains(roomId) || !m_rooms[roomId].members.contains(context.user))
            return;
        auto &media = m_rooms[roomId].media[context.user];
        media.audioOn = state.audio_on();
        media.videoOn = state.video_on();
        media.screenOn = state.screen_on();
        media.recording = state.recording();
        room = m_rooms.value(roomId);
    }

    proto::ParticipantEvt evt;
    evt.set_meeting_id(roomId.toStdString());
    evt.set_change(proto::ParticipantEvt::UPDATED);
    *evt.mutable_participant() = makeParticipant(room, context.user);
    notifyParticipants(room, evt);
}

void MeetingService::updateHuddle(const Room &room,int level,UserId only)
{
    if (!room.group || !room.card) return;
    auto env=EnvelopeFactory::event();
    auto *h=env.mutable_huddle();
    h->set_group_id(room.group);
    h->set_message_id(room.card);
    h->set_members(room.members.size());
    h->set_level(level);
    if (!room.members.isEmpty()) h->set_code(room.code.toStdString());
    if (only) m_sessions->sendTo(only,env);
    else m_sessions->broadcast(m_storage->members(room.group).result(),env);
}

void MeetingService::speaking(const QString &id,int level)
{
    Room active;
    {
        QMutexLocker lock(&m_mutex);
        auto it=m_rooms.find(id);
        const auto now=QDateTime::currentMSecsSinceEpoch();
        if (it==m_rooms.end() || !it->group || now-it->lastPulse<350) return;
        it->lastPulse=now;
        active=*it;
    }
    updateHuddle(active,level);
}

void MeetingService::onMeetingCreate(const RequestContext &context, const proto::Envelope &envelope)
{
    const auto &req = envelope.meeting_create();
    const QString title = QString::fromStdString(req.title()).trimmed();
    const bool video = req.video();

    QString code;
    for (int attempt = 0; attempt < 8; ++attempt) {
        code = Ids::meetingCode(8);
        if (!m_storage->meetingByCode(code).result())
            break;
        code.clear();
    }
    if (code.isEmpty()) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_INTERNAL,
                                                      QStringLiteral("Cannot allocate meeting code")));
        return;
    }

    const ConversationId conversation =
        m_storage->createMeetingConversation(QList<UserId>{context.user}).result();
    if (conversation == 0) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_INTERNAL,
                                                      QStringLiteral("Cannot create meeting chat")));
        return;
    }

    const QString meetingId = Ids::uuid();
    MeetingRecord record;
    record.meetingId = meetingId;
    record.code = code;
    record.title = title.isEmpty() ? QStringLiteral("Meeting") : title;
    record.host = context.user;
    record.conversationId = conversation;
    record.active = true;
    record.createdMs = QDateTime::currentMSecsSinceEpoch();
    if (!m_storage->saveMeeting(record).result()) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_INTERNAL,
                                                      QStringLiteral("Cannot save meeting")));
        return;
    }

    if (!m_storage->meter(context.user,"meetings",1,0).result()) {
        m_storage->closeMeeting(meetingId).result();
        m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_FORBIDDEN,
            QStringLiteral("Network allowance reached. Check Wallet.")));
        return;
    }
    Room room;
    room.roomId = meetingId;
    room.code = code;
    room.title = record.title;
    room.host = context.user;
    room.conversationId = conversation;
    room.members = {context.user};
    room.media.insert(context.user, {true, video});
    room.isCall = false;
    room.group=req.group_id();
    if (room.group) {
        MessageRecord message;
        message.fromUser=context.user;
        message.conversationId=room.group;
        message.clientMsgId=Ids::uuid();
        message.text=QStringLiteral("Group huddle");
        message.transferKind=QStringLiteral("huddle");
        const auto saved=m_storage->saveMessage(message).result();
        if (!saved.id) {
            m_storage->closeMeeting(meetingId).waitForFinished();
            m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_FORBIDDEN,
                QStringLiteral("Only members of a group can start a huddle.")));
            return;
        }
        room.card=saved.id;
        auto e=EnvelopeFactory::event();
        auto *evt=e.mutable_chat_evt();
        evt->set_conversation_id(room.group);
        evt->set_message_id(saved.id);
        evt->set_space_title(saved.spaceTitle.toStdString());
        evt->set_from_user_id(context.user);
        evt->set_from_display_name(m_sessions->displayName(context.user).toStdString());
        evt->set_timestamp_ms(saved.timestampMs);
        evt->set_transfer_kind("huddle");
        evt->set_text("Group huddle");
        m_sessions->broadcast(m_storage->members(room.group).result(),e);
    }

    {
        QMutexLocker locker(&m_mutex);
        m_rooms.insert(meetingId, room);
        m_codeToRoom.insert(code.toUpper(), meetingId);
    }

    if (m_sfu) {
        m_sfu->openRoom(meetingId,"meetings");
        m_sfu->addParticipant(meetingId, context.user);
    }

    proto::Envelope created = EnvelopeFactory::reply(envelope);
    auto *out = created.mutable_meeting_created();
    out->set_meeting_id(meetingId.toStdString());
    out->set_code(code.toStdString());
    m_sessions->sendToConn(context.conn, created);

    // Full join snapshot as an event so the client can start media without correlating replies.
    proto::Envelope joined = EnvelopeFactory::event();
    *joined.mutable_meeting_joined() = makeJoined(room);
    updateHuddle(room);
    m_sessions->sendTo(context.user, joined);

    qCInfo(lcApp) << "Meeting created" << meetingId << "code" << code << "host" << context.user;
}

void MeetingService::onMeetingJoin(const RequestContext &context, const proto::Envelope &envelope)
{
    const auto &req = envelope.meeting_join();
    const QString code = QString::fromStdString(req.code()).trimmed().toUpper();
    if (code.isEmpty()) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_INVALID,
                                                      QStringLiteral("Missing meeting code")));
        return;
    }

    Room room;
    QString error;
    if (!ensureRoomLoaded(code, &room, &error)) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_NOT_FOUND, error));
        return;
    }

    {
        QMutexLocker locker(&m_mutex);
        auto it = m_rooms.find(room.roomId);
        if (it == m_rooms.end()) {
            m_sessions->sendToConn(context.conn,
                                   EnvelopeFactory::error(envelope, proto::ERR_NOT_FOUND,
                                                          QStringLiteral("Meeting ended")));
            return;
        }
        if (it->group && !m_storage->isMember(it->group,context.user).result()) {
            m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_FORBIDDEN,
                QStringLiteral("This huddle is for group members.")));
            return;
        }
        if (it->members.contains(context.user)) {
            room = *it;
        } else {
            if (it->members.size() >= kMaxMeetingMembers) {
                m_sessions->sendToConn(context.conn,
                                       EnvelopeFactory::error(envelope, proto::ERR_BUSY,
                                                              QStringLiteral("Meeting is full")));
                return;
            }
            if (!m_storage->meter(context.user,"meetings",1,0).result()) {
                m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_FORBIDDEN,
                    QStringLiteral("Network allowance reached. Check Wallet.")));
                return;
            }
            if (it->conversationId && !m_storage->addMember(it->conversationId,context.user).result()) {
                m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_INTERNAL,
                    QStringLiteral("Unable to join meeting chat")));
                return;
            }
            it->members.insert(context.user);
            it->media.insert(context.user, {req.audio(), req.video()});
            room = *it;
        }
    }

    if (m_sfu) {
        m_sfu->openRoom(room.roomId,"meetings");
        m_sfu->addParticipant(room.roomId, context.user);
    }

    proto::Envelope reply = EnvelopeFactory::reply(envelope);
    *reply.mutable_meeting_joined() = makeJoined(room);
    m_sessions->sendToConn(context.conn, reply);

    proto::ParticipantEvt evt;
    evt.set_meeting_id(room.roomId.toStdString());
    evt.set_change(proto::ParticipantEvt::JOINED);
    *evt.mutable_participant() = makeParticipant(room, context.user);
    notifyParticipants(room, evt, context.user);
    updateHuddle(room);

    qCInfo(lcApp) << "Meeting join" << room.roomId << "user" << context.user;
}

void MeetingService::onMeetingLeave(const RequestContext &context, const proto::Envelope &envelope)
{
    const QString meetingId = QString::fromStdString(envelope.meeting_leave().meeting_id());
    if (meetingId.isEmpty())
        return;
    leaveRoom(meetingId, context.user, true);
}

void MeetingService::leaveRoom(const QString &roomId, UserId user, bool notifyLeft)
{
    Room before;
    Room remaining;
    bool roomGone = false;
    bool wasMeeting = false;
    {
        QMutexLocker locker(&m_mutex);
        auto it = m_rooms.find(roomId);
        if (it == m_rooms.end() || !it->members.contains(user))
            return;

        before = *it;
        wasMeeting = !it->isCall;
        it->members.remove(user);
        it->media.remove(user);
        if (wasMeeting && !it->members.isEmpty() && m_storage)
            m_storage->leaveMeetingChat(before.conversationId,user).waitForFinished();

        if (it->members.isEmpty() || it->isCall) {
            if (!it->code.isEmpty())
                m_codeToRoom.remove(it->code.toUpper());
            m_rooms.erase(it);
            roomGone = true;
        } else {
            remaining = *it;
        }
    }

    if (m_sfu) {
        if (roomGone)
            m_sfu->closeRoom(roomId);
        else
            m_sfu->removeParticipant(roomId, user);
    }

    if (before.group) {
        if (roomGone) before.members.clear();
        updateHuddle(roomGone ? before : remaining);
    }
    if (roomGone && wasMeeting && m_storage && !m_storage->closeMeeting(roomId).result())
        qCWarning(lcApp) << "Meeting cleanup queued for recovery" << roomId;

    // 1:1 call: when a peer disconnects / goes offline, hang up the remaining side.
    if (notifyLeft && before.isCall) {
        for (UserId member : before.members) {
            if (member == user)
                continue;
            proto::Envelope env = EnvelopeFactory::event();
            auto *hangup = env.mutable_call_hangup();
            hangup->set_call_id(roomId.toStdString());
            hangup->set_reason("peer_left");
            m_sessions->sendTo(member, env);
        }
    }

    if (notifyLeft && wasMeeting) {
        proto::ParticipantEvt evt;
        evt.set_meeting_id(roomId.toStdString());
        evt.set_change(proto::ParticipantEvt::LEFT);
        auto *p = evt.mutable_participant();
        p->mutable_user()->set_id(user);
        p->mutable_user()->set_display_name(m_sessions->displayName(user).toStdString());

        const QSet<UserId> recipients = roomGone ? before.members : remaining.members;
        for (UserId member : recipients) {
            if (member == user)
                continue;
            proto::Envelope env = EnvelopeFactory::event();
            *env.mutable_participant_evt() = evt;
            m_sessions->sendTo(member, env);
        }
    }
}

void MeetingService::notifyParticipants(const Room &room, const proto::ParticipantEvt &event,
                                        UserId except)
{
    proto::Envelope env = EnvelopeFactory::event();
    *env.mutable_participant_evt() = event;
    for (UserId member : room.members) {
        if (member == except)
            continue;
        m_sessions->sendTo(member, env);
    }
}

proto::Participant MeetingService::makeParticipant(const Room &room, UserId user) const
{
    proto::Participant p;
    p.mutable_user()->set_id(user);
    p.mutable_user()->set_display_name(m_sessions->displayName(user).toStdString());
    const MemberMedia media = room.media.value(user, {true, true});
    p.set_audio_on(media.audioOn);
    p.set_video_on(media.videoOn);
    p.set_screen_on(media.screenOn);
    p.set_recording(media.recording);
    if (m_sfu) {
        const QList<proto::TrackInfo> tracks = m_sfu->tracksOf(room.roomId, user);
        for (const proto::TrackInfo &t : tracks)
            *p.add_tracks() = t;
    }
    return p;
}

proto::MeetingJoined MeetingService::makeJoined(const Room &room) const
{
    proto::MeetingJoined joined;
    joined.set_meeting_id(room.roomId.toStdString());
    joined.set_title(room.title.toStdString());
    joined.set_code(room.code.toStdString());
    joined.set_conversation_id(room.conversationId);
    for (UserId member : room.members)
        *joined.add_participants() = makeParticipant(room, member);
    return joined;
}

bool MeetingService::ensureRoomLoaded(const QString &code, Room *outRoom, QString *error)
{
    // Only a live room accepts joins. A previous room may still be draining its
    // database records between removal from the directory and transaction commit.
    QMutexLocker locker(&m_mutex);
    const auto it = m_rooms.constFind(m_codeToRoom.value(code.trimmed().toUpper()));
    if (it == m_rooms.cend() || it->isCall) {
        if (error) *error = QStringLiteral("Unknown meeting code");
        return false;
    }
    *outRoom = *it;
    return true;
}

} // namespace qm
