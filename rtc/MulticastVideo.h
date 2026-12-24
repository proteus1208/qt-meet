#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QUdpSocket>
#include <memory>
#include "messages.pb.h"

namespace qm {
class GroupSrtp;

// A room has a single SRTP sender. Inner RTP packets keep the same SSRC,
// timestamps and sequence numbers as the unicast packets.
class MulticastVideoSender
{
public:
    static constexpr quint16 Port = 40101;
    static bool supported();
    explicit MulticastVideoSender(quint32 address);
    ~MulticastVideoSender();
    bool valid() const;
    proto::GroupVideo offer(quint32 ownSsrc) const;
    bool probe(QUdpSocket &socket);
    bool accepts(const QByteArray &token) const;
    bool sendVideo(QUdpSocket &socket, const QByteArray &rtp);
private:
    bool send(QUdpSocket &socket, int type, const QByteArray &payload);
    std::unique_ptr<GroupSrtp> m_session;
    QHostAddress m_group;
    quint32 m_ssrc = 0;
    quint32 m_counter = 0;
    QByteArray m_key, m_probe, m_previous;
    QElapsedTimer m_age;
};

class MulticastVideoReceiver : public QObject
{
    Q_OBJECT
public:
    explicit MulticastVideoReceiver(QObject *parent = nullptr);
    ~MulticastVideoReceiver() override;
    bool open(const proto::GroupVideo &offer, const QHostAddress &local = {},
              const QHostAddress &server = {});
    bool receiving() const;
Q_SIGNALS:
    void receipt(const QByteArray &proof);
    void videoPacket(const QByteArray &rtp, qint64 arrivalUs);
private:
    void drain();
    QUdpSocket m_socket;
    std::unique_ptr<GroupSrtp> m_session;
    quint32 m_ssrc = 0, m_ignoreSsrc = 0, m_server = 0;
    QHostAddress m_group;
    QElapsedTimer m_lastVideo;
    bool m_drainQueued = false;
};
} // namespace qm
