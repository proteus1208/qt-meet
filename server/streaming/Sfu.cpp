#include "Sfu.h"

#include <QRandomGenerator>
#include <QSet>
#include <QThread>
#include <QNetworkInterface>
#include "rtc/MulticastVideo.h"
#include "rtc/RtpPacketizer.h"

#include "common/Logger.h"
#include "rtc/RtcPeer.h"
#include "rtc/RtpUtil.h"

namespace qm {

struct Sfu::Participant
{
    UserId             user = 0;
    RtcPeer           *peer = nullptr;
    int                audioRecvTrack = -1;
    int                videoRecvTrack = -1;
    int                screenRecvTrack = -1;
    quint32            screenSsrc = 0;
    QHash<UserId, int> screenSendByPublisher;
    QSet<UserId>       screenNeedsRefresh;
    QHash<UserId, int> audioSendByPublisher; // publisher -> track id on this peer
    QHash<UserId, int> videoSendByPublisher;
    QHash<UserId, int> preferredLayer;
    QSet<UserId> needsRefresh;
    quint32            audioSsrc = 0;
    quint32            videoSsrc = 0;
    std::shared_ptr<rtc::MediaHandler> packetizer;
    qint64 readyUntil = 0;
    qint64 retryAfter = 0;
    struct Ingress { int nextSequence = -1; quint32 inputSsrc = 0; };
    Ingress cameraInput, screenInput;
    int                audioChoice = 0;
    quint32            audioClock = 0;
    bool               localPublisher = false; // IPTV server-side source
};

struct Sfu::Room
{
    QString                      roomId;
    QString                      usageKind;
    std::unique_ptr<MulticastVideoSender> group;
    bool membershipChanged = true;
    qint64 renewAt = 0;
    QHash<UserId, Participant *> participants;
};

Sfu::Sfu(const RtcConfig &config, QObject *parent)
    : QObject(parent)
    , m_config(config)
{
    m_clock.start();
    connect(&m_meterTimer,&QTimer::timeout,this,[this] {
        decltype(m_usage) batch;
        {
            QMutexLocker lock(&m_mutex);
            batch.swap(m_usage);
        }
        for (auto it=batch.cbegin();it!=batch.cend();++it)
            Q_EMIT mediaUsage(it.key().first,it.key().second,it.value().first,it.value().second);
    });
    m_meterTimer.start(500);
    m_groupTimer.setInterval(900);
    connect(&m_groupTimer,&QTimer::timeout,this,&Sfu::updateGroups);
}

Sfu::~Sfu()
{
    const QStringList ids = m_rooms.keys();
    for (const QString &id : ids)
        closeRoom(id);
}

void Sfu::setMulticastVideo(bool enabled, int ttl)
{
    QMutexLocker lock(&m_mutex);
    m_multicast = false;
    m_groupTimer.stop();
    m_groupError.clear();
    for (Room *room : std::as_const(m_rooms)) {
        if (room->group) {
            for (Participant *sub : room->participants)
                if (sub->peer) announceGroup(*room,*sub,false);
        }
        room->group.reset();
        room->membershipChanged = true;
    }
    m_groupSocket.close();
    if (!enabled) return;
    if (!MulticastVideoSender::supported()) {
        m_groupError = tr("Group encryption unavailable. Using WebRTC.");
        return;
    }
    QHostAddress bind(m_config.bindAddress);
    if (bind.isNull() || bind == QHostAddress::Any) bind = QHostAddress::AnyIPv4;
    if (bind.protocol() != QAbstractSocket::IPv4Protocol || !m_groupSocket.bind(bind,0)) {
        m_groupError = tr("No IPv4 multicast interface. Using WebRTC.");
        return;
    }
    if (bind != QHostAddress::AnyIPv4) {
        for (const auto &iface : QNetworkInterface::allInterfaces())
            for (const auto &entry : iface.addressEntries())
                if (entry.ip() == bind) m_groupSocket.setMulticastInterface(iface);
    }
    m_groupSocket.setSocketOption(QAbstractSocket::MulticastTtlOption,qBound(1,ttl,32));
    m_groupSocket.setSocketOption(QAbstractSocket::MulticastLoopbackOption,1);
    m_multicast = true;
    m_groupTimer.start();
}

QVariantMap Sfu::multicastStats() const
{
    QMutexLocker lock(&m_mutex);
    const auto now = m_clock.elapsed();
    int groups = 0, ready = 0, offered = 0;
    for (Room *room : m_rooms) {
        if (!room->group || room->membershipChanged) continue;
        ++groups;
        for (const Participant *sub : room->participants) {
            if (!sub->peer) continue;
            ++offered;
            if (sub->readyUntil > now) ++ready;
        }
    }
    return {{"groups",groups},{"ready",ready},{"offered",offered},{"error",m_groupError},
            {"packets",m_groupPackets},{"saved",m_savedCopies}};
}

void Sfu::announceGroup(const Room &room, const Participant &sub, bool enabled)
{
    proto::RtcSignal signal;
    signal.set_session_id(room.roomId.toStdString());
    auto *offer = signal.mutable_group_video();
    if (enabled) *offer = room.group->offer(sub.videoSsrc);
    // Session delivery may itself touch the SFU. Never call it under the room lock.
    QMetaObject::invokeMethod(this,[this,id=sub.user,signal] { Q_EMIT signalForUser(id,signal); },
                              Qt::QueuedConnection);
}

void Sfu::updateGroups()
{
    QMutexLocker lock(&m_mutex);
    const auto now = m_clock.elapsed();
    m_groupError.clear();
    for (Room *room : std::as_const(m_rooms)) {
        // One server-side publisher plus two viewers, or three meeting peers.
        // Direct calls and rooms with one viewer cannot save a copy.
        if (room->membershipChanged || (room->group && now >= room->renewAt)) {
            const bool previous = bool(room->group);
            room->group.reset();
            room->membershipChanged = false;
            if (room->participants.size() >= 3) {
                const auto address = 0xefc00000u | QRandomGenerator::global()->bounded(1u,0x3ffffu);
                room->group = std::make_unique<MulticastVideoSender>(address);
                if (!room->group->valid()) {
                    room->group.reset();
                    m_groupError = tr("Cannot initialize group encryption. Using WebRTC.");
                }
                room->renewAt = now + 600000;
            }
            for (Participant *sub : room->participants) {
                sub->readyUntil = sub->retryAfter = 0;
                if (sub->peer && (previous || room->group))
                    announceGroup(*room,*sub,bool(room->group));
            }
            continue; // Allow receivers time to join before the first probe.
        }
        if (!room->group) continue;
        if (!room->group->probe(m_groupSocket)) {
            m_groupError = tr("Multicast send failed. Using WebRTC.");
            for (Participant *sub : room->participants) sub->readyUntil = 0;
            continue;
        }
        for (Participant *sub : room->participants) {
            if (sub->retryAfter && now >= sub->retryAfter) {
                sub->retryAfter = 0;
                // Rejoin with a fresh group session so the receiver never has
                // to guess the SRTP rollover counter after a long absence.
                room->membershipChanged = true;
            }
            if (sub->readyUntil && sub->readyUntil <= now) {
                sub->readyUntil = 0;
                sub->needsRefresh.unite(QSet<UserId>(sub->videoSendByPublisher.keyBegin(),
                                                      sub->videoSendByPublisher.keyEnd()));
                sub->screenNeedsRefresh.unite(QSet<UserId>(sub->screenSendByPublisher.keyBegin(),
                                                           sub->screenSendByPublisher.keyEnd()));
            }
        }
    }
}

void Sfu::openRoom(const QString &roomId,const QString &usageKind)
{
    QMutexLocker locker(&m_mutex);
    if (m_rooms.contains(roomId))
        return;
    auto *room = new Room;
    room->roomId = roomId;
    room->usageKind = usageKind;
    m_rooms.insert(roomId, room);
    qCInfo(lcRtc) << "SFU openRoom" << roomId;
}

void Sfu::closeRoom(const QString &roomId)
{
    QMutexLocker locker(&m_mutex);
    Room *room = m_rooms.take(roomId);
    if (!room)
        return;
    for (Participant *p : room->participants) {
        if (p->peer) {
            p->peer->close();
            p->peer->deleteLater();
        }
        delete p;
    }
    Q_EMIT auditClosed(roomId,0);
    delete room;
    qCInfo(lcRtc) << "SFU closeRoom" << roomId;
}

void Sfu::addParticipant(const QString &roomId, UserId user)
{
    Participant *participant = nullptr;
    Room *room = nullptr;
    {
        QMutexLocker locker(&m_mutex);
        room = m_rooms.value(roomId);
        if (!room || room->participants.contains(user))
            return;

        participant = new Participant;
        participant->user = user;
        participant->audioSsrc = quint32(QRandomGenerator::global()->generate());
        participant->videoSsrc = quint32(QRandomGenerator::global()->generate());
        // Requests arrive on pool threads without event loops. Retire peers via
        // deleteLater on the SFU thread, never as children of a cross-thread parent.
        participant->peer = new RtcPeer(m_config, RtcPeer::Role::Sfu, roomId);
        participant->peer->moveToThread(thread());

        // IPTV rooms (any local publisher): viewers only subscribe to publishers, no viewer mesh.
        bool channelRoom = false;
        for (Participant *other : room->participants) {
            if (other->localPublisher) {
                channelRoom = true;
                break;
            }
        }

        // Ingest tracks from this client (skip for IPTV viewers — receive-only).
        if (!channelRoom) {
            participant->audioRecvTrack =
                participant->peer->addTrack(RtcPeer::TrackKind::Audio, QStringLiteral("audio"),
                                            participant->audioSsrc, RtcPeer::Direction::RecvOnly);
            participant->videoRecvTrack =
                participant->peer->addTrack(RtcPeer::TrackKind::Video, QStringLiteral("video"),
                                            participant->videoSsrc, RtcPeer::Direction::RecvOnly);
            participant->screenSsrc = QRandomGenerator::global()->generate();
            participant->screenRecvTrack =
                participant->peer->addTrack(RtcPeer::TrackKind::Video, QStringLiteral("screen"),
                                            participant->screenSsrc, RtcPeer::Direction::RecvOnly);
        }

        for (Participant *other : room->participants) {
            if (channelRoom && !other->localPublisher)
                continue;

            const int a = participant->peer->addTrack(
                RtcPeer::TrackKind::Audio, QStringLiteral("a-%1").arg(other->user),
                other->audioSsrc, RtcPeer::Direction::SendOnly, other->localPublisher);
            const int v = participant->peer->addTrack(
                RtcPeer::TrackKind::Video, QStringLiteral("v-%1").arg(other->user),
                other->videoSsrc, RtcPeer::Direction::SendOnly, false);
            participant->audioSendByPublisher.insert(other->user, a);
            participant->videoSendByPublisher.insert(other->user, v);
            if (!channelRoom)
                participant->screenSendByPublisher.insert(other->user, participant->peer->addTrack(
                    RtcPeer::TrackKind::Video, QStringLiteral("s-%1").arg(other->user),
                    other->screenSsrc, RtcPeer::Direction::SendOnly, false));

            // Meeting mesh: existing peers also need send tracks for the newcomer.
            if (!channelRoom && other->peer && !other->localPublisher) {
                const int oa = other->peer->addTrack(
                    RtcPeer::TrackKind::Audio, QStringLiteral("a-%1").arg(user),
                    participant->audioSsrc, RtcPeer::Direction::SendOnly, false);
                const int ov = other->peer->addTrack(
                    RtcPeer::TrackKind::Video, QStringLiteral("v-%1").arg(user),
                    participant->videoSsrc, RtcPeer::Direction::SendOnly, false);
                other->audioSendByPublisher.insert(user, oa);
                other->videoSendByPublisher.insert(user, ov);
                other->screenSendByPublisher.insert(user, other->peer->addTrack(
                    RtcPeer::TrackKind::Video, QStringLiteral("s-%1").arg(user),
                    participant->screenSsrc, RtcPeer::Direction::SendOnly, false));
            }
        }

        room->membershipChanged = true;
        room->participants.insert(user, participant);

        connect(participant->peer, &RtcPeer::localSignal, this,
                [this, user](const proto::RtcSignal &signal) { Q_EMIT signalForUser(user, signal); });
        connect(participant->peer, &RtcPeer::rtpReceived, this,
                [this, roomId, user](int trackId, const QByteArray &packet) {
                    onRtp(roomId, user, trackId, packet);
                });

        // Keep the room locked until all peers have been offered their tracks.
        // A simultaneous hangup can otherwise free the new participant.
        if (!channelRoom) {
            for (Participant *p : room->participants) {
                if (p->user != user)
                    renegotiate(*room, p->user);
            }
        }
        participant->peer->createOffer();
    }
    Q_EMIT tracksChanged(roomId, user);
}

void Sfu::removeParticipant(const QString &roomId, UserId user)
{
    QMutexLocker locker(&m_mutex);
    Room *room = m_rooms.value(roomId);
    if (!room)
        return;
    Participant *p = room->participants.take(user);
    if (p) Q_EMIT auditClosed(roomId,user);
    if (!p)
        return;
    if (p->peer) {
        p->peer->close();
        p->peer->deleteLater();
    }
    delete p;
    room->membershipChanged = true;

    for (Participant *other : room->participants) {
        if (!other->peer)
            continue;
        other->needsRefresh.remove(user);
        other->screenNeedsRefresh.remove(user);
        if (other->screenSendByPublisher.contains(user)) {
            const int t=other->screenSendByPublisher.take(user);
            if (t>=0) other->peer->removeTrack(t);
        }
        other->preferredLayer.remove(user);
        // Viewers of a channel do not subscribe to one another.
        if (!other->audioSendByPublisher.contains(user) && !other->videoSendByPublisher.contains(user))
            continue;
        if (const int t = other->audioSendByPublisher.take(user); t >= 0)
            other->peer->removeTrack(t);
        if (const int t = other->videoSendByPublisher.take(user); t >= 0)
            other->peer->removeTrack(t);
        renegotiate(*room, other->user);
    }

    if (room->participants.isEmpty()) {
        locker.unlock();
        closeRoom(roomId);
    }
}

void Sfu::removeEverywhere(UserId user)
{
    QStringList rooms;
    {
        QMutexLocker locker(&m_mutex);
        for (auto it = m_rooms.begin(); it != m_rooms.end(); ++it) {
            if (it.value()->participants.contains(user))
                rooms.append(it.key());
        }
    }
    for (const QString &roomId : rooms)
        removeParticipant(roomId, user);
}

void Sfu::applySignal(UserId user, const proto::RtcSignal &signal)
{
    QMutexLocker locker(&m_mutex);
    const QString roomId = QString::fromStdString(signal.session_id());
    Room *room = m_rooms.value(roomId);
    if (!room)
        return;
    Participant *p = room->participants.value(user);
    if (!p || !p->peer)
        return;
    if (signal.has_group_video()) return; // a client can never select the destination or key
    if (signal.has_group_receipt()) {
        if (signal.group_receipt().size() == 16 && !room->membershipChanged && room->group && !p->retryAfter &&
            room->group->accepts(QByteArray::fromStdString(signal.group_receipt())))
            p->readyUntil = m_clock.elapsed() + 2700;
        return;
    }
    if (!signal.has_reception()) {
        p->peer->applyRemoteSignal(signal);
        return;
    }

    // Resolve the rewritten SSRC inside this room. A subscriber cannot choose
    // another room, publisher identity or media kind in its feedback.
    const auto &sample = signal.reception();
    if (sample.received() > 1000000 || sample.lost() > 1000000)
        return;
    for (const Participant *pub : room->participants) {
        const bool screen = pub->screenSsrc && sample.ssrc() == pub->screenSsrc;
        const bool video = screen || sample.ssrc() == pub->videoSsrc;
        if (pub == p || (!video && sample.ssrc() != pub->audioSsrc))
            continue;
        const auto &tracks = screen ? p->screenSendByPublisher : video ? p->videoSendByPublisher : p->audioSendByPublisher;
        if (tracks.value(pub->user, -1) < 0)
            return;
        if (video && room->group && p->readyUntil > m_clock.elapsed() &&
            sample.received()+sample.lost() >= 20 && sample.lost()*20 >= sample.received()+sample.lost()) {
            // A reachable route can still have excessive loss. Let WebRTC's
            // retransmission cache repair this viewer while other viewers stay on the group.
            p->readyUntil = 0;
            p->retryAfter = m_clock.elapsed() + 15000;
            (screen ? p->screenNeedsRefresh : p->needsRefresh).insert(pub->user);
            announceGroup(*room,*p,false);
        }
        proto::RtcSignal routed = signal;
        routed.mutable_reception()->set_receiver_id(user);
        routed.mutable_reception()->set_kind(video ? proto::MEDIA_VIDEO : proto::MEDIA_AUDIO);
        const auto target = pub->user;
        const bool local = pub->localPublisher;
        locker.unlock();
        if (local)
            Q_EMIT localReception(routed);
        else
            Q_EMIT signalForUser(target, routed);
        return;
    }
}

QList<proto::TrackInfo> Sfu::tracksOf(const QString &roomId, UserId publisher) const
{
    QMutexLocker locker(&m_mutex);
    Room *room = m_rooms.value(roomId);
    if (!room)
        return {};
    Participant *p = room->participants.value(publisher);
    if (!p)
        return {};
    QList<proto::TrackInfo> out;
    proto::TrackInfo audio;
    audio.set_mid("audio");
    audio.set_ssrc(p->audioSsrc);
    audio.set_kind(proto::MEDIA_AUDIO);
    out.append(audio);
    proto::TrackInfo video;
    video.set_mid("video");
    video.set_ssrc(p->videoSsrc);
    video.set_kind(proto::MEDIA_VIDEO);
    out.append(video);
    if (p->screenRecvTrack >= 0) {
        proto::TrackInfo screen;
        screen.set_mid("screen");
        screen.set_ssrc(p->screenSsrc);
        screen.set_kind(proto::MEDIA_VIDEO);
        out.append(screen);
    }
    return out;
}

void Sfu::setPreferredLayer(const QString &roomId, UserId subscriber, UserId publisher, int layer)
{
    QMutexLocker locker(&m_mutex);
    Room *room = m_rooms.value(roomId);
    if (!room)
        return;
    if (Participant *p = room->participants.value(subscriber))
        p->preferredLayer.insert(publisher, layer);
}

void Sfu::onRtp(const QString &roomId, UserId publisher, int trackId, const QByteArray &packet)
{
    QMutexLocker locker(&m_mutex);
    Room *room = m_rooms.value(roomId);
    if (!room)
        return;
    Participant *pub = room->participants.value(publisher);
    if (!pub)
        return;

    // Only forward ingest tracks.
    if (trackId != pub->audioRecvTrack && trackId != pub->videoRecvTrack && trackId != pub->screenRecvTrack)
        return;

    if (!room->usageKind.isEmpty()) {
        auto &sample=m_usage[{roomId,publisher}];
        sample.first=room->usageKind;
        sample.second+=packet.size();
    }
    if (trackId==pub->audioRecvTrack && (room->usageKind=="meetings" || room->usageKind=="calls"))
        Q_EMIT auditAudio(roomId,publisher,room->usageKind,packet);
    forward(*room, publisher, trackId, packet);
}

bool Sfu::forward(Room &room, UserId publisher, int trackId, const QByteArray &packet)
{
    Participant *pub = room.participants.value(publisher);
    if (!pub)
        return false;
    const bool screen = trackId >= 0 && trackId == pub->screenRecvTrack;
    const bool isVideo = screen || trackId == pub->videoRecvTrack;
    auto &input = screen ? pub->screenInput : pub->cameraInput;
    RtpInfo info;
    if (!RtpUtil::parse(packet, info) || info.isRtcp) return false;
    if (isVideo && pub->peer) {
        if (input.inputSsrc != info.ssrc) {
            input.inputSsrc = info.ssrc;
            input.nextSequence = -1;
        }
        const int gap = input.nextSequence < 0 ? 0 : qint16(info.sequence - input.nextSequence);
        if (gap > 0 && gap <= 32) {
            QList<quint16> missing;
            for (int i = 0; i < gap; ++i) missing.append(quint16(input.nextSequence + i));
            pub->peer->requestPackets(trackId, info.ssrc, missing);
        }
        if (gap >= 0) input.nextSequence = quint16(info.sequence + 1);
    }
    // The outgoing SSRC is identical for all subscribers of this publisher.
    QByteArray copy = packet;
    RtpUtil::rewriteSsrc(copy, screen ? pub->screenSsrc : isVideo ? pub->videoSsrc : pub->audioSsrc);

    const auto now = m_clock.elapsed();
    bool grouped = false;
    if (isVideo && m_multicast && !room.membershipChanged && room.group &&
        QThread::currentThread() == thread()) {
        int recipients = 0;
        for (auto *sub : room.participants)
            if (sub->readyUntil > now && (screen ? sub->screenSendByPublisher : sub->videoSendByPublisher).value(publisher,-1) >= 0)
                ++recipients;
        if (recipients >= 2 && room.group->sendVideo(m_groupSocket,copy)) {
            grouped = true;
            ++m_groupPackets;
            m_savedCopies += recipients - 1;
            if (room.usageKind.isEmpty() && recipients == room.participants.size()-1) return true;
        }
    }
    bool sent = grouped;
    for (Participant *sub : room.participants) {
        if (sub->user == publisher) continue;
        auto &refresh = screen ? sub->screenNeedsRefresh : sub->needsRefresh;
        const int outTrack = screen ? sub->screenSendByPublisher.value(publisher,-1) : isVideo ? sub->videoSendByPublisher.value(publisher, -1)
                                     : sub->audioSendByPublisher.value(publisher, -1);
        if (outTrack < 0 || !sub->peer)
            continue;
        const bool multicastDelivery = grouped && sub->readyUntil > now;
        const bool ok = multicastDelivery || sub->peer->sendRtp(outTrack,copy);
        if (ok && !room.usageKind.isEmpty()) {
            auto &usage=m_usage[{room.roomId,sub->user}];
            usage.first=room.usageKind;
            usage.second+=copy.size();
        }
        if (multicastDelivery) continue;
        sent |= ok;
        if (!ok && isVideo)
            refresh.insert(publisher);  // next successful send triggers recovery
        else if (isVideo && refresh.remove(publisher)) {
            auto request = proto::RtcSignal{};
            request.set_session_id(room.roomId.toStdString());
            request.mutable_reception()->set_key_frame(true);
            request.mutable_reception()->set_kind(proto::MEDIA_VIDEO);
            QMetaObject::invokeMethod(this, [this, publisher, request,local=pub->localPublisher] {
                if (local) Q_EMIT localReception(request);
                else Q_EMIT signalForUser(publisher, request);
            },
                                      Qt::QueuedConnection);
        }
    }
    return sent;
}

void Sfu::onKeyFrameRequest(const QString &roomId, UserId subscriber, int trackId)
{
    Q_UNUSED(subscriber)
    QMutexLocker locker(&m_mutex);
    Room *room = m_rooms.value(roomId);
    if (!room)
        return;
    for (Participant *p : room->participants) {
        if (p->videoRecvTrack == trackId && p->peer) {
            p->peer->requestKeyFrame(trackId);
            return;
        }
    }
}

void Sfu::renegotiate(Room &room, UserId subscriber)
{
    Participant *p = room.participants.value(subscriber);
    if (p && p->peer)
        p->peer->createOffer();
}

void Sfu::addLocalPublisher(const QString &roomId, UserId publisherId)
{
    openRoom(roomId);
    QList<UserId> renegotiateUsers;
    {
        QMutexLocker locker(&m_mutex);
        Room *room = m_rooms.value(roomId);
        if (!room || room->participants.contains(publisherId))
            return;

        auto *publisher = new Participant;
        publisher->user = publisherId;
        publisher->localPublisher = true;
        publisher->audioSsrc = quint32(QRandomGenerator::global()->generate());
        publisher->videoSsrc = quint32(QRandomGenerator::global()->generate());
        room->membershipChanged = true;
        publisher->packetizer = RtpPacketizer::createChain(RtpCodec::H264,publisher->videoSsrc,
                                                           QStringLiteral("channel"),m_config.mtu);
        room->participants.insert(publisherId, publisher);

        for (Participant *viewer : room->participants) {
            if (viewer->user == publisherId || !viewer->peer)
                continue;
            const int a = viewer->peer->addTrack(
                RtcPeer::TrackKind::Audio, QStringLiteral("a-%1").arg(publisherId),
                publisher->audioSsrc, RtcPeer::Direction::SendOnly);
            const int v = viewer->peer->addTrack(
                RtcPeer::TrackKind::Video, QStringLiteral("v-%1").arg(publisherId),
                publisher->videoSsrc, RtcPeer::Direction::SendOnly,false);
            viewer->audioSendByPublisher.insert(publisherId, a);
            viewer->videoSendByPublisher.insert(publisherId, v);
            renegotiateUsers.append(viewer->user);
        }
    }
    for (UserId user : renegotiateUsers) {
        QMutexLocker locker(&m_mutex);
        if (Room *room = m_rooms.value(roomId))
            renegotiate(*room, user);
    }
    Q_EMIT tracksChanged(roomId, publisherId);
    qCInfo(lcRtc) << "SFU local publisher" << publisherId << "in" << roomId;
}

void Sfu::removeLocalPublisher(const QString &roomId, UserId publisherId)
{
    removeParticipant(roomId, publisherId);
}

void Sfu::selectChannelAudio(const QString &roomId, UserId viewer, int choice)
{
    QMutexLocker locker(&m_mutex);
    if (auto *room = m_rooms.value(roomId))
        if (auto *sub = room->participants.value(viewer))
            sub->audioChoice = choice;
}

bool Sfu::publishFrame(const QString &roomId, UserId publisherId, bool video,
                       const QByteArray &encodedFrame, quint32 rtpTimestamp, int audioChoice, quint32 audioDuration)
{
    if (encodedFrame.isEmpty())
        return false;
    QMutexLocker locker(&m_mutex);
    Room *room = m_rooms.value(roomId);
    if (!room)
        return false;
    Participant *pub = room->participants.value(publisherId);
    if (!pub || !pub->localPublisher)
        return false;

    bool any = false;
    if (video) {
        // Packetize only once, even for mixed groups. All receivers now use
        // identical sequence numbers when switching between delivery paths.
        const auto packets = RtpPacketizer::packetize(pub->packetizer,encodedFrame,rtpTimestamp);
        for (const auto &packet : packets)
            any |= forward(*room,publisherId,pub->videoRecvTrack,packet);
    } else {
        for (Participant *sub : room->participants) {
            if (!sub->peer || sub->audioChoice != audioChoice) continue;
            const int track = sub->audioSendByPublisher.value(publisherId,-1);
            // Independent encoders start at different offsets. Keep a single
            // continuous RTP clock on each subscriber's negotiated Opus track.
            if (track >= 0) {
                const bool sent=sub->peer->sendFrame(track,encodedFrame,audioDuration ? sub->audioClock : rtpTimestamp);
                if (sent && !room->usageKind.isEmpty()) {
                    auto &usage=m_usage[{roomId,sub->user}];
                    usage.first=room->usageKind;
                    usage.second+=encodedFrame.size();
                }
                any |= sent;
                sub->audioClock += audioDuration;
            }
        }
    }
    return any;
}

} // namespace qm
