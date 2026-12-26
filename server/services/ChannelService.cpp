#include <QRegularExpression>
#include "ChannelService.h"
#include <QTimer>
#include "storage/StorageManager.h"
#include <QFutureWatcher>

#include <QFile>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtGlobal>
#include <QVariantMap>

#include "common/EnvelopeFactory.h"
#include "common/Ids.h"
#include "common/Logger.h"
#include "net/SessionRegistry.h"
#include "streaming/ChannelPublisher.h"
#include "streaming/Sfu.h"
#include "streaming/NetworkFeed.h"

namespace qm {

namespace {
QString streamHandle(const QString &id)
{
    return "live-"+QString(id).remove('-').remove('{').remove('}').toLower();
}


// Only human track names cross the wire. A device label can itself be
// a file path, URL (including credentials), or SDP description.
QStringList publicAudioChoices(const SourceSpec &source)
{
    QStringList result;
    for (const auto &track : NetworkFeed::audioTracks(source)) {
        QString label=track.toMap().value("label").toString().trimmed();
        if (label.isEmpty() || label.contains('/') || label.contains('\\') || label.contains('@')
            || label.contains('\n') || label.contains('\r') || label.contains("://")
            || (!source.location.isEmpty() && label.contains(source.location,Qt::CaseInsensitive)))
            label=QObject::tr("Audio %1").arg(result.size()+1);
        result.append(label.left(96));
    }
    return result;
}

QString kindName(SourceKind kind)
{
    switch (kind) {
    case SourceKind::Camera:
        return QStringLiteral("camera");
    case SourceKind::Screen:
        return QStringLiteral("screen");
    case SourceKind::Microphone:
        return QStringLiteral("microphone");
    case SourceKind::Rtsp:
        return QStringLiteral("rtsp");
    case SourceKind::Url:
        return QStringLiteral("url");
    case SourceKind::File:
    default:
        return QStringLiteral("file");
    }
}

SourceKind kindFromName(const QString &name)
{
    if (name == QLatin1String("camera"))
        return SourceKind::Camera;
    if (name == QLatin1String("screen"))
        return SourceKind::Screen;
    if (name == QLatin1String("microphone"))
        return SourceKind::Microphone;
    if (name == QLatin1String("rtsp"))
        return SourceKind::Rtsp;
    if (name == QLatin1String("url"))
        return SourceKind::Url;
    return SourceKind::File;
}

} // namespace

ChannelService::ChannelService(SessionRegistry *sessions, Sfu *sfu, const QString &storePath,
                               QObject *parent)
    : QObject(parent)
    , m_sessions(sessions)
    , m_sfu(sfu)
    , m_storePath(storePath)
{
    loadStations();
    loadStore();
}

void ChannelService::startConfigured()
{
    QMutexLocker guard(&m_mutex);
    for (Channel *channel : m_channels) {
        QString error;
        if (channel->station.isEmpty() && channel->wantRunning && !startLocked(*channel, &error))
            qCWarning(lcApp) << "Cannot start channel" << channel->name << error;
    }
}

void ChannelService::startConfiguredAsync(std::function<void()> ready)
{
    // Publishers and their timers must be constructed on the service thread.
    // Open at most one capture device per turn, rechecking the saved intent
    // because the operator may have changed a channel during startup.
    QMutexLocker guard(&m_mutex);
    const auto ids=m_channels.keys();
    guard.unlock();
    auto *timer=new QTimer(this);
    connect(timer,&QTimer::timeout,this,[this,timer,ids,index=0,ready=std::move(ready)]() mutable {
        while (index<ids.size()) {
            QMutexLocker lock(&m_mutex);
            auto *channel=m_channels.value(ids.at(index++));
            if (!channel || !channel->station.isEmpty() || !channel->wantRunning) continue;
            QString error;
            if (!startLocked(*channel,&error))
                qCWarning(lcApp) << "Cannot start channel" << channel->name << error;
            return;
        }
        timer->stop();
        timer->deleteLater();
        ready();
    });
    timer->start(10);
}

ChannelService::~ChannelService()
{
    QMutexLocker locker(&m_mutex);
    for (Channel *channel : m_channels) {
        stopLocked(*channel);
        delete channel;
    }
    m_channels.clear();
}

void ChannelService::handle(const RequestContext &context, const proto::Envelope &envelope)
{
    switch (envelope.body_case()) {
    case proto::Envelope::kChannelListReq:
        onList(context, envelope);
        break;
    case proto::Envelope::kChannelJoin:
        onJoin(context, envelope);
        break;
    case proto::Envelope::kChannelLeave:
        onLeave(context, envelope);
        break;
    case proto::Envelope::kChannelBandwidth:
        onBandwidth(context, envelope);
        break;
    default:
        break;
    }
}

void ChannelService::setTransportMode(TransportMode mode)
{
    QMutexLocker locker(&m_mutex);
    m_transportMode = mode;
    for (Channel *channel : m_channels)
        applyChannelBitrateLocked(*channel);
}

void ChannelService::setDefaultBitrateKbps(int kbps)
{
    QMutexLocker locker(&m_mutex);
    m_defaultBitrateKbps = clampBitrateKbps(kbps);
    for (Channel *channel : m_channels)
        applyChannelBitrateLocked(*channel);
}

QVariantList ChannelService::listForAdmin() const
{
    QMutexLocker locker(&m_mutex);
    QVariantList out;
    for (const Channel *channel : m_order) {
        QVariantMap row;
        row.insert(QStringLiteral("id"), channel->id);
        row["handle"]=channel->handle;
        row.insert(QStringLiteral("name"), channel->name);
        row["hasVideo"]=!channel->video.location.isEmpty();
        row["running"]=channel->live || (channel->publisher && channel->publisher->isRunning());
        row["stationId"]=channel->station;
        row["stationName"]=m_stations.value(channel->station).name;
        if (!channel->station.isEmpty()) {
            row["status"]=channel->live ? tr("Live") : channel->receiving ? tr("Starting") : tr("Offline");
            row["receiving"]=channel->receiving;
        }
        row.insert(QStringLiteral("videoLabel"),
                   channel->video.location.isEmpty()
                       ? QStringLiteral("—")
                       : (channel->video.displayName.isEmpty() ? channel->video.location
                                                                : channel->video.displayName));
        row.insert(QStringLiteral("audioLabel"),
                   channel->audio.location.isEmpty()
                       ? QStringLiteral("—")
                       : (channel->audio.displayName.isEmpty() ? channel->audio.location
                                                                : channel->audio.displayName));
        row.insert("recordingAllowed",channel->recordingAllowed);
        row.insert(QStringLiteral("viewers"), channel->viewers.size());
        const int bitrate = channel->adminBitrateKbps > 0 ? channel->adminBitrateKbps
                                                          : m_defaultBitrateKbps;
        row.insert(QStringLiteral("bitrateKbps"), bitrate);
        row.insert(QStringLiteral("currentBandwidthKbps"), channel->publisher
            ? channel->publisher->videoBitrate() / 1000 : targetBitrateKbpsLocked(*channel));
        const auto &source = channel->video.location.isEmpty() ? channel->audio : channel->video;
        if (source.kind == SourceKind::Url || (source.kind==SourceKind::File && source.options.contains("qt_stream"))) {
            row["url"] = source.location;
            if (source.kind==SourceKind::File) {
                row["playlist"]=QJsonDocument::fromJson(source.options.value("qt_playlist").toUtf8()).toVariant().toList();
                row["shuffle"]=source.options.value("qt_shuffle")=="1";
            }
            row["format"] = source.kind==SourceKind::File ? QStringLiteral("file") : source.format;
            row["videoTrack"] = channel->video.options.value("qt_stream","-1").toInt();
            row["audioTrack"] = channel->audio.options.value("qt_stream","-1").toInt();
            row["audioTracks"] = NetworkFeed::audioTracks(channel->audio);
            row["status"] = channel->publisher ? channel->publisher->inputStatus() : QString();
        }
        row.insert(QStringLiteral("videoLocation"), channel->video.location);
        row.insert(QStringLiteral("audioLocation"), channel->audio.location);
        out.append(row);
    }
    return out;
}

bool ChannelService::saveGroup(const QString &anchor, const SourceSpec &input,
                               const QVariantList &rows, QString *error)
{
    QMutexLocker guard(&m_mutex);
    auto reject = [&](const QString &reason) { if (error) *error = reason; return false; };
    if (input.location.isEmpty() || rows.isEmpty())
        return reject(tr("Enter an endpoint and add at least one channel."));
    auto configured=input;
    if (input.kind==SourceKind::File) {
        const auto firstRow=rows.first().toMap();
        const auto files=firstRow["playlist"].toList();
        if (files.size()>500) return reject(tr("Choose up to 500 videos."));
        QJsonArray paths;
        for (const auto &file:files) {
            const auto spec=NetworkFeed::source(file.toString(),"file");
            if (spec.location.isEmpty()) return reject(tr("A playlist file cannot be opened. Check its location."));
            paths.append(spec.location);
        }
        if (!paths.isEmpty() && paths.first().toString()!=input.location)
            return reject(tr("Analyze the first video in the playlist before saving."));
        if (paths.size()>1) {
            configured.options["qt_playlist"]=QString::fromUtf8(QJsonDocument(paths).toJson(QJsonDocument::Compact));
            configured.options["qt_shuffle"]=firstRow["shuffle"].toBool() ? "1" : "0";
        }
    }
    auto endpoint = [](const Channel *c) -> const SourceSpec & {
        return c->video.location.isEmpty() ? c->audio : c->video;
    };
    auto matches = [&](const Channel *c, const SourceSpec &spec) {
        const auto &s = endpoint(c);
        return s.kind == spec.kind && s.location == spec.location && s.format == spec.format;
    };
    const auto *first = m_channels.value(anchor);
    if (!anchor.isEmpty() && (!first || (endpoint(first).kind != SourceKind::Url && !endpoint(first).options.contains("qt_stream"))))
        return reject(tr("The group changed. Close the editor and reopen it."));
    QHash<QString,Channel *> existing;
    auto order = m_order;
    int insertion = int(order.size());
    for (auto *item : m_order) {
        if (first && matches(item,endpoint(first))) {
            insertion = qMin(insertion,int(order.indexOf(item)));
            existing.insert(item->id,item);
            order.removeOne(item);
        } else if (matches(item,input)) {
            return reject(tr("This endpoint already exists. Use Edit group to add a channel."));
        }
    }

    // Stage everything before touching a publisher or writing the JSON file.
    std::vector<std::unique_ptr<Channel>> staged;
    QSet<QString> ids;
    for (const auto &value : rows) {
        const auto row = value.toMap();
        const auto id = row["id"].toString();
        const auto *old = existing.value(id);
        if (!id.isEmpty() && (!old || ids.contains(id)))
            return reject(tr("The channel list changed. Reopen the group."));
        auto c = std::make_unique<Channel>();
        c->id = old ? id : Ids::uuid();
        c->publisherId = makePublisherId(c->id);
        c->wantRunning = old ? old->wantRunning : true;
        c->handle = old ? old->handle : streamHandle(c->id);
        c->recordingAllowed = old && old->recordingAllowed;
        c->name = row["name"].toString().trimmed();
        c->adminBitrateKbps = clampBitrateKbps(row["bitrateKbps"].toInt());
        if (c->name.isEmpty()) return reject(tr("Every channel needs a name."));
        const int video = row.value("videoTrack",-1).toInt();
        auto track = [&](int key, const QString &label) {
            auto spec = configured;
            spec.options["qt_stream"] = QString::number(key);
            spec.displayName = label.isEmpty() ? tr("Track %1").arg(key) : label;
            return spec;
        };
        if (video >= 0) c->video = track(video,row["videoLabel"].toString());
        QSet<int> seen{video};
        QVariantList audios;
        for (const auto &item : row["audioTracks"].toList()) {
            const auto audio = item.toMap();
            const int key = audio.value("index",-1).toInt();
            if (key < 0 || seen.contains(key))
                return reject(tr("Choose distinct video and audio tracks for %1.").arg(c->name));
            seen.insert(key);
            const auto source = track(key,audio["label"].toString());
            if (audios.isEmpty()) c->audio = source;
            audios.append(QVariantMap{{"index",key},{"label",source.displayName}});
        }
        if (video < 0 && audios.isEmpty())
            return reject(tr("Choose video or audio for %1.").arg(c->name));
        if (!audios.isEmpty()) {
            c->audio.options["qt_audio"] = QString::fromUtf8(
                QJsonDocument::fromVariant(audios).toJson(QJsonDocument::Compact));
            if (audios.size() > 1) c->audio.displayName = tr("%1 audio tracks").arg(audios.size());
        }
        ids.insert(c->id);
        order.insert(insertion++,c.get());
        staged.push_back(std::move(c));
    }

    const auto previousIds = existing.keys();
    QList<Channel *> changed;
    const auto rollback = [&] {
        for (auto *old : changed)
            old->publisher->replaceInput(old->video,old->audio);
        return false;
    };
    for (const auto &next : staged) {
        auto *old = existing.value(next->id);
        if (old && old->publisher) {
            if (sourceToMap(old->audio) != sourceToMap(next->audio)
                || sourceToMap(old->video) != sourceToMap(next->video)) {
                changed.append(old);
                if (!old->publisher->replaceInput(next->video,next->audio)) {
                    if (error) *error = tr("Could not open %1. Check available codecs.").arg(next->name);
                    return rollback();
                }
            }
        } else if (!old && m_sfu && !startLocked(*next,error)) {
            return rollback();
        }
    }
    m_order.swap(order);
    if (!saveStore(error)) {
        m_order.swap(order);
        return rollback();
    }
    for (auto &next : staged) {
        auto *c = next.release();
        if (auto *old = existing.take(c->id)) {
            c->publisher = std::move(old->publisher);
            c->viewers = old->viewers;
            c->viewerBandwidthKbps = old->viewerBandwidthKbps;
            if (NetworkFeed::audioTracks(old->audio) == NetworkFeed::audioTracks(c->audio))
                c->audioChoices = old->audioChoices;
            else if (m_sfu)
                for (auto user : c->viewers) m_sfu->selectChannelAudio(c->id,user,0);
            delete old;
            applyChannelBitrateLocked(*c);
        }
        m_channels.insert(c->id,c);
    }
    for (auto *old : existing) {
        m_channels.remove(old->id);
        stopLocked(*old);
        if (m_sfu)
            for (auto user : old->viewers) m_sfu->removeParticipant(old->id,user);
        broadcastEvent(proto::ChannelEvt::REMOVED,*old);
        delete old;
    }
    // Other groups may shift when this one gains or loses a channel.
    for (auto *c : m_order)
        broadcastEvent(previousIds.contains(c->id) || !ids.contains(c->id) ? proto::ChannelEvt::UPDATED
                                                                : proto::ChannelEvt::ADDED,*c);
    guard.unlock();
    Q_EMIT channelsChanged();
    return true;
}

QString ChannelService::addChannel(const QString &name, const SourceSpec &video,
                                   const SourceSpec &audio, int bitrateKbps, QString *error)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        if (error)
            *error = QStringLiteral("Channel name is required");
        return {};
    }
    if (video.location.isEmpty() && audio.location.isEmpty()) {
        if (error)
            *error = QStringLiteral("Pick at least a video or audio source");
        return {};
    }

    auto *channel = new Channel;
    channel->id = Ids::uuid();
    channel->handle=streamHandle(channel->id);
    channel->name = trimmed;
    channel->video = video;
    channel->audio = audio;
    channel->adminBitrateKbps = bitrateKbps > 0 ? clampBitrateKbps(bitrateKbps) : 0;
    channel->publisherId = makePublisherId(channel->id);
    channel->wantRunning = true;

    {
        QMutexLocker locker(&m_mutex);
        m_channels.insert(channel->id, channel);
        m_order.append(channel);
        if ((m_sfu && !startLocked(*channel, error)) || !saveStore(error)) {
            m_channels.remove(channel->id);
            m_order.removeLast();
            delete channel;
            return {};
        }
    }

    broadcastEvent(proto::ChannelEvt::ADDED, *channel);
    Q_EMIT channelsChanged();
    qCInfo(lcApp) << "Channel added" << channel->id << channel->name;
    return channel->id;
}

bool ChannelService::updateChannel(const QString &channelId, const QString &name,
                                   const SourceSpec &video, const SourceSpec &audio,
                                   int bitrateKbps, QString *error)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        if (error)
            *error = QStringLiteral("Channel name is required");
        return false;
    }
    if (video.location.isEmpty() && audio.location.isEmpty()) {
        if (error)
            *error = QStringLiteral("Pick at least a video or audio source");
        return false;
    }

    Channel *channel = nullptr;
    {
        QMutexLocker locker(&m_mutex);
        channel = m_channels.value(channelId);
        if (!channel) {
            if (error)
                *error = QStringLiteral("Unknown channel");
            return false;
        }
        if (!channel->station.isEmpty()) {
            if (error) *error=tr("Edit device inputs on the streaming server.");
            return false;
        }
        const bool wasRunning = channel->publisher && channel->publisher->isRunning();
        const auto oldName = channel->name;
        const auto oldVideo = channel->video;
        const auto oldAudio = channel->audio;
        const int oldBitrate = channel->adminBitrateKbps;
        const bool restart = wasRunning && (sourceToMap(video) != sourceToMap(oldVideo)
                                            || sourceToMap(audio) != sourceToMap(oldAudio));
        channel->name = trimmed;
        channel->video = video;
        channel->audio = audio;
        channel->adminBitrateKbps = bitrateKbps > 0 ? clampBitrateKbps(bitrateKbps) : 0;
        if (restart) stopLocked(*channel);
        if ((restart && !startLocked(*channel, error)) || !saveStore(error)) {
            channel->name = oldName;
            channel->video = oldVideo;
            channel->audio = oldAudio;
            channel->adminBitrateKbps = oldBitrate;
            if (restart) {
                stopLocked(*channel);
                startLocked(*channel, nullptr);
            }
            return false;
        }
        if (!restart) applyChannelBitrateLocked(*channel);
    }

    broadcastEvent(proto::ChannelEvt::UPDATED, *channel);
    Q_EMIT channelsChanged();
    qCInfo(lcApp) << "Channel updated" << channelId << trimmed;
    return true;
}

bool ChannelService::removeChannel(const QString &channelId, QString *error)
{
    proto::ChannelInfo removedInfo;
    {
        QMutexLocker locker(&m_mutex);
        Channel *channel = m_channels.take(channelId);
        if (!channel) {
            if (error)
                *error = QStringLiteral("Unknown channel");
            return false;
        }
        const auto position = m_order.indexOf(channel);
        m_order.removeAt(position);
        if (!saveStore(error)) {
            m_order.insert(position,channel);
            m_channels.insert(channelId,channel);
            return false;
        }
        if (!channel->station.isEmpty()) {
            stationControl(*channel,proto::StationStatus::REMOVED);
            m_sourceIds.remove(channel->station+"/"+channel->source);
        }
        const QSet<UserId> viewers = channel->viewers;
        stopLocked(*channel);
        removedInfo = toInfo(*channel);
        removedInfo.set_running(false);
        delete channel;

        if (m_sfu) {
            for (UserId viewer : viewers)
                m_sfu->removeParticipant(channelId, viewer);
        }
    }

    if (m_sessions) {
        proto::Envelope env = EnvelopeFactory::event();
        auto *evt = env.mutable_channel_evt();
        evt->set_change(proto::ChannelEvt::REMOVED);
        *evt->mutable_channel() = removedInfo;
        m_sessions->broadcastAll(env);
    }
    Q_EMIT channelsChanged();
    return true;
}

bool ChannelService::startChannel(const QString &channelId, QString *error)
{
    QMutexLocker locker(&m_mutex);
    Channel *channel = m_channels.value(channelId);
    if (!channel) {
        if (error)
            *error = QStringLiteral("Unknown channel");
        return false;
    }
    if (!startLocked(*channel, error)) return false;
    const bool wanted = channel->wantRunning;
    channel->wantRunning = true;
    if (!saveStore(error)) {
        channel->wantRunning = wanted;
        if (!wanted) stopLocked(*channel);
        return false;
    }
    locker.unlock();
    broadcastEvent(proto::ChannelEvt::UPDATED, *channel);
    Q_EMIT channelsChanged();
    return true;
}

bool ChannelService::stopChannel(const QString &channelId, QString *error)
{
    QMutexLocker locker(&m_mutex);
    Channel *channel = m_channels.value(channelId);
    if (!channel) {
        if (error)
            *error = QStringLiteral("Unknown channel");
        return false;
    }
    const bool wanted = channel->wantRunning;
    channel->wantRunning = false;
    if (!saveStore(error)) {
        channel->wantRunning = wanted;
        return false;
    }
    stopLocked(*channel);
    locker.unlock();
    broadcastEvent(proto::ChannelEvt::UPDATED, *channel);
    Q_EMIT channelsChanged();
    return true;
}

bool ChannelService::setHandle(const QString &id,const QString &handle,QString *error)
{
    const auto name=QStringLiteral("live-")+handle.toLower();
    static const QRegularExpression valid("\\A[A-Za-z0-9_]{1,40}\\z");
    QMutexLocker locker(&m_mutex);
    auto *channel=m_channels.value(id);
    if (!channel || !valid.match(handle).hasMatch()) {
        *error=tr("Use 1–40 letters, numbers or underscores.");
        return false;
    }
    if (channel->handle==name) return true;
    for (const auto *other:std::as_const(m_channels)) {
        if (other->handle==name || (other!=channel && streamHandle(other->id)==name)) {
            *error=tr("This live channel ID is already in use.");
            return false;
        }
    }
    const auto previous=channel->handle;
    channel->handle=name;
    if (!saveStore(error)) { channel->handle=previous; return false; }
    if (channel->receiving) stationControl(*channel,proto::StationStatus::CONTROL);
    broadcastEvent(proto::ChannelEvt::UPDATED,*channel);
    locker.unlock();
    Q_EMIT channelsChanged();
    return true;
}

bool ChannelService::setRecordingAllowed(const QString &id, bool allowed, QString *error)
{
    QMutexLocker locker(&m_mutex);
    auto *channel=m_channels.value(id);
    if (!channel) {
        if (error) *error=tr("Unknown channel");
        return false;
    }
    if (channel->recordingAllowed==allowed) return true;
    channel->recordingAllowed=allowed;
    if (!saveStore(error)) {
        channel->recordingAllowed=!allowed;
        return false;
    }
    locker.unlock();
    broadcastEvent(proto::ChannelEvt::UPDATED,*channel);
    Q_EMIT channelsChanged();
    return true;
}

bool ChannelService::setChannelBitrateKbps(const QString &channelId, int kbps, QString *error)
{
    QMutexLocker locker(&m_mutex);
    Channel *channel = m_channels.value(channelId);
    if (!channel) {
        if (error)
            *error = QStringLiteral("Unknown channel");
        return false;
    }
    const int previous = channel->adminBitrateKbps;
    channel->adminBitrateKbps = clampBitrateKbps(kbps);
    if (!saveStore(error)) {
        channel->adminBitrateKbps = previous;
        return false;
    }
    applyChannelBitrateLocked(*channel);
    // Intentionally skip channelsChanged — admin UI updates the slider locally
    // without rebuilding the list mid-drag.
    return true;
}

void ChannelService::onUserOffline(UserId user)
{
    QStringList rooms;
    {
        QMutexLocker locker(&m_mutex);
        for (Channel *channel : m_channels) {
            if (channel->viewers.contains(user))
                rooms.append(channel->id);
        }
    }
    for (const QString &id : rooms)
        leaveViewer(id, user);
}

QByteArray ChannelService::preview(const QString &id)
{
    QMutexLocker locker(&m_mutex);
    auto *entry=m_channels.value(id);
    if (entry && entry->live) return entry->poster;
    if (!entry || !entry->publisher || !entry->publisher->isRunning() || entry->video.location.isEmpty()) return {};
    return entry->publisher->preview();
}

void ChannelService::onList(const RequestContext &context, const proto::Envelope &envelope)
{
    proto::Envelope reply = EnvelopeFactory::reply(envelope);
    auto *out = reply.mutable_channel_list_res();
    const auto &key=envelope.channel_list_req().preview_id();
    if (!key.empty()) {
        if (context.user && key.size()<=128) {
            const auto poster=preview(QString::fromStdString(key));
            // The dispatcher serializes requests per connection on a worker
            // without an event loop. Finish metering before releasing its slot.
            if (!poster.isEmpty() && (!m_storage || m_storage->meter(context.user,"channel_preview",0,poster.size()).result()))
                out->set_preview_jpeg(poster.toStdString());
        }
        m_sessions->sendToConn(context.conn,reply);
        return;
    }
    QMutexLocker locker(&m_mutex);
    *out->mutable_directory()=directoryLocked();
    for (const Channel *channel : m_order)
        *out->add_channels() = toInfo(*channel);
    m_sessions->sendToConn(context.conn, reply);
}

void ChannelService::setStorage(StorageManager *storage)
{
    m_storage=storage;
    connect(m_sfu,&Sfu::mediaUsage,this,[this](const QString &room,quint64 user,const QString &kind,qint64 bytes) {
        if (kind!="channels") return;
        auto *watcher=new QFutureWatcher<bool>(this);
        connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,room,user] {
            watcher->deleteLater();
            if (watcher->result()) return;
            leaveViewer(room,user);
            auto e=EnvelopeFactory::event();
            e.mutable_call_hangup()->set_call_id(room.toStdString());
            e.mutable_call_hangup()->set_reason("Network allowance reached.");
            m_sessions->sendTo(user,e);
        });
        watcher->setFuture(m_storage->meter(user,kind,0,bytes));
    });
}

void ChannelService::onJoin(const RequestContext &context, const proto::Envelope &envelope)
{
    const auto &req = envelope.channel_join();
    const QString channelId = QString::fromStdString(req.channel_id()).trimmed();
    if (channelId.isEmpty()) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_INVALID,
                                                      QStringLiteral("Missing channel id")));
        return;
    }

    if (m_storage && !m_storage->meter(context.user,"channels",1,0,true).result()) {
        m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_FORBIDDEN,
                               tr("Network allowance reached.")));
        return;
    }
    const int bw = clampBitrateKbps(int(req.bandwidth_kbps()));
    proto::Envelope reply = EnvelopeFactory::reply(envelope);
    {
        QMutexLocker locker(&m_mutex);
        Channel *channel = m_channels.value(channelId);
        if (!channel || (!channel->live && (!channel->publisher || !channel->publisher->isRunning()))) {
            m_sessions->sendToConn(context.conn,
                                   EnvelopeFactory::error(envelope, proto::ERR_NOT_FOUND,
                                                          QStringLiteral("Channel offline")));
            return;
        }
        channel->viewers.insert(context.user);
        channel->audioChoices.remove(context.user);
        if (bw > 0)
            channel->viewerBandwidthKbps.insert(context.user, bw);
        applyChannelBitrateLocked(*channel);

        // Keep the channel alive until the subscription and reply are complete.
        if (m_sfu) {
            m_sfu->openRoom(channelId);
            m_sfu->addParticipant(channelId, context.user);
            m_sfu->selectChannelAudio(channelId,context.user,0);
        }

        auto *joined = reply.mutable_channel_joined();
        joined->set_channel_id(channelId.toStdString());
        joined->set_name(channel->name.toStdString());
        joined->set_session_id(channelId.toStdString());
        joined->set_publisher_id(channel->publisherId);
        joined->set_recording_allowed(channel->recordingAllowed);
        joined->set_has_video(!channel->video.location.isEmpty());
        joined->set_has_audio(!channel->audio.location.isEmpty());
        for (const auto &label : publicAudioChoices(channel->audio))
            joined->add_audio_choices(label.toStdString());
        if (m_sfu) {
            for (const proto::TrackInfo &track : m_sfu->tracksOf(channelId, channel->publisherId))
                *joined->add_tracks() = track;
        }
        broadcastEvent(proto::ChannelEvt::UPDATED,*channel);
    }
    m_sessions->sendToConn(context.conn, reply);
    qCInfo(lcApp) << "Channel join" << channelId << "user" << context.user << "bw" << bw;
}

void ChannelService::onLeave(const RequestContext &context, const proto::Envelope &envelope)
{
    const QString channelId = QString::fromStdString(envelope.channel_leave().channel_id());
    if (channelId.isEmpty())
        return;
    leaveViewer(channelId, context.user);
}

void ChannelService::onBandwidth(const RequestContext &context, const proto::Envelope &envelope)
{
    const auto &req = envelope.channel_bandwidth();
    const QString channelId = QString::fromStdString(req.channel_id()).trimmed();
    const int bw = clampBitrateKbps(int(req.bandwidth_kbps()));
    if (channelId.isEmpty() || (!req.audio_choice() && bw <= 0))
        return;

    QMutexLocker locker(&m_mutex);
    Channel *channel = m_channels.value(channelId);
    if (!channel || !channel->viewers.contains(context.user))
        return;
    if (bw > 0) channel->viewerBandwidthKbps.insert(context.user, bw);
    if (req.audio_choice() && req.audio_choice() <= NetworkFeed::audioTracks(channel->audio).size()) {
        const int choice = int(req.audio_choice()) - 1;
        channel->audioChoices.insert(context.user,choice);
        if (m_sfu) m_sfu->selectChannelAudio(channelId,context.user,choice);
    }
    applyChannelBitrateLocked(*channel);
}

void ChannelService::leaveViewer(const QString &channelId, UserId user)
{
    {
        QMutexLocker locker(&m_mutex);
        Channel *channel = m_channels.value(channelId);
        if (!channel || !channel->viewers.remove(user))
            return;
        channel->viewerBandwidthKbps.remove(user);
        channel->audioChoices.remove(user);
        applyChannelBitrateLocked(*channel);
        broadcastEvent(proto::ChannelEvt::UPDATED,*channel);
    }
    if (m_sfu)
        m_sfu->removeParticipant(channelId, user);
}

void ChannelService::broadcastEvent(proto::ChannelEvt::Change change, const Channel &channel)
{
    if (!m_sessions)
        return;
    proto::Envelope env = EnvelopeFactory::event();
    auto *evt = env.mutable_channel_evt();
    evt->set_change(change);
    *evt->mutable_channel() = toInfo(channel);
    m_sessions->broadcastAll(env);
}

proto::ChannelInfo ChannelService::toInfo(const Channel &channel) const
{
    proto::ChannelInfo info;
    info.set_id(channel.id.toStdString());
    info.set_position(m_order.indexOf(&channel) + 1);
    info.set_recording_allowed(channel.recordingAllowed);
    for (const auto &label : publicAudioChoices(channel.audio))
        info.add_audio_choices(label.toStdString());
    info.set_name(channel.name.toStdString());
    if (!channel.station.isEmpty()) {
        info.set_station_id(channel.station.toStdString());
        info.set_station_name(m_stations.value(channel.station).name.toStdString());
    }
    const bool running = channel.live || (channel.publisher && channel.publisher->isRunning());
    info.set_running(running);
    info.set_has_video(!channel.video.location.isEmpty());
    info.set_has_audio(!channel.audio.location.isEmpty());
    if (info.has_video()) info.set_video_label("H.264");
    if (info.has_audio()) info.set_audio_label("Opus");
    info.set_handle(channel.handle.toStdString());
    info.set_viewer_count(uint32_t(channel.viewers.size()));
    info.set_bitrate_kbps(uint32_t(channel.publisher
        ? channel.publisher->videoBitrate() / 1000 : targetBitrateKbpsLocked(channel)));
    return info;
}

bool ChannelService::startLocked(Channel &channel, QString *error)
{
    if (!channel.station.isEmpty()) {
        if (error) *error=tr("Start capture on the streaming server.");
        return false;
    }
    if (channel.publisher && channel.publisher->isRunning())
        return true;
    if (!m_sfu) {
        if (error)
            *error = QStringLiteral("SFU unavailable");
        return false;
    }

    channel.publisher = std::make_unique<ChannelPublisher>(m_sfu, channel.id, channel.publisherId,
                                                           channel.video, channel.audio, this);
    channel.publisher->setVideoBitrate(targetBitrateKbpsLocked(channel) * 1000);
    connect(channel.publisher.get(), &ChannelPublisher::inputChanged, this, &ChannelService::channelsChanged, Qt::QueuedConnection);
    connect(channel.publisher.get(), &ChannelPublisher::errorOccurred, this,
            [this](const QString &message) {
                qCWarning(lcApp) << "ChannelPublisher:" << message;
            });
    channel.publisher->setAudienceActive(m_transportMode == TransportMode::Direct || !channel.viewers.isEmpty());
    if (!channel.publisher->start()) {
        if (error)
            *error = QStringLiteral("Cannot start capture for this channel");
        channel.publisher.reset();
        return false;
    }
    return true;
}

void ChannelService::applyChannelBitrateLocked(Channel &channel)
{
    if (channel.receiving) {
        stationControl(channel,proto::StationStatus::CONTROL);
        return;
    }
    if (!channel.publisher)
        return;
    // Viewer requests run on pool threads. Encoder swaps belong to the
    // publisher thread, serialized with capture and the quality timer.
    auto *publisher = channel.publisher.get();
    const int cap = targetBitrateKbpsLocked(channel) * 1000;
    const bool active = m_transportMode == TransportMode::Direct || !channel.viewers.isEmpty();
    QSet<int> choices;
    for (auto viewer : channel.viewers) choices.insert(channel.audioChoices.value(viewer,0));
    if (choices.isEmpty()) choices.insert(0);
    QMetaObject::invokeMethod(publisher, [publisher, cap, active, choices] {
        if (!active) publisher->setAudienceActive(false);
        publisher->setAudioChoices(choices);
        publisher->setVideoBitrate(cap);
        if (active) publisher->setAudienceActive(true);
    }, Qt::QueuedConnection);
}

int ChannelService::targetBitrateKbpsLocked(const Channel &channel) const
{
    // The publisher sends one encoded stream to every subscriber.
    int target = channel.adminBitrateKbps > 0 ? channel.adminBitrateKbps : m_defaultBitrateKbps;
    for (int kbps : channel.viewerBandwidthKbps) {
        if (kbps > 0)
            target = qMin(target, kbps);
    }
    return qBound(200, target, 8000);
}

int ChannelService::clampBitrateKbps(int kbps)
{
    if (kbps <= 0)
        return 0;
    return qBound(200, kbps, 8000);
}

void ChannelService::stopLocked(Channel &channel)
{
    if (channel.receiving) stopRemote(channel,tr("Stopped by the main server."));
    if (channel.publisher) {
        channel.publisher->stop();
        channel.publisher.reset();
    }
}

void ChannelService::loadStore()
{
    QFile file(m_storePath);
    if (!file.exists() || !file.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isArray())
        return;
    for (const QJsonValue &value : doc.array()) {
        const QJsonObject obj = value.toObject();
        auto *channel = new Channel;
        channel->id = obj.value(QStringLiteral("id")).toString();
        channel->name = obj.value(QStringLiteral("name")).toString();
        channel->video = sourceFromMap(obj.value(QStringLiteral("video")).toObject().toVariantMap());
        channel->audio = sourceFromMap(obj.value(QStringLiteral("audio")).toObject().toVariantMap());
        channel->handle=obj.value("handle").toString(streamHandle(channel->id));
        channel->recordingAllowed = obj.value("recordingAllowed").toBool(false);
        channel->wantRunning = obj.value(QStringLiteral("wantRunning")).toBool(true);
        channel->adminBitrateKbps = obj.value(QStringLiteral("bitrateKbps")).toInt(0);
        if (channel->adminBitrateKbps > 0)
            channel->adminBitrateKbps = clampBitrateKbps(channel->adminBitrateKbps);
        if (channel->id.isEmpty() || channel->name.isEmpty()) {
            delete channel;
            continue;
        }
        channel->station=obj.value("station").toString();
        channel->source=obj.value("source").toString();
        if (!channel->station.isEmpty()) {
            if (!m_stations.contains(channel->station) || channel->source.isEmpty()) { delete channel; continue; }
            m_sourceIds[channel->station+"/"+channel->source]=channel->id;
        }
        channel->publisherId = makePublisherId(channel->id);
        m_channels.insert(channel->id, channel);
        m_order.append(channel);
    }
}

bool ChannelService::saveStore(QString *error) const
{
    QJsonArray array;
    for (const Channel *channel : m_order) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), channel->id);
        obj.insert(QStringLiteral("name"), channel->name);
        obj.insert(QStringLiteral("wantRunning"), channel->wantRunning);
        obj.insert("handle",channel->handle);
        if (!channel->station.isEmpty()) {
            obj.insert("station",channel->station);
            obj.insert("source",channel->source);
        }
        obj.insert("recordingAllowed",channel->recordingAllowed);
        if (channel->adminBitrateKbps > 0)
            obj.insert(QStringLiteral("bitrateKbps"), channel->adminBitrateKbps);
        obj.insert(QStringLiteral("video"),
                   QJsonObject::fromVariantMap(sourceToMap(channel->video)));
        obj.insert(QStringLiteral("audio"),
                   QJsonObject::fromVariantMap(sourceToMap(channel->audio)));
        array.append(obj);
    }
    QSaveFile file(m_storePath);
    const auto data = QJsonDocument(array).toJson(QJsonDocument::Indented);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        if (error) *error = tr("Cannot save channels. %1").arg(file.errorString());
        qCWarning(lcApp) << "Cannot write channel store" << m_storePath;
        return false;
    }
    return true;
}

UserId ChannelService::makePublisherId(const QString &channelId)
{
    return 0xC000000000000000ULL | (quint64(qHash(channelId, 0xC0FFEEu)) & 0x0FFFFFFFFFFFFFFFULL);
}

QVariantMap ChannelService::sourceToMap(const SourceSpec &spec)
{
    QVariantMap map;
    map.insert(QStringLiteral("kind"), kindName(spec.kind));
    map.insert(QStringLiteral("location"), spec.location);
    map.insert(QStringLiteral("format"), spec.format);
    map.insert(QStringLiteral("displayName"), spec.displayName);
    QVariantMap options;
    for (auto it = spec.options.begin(); it != spec.options.end(); ++it)
        options.insert(it.key(), it.value());
    map.insert(QStringLiteral("options"), options);
    return map;
}

SourceSpec ChannelService::sourceFromMap(const QVariantMap &map)
{
    SourceSpec spec;
    spec.kind = kindFromName(map.value(QStringLiteral("kind")).toString());
    spec.location = map.value(QStringLiteral("location")).toString();
    spec.format = map.value(QStringLiteral("format")).toString();
    spec.displayName = map.value(QStringLiteral("displayName")).toString();
    const QVariantMap options = map.value(QStringLiteral("options")).toMap();
    for (auto it = options.begin(); it != options.end(); ++it)
        spec.options.insert(it.key(), it.value().toString());
    return spec;
}

} // namespace qm
