#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QTimer>
#include <QElapsedTimer>
#include <QUdpSocket>
#include <QVariantMap>
#include <QObject>

#include "common/Ids.h"
#include "messages.pb.h"
#include "rtc/RtcConfig.h"

namespace qm {

class RtcPeer;

/// Aim: Selective Forwarding Unit. Per room, one RtcPeer per participant (server side).
/// Incoming RTP from a publisher is forwarded (no decode) to every subscriber in the room;
/// routes receiver measurements and key-frame requests back to each publisher.
class Sfu : public QObject
{
    Q_OBJECT

public:
    explicit Sfu(const RtcConfig &config, QObject *parent = nullptr);
    ~Sfu() override;

    void setMulticastVideo(bool enabled, int ttl = 1);
    QVariantMap multicastStats() const;
    void openRoom(const QString &roomId,const QString &usageKind={});
    void closeRoom(const QString &roomId);

    void addParticipant(const QString &roomId, UserId user);
    void removeParticipant(const QString &roomId, UserId user);
    void removeEverywhere(UserId user);

    /// Server-side IPTV publisher (no client PeerConnection). Fans encoded frames to viewers.
    void addLocalPublisher(const QString &roomId, UserId publisherId);
    void removeLocalPublisher(const QString &roomId, UserId publisherId);
    void selectChannelAudio(const QString &roomId, UserId viewer, int choice);
    bool publishFrame(const QString &roomId, UserId publisherId, bool video,
                      const QByteArray &encodedFrame, quint32 rtpTimestamp, int audioChoice = 0, quint32 audioDuration = 0);

    void applySignal(UserId user, const proto::RtcSignal &signal);

    QList<proto::TrackInfo> tracksOf(const QString &roomId, UserId publisher) const;
    void setPreferredLayer(const QString &roomId, UserId subscriber, UserId publisher, int layer);

Q_SIGNALS:
    void auditAudio(const QString &room,quint64 user,const QString &kind,const QByteArray &rtp);
    void auditClosed(const QString &room,quint64 user);
    void mediaUsage(const QString &roomId,quint64 user,const QString &kind,qint64 bytes);
    void localReception(const qm::proto::RtcSignal &signal);
    void signalForUser(qm::UserId user, const qm::proto::RtcSignal &signal);
    void tracksChanged(const QString &roomId, qm::UserId publisher);

private:
    struct Participant;
    struct Room;

    void onRtp(const QString &roomId, UserId publisher, int trackId, const QByteArray &packet);
    void updateGroups();
    void announceGroup(const Room &room, const Participant &sub, bool enabled);
    bool forward(Room &room, UserId publisher, int trackId, const QByteArray &packet);
    void onKeyFrameRequest(const QString &roomId, UserId subscriber, int trackId);
    void renegotiate(Room &room, UserId subscriber);

    QTimer                  m_groupTimer;
    QTimer                  m_meterTimer;
    QHash<QPair<QString,UserId>,QPair<QString,qint64>> m_usage;
    QElapsedTimer           m_clock;
    QUdpSocket              m_groupSocket;
    bool                    m_multicast = false;
    QString                 m_groupError;
    quint64                 m_groupPackets = 0;
    quint64                 m_savedCopies = 0;
    RtcConfig               m_config;
    mutable QMutex          m_mutex;
    QHash<QString, Room *>  m_rooms;
};

} // namespace qm
