#include "ChannelService.h"
#include "common/EnvelopeFactory.h"
#include "net/SessionRegistry.h"
#include "streaming/Sfu.h"
#include "streaming/ChannelPublisher.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>

namespace qm {
namespace {
using Push=proto::StationPush;
using Status=proto::StationStatus;
constexpr int timeoutMs=15000;

QString registryPath(const QString &channels)
{
    return QFileInfo(channels).dir().filePath("streaming-servers.json");
}
}

void ChannelService::loadStations()
{
    QFile file(registryPath(m_storePath));
    if (!file.open(QIODevice::ReadOnly)) return;
    const auto list=QJsonDocument::fromJson(file.readAll()).array();
    for (const auto &item:list) {
        const auto row=item.toObject();
        Station station;
        station.id=row["id"].toString();
        station.name=row["name"].toString();
        station.digest=QByteArray::fromHex(row["digest"].toString().toLatin1());
        if (!station.id.isEmpty() && !station.name.isEmpty() && station.digest.size()==32)
            m_stations.insert(station.id,station);
    }
}

bool ChannelService::saveStations() const
{
    QJsonArray list;
    for (const auto &station:m_stations)
        list.append(QJsonObject{{"id",station.id},{"name",station.name},{"digest",QString::fromLatin1(station.digest.toHex())}});
    const auto data=QJsonDocument(list).toJson();
    QSaveFile file(registryPath(m_storePath));
    return file.open(QIODevice::WriteOnly) && file.write(data)==data.size() && file.commit();
}

void ChannelService::enableStations(const QByteArray &certificate)
{
    m_certificate=certificate;
    m_clock.start();
    auto *timer=new QTimer(this);
    connect(timer,&QTimer::timeout,this,&ChannelService::sweepStations);
    timer->start(2000);
    // The same receiver reports used by local channels drive the remote encoder.
    connect(m_sfu,&Sfu::localReception,this,[this](const proto::RtcSignal &signal) {
        QMutexLocker guard(&m_mutex);
        auto *c=m_channels.value(QString::fromStdString(signal.session_id()));
        if (!c || !c->live || !signal.has_reception()) return;
        const auto station=m_stations.value(c->station);
        if (!station.conn) return;
        auto event=EnvelopeFactory::event();
        auto *out=event.mutable_station_status();
        out->set_kind(Status::CONTROL);
        out->set_source(c->source.toStdString());
        out->set_received(station.received);
        *out->mutable_reception()=signal.reception();
        m_sessions->sendToConn(station.conn,event);
    },Qt::QueuedConnection);
}

QString ChannelService::pairStation(const QString &name,QString *error)
{
    const auto label=name.simplified();
    QMutexLocker guard(&m_mutex);
    if (label.isEmpty() || label.size()>64 || m_certificate.size()!=32) {
        *error=tr("Start the main server and enter a name of up to 64 characters.");
        return {};
    }
    for (const auto &s:std::as_const(m_stations)) {
        if (s.name.compare(label,Qt::CaseInsensitive)==0) {
            *error=tr("A streaming server already uses that name.");
            return {};
        }
    }
    quint32 random[8];
    QRandomGenerator::system()->fillRange(random);
    const auto secret=QByteArray(reinterpret_cast<const char *>(random),sizeof(random)).toHex();
    Station s;
    s.id="station-"+Ids::uuid();
    s.name=label;
    s.digest=QCryptographicHash::hash(secret,QCryptographicHash::Sha256);
    m_stations.insert(s.id,s);
    if (!saveStations()) {
        m_stations.remove(s.id);
        *error=tr("Could not save streaming servers.");
        return {};
    }
    guard.unlock();
    stationDirectoryChanged();
    // A pin travels with the publishing secret. The sender checks it before sending any credentials.
    return "QMS1."+QString::fromLatin1(m_certificate.toHex())+"."+QString::fromLatin1(secret);
}

bool ChannelService::revokeStation(const QString &id)
{
    QMutexLocker guard(&m_mutex);
    if (!m_stations.contains(id)) return false;
    const auto station=m_stations.take(id);
    if (!saveStations()) { m_stations.insert(id,station); return false; }
    if (station.conn) {
        m_stationConnections.remove(station.conn);
        auto event=EnvelopeFactory::event();
        auto *s=event.mutable_station_status();
        s->set_kind(Status::REJECTED);
        s->set_error("The administrator revoked this streaming server.");
        m_sessions->sendToConn(station.conn,event);
    }
    const auto channels=m_order;
    for (Channel *c:channels) {
        if (c->station!=id) continue;
        stopRemote(*c);
        broadcastEvent(proto::ChannelEvt::REMOVED,*c);
        m_channels.remove(c->id);
        m_sourceIds.remove(id+"/"+c->source);
        m_order.removeOne(c);
        delete c;
    }
    // Access is already revoked. loadStore also rejects orphaned station channels.
    saveStore();
    guard.unlock();
    stationDirectoryChanged();
    return true;
}

QVariantList ChannelService::stations() const
{
    QMutexLocker guard(&m_mutex);
    QVariantList rows;
    for (const auto &s:m_stations) {
        int count=0,live=0;
        for (const auto *c:m_order) if (c->station==s.id) { ++count; if (c->live) ++live; }
        rows.append(QVariantMap{{"id",s.id},{"name",s.name},{"online",bool(s.conn)},{"channels",count},{"live",live}});
    }
    return rows;
}

proto::StationDirectory ChannelService::directoryLocked() const
{
    proto::StationDirectory directory;
    for (const auto &s:m_stations) {
        auto *row=directory.add_stations();
        row->set_id(s.id.toStdString());
        row->set_name(s.name.toStdString());
        row->set_online(bool(s.conn));
    }
    return directory;
}

void ChannelService::stationDirectoryChanged()
{
    if (m_sessions) {
        QMutexLocker guard(&m_mutex);
        auto event=EnvelopeFactory::event();
        *event.mutable_station_directory()=directoryLocked();
        m_sessions->broadcastAll(event);
    }
    Q_EMIT channelsChanged();
}

void ChannelService::stationControl(const Channel &channel,Status::Kind kind,const QString &error)
{
    const auto s=m_stations.value(channel.station);
    if (!s.conn || !m_sessions) return;
    auto event=EnvelopeFactory::event();
    auto *out=event.mutable_station_status();
    out->set_kind(kind);
    out->set_source(channel.source.toStdString());
    out->set_handle(channel.handle.toStdString());
    out->set_received(s.received);
    out->set_kbps(targetBitrateKbpsLocked(channel));
    out->set_viewers(channel.viewers.size());
    out->set_active(!channel.live || m_transportMode==TransportMode::Direct || !channel.viewers.isEmpty());
    out->set_error(error.toStdString());
    m_sessions->sendToConn(s.conn,event);
}

void ChannelService::stopRemote(Channel &c,const QString &reason)
{
    if (c.receiving && !reason.isEmpty()) stationControl(c,Status::STOPPED,reason);
    if (c.live && m_sfu) m_sfu->closeRoom(c.id);
    c.receiving=c.live=false;
    c.videoAt=c.audioAt=c.posterAt=-1;
    c.poster.clear();
    c.viewers.clear();
    c.viewerBandwidthKbps.clear();
    c.audioChoices.clear();
}

void ChannelService::stationDisconnected(ConnId conn)
{
    QMutexLocker guard(&m_mutex);
    const auto id=m_stationConnections.take(conn);
    if (id.isEmpty()) return;
    m_stations[id].conn=0;
    for (Channel *c:m_order) {
        if (c->station!=id || !c->receiving) continue;
        stopRemote(*c);
        broadcastEvent(proto::ChannelEvt::UPDATED,*c);
    }
    guard.unlock();
    stationDirectoryChanged();
}

void ChannelService::sweepStations()
{
    const auto now=m_clock.elapsed();
    QMutexLocker guard(&m_mutex);
    QList<ConnId> gone;
    for (const auto &s:std::as_const(m_stations))
        if (s.conn && now-s.seen>timeoutMs) gone.append(s.conn);
    bool changed=false;
    for (Channel *c:m_order) {
        if (!c->receiving) continue;
        if (c->live && m_transportMode!=TransportMode::Direct && c->viewers.isEmpty()) {
            c->started=now;
            continue;
        }
        const bool stalledVideo=!c->video.location.isEmpty() && now-qMax(c->videoAt,c->started)>timeoutMs;
        const bool stalledAudio=!c->audio.location.isEmpty() && now-qMax(c->audioAt,c->started)>timeoutMs;
        if (!stalledVideo && !stalledAudio) continue;
        stopRemote(*c,tr("An input stopped sending. Check the capture device."));
        broadcastEvent(proto::ChannelEvt::UPDATED,*c);
        changed=true;
    }
    guard.unlock();
    for (const auto conn:gone) stationDisconnected(conn);
    if (changed) Q_EMIT channelsChanged();
}

bool ChannelService::stationMessage(ConnId conn,const proto::Envelope &envelope)
{
    // All registration and socket events run on the main server thread. Channel
    // joins and rate changes can concurrently arrive from dispatcher workers.
    if (!m_sessions || !m_sfu) return envelope.has_station_push();
    if (!envelope.has_station_push()) return m_stationConnections.contains(conn);
    const auto &req=envelope.station_push();
    const auto now=m_clock.elapsed();
    const auto source=QString::fromStdString(req.source()).left(64);
    auto event=EnvelopeFactory::event();
    auto *out=event.mutable_station_status();
    auto send=[&](Status::Kind kind,const QString &error={}) {
        out->set_kind(kind);
        out->set_error(error.toStdString());
        m_sessions->sendToConn(conn,event);
        return true;
    };
    QMutexLocker guard(&m_mutex);
    if (req.kind()==Push::HELLO) {
        if (req.key().size()!=64 || m_stationConnections.contains(conn) || m_sessions->userOf(conn))
            return send(Status::REJECTED,tr("Use a dedicated streaming server connection."));
        const auto hash=QCryptographicHash::hash(QByteArray::fromStdString(req.key()),QCryptographicHash::Sha256);
        for (auto &s:m_stations) {
            if (s.digest!=hash) continue;
            if (s.conn) return send(Status::REJECTED,tr("This streaming server is already connected."));
            s.conn=conn;
            s.seen=now;
            s.received=0;
            s.lastAck=0;
            m_stationConnections[conn]=s.id;
            out->set_name(s.name.toStdString());
            send(Status::CONNECTED);
            guard.unlock();
            stationDirectoryChanged();
            return true;
        }
        return send(Status::REJECTED,tr("Invalid or revoked pairing code."));
    }
    const auto id=m_stationConnections.value(conn);
    if (id.isEmpty()) return send(Status::REJECTED,tr("Pair this streaming server first."));
    auto &station=m_stations[id];
    station.seen=now;
    station.received+=req.payload().size();
    out->set_received(station.received);
    if (req.kind()==Push::PING) return send(Status::ACK);
    out->set_source(source.toStdString());
    static const QRegularExpression valid("^[a-f0-9-]{36}$");
    if (req.source().size()!=36 || !valid.match(source).hasMatch())
        return send(Status::REJECTED,tr("Invalid device channel."));
    const auto key=id+"/"+source;
    auto *c=m_channels.value(m_sourceIds.value(key));
    if (req.kind()==Push::START) {
        const auto name=QString::fromStdString(req.name()).simplified();
        const auto camera=QString::fromStdString(req.camera()).simplified();
        const auto mic=QString::fromStdString(req.microphone()).simplified();
        if (name.isEmpty() || name.size()>80 || (camera.isEmpty() && mic.isEmpty()) ||
            camera.size()>256 || mic.size()>256 || (c && c->receiving))
            return send(Status::REJECTED,tr("Choose a name and at least one available device."));
        const bool added=!c;
        if (added) {
            int count=0;
            for (auto *entry:m_order) if (entry->station==id) ++count;
            if (count>=64) return send(Status::REJECTED,tr("Each streaming server can publish up to 64 channels."));
            c=new Channel;
            c->id=Ids::uuid();
            c->publisherId=makePublisherId(c->id);
            c->handle="live-"+QString(c->id).remove('-');
            c->station=id;
            c->source=source;
            m_sourceIds[key]=c->id;
            m_order.append(c);
            m_channels.insert(c->id,c);
        }
        const auto previous=c->name;
        const auto video=c->video,audio=c->audio;
        c->name=name;
        c->video.kind=SourceKind::Camera;
        c->video.displayName=c->video.location=camera;
        c->audio.kind=SourceKind::Microphone;
        c->audio.displayName=c->audio.location=mic;
        if (!saveStore()) {
            if (added) {
                m_channels.remove(c->id);
                m_order.removeOne(c);
                m_sourceIds.remove(key);
                delete c;
            } else { c->name=previous; c->video=video; c->audio=audio; }
            return send(Status::REJECTED,tr("The main server could not save this channel."));
        }
        c->receiving=true;
        c->started=now;
        c->videoAt=c->audioAt=-1;
        stationControl(*c,Status::READY);
        broadcastEvent(added?proto::ChannelEvt::ADDED:proto::ChannelEvt::UPDATED,*c);
        guard.unlock();
        Q_EMIT channelsChanged();
        return true;
    }
    if (req.kind()==Push::REMOVE) {
        if (!c) return send(Status::REMOVED);
        const auto channelId=c->id;
        guard.unlock();
        QString error;
        if (!removeChannel(channelId,&error)) return send(Status::REJECTED,error);
        return true;
    }
    if (!c || !c->receiving) return send(Status::STOPPED);
    if (req.kind()==Push::STOP) {
        stopRemote(*c);
        broadcastEvent(proto::ChannelEvt::UPDATED,*c);
        guard.unlock();
        Q_EMIT channelsChanged();
        return send(Status::STOPPED);
    }
    const bool video=req.kind()==Push::VIDEO;
    const auto &bytes=req.payload();
    if (bytes.empty()) return true;
    if (req.kind()==Push::POSTER) {
        if (!c->video.location.isEmpty() && bytes.size()<=65536 && (c->posterAt<0 || now-c->posterAt>3000)) {
            c->poster=QByteArray::fromStdString(bytes);
            c->posterAt=now;
        }
    } else {
        if (video) {
            if (c->video.location.isEmpty() || bytes.size()>2097152) return true;
            c->videoAt=now;
        } else if (req.kind()==Push::AUDIO) {
            if (c->audio.location.isEmpty() || bytes.size()>4096 || !req.timestamp() || req.timestamp()>5760) return true;
            c->audioAt=now;
        } else return true;
        if (!c->live && (c->video.location.isEmpty() || c->videoAt>=0)
            && (c->audio.location.isEmpty() || c->audioAt>=0)) {
            m_sfu->openRoom(c->id,"channels");
            m_sfu->addLocalPublisher(c->id,c->publisherId);
            c->live=true;
            broadcastEvent(proto::ChannelEvt::UPDATED,*c);
            stationControl(*c,Status::CONTROL);
            QMetaObject::invokeMethod(this,&ChannelService::channelsChanged,Qt::QueuedConnection);
        }
        if (c->live && !c->viewers.isEmpty())
            m_sfu->publishFrame(c->id,c->publisherId,video,QByteArray::fromStdString(bytes),req.timestamp(),0,video?0:req.timestamp());
    }
    if (now-station.lastAck>=60) {
        station.lastAck=now;
        return send(Status::ACK);
    }
    return true;
}
}
