#include "MulticastVideo.h"
#include "RtpPacketizer.h"
#include "RtpUtil.h"
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QVariant>
#include <QRandomGenerator>
#include <QtEndian>
#include <chrono>
#include <cstring>
#ifdef QM_HAVE_GROUP_SRTP
#include <srtp2/srtp.h>
#endif

namespace qm {
namespace {
constexpr int VideoType = 126;
constexpr int ProbeType = 127;
constexpr int TokenSize = 16;
constexpr int MaxPayload = 1370;

QByteArray randomBytes(int size)
{
    QByteArray result(size, Qt::Uninitialized);
    auto *generator = QRandomGenerator::system();
    for (int i = 0; i < size; i += 4) {
        const auto word = generator->generate();
        std::memcpy(result.data()+i,&word,qMin(4,size-i));
    }
    return result;
}
}

bool MulticastVideoSender::supported()
{
#ifdef QM_HAVE_GROUP_SRTP
    static const bool ready = srtp_init() == srtp_err_status_ok;
    return ready;
#else
    return false;
#endif
}

class GroupSrtp
{
public:
    GroupSrtp(quint32 ssrc, QByteArray key)
    {
#ifdef QM_HAVE_GROUP_SRTP
        if (!MulticastVideoSender::supported() || key.size() != SRTP_AES_GCM_128_KEY_LEN_WSALT) return;
        srtp_policy_t policy{};
        srtp_crypto_policy_set_aes_gcm_128_16_auth(&policy.rtp);
        srtp_crypto_policy_set_aes_gcm_128_16_auth(&policy.rtcp);
        policy.ssrc.type = ssrc_specific;
        policy.ssrc.value = ssrc;
        policy.key = reinterpret_cast<unsigned char *>(key.data());
        policy.window_size = 256;
        if (srtp_create(&m_context,&policy) != srtp_err_status_ok) m_context = nullptr;
#else
        Q_UNUSED(ssrc)
        Q_UNUSED(key)
#endif
    }
    ~GroupSrtp()
    {
#ifdef QM_HAVE_GROUP_SRTP
        if (m_context) srtp_dealloc(m_context);
#endif
    }
    bool valid() const { return m_context != nullptr; }
    bool process(QByteArray &packet, bool send)
    {
#ifdef QM_HAVE_GROUP_SRTP
        if (!valid()) return false;
        int size = int(packet.size());
        if (send) packet.resize(size + SRTP_MAX_TRAILER_LEN);
        const auto status = send ? srtp_protect(m_context,packet.data(),&size)
                                 : srtp_unprotect(m_context,packet.data(),&size);
        if (status != srtp_err_status_ok) return false;
        packet.resize(size);
        return true;
#else
        Q_UNUSED(packet)
        Q_UNUSED(send)
        return false;
#endif
    }
private:
#ifdef QM_HAVE_GROUP_SRTP
    srtp_t m_context = nullptr;
#else
    void *m_context = nullptr;
#endif
};

MulticastVideoSender::MulticastVideoSender(quint32 address)
    : m_group(address), m_ssrc(QRandomGenerator::system()->generate() | 1u)
{
#ifdef QM_HAVE_GROUP_SRTP
    m_key = randomBytes(SRTP_AES_GCM_128_KEY_LEN_WSALT);
    m_session = std::make_unique<GroupSrtp>(m_ssrc,m_key);
#endif
}

MulticastVideoSender::~MulticastVideoSender() = default;
bool MulticastVideoSender::valid() const { return m_session && m_session->valid(); }

proto::GroupVideo MulticastVideoSender::offer(quint32 ownSsrc) const
{
    proto::GroupVideo result;
    if (!valid()) return result;
    result.set_address(m_group.toIPv4Address());
    result.set_ssrc(m_ssrc);
    result.set_ignore_ssrc(ownSsrc);
    result.set_master_key(m_key.toStdString());
    return result;
}

bool MulticastVideoSender::send(QUdpSocket &socket, int type, const QByteArray &payload)
{
    if (!valid() || payload.size() > MaxPayload) return false;
    QByteArray bytes(12,0);
    bytes[0] = char(0x80);
    bytes[1] = char(type);
    qToBigEndian(quint16(m_counter++),bytes.data()+2);
    qToBigEndian(m_counter,bytes.data()+4);
    qToBigEndian(m_ssrc,bytes.data()+8);
    bytes.append(payload);
    if (!m_session->process(bytes,true)) return false;
    return socket.writeDatagram(bytes,m_group,Port) == bytes.size();
}

bool MulticastVideoSender::probe(QUdpSocket &socket)
{
    m_previous = m_probe;
    m_probe = randomBytes(TokenSize);
    // Exercise a video-sized datagram, including the path MTU.
    const bool ok = send(socket,ProbeType,m_probe.leftJustified(1200,0));
    if (ok) m_age.start();
    else { m_previous.clear(); m_probe.clear(); m_age.invalidate(); }
    return ok;
}

bool MulticastVideoSender::accepts(const QByteArray &token) const
{
    return token.size() == TokenSize && m_age.isValid() && m_age.elapsed() < 2000 &&
           (token == m_probe || token == m_previous);
}

bool MulticastVideoSender::sendVideo(QUdpSocket &socket, const QByteArray &rtp)
{
    return send(socket,VideoType,rtp);
}

MulticastVideoReceiver::MulticastVideoReceiver(QObject *parent) : QObject(parent)
{
    connect(&m_socket,&QUdpSocket::readyRead,this,&MulticastVideoReceiver::drain);
}

MulticastVideoReceiver::~MulticastVideoReceiver() = default;

bool MulticastVideoReceiver::open(const proto::GroupVideo &offer, const QHostAddress &local, const QHostAddress &server)
{
    // Restrict signaling to organization-local IPv4 groups (239.192/14).
    if ((offer.address() & 0xfffc0000u) != 0xefc00000u || !offer.ssrc()
        || offer.master_key().size() > 64 || m_session) return false;
    m_server = server.toIPv4Address();
    m_group = QHostAddress(offer.address());
    m_ssrc = offer.ssrc();
    m_ignoreSsrc = offer.ignore_ssrc();
    m_session = std::make_unique<GroupSrtp>(m_ssrc,QByteArray::fromStdString(offer.master_key()));
    if (!m_session->valid() ||
        !m_socket.bind(QHostAddress::AnyIPv4,MulticastVideoSender::Port,
                       QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) return false;
    m_socket.setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption,2*1024*1024);
    // Prefer the same adapter as the control connection on multi-NIC clients.
    if (!local.isNull() && local.toIPv4Address()) {
        for (const auto &iface : QNetworkInterface::allInterfaces())
            for (const auto &entry : iface.addressEntries())
                if (entry.ip().toIPv4Address() == local.toIPv4Address())
                    return m_socket.joinMulticastGroup(m_group,iface);
    }
    return m_socket.joinMulticastGroup(m_group);
}

bool MulticastVideoReceiver::receiving() const
{
    return m_lastVideo.isValid() && m_lastVideo.elapsed() < 3000;
}

void MulticastVideoReceiver::drain()
{
    // Yield regularly to rendering and the control channel in a busy room.
    int remaining = 64;
    while (m_socket.hasPendingDatagrams()) {
        if (!remaining--) {
            if (!m_drainQueued) {
                m_drainQueued = true;
                QMetaObject::invokeMethod(this,[this] {
                    m_drainQueued = false;
                    drain();
                },Qt::QueuedConnection);
            }
            return;
        }
        const auto datagram = m_socket.receiveDatagram(1500);
        if (!datagram.isValid()) break;
        if (m_server && datagram.senderAddress().toIPv4Address() != m_server) continue;
        if (!datagram.destinationAddress().isNull() &&
            datagram.destinationAddress().toIPv4Address() != m_group.toIPv4Address()) continue;
        auto packet = datagram.data();
        if (packet.size() < 28 || packet[0] != char(0x80) ||
            qFromBigEndian<quint32>(packet.constData()+8) != m_ssrc ||
            !m_session->process(packet,false)) continue;
        if (packet[1] == ProbeType && packet.size() == 1212) {
            Q_EMIT receipt(packet.mid(12,TokenSize));
            continue;
        }
        if (packet[1] != VideoType) continue;
        packet.remove(0,12);
        RtpInfo info;
        if (!RtpUtil::parse(packet,info) || info.isRtcp || info.ssrc == m_ignoreSsrc ||
            info.payloadType != RtpPacketizer::H264PayloadType) continue;
        m_lastVideo.start();
        using namespace std::chrono;
        Q_EMIT videoPacket(packet,duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
    }
}
} // namespace qm
