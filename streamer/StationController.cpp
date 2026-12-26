#include "StationController.h"
#include "DeviceFeed.h"
#include "common/EnvelopeFactory.h"
#include "common/Ids.h"
#include "media/MediaSource.h"
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QWindowCapture>

namespace qm {
using Push=proto::StationPush;
using Status=proto::StationStatus;

namespace {
QString label(const SourceSpec &spec)
{
    return spec.displayName.isEmpty() ? spec.location : spec.displayName;
}

SourceSpec source(const QList<SourceSpec> &sources,const QString &location)
{
    for (const auto &s:sources) if (s.location==location) return s;
    return {};
}

QStringList labels(const QList<SourceSpec> &sources)
{
    QStringList list{StationController::tr("None")};
    for (const auto &spec:sources) list.append(label(spec));
    return list;
}

int indexOf(const QList<SourceSpec> &sources,const QString &location)
{
    if (location.isEmpty()) return 0;
    for (int i=0;i<sources.size();++i) if (sources.at(i).location==location) return i+1;
    return -1;
}
}

StationController::StationController(QObject *parent) : QObject(parent)
{
    m_store.setProfile(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)+"/streaming-server");
    if (m_store.load(m_saved) && m_saved.valid()) m_login=m_saved;
    else {
        m_login.host=m_settings.value("station/host").toString();
        m_login.port=m_settings.value("station/port",7400).toInt();
    }
    m_resources.start();
    m_retry.setSingleShot(true);
    connect(&m_retry,&QTimer::timeout,this,&StationController::connectNow);
    connect(&m_timer,&QTimer::timeout,this,&StationController::tick);
    connect(&m_network,&NetworkClient::stateChanged,this,[this](NetworkClient::State state) {
        if (!m_wanted || m_retry.isActive()) return;
        if (state==NetworkClient::State::Connected) {
            if (m_network.peerCertificateDigest()!=m_login.certificate) {
                reset(tr("Certificate mismatch. Check the address and pairing code."),false);
                return;
            }
            push(Push::HELLO);
        } else if (state==NetworkClient::State::Disconnected) {
            reset(tr("Connection lost."),true);
        }
    });
    connect(&m_network,&NetworkClient::errorOccurred,this,[this](const QString &error) {
        if (m_wanted && !m_retry.isActive()) reset(error,true);
    });
    connect(&m_network,&NetworkClient::envelopeReceived,this,[this](const proto::Envelope &event) {
        if (m_wanted && event.has_station_status()) receive(event.station_status());
    });
}

StationController::~StationController()
{
    reset({},false);
    m_network.shutdown();
    qDeleteAll(m_channels);
}

void StationController::connectStation(const QString &host,int port,const QString &code,bool remember)
{
    if (m_wanted) return;
    const auto key=code.trimmed();
    static const QRegularExpression valid("^QMS1[.][0-9a-f]{64}[.][0-9a-f]{64}$");
    if (host.trimmed().isEmpty() || port<1 || port>65535) {
        m_status=tr("Enter the main server address and TCP port.");
        Q_EMIT connectionChanged();
        return;
    }
    if (key.isEmpty() && remembered() && m_saved.host==host.trimmed() && m_saved.port==port) {
        m_login=m_saved;
    } else if (valid.match(key).hasMatch()) {
        m_login={host.trimmed(),port,{},key.right(64),QByteArray::fromHex(key.mid(5,64).toLatin1())};
    } else {
        m_status=tr("Paste the pairing code from Live streams → Streaming servers.");
        Q_EMIT connectionChanged();
        return;
    }
    m_remember=remember && canRemember();
    m_wanted=true;
    connectNow();
}

void StationController::connectNow()
{
    m_status=tr("Connecting…");
    m_sent=m_ack=0;
    m_received.restart();
    m_timer.start(1000);
    m_network.connectToServer(host(),quint16(port()));
    Q_EMIT connectionChanged();
}

void StationController::reset(const QString &reason,bool retry)
{
    m_timer.stop();
    m_retry.stop();
    m_wanted=false;
    m_online=false;
    m_network.disconnectFromServer();
    for (auto *c:m_channels) {
        c->release();
        c->live=c->removing=c->stopping=false;
        c->viewers=0;
        if (!retry) c->wanted=false;
    }
    m_status=reason;
    if (retry) {
        m_status+=tr(" Retrying in 5 seconds.");
        m_wanted=true;
        m_retry.start(5000);
    } else {
        m_login.password.clear();
        qDeleteAll(m_channels);
        m_channels.clear();
    }
    Q_EMIT connectionChanged();
    Q_EMIT channelsChanged();
}

bool StationController::resumeOnLaunch() const
{
    return remembered() && m_login.password==m_saved.password && m_settings.value(profile()+"/resume",false).toBool();
}

void StationController::setResumeOnLaunch(bool enabled)
{
    if (!m_online || !remembered() || m_login.password!=m_saved.password) return;
    m_settings.setValue(profile()+"/resume",enabled);
    saveChannels();
    Q_EMIT connectionChanged();
}

void StationController::restoreSession()
{
    if (!resumeOnLaunch() || m_wanted) return;
    m_restoring=true;
    connectStation(m_saved.host,m_saved.port,{},true);
}

void StationController::disconnectStation()
{
    if (resumeOnLaunch()) setResumeOnLaunch(false);
    m_restoring=false;
    reset({},false);
}

void StationController::forget()
{
    if (remembered()) {
        const auto key=QString::fromLatin1(QCryptographicHash::hash(m_saved.password.toLatin1(),QCryptographicHash::Sha256).toHex());
        m_settings.remove("devices/"+key+"/resume");
    }
    if (m_store.remove()) m_saved={};
    else m_status=tr("Could not remove saved credentials.");
    Q_EMIT connectionChanged();
}

QString StationController::profile() const
{
    return "devices/"+QString::fromLatin1(QCryptographicHash::hash(m_login.password.toLatin1(),QCryptographicHash::Sha256).toHex());
}

void StationController::Channel::release()
{
    feed.reset();
    if (desktop) desktop->pause();
}

void StationController::loadChannels()
{
    const auto rows=m_settings.value(profile()).toList();
    const auto oldScreen=MediaSource::defaultScreen().location;
    for (const auto &entry:rows) {
        const auto row=entry.toMap();
        const auto id=row["id"].toString();
        if (id.isEmpty() || m_channels.contains(id)) continue;
        auto *c=new Channel;
        c->id=id;
        c->title=row["title"].toString();
        c->camera=row["camera"].toString();
        c->mic=row["mic"].toString();
        c->screen=row["screen"].toString();
        c->priority=qBound(0,row["priority"].toInt(),2);
        if (!oldScreen.isEmpty() && c->camera==oldScreen) { c->screen="all"; c->camera.clear(); }
        if (c->screen=="all") c->selection.displayName=tr("All displays");
        else if (!c->screen.isEmpty()) c->message=tr("Choose the screen source again before starting.");
        c->wanted=m_restoring && resumeOnLaunch() && row["resume"].toBool() && c->message.isEmpty();
        m_channels.insert(id,c);
    }
}

void StationController::saveChannels()
{
    QVariantList rows;
    for (const auto *c:m_channels)
        rows.append(QVariantMap{{"id",c->id},{"title",c->title},{"camera",c->camera},{"mic",c->mic},{"resume",c->wanted},{"screen",c->screen},{"priority",c->priority}});
    m_settings.setValue(profile(),rows);
    m_settings.sync();
}

QList<SourceSpec> StationController::inputs(bool video) const
{
    if (video) {
        return MediaSource::enumerateCameras();
    }
    auto audio=MediaSource::enumerateMicrophones();
    const auto outputs=MediaSource::enumerateSystemAudio(audio);
    if (!outputs.isEmpty()) {
        auto system=outputs.first();
        system.options["continuous_audio"]="1";
        audio.append(system);
    }
    return audio;
}

void StationController::refreshDevices()
{
    m_cameras=inputs(true);
    m_mics=inputs(false);
    Q_EMIT devicesChanged();
    Q_EMIT channelsChanged();
}

QStringList StationController::cameras() const { return labels(m_cameras); }
QStringList StationController::microphones() const { return labels(m_mics); }

QVariantList StationController::channels() const
{
    QVariantList rows;
    for (const auto *c:m_channels) {
        const auto state=c->removing ? tr("Removing…") : c->stopping ? tr("Stopping…") : !c->wanted ? tr("Stopped") :
                         !c->live ? tr("Starting…") : c->feed ? tr("Live") : tr("Waiting for viewers");
        const int video=indexOf(m_cameras,c->camera),audio=indexOf(m_mics,c->mic);
        rows.append(QVariantMap{{"id",c->id},{"title",c->title},{"handle",c->handle},{"status",state},
            {"screen",!c->screen.isEmpty()},{"camera",!c->screen.isEmpty() ? c->selection.displayName : video<0?tr("Camera unavailable"):label(source(m_cameras,c->camera))},
            {"mic",audio<0?tr("Microphone unavailable"):label(source(m_mics,c->mic))},
            {"videoIndex",video},{"audioIndex",audio},{"error",c->message},{"viewers",c->viewers},
            {"wanted",c->wanted},{"busy",c->removing || c->stopping},{"live",c->live},
            {"kbps",c->feed ? c->feed->target() : 0},{"poster",c->poster}});
    }
    return rows;
}

QStringList StationController::listShareWindows()
{
    m_windows.clear();
    QStringList titles;
    for (const auto &window:QWindowCapture::capturableWindows()) {
        if (!window.isValid() || window.description().trimmed().isEmpty()) continue;
        m_windows.append(window);
        const auto title=window.description().trimmed();
        titles.append(title.startsWith("Window 0x") ? tr("Window %1").arg(m_windows.size()) : title);
    }
    return titles;
}

QCapturableWindow StationController::shareWindowAt(int index) const
{
    return index>0 ? m_windows.value(index-1) : QCapturableWindow{};
}

QString StationController::publishScreen(const QString &id,const QString &title,const QString &kind,int index,int priority,bool audio)
{
    SourceSpec selection;
    QCapturableWindow window;
    if (kind=="window") {
        window=shareWindowAt(index);
        if (!window.isValid() || !QWindowCapture::capturableWindows().contains(window))
            return tr("That window closed. Choose a window again.");
        selection.kind=SourceKind::Screen;
        selection.displayName=tr("Window");
    } else {
        selection=m_picker->source(kind,index);
        if (selection.location.isEmpty()) return tr("The display changed. Choose a screen source again.");
    }
    const int mic=audio ? indexOf(m_mics,"default") : 0;
    if (audio && (mic<=0 || m_mics.at(mic-1).format!="wasapi"))
        return tr("System audio is unavailable. Refresh devices or share without sound.");
    return publishSource(id,title,0,mic,kind,qBound(0,priority,2),selection,window);
}

QString StationController::publish(const QString &id,const QString &title,int camera,int mic)
{
    return publishSource(id,title,camera,mic,{},0,{},{});
}

QString StationController::publishSource(const QString &id,const QString &title,int camera,int mic,
                                         const QString &kind,int priority,const SourceSpec &selection,const QCapturableWindow &window)
{
    auto *c=m_channels.value(id);
    if (!m_online || (!id.isEmpty() && !c) || (c && (c->wanted || c->stopping || c->removing)))
        return tr("Connect to the main server and stop this channel before editing.");
    const auto name=title.simplified();
    if (name.isEmpty() || name.size()>80) return tr("Enter a name of up to 80 characters.");
    if (camera<0 || camera>m_cameras.size() || mic<0 || mic>m_mics.size() || (!camera && !mic && kind.isEmpty()))
        return tr("Select a video or audio source.");
    if (!c) {
        if (m_channels.size()>=64) return tr("Each server can have up to 64 device channels.");
        c=new Channel;
        c->id=Ids::uuid();
        m_channels.insert(c->id,c);
    }
    c->desktop.reset();
    c->selection=selection;
    c->screen=kind;
    c->window=window;
    c->priority=priority;
    if (!kind.isEmpty()) {
        c->desktop=std::move(m_picker);
        m_picker=std::make_unique<DesktopShare>();
        Q_EMIT pickerChanged();
        watchDesktop(c);
    }
    c->title=name;
    c->camera=m_cameras.value(camera-1).location;
    c->mic=m_mics.value(mic-1).location;
    c->poster.clear();
    saveChannels();
    start(c->id);
    return {};
}

void StationController::watchDesktop(Channel *c)
{
    connect(c->desktop.get(),&DesktopShare::layoutChanged,this,[this,c] {
        if (c->screen=="window") return;
        c->selection={};
        if (c->wanted && m_online) stop(c->id);
        c->wanted=false;
        c->message=tr("Displays changed. Choose the screen source again.");
        Q_EMIT channelsChanged();
    });
}

void StationController::start(const QString &id)
{
    auto *c=m_channels.value(id);
    if (!m_online || !c || c->wanted || c->removing || c->stopping) return;
    if (c->screen=="all" && !c->desktop) {
        c->desktop=std::make_unique<DesktopShare>();
        c->selection=c->desktop->source("all",-1);
        watchDesktop(c);
    }
    if (!c->screen.isEmpty() && (c->screen=="window" ? !c->window.isValid() : c->selection.location.isEmpty())) {
        c->message=tr("Choose the screen source again before starting.");
    } else if (indexOf(m_cameras,c->camera)<0 || indexOf(m_mics,c->mic)<0) {
        c->message=tr("Device missing. Refresh inputs or edit this channel.");
    } else {
        c->wanted=true;
        c->dropped=false;
        c->message.clear();
        push(Push::START,c);
        if (resumeOnLaunch()) saveChannels();
    }
    Q_EMIT channelsChanged();
}

void StationController::stop(const QString &id)
{
    auto *c=m_channels.value(id);
    if (!c || !c->wanted || !m_online) return;
    c->release();
    c->wanted=c->live=false;
    c->stopping=true;
    c->viewers=0;
    push(Push::STOP,c);
    if (resumeOnLaunch()) saveChannels();
    Q_EMIT channelsChanged();
}

void StationController::remove(const QString &id)
{
    auto *c=m_channels.value(id);
    if (!c || !m_online || c->wanted || c->stopping || c->removing) return;
    c->removing=true;
    push(Push::REMOVE,c);
    Q_EMIT channelsChanged();
}

void StationController::push(Push::Kind kind,const Channel *c,const QByteArray &bytes,quint32 time)
{
    auto event=EnvelopeFactory::event();
    auto *p=event.mutable_station_push();
    p->set_kind(kind);
    if (kind==Push::HELLO) p->set_key(m_login.password.toStdString());
    if (c) p->set_source(c->id.toStdString());
    if (kind==Push::START) {
        p->set_name(c->title.toStdString());
        p->set_camera((c->screen.isEmpty() ? label(source(m_cameras,c->camera)) : c->selection.displayName).toStdString());
        p->set_microphone(label(source(m_mics,c->mic)).toStdString());
    }
    if (!bytes.isEmpty()) {
        p->set_payload(bytes.constData(),bytes.size());
        p->set_timestamp(time);
        m_sent+=bytes.size();
    }
    m_network.post(std::move(event));
}

void StationController::fail(Channel *c,const QString &reason)
{
    c->message=reason;
    stop(c->id);
}

void StationController::activate(Channel *c)
{
    c->feed=std::make_unique<DeviceFeed>();
    auto *feed=c->feed.get();
    connect(feed,&DeviceFeed::packet,feed,[this,c](Push::Kind kind,const QByteArray &bytes,quint32 time) {
        // Bound latency on the shared uplink. Keep headroom for audio and
        // resume video with an intra frame after shedding a congested burst.
        const auto pending=m_sent-m_ack;
        if (kind==Push::POSTER) {
            c->poster="data:image/jpeg;base64,"+QString::fromLatin1(bytes.toBase64());
            Q_EMIT channelsChanged();
            if (pending>262144) return;
        } else if (kind==Push::VIDEO && (pending>524288 || bytes.size()>2097152)) {
            c->dropped=true;
            return;
        }
        if (pending<3145728) push(kind,c,bytes,time);
    });
    connect(feed,&DeviceFeed::failed,feed,[this,c](const QString &message) {
        QTimer::singleShot(0,c->feed.get(),[this,c,message] { fail(c,message); });
    });
    const auto camera=c->screen.isEmpty() ? source(m_cameras,c->camera) : c->selection;
    if (c->screen=="window" && (!c->window.isValid() || !QWindowCapture::capturableWindows().contains(c->window))) {
        fail(c,tr("The selected window is no longer available."));
        return;
    }
    if (c->desktop) c->desktop->started(c->screen=="area");
    if (!feed->start(camera,source(m_mics,c->mic),c->limit,c->priority,c->window))
        fail(c,tr("Could not open capture devices or encoder."));
}

void StationController::tick()
{
    if (m_received.elapsed()>12000) { reset(tr("The main server did not respond."),true); return; }
    if (!m_online) return;
    push(Push::PING);
    bool changed=false;
    for (auto *c:m_channels) {
        if (!c->feed) continue;
        const int before=c->feed->target();
        c->feed->update(c->limit,m_resources.pressure()==ResourceMonitor::Pressure::High,c->dropped);
        if (c->dropped && m_sent-m_ack<262144) {
            c->feed->requestKeyFrame();
            c->dropped=false;
        }
        changed|=before!=c->feed->target();
    }
    if (changed) Q_EMIT channelsChanged();
}

void StationController::receive(const Status &s)
{
    m_received.restart();
    m_ack=qMax(m_ack,qMin(m_sent,quint64(s.received())));
    const auto error=QString::fromStdString(s.error());
    if (s.kind()==Status::ACK) return;
    if (s.kind()==Status::REJECTED && s.source().empty()) {
        reset(error,false);
        return;
    }
    if (s.kind()==Status::CONNECTED && !m_online) {
        m_online=true;
        m_login.username=QString::fromStdString(s.name());
        m_settings.setValue("station/host",host());
        m_settings.setValue("station/port",port());
        m_status.clear();
        if (m_remember) {
            if (m_store.save(m_login)) m_saved=m_login;
            else m_status=tr("Could not save credentials on this computer.");
        } else if (remembered()) forget();
        if (m_channels.isEmpty()) loadChannels();
        m_restoring=false;
        refreshDevices();
        for (auto *c:m_channels) if (c->wanted) {
            c->wanted=false;
            start(c->id);
        }
        Q_EMIT connectionChanged();
        return;
    }
    auto *c=m_channels.value(QString::fromStdString(s.source()));
    if (!c || !m_online) return;
    if (s.has_reception()) {
        if (c->feed) c->feed->feedback(s.reception());
        return;
    }
    if (s.kind()==Status::REMOVED) {
        m_channels.remove(c->id);
        delete c;
        saveChannels();
    } else if (s.kind()==Status::STOPPED || s.kind()==Status::REJECTED) {
        c->release();
        c->live=c->wanted=c->stopping=c->removing=false;
        c->viewers=0;
        if (!error.isEmpty()) c->message=error;
        if (resumeOnLaunch()) saveChannels();
    } else if (c->wanted && (s.kind()==Status::READY || s.kind()==Status::CONTROL)) {
        c->handle=QString::fromStdString(s.handle());
        c->limit=int(s.kbps());
        if (c->feed && s.viewers()>unsigned(c->viewers)) c->feed->requestKeyFrame();
        c->viewers=int(s.viewers());
        c->live=s.kind()==Status::CONTROL;
        if (s.active() && !c->feed) activate(c);
        if (!s.active()) c->release();
    }
    Q_EMIT channelsChanged();
}
}
