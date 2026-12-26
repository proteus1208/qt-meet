#include "AdminController.h"
#include "../../client/core/ComposerHighlighter.h"
#include <QQuickTextDocument>
#include <QStorageInfo>
#include <QRegularExpression>

#include <algorithm>

#include <QSet>
#include <QDateTime>
#include <QImageReader>
#include <QMimeDatabase>
#include <QBuffer>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QCryptographicHash>
#include <QSaveFile>
#include <QDir>
#include <QUuid>
#include <QTimer>
#include "rtc/MulticastVideo.h"
#include <QtConcurrent>
#include "streaming/AudioArchive.h"
#include "ActivityHistory.h"
#include <QFutureWatcher>
#include <QtGlobal>

#include "ServerApp.h"
#include "common/ChatSpaceModel.h"
#include "common/EnvelopeFactory.h"
#include "common/AppConfig.h"
#include "media/MediaSource.h"
#include "streaming/NetworkFeed.h"
#include "media/MediaTypes.h"
#include "net/ConnectionManager.h"
#include "net/SessionRegistry.h"
#include "services/ChannelService.h"
#include "storage/StorageManager.h"
#include "storage/StorageTypes.h"

namespace qm {

namespace {

QVariantMap sourceToVariant(const SourceSpec &spec)
{
    QVariantMap map;
    map.insert(QStringLiteral("kind"), int(spec.kind));
    map.insert(QStringLiteral("location"), spec.location);
    map.insert(QStringLiteral("format"), spec.format);
    map.insert(QStringLiteral("displayName"),
               spec.displayName.isEmpty() ? spec.location : spec.displayName);
    QVariantMap options;
    for (auto it = spec.options.begin(); it != spec.options.end(); ++it)
        options.insert(it.key(), it.value());
    map.insert(QStringLiteral("options"), options);
    return map;
}

SourceSpec sourceFromVariant(const QVariantMap &map)
{
    SourceSpec spec;
    spec.kind = SourceKind(map.value(QStringLiteral("kind")).toInt());
    spec.location = map.value(QStringLiteral("location")).toString();
    spec.format = map.value(QStringLiteral("format")).toString();
    spec.displayName = map.value(QStringLiteral("displayName")).toString();
    const QVariantMap options = map.value(QStringLiteral("options")).toMap();
    for (auto it = options.begin(); it != options.end(); ++it)
        spec.options.insert(it.key(), it.value().toString());
    return spec;
}

QVariantMap userRow(UserId id, const QString &name, const QString &username, bool online, bool approved = true)
{
    QVariantMap row;
    row.insert(QStringLiteral("id"), qint64(id));
    row.insert(QStringLiteral("name"), name);
    row.insert(QStringLiteral("username"), username);
    row.insert(QStringLiteral("online"), online);
    row.insert(QStringLiteral("approved"), approved);
    return row;
}

} // namespace

AdminController::AdminController(ServerApp *server, const QString &configPath, QObject *parent)
    : QObject(parent)
    , m_server(server)
    , m_configPath(configPath)
{
    connect(m_server, &ServerApp::hostedFolderChanged, this, &AdminController::hostedFolderChanged);
    connect(m_server,&ServerApp::startingChanged,this,&AdminController::startingChanged);
    connect(m_server, &ServerApp::runningChanged, this, &AdminController::runningChanged);
    connect(m_server, &ServerApp::runningChanged, this, &AdminController::bindChannelSignals);
    connect(m_server, &ServerApp::runningChanged, this, &AdminController::bindSessionSignals);
    connect(m_server, &ServerApp::transportModeChanged, this, &AdminController::transportModeChanged);
    connect(m_server, &ServerApp::errorOccurred, this, &AdminController::errorOccurred);

    m_statsTimer = new QTimer(this);
    m_statsTimer->setInterval(1000);
    m_statsTimer->setTimerType(Qt::PreciseTimer);
    m_history.poll();
    connect(m_statsTimer,&QTimer::timeout,this,[this] {
        m_history.poll();
        Q_EMIT networkChanged();
    });
    connect(m_statsTimer, &QTimer::timeout, this, &AdminController::refreshStats);
    connect(m_statsTimer, &QTimer::timeout, this, &AdminController::multicastStatsChanged);
    connect(this, &AdminController::transportModeChanged, this, &AdminController::multicastStatsChanged);
    connect(this, &AdminController::runningChanged, this, &AdminController::multicastStatsChanged);
    connect(m_server, &ServerApp::runningChanged, this, [this] {
        m_activityCache.clear();
        if (!running()) {
            ++m_spaceSession;
            m_loadingStats=false;
            m_spaces.clear();
            Q_EMIT spacesChanged();
        }
    });
    m_statsTimer->start();
    bindChannelSignals();
}

QString AdminController::hostedFolder() const
{
    return m_server->hostedFolder();
}

void AdminController::spacePhoto(qint64 id, const QUrl &file)
{
    if (!running()) return;
    proto::SpaceRequest request;
    request.set_action(proto::SpaceRequest::PHOTO);
    request.set_id(id);
    if (!prepareSpacePhoto(&request,file) || !m_server->storage()->spaces(0,request,true).result().error().empty()) {
        Q_EMIT spaceError(tr("Select a readable image under 64 megapixels."));
        return;
    }
    spaceAction("LIST");
    auto event = EnvelopeFactory::event();
    event.mutable_spaces_changed();
    m_server->sessions()->broadcastAll(event);
}

void AdminController::spaceAction(const QString &action, qint64 id, qint64 target,
                                  const QString &title, bool channel)
{
    proto::SpaceRequest request;
    if (!running() || !makeSpaceRequest(request,action,id,target,title,channel)) return;
    auto *watcher = new QFutureWatcher<proto::SpaceList>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,session=m_spaceSession,action] {
        watcher->deleteLater();
        if (session != m_spaceSession || !running()) return;
        const auto result = watcher->result();
        if (!result.error().empty()) {
            Q_EMIT spaceError(QString::fromStdString(result.error()));
            return;
        }
        const auto rows = spaceRows(result,0);
        if (rows != m_spaces) {
            m_spaces = rows;
            Q_EMIT spacesChanged();
        }
        if (action != "LIST") {
            auto event = EnvelopeFactory::event();
            event.mutable_spaces_changed();
            m_server->sessions()->broadcastAll(event);
        }
    });
    watcher->setFuture(m_server->storage()->spaces(0,request,true));
}

bool AdminController::running() const
{
    return m_server->isRunning();
}

QVariantList AdminController::onlineUsers() const
{
    return m_onlineUsers;
}

int AdminController::connectionCount() const
{
    return m_connectionCount;
}

QVariantMap AdminController::folderDisk(const QUrl &folder) const
{
    QStorageInfo disk(folder.toLocalFile());
    return {{"disk",disk.rootPath()},{"available",disk.isReady()?disk.bytesAvailable():-1},
            {"capacity",disk.isReady()?disk.bytesTotal():-1}};
}

void AdminController::setAttachmentFolder(const QUrl &folder,qint64 quota,bool create)
{
    if (!running()) return;
    auto *job=new QFutureWatcher<QString>(this);
    connect(job,&QFutureWatcherBase::finished,this,[this,job,epoch=m_spaceSession] {
        job->deleteLater();
        if (!running() || epoch!=m_spaceSession) return;
        if (!job->result().isEmpty()) Q_EMIT storageReady({{"error",job->result()}});
        else inspectStorage();
    });
    job->setFuture(m_server->storage()->setAttachmentFolder(folder.toLocalFile(),quota,create));
}

void AdminController::refreshVolumes()
{
    if (!running()) return;
    m_server->storage()->attachmentVolumes().then(this,[this,epoch=m_spaceSession](const QVariantList &folders) {
        if (running() && epoch==m_spaceSession) Q_EMIT volumesReady(folders);
    });
}

void AdminController::inspectStorage(bool clean)
{
    if (!running()) return;
    const auto epoch=m_spaceSession;
    auto *job=new QFutureWatcher<QVariantMap>(this);
    connect(job,&QFutureWatcherBase::finished,this,[this,job,epoch] {
        job->deleteLater();
        if (running() && m_spaceSession==epoch) Q_EMIT storageReady(job->result());
    });
    job->setFuture(m_server->storage()->storageReport(clean ? StorageManager::Confirmed : StorageManager::Preview));
}

QUrl AdminController::noticeUrl(const QString &asset) const
{
    static const QRegularExpression valid("^[a-f0-9-]{36}[.](png|bin)$");
    if (!valid.match(asset).hasMatch()) return {};
    return QUrl::fromLocalFile(m_server->settings().dataDir+"/blobs/notices/"+asset);
}

void AdminController::manageAccount(qint64 uid,const QVariantMap &request)
{
    if (!running()) return;
    const auto epoch=m_spaceSession;
    const auto submit=[this,uid,epoch](const QVariantMap &command,const QString &imported={}) {
        if (!running() || epoch!=m_spaceSession || command.contains("error")) {
            if (!imported.isEmpty()) QFile::remove(imported);
            Q_EMIT accountReady(uid,{{"error",command.value("error",tr("Server stopped."))}});
            return;
        }
        auto *watcher=new QFutureWatcher<QVariantMap>(this);
        connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,uid,epoch,imported,operation=command.value("op")] {
            watcher->deleteLater();
            auto state=watcher->result();
            state["adminCommand"]=operation;
            if (!uid && state.contains("items") && running() && epoch==m_spaceSession) {
                const QDir folder(m_server->settings().dataDir+"/blobs/collectibles");
                auto items=state["items"].toList();
                for (auto &entry:items) {
                    auto row=entry.toMap();
                    row["source"]=QUrl::fromLocalFile(folder.filePath(QFileInfo(row["asset"].toString()).fileName()));
                    entry=row;
                }
                state["items"]=items;
            }
            if (state.contains("error") && !imported.isEmpty()) QFile::remove(imported);
            if (running() && epoch==m_spaceSession) Q_EMIT accountReady(uid,state);
        });
        watcher->setFuture(m_server->storage()->account(uid,command,true));
    };
    const auto op=request.value("op").toString();
    if (!uid && (op=="NOTICE_SAVE" || op=="NOTICE_DELETE")) {
        // The picker supplies local URLs only to this desktop controller.
        // Never send paths to the database or to subscribed clients.
        const auto folder=m_server->settings().dataDir+"/blobs/notices/";
        auto *importer=new QFutureWatcher<QVariantMap>(this);
        connect(importer,&QFutureWatcherBase::finished,this,[this,importer,epoch,folder,op] {
            importer->deleteLater();
            auto command=importer->result();
            const auto created=command.take("createdPaths").toStringList();
            if (command.contains("error") || !running() || epoch!=m_spaceSession) {
                for (const auto &path:created) QFile::remove(path);
                if (running() && epoch==m_spaceSession) Q_EMIT accountReady(0,command);
                return;
            }
            auto *job=new QFutureWatcher<QVariantMap>(this);
            connect(job,&QFutureWatcherBase::finished,this,[this,job,created,epoch,op] {
                job->deleteLater();
                auto result=job->result();
                if (result.contains("error")) {
                    for (const auto &path:created) QFile::remove(path);
                } else {
                    for (const auto &asset:result.take("removedAssets").toStringList()) {
                        const auto path=noticeUrl(asset).toLocalFile();
                        if (!path.isEmpty()) QFile::remove(path);
                    }
                }
                result["adminCommand"]=op;
                if (running() && epoch==m_spaceSession) Q_EMIT accountReady(0,result);
            });
            job->setFuture(m_server->storage()->account(0,command,true));
        });
        importer->setFuture(QtConcurrent::run([request,folder,op] {
            auto data=request;
            QStringList created;
            const auto fail=[&](const QString &message) {
                return QVariantMap{{"error",message},{"createdPaths",created},{"adminCommand",op}};
            };
            QVariantList attachments;
            if (op=="NOTICE_SAVE") {
                if (data["attachments"].toList().size()>16) return fail(tr("Choose up to 16 attachments."));
                if (!QDir().mkpath(folder)) return fail(tr("Cannot create the notices folder."));
                for (const auto &input:data["attachments"].toList()) {
                    const auto row=input.toMap();
                    const auto source=row.value("source").toUrl().toLocalFile();
                    if (source.isEmpty()) {
                        if (row.value("asset").toString().isEmpty()) return fail(tr("Choose a local file."));
                        attachments.append(row);
                        continue;
                    }
                    const QFileInfo file(source);
                    if (!file.isFile() || !file.size()) return fail(tr("Cannot read %1.").arg(file.fileName()));
                    const bool image=row.value("image").toBool();
                    const auto asset=QUuid::createUuid().toString(QUuid::WithoutBraces)+(image?".png":".bin");
                    const auto path=folder+asset;
                    created.append(path);
                    if (image) {
                        QImageReader reader(source);
                        const auto size=reader.size();
                        if (!size.isValid() || qint64(size.width())*size.height()>64000000)
                            return fail(tr("Choose a readable image under 64 megapixels."));
                        reader.setAutoTransform(true);
                        if (size.width()>2560 || size.height()>2560)
                            reader.setScaledSize(size.scaled(2560,2560,Qt::KeepAspectRatio));
                        if (!reader.read().save(path,"PNG")) return fail(tr("Cannot store this image."));
                    } else if (!QFile::copy(source,path)) return fail(tr("Cannot store this attachment."));
                    attachments.append(QVariantMap{{"asset",asset},{"image",image},{"name",file.fileName()},
                                                  {"size",QFileInfo(path).size()}});
                }
            }
            data["attachments"]=attachments;
            data["createdPaths"]=created;
            return data;
        }));
        return;
    }
    const auto source=request.value("source").toUrl().toLocalFile();
    if (op!="ISSUE" && (op!="EMOJI" || source.isEmpty())) { submit(request); return; }
    const auto folder=m_server->settings().dataDir+"/blobs/collectibles/";
    auto *job=new QFutureWatcher<QVariantMap>(this);
    connect(job,&QFutureWatcherBase::finished,this,[submit,job,folder] {
        job->deleteLater();
        auto data=job->result();
        const auto asset=data.value("asset").toString();
        submit(data,asset.isEmpty()?QString():folder+asset);
    });
    job->setFuture(QtConcurrent::run([request,folder,source,op]() -> QVariantMap {
        const auto fail=[](const QString &s){ return QVariantMap{{"error",s}}; };
        QVariantMap data=request;
        QFileInfo info(source);
        if (source.isEmpty() || !info.isFile() || info.size()<=0) return fail(tr("Choose a local media file."));
        const auto ext=info.suffix().toLower();
        const bool video=QStringList{"mp4","webm","mov"}.contains(ext);
        if (video && op=="EMOJI") return fail(tr("Choose a still image."));
        if (video) {
            const auto type=QMimeDatabase().mimeTypeForFile(source,QMimeDatabase::MatchContent).name();
            if (!type.startsWith("video/") && type!="application/mp4") return fail(tr("Choose a valid video file."));
        }
        if (!video) {
            QImageReader reader(source);
            if (!QStringList{"png","jpg","jpeg","webp","gif"}.contains(ext) || !reader.canRead())
                return fail(tr("Unsupported image."));
            if (op=="EMOJI") {
                if (reader.size().isValid()) reader.setScaledSize(reader.size().scaled(56,56,Qt::KeepAspectRatio));
                const auto picture=reader.read().scaled(56,56,Qt::KeepAspectRatio,Qt::SmoothTransformation);
                QByteArray bytes;
                QBuffer b(&bytes);
                b.open(QIODevice::WriteOnly);
                if (picture.isNull() || !picture.save(&b,"PNG")) return fail(tr("Invalid image."));
                data["picture"]="data:image/png;base64,"+QString::fromLatin1(bytes.toBase64());
                return data;
            }
        }
        const auto name=QUuid::createUuid().toString(QUuid::WithoutBraces)+"."+ext;
        if (!QDir().mkpath(folder) || !QFile::copy(source,folder+name)) return fail(tr("Could not store this media file."));
        data["asset"]=name;
        data["media"]=video?"video":ext=="gif"?"gif":"image";
        return data;
    }));
}

void AdminController::searchAudit(qint64 chat,const QString &query,bool removedOnly,qint64 after,int category,qint64 fromMs,qint64 untilMs,bool hideDeleted)
{
    if (!running()) return;
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,serial=++m_auditRequest,session=m_spaceSession] {
        watcher->deleteLater();
        if (!running() || session!=m_spaceSession || serial!=m_auditRequest) return;
        Q_EMIT auditReady(watcher->result());
    });
    watcher->setFuture(m_server->storage()->audit(chat,query,removedOnly,after,category,fromMs,untilMs,hideDeleted));
}

void AdminController::requestAudioAudit()
{
    const auto folder=m_server->settings().dataDir+"/audio-audit";
    auto *job=new QFutureWatcher<QVariantList>(this);
    connect(job,&QFutureWatcherBase::finished,this,[this,job] {
        job->deleteLater();
        Q_EMIT audioAuditReady(job->result());
    });
    job->setFuture(QtConcurrent::run([folder]{ return AudioArchive::recordings(folder); }));
}

void AdminController::requestActivity(int days,bool force)
{
    if (!QList<int>{1,7,30,365,0}.contains(days) || m_activityJobs.contains(days)) return;
    const auto now=QDateTime::currentDateTime();
    const auto cached=m_activityCache.value(days);
    const auto stamp=cached.value("calculated").toDateTime();
    if (!force && stamp.date()==now.date() && stamp.secsTo(now)>=0 && stamp.secsTo(now)<3600) {
        Q_EMIT activityReady(days,cached);
        return;
    }
    m_server->flushActivity();
    m_activityJobs.insert(days);
    const auto folder=m_server->settings().dataDir;
    auto *job=new QFutureWatcher<QVariantMap>(this);
    connect(job,&QFutureWatcherBase::finished,this,[this,job,days] {
        m_activityJobs.remove(days);
        job->deleteLater();
        const auto data=job->result();
        m_activityCache.insert(days,data);
        Q_EMIT activityReady(days,data);
    });
    auto coins=running() ? m_server->storage()->coinStats(days ? now.date().addDays(1-days).startOfDay().toMSecsSinceEpoch() : 0,days) : QFuture<QVariantMap>();
    job->setFuture(QtConcurrent::run([days,folder,now,coins] {
        ActivityHistory reader(folder);
        auto result=reader.report(days,now);
        if (coins.isValid()) {
            auto stats=coins.result();
            const auto periods=stats.take("periods").toMap();
            result["coins"]=stats;
            auto rows=result["rows"].toList();
            double balance=stats["circulation"].toDouble();
            for (int i=rows.size()-1;i>=0;--i) {
                auto row=rows.at(i).toMap();
                const auto bucket=periods.value(row["period"].toString()).toMap();
                row["circulation"]=balance;
                balance-=bucket.value("net").toDouble();
                for (const auto key:{"issued","spent","fees","premium","gifts","resets"})
                    row[key]=bucket.value(key,0.);
                rows[i]=row;
            }
            result["rows"]=rows;
        }
        result["calculated"]=now;
        return result;
    }));
}

QVariantList AdminController::ports() const
{
    const auto &s=m_server->settings();
    return {int(s.tcpPort),int(s.httpPort),int(s.rtcPortMin),int(s.rtcPortMax)};
}

QString AdminController::configurePorts(int tcp, int http, int low, int high)
{
    if (running()) return tr("Stop the service before changing ports.");
    for (auto port : {tcp,http,low,high})
        if (port<1 || port>65535) return tr("Each port must be between 1 and 65535.");
    if (tcp==http) return tr("Signaling and HTTP need different TCP ports.");
    if (low>high) return tr("The first UDP port must be at or below the last.");
    m_server->setPorts(tcp,http,low,high);
    persistSettings();
    return {};
}

QString AdminController::listenInfo() const
{
    if (!m_server->isRunning())
        return QStringLiteral("Stopped");
    const auto &s = m_server->settings();
    const bool httpUp = m_server->httpMediaListening();
    const QString mode = s.transportMode == TransportMode::Multicast ? QStringLiteral("On demand")
                                                                     : QStringLiteral("Always on");
    return QStringLiteral("TCP %1 | HTTP %2%3 | UDP %4-%5 | %6")
        .arg(s.tcpPort)
        .arg(s.httpPort)
        .arg(httpUp ? QString() : QStringLiteral(" (DOWN)"))
        .arg(s.rtcPortMin)
        .arg(s.rtcPortMax)
        .arg(mode);
}

QVariantList AdminController::channels() const
{
    return m_channels;
}

QStringList AdminController::videoSourceLabels() const
{
    return m_videoLabels;
}

QStringList AdminController::audioSourceLabels() const
{
    return m_audioLabels;
}

bool AdminController::multicastVideo() const { return m_server->settings().multicastVideo; }
int AdminController::multicastTtl() const { return m_server->settings().multicastTtl; }
bool AdminController::multicastSupported() const { return MulticastVideoSender::supported(); }
QVariantMap AdminController::multicastStats() const { return m_server->multicastStats(); }

void AdminController::setMulticastVideo(bool enabled)
{
    if (enabled && !multicastSupported()) return;
    m_server->setMulticastVideo(enabled,multicastTtl());
    persistSettings();
}

void AdminController::setMulticastTtl(int ttl)
{
    m_server->setMulticastVideo(multicastVideo(),ttl);
    persistSettings();
}

int AdminController::transportMode() const
{
    return int(m_server->transportMode());
}

void AdminController::setTransportMode(int mode)
{
    m_server->setTransportMode(mode == 1 ? TransportMode::Multicast : TransportMode::Direct);
    persistSettings();
    Q_EMIT transportModeChanged();
    Q_EMIT runningChanged();
}

int AdminController::defaultChannelBitrateKbps() const
{
    return m_server->defaultChannelBitrateKbps();
}

void AdminController::setDefaultChannelBitrateKbps(int kbps)
{
    m_server->setDefaultChannelBitrateKbps(kbps);
    persistSettings();
    Q_EMIT transportModeChanged();
}

int AdminController::defaultCallBitrateKbps() const
{
    return m_server->defaultCallBitrateKbps();
}

void AdminController::setDefaultCallBitrateKbps(int kbps)
{
    m_server->setDefaultCallBitrateKbps(kbps);
    persistSettings();
    Q_EMIT transportModeChanged();
}

int AdminController::defaultMeetingBitrateKbps() const
{
    return m_server->defaultMeetingBitrateKbps();
}

void AdminController::setDefaultMeetingBitrateKbps(int kbps)
{
    m_server->setDefaultMeetingBitrateKbps(kbps);
    persistSettings();
    Q_EMIT transportModeChanged();
}

QStringList AdminController::transportModeLabels() const
{
    return {tr("Always on"), tr("On demand")};
}

void AdminController::styleComposer(QObject *document,const QVariantList &tiles,const QColor &color)
{
    auto *quick=qobject_cast<QQuickTextDocument *>(document);
    if (quick && quick->textDocument()) ComposerHighlighter::apply(quick->textDocument(),tiles,color);
}

void AdminController::refreshUsage()
{
    if (!running()) return;
    m_server->storage()->usageRows().then(this,[this,epoch=m_spaceSession](const QVariantList &rows){
        if (running() && epoch==m_spaceSession) Q_EMIT usageReady(rows);
    });
}

void AdminController::readDatabaseSize()
{
    if (!running()) return;
    const auto now=QDateTime::currentMSecsSinceEpoch();
    if (m_sizeEpoch==int(m_spaceSession) && now-m_sizeAt<60000) { Q_EMIT databaseSizeReady(m_dbBytes); return; }
    m_server->storage()->databaseSize().then(this,[this,epoch=m_spaceSession,now](qint64 size){
        if (!running() || epoch!=m_spaceSession) return;
        m_sizeAt=now; m_sizeEpoch=int(epoch); m_dbBytes=size;
        Q_EMIT databaseSizeReady(size);
    });
}

QVariantMap AdminController::databaseSettings() const
{
    const auto &db = m_server->settings().database;
    return {{"postgres", db.postgres}, {"host", db.host}, {"port", db.port}, {"name", db.name},
            {"user", db.user}, {"verifyTls", db.verifyTls}, {"hasPassword",!db.password.isEmpty()}};
}

void AdminController::databaseAction(const QVariantMap &values, const QString &action)
{
    DatabaseSettings db;
    db.postgres = values.value("postgres").toBool();
    db.host = values.value("host").toString().trimmed();
    db.port = values.value("port").toInt();
    db.name = values.value("name").toString().trimmed();
    db.user = values.value("user").toString().trimmed();
    db.verifyTls = values.value("verifyTls").toBool();
    const auto previous=m_server->settings().database;
    if (db.postgres && !values.value("forget").toBool()) {
        db.password=values.value("password").toString();
        if (db.password.isEmpty() && previous.postgres && previous.host==db.host && previous.port==db.port
            && previous.name==db.name && previous.user==db.user && previous.verifyTls==db.verifyTls)
            db.password=previous.password;
    }
    if (db.postgres && (db.host.isEmpty() || db.port < 1 || db.port > 65535 || db.user.isEmpty()
                        || db.name.isEmpty() || db.name.contains('=') || db.name.contains("://"))) {
        Q_EMIT databaseResult(false, tr("Enter a host, port, database name and user."));
        return;
    }
    if (running() && action != "test") {
        Q_EMIT databaseResult(false, tr("Stop the server before changing storage."));
        return;
    }
    if (action == "save") {
        m_server->setDatabase(db);
        AppConfig config;
        config.load(m_configPath);
        config.setServer(m_server->settings());
        if (!config.save(m_configPath)) {
            m_server->setDatabase(previous);
            Q_EMIT databaseResult(false, tr("Cannot write settings."));
            return;
        }
        Q_EMIT databaseResult(true, tr("Saved. Start the server to use this database."));
        return;
    }
    const bool initialize=action=="initialize";
    if (!initialize && action!="test") return;
    const auto path=m_server->settings().dataDir+"/qtmeet.db";
    using Result=QPair<bool,QString>;
    auto *watcher=new QFutureWatcher<Result>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher] {
        const auto result=watcher->result();
        watcher->deleteLater();
        Q_EMIT databaseResult(result.first,result.second);
    });
    watcher->setFuture(QtConcurrent::run([db,path,initialize]() -> Result {
        if (!db.postgres && !QDir().mkpath(QFileInfo(path).absolutePath()))
            return {false,tr("Cannot create the server data directory.")};
        StorageManager storage(path);
        storage.setDatabase(db);
        const bool ok=storage.start(initialize).result();
        if (!storage.schemaStatus().isEmpty()) return {ok,storage.schemaStatus()};
        return {ok,ok ? tr("Connection successful.") : db.postgres ?
            tr("Check the PostgreSQL driver, address, credentials, TLS and schema permissions.") :
            tr("Cannot open the SQLite database. Check the server data directory.")};
    }));
}

bool AdminController::starting() const { return m_server->starting(); }

void AdminController::start()
{
    m_server->startAsync();
}

void AdminController::portrait(qint64 user,qint64 revision)
{
    if (!running() || user<=0 || !revision) return;
    m_server->storage()->account(0,{{"op","STATUS"},{"recipient",user}},true).then(this,
        [this,user,revision,epoch=m_spaceSession](const QVariantMap &row) {
            if (running() && epoch==m_spaceSession)
                Q_EMIT portraitReady(user,revision,row);
        });
}

void AdminController::stop()
{
    m_server->stop();
    bindChannelSignals();
    refreshStats();
}

void AdminController::chooseFolder(const QUrl &folder)
{
    m_server->setHostedFolder(folder.toLocalFile());
    persistSettings();
}

void AdminController::analyzeFeed(const QString &location, const QString &format)
{
    auto *watch = new QFutureWatcher<QVariantMap>(this);
    connect(watch, &QFutureWatcher<QVariantMap>::finished, this, [this, watch, location, format] {
        Q_EMIT feedAnalyzed(location, format, watch->result());
        watch->deleteLater();
    });
    const auto input = NetworkFeed::source(location, format);
    watch->setFuture(QtConcurrent::run([input] { return NetworkFeed::probe(input); }));
}

QString AdminController::saveFeedGroup(const QString &anchor, const QString &location,
                                       const QString &format, const QVariantList &rows)
{
    auto *service = m_server->channels();
    if (!service) return tr("Channel storage is unavailable.");
    QString error;
    const auto input = NetworkFeed::source(location,format);
    if (!service->saveGroup(anchor,input,rows,&error))
        return error.isEmpty() ? tr("Could not save this group.") : error;
    refreshChannels();
    return {};
}

bool AdminController::saveFeed(const QString &id, const QString &name, const QString &location,
                               const QString &format, int video, int audio, int bitrate)
{
    const auto input = NetworkFeed::source(location, format);
    if (input.location.isEmpty() || (video < 0 && audio < 0) || video == audio) {
        Q_EMIT errorOccurred(tr("Choose at least one valid network track."));
        return false;
    }
    const auto track = [&](int index) {
        if (index < 0) return SourceSpec{};
        auto s = input;
        s.options.insert("qt_stream", QString::number(index));
        s.displayName = index >= 0x10000 ? tr("MPEG-TS PID %1").arg(index - 0x10000)
                                          : tr("Network track %1").arg(index);
        return s;
    };
    auto *service = m_server->channels();
    if (!service) return false;
    QString error;
    const bool ok = id.isEmpty()
        ? !service->addChannel(name, track(video), track(audio), bitrate, &error).isEmpty()
        : service->updateChannel(id, name, track(video), track(audio), bitrate, &error);
    if (!ok) Q_EMIT errorOccurred(error);
    refreshChannels();
    return ok;
}

void AdminController::refreshSources()
{
    m_videoSources.clear();
    m_audioSources.clear();
    m_videoLabels.clear();
    m_audioLabels.clear();

    // Index 0 = None (video-only / audio-only channels).
    m_videoLabels.append(QStringLiteral("— None —"));
    m_audioLabels.append(QStringLiteral("— None —"));

    for (const SourceSpec &cam : MediaSource::enumerateCameras()) {
        m_videoSources.append(sourceToVariant(cam));
        m_videoLabels.append(cam.displayName.isEmpty() ? cam.location : cam.displayName);
    }
    for (const SourceSpec &screen : MediaSource::enumerateScreens()) {
        m_videoSources.append(sourceToVariant(screen));
        m_videoLabels.append(screen.displayName.isEmpty() ? QStringLiteral("Screen")
                                                          : screen.displayName);
    }

    // System output first so admins can pick speakers/loopback as the "mic" source.
    const auto inputs = MediaSource::enumerateMicrophones();
    for (const SourceSpec &sys : MediaSource::enumerateSystemAudio(inputs)) {
        m_audioSources.append(sourceToVariant(sys));
        m_audioLabels.append(sys.displayName.isEmpty() ? sys.location : sys.displayName);
    }
    for (const SourceSpec &mic : inputs) {
        bool dup = false;
        for (const QVariant &existing : m_audioSources) {
            if (existing.toMap().value(QStringLiteral("location")).toString() == mic.location) {
                dup = true;
                break;
            }
        }
        if (dup)
            continue;
        m_audioSources.append(sourceToVariant(mic));
        m_audioLabels.append(mic.displayName.isEmpty() ? mic.location : mic.displayName);
    }

    Q_EMIT sourcesChanged();
}

QString AdminController::channelPoster(const QString &id)
{
    if (!running()) return {};
    const auto bytes=m_server->channels()->preview(id);
    return bytes.isEmpty() ? QString{} : "data:image/jpeg;base64,"+QString::fromLatin1(bytes.toBase64());
}

QVariantList AdminController::streamingServers() const
{
    auto *service=m_server->channels();
    return service ? service->stations() : QVariantList{};
}

QString AdminController::pairStreamingServer(const QString &name)
{
    QString error;
    auto *service=m_server->channels();
    if (!service || !running()) return {};
    const auto code=service->pairStation(name,&error);
    if (code.isEmpty()) Q_EMIT errorOccurred(error);
    return code;
}

bool AdminController::revokeStreamingServer(const QString &id)
{
    auto *service=m_server->channels();
    if (service && service->revokeStation(id)) return true;
    Q_EMIT errorOccurred(tr("Could not remove this streaming server."));
    return false;
}

void AdminController::refreshChannels()
{
    if (auto *svc = m_server->channels())
        m_channels = svc->listForAdmin();
    else
        m_channels.clear();
    Q_EMIT channelsChanged();
}

static bool resolveChannelSources(const QVariantList &videoSources, const QVariantList &audioSources,
                                  int videoIndex, int audioIndex, SourceSpec *video, SourceSpec *audio,
                                  QString *error)
{
    if (videoIndex > 0) {
        const int src = videoIndex - 1;
        if (src < 0 || src >= videoSources.size()) {
            if (error)
                *error = QStringLiteral("Pick a camera or screen source.");
            return false;
        }
        *video = sourceFromVariant(videoSources.at(src).toMap());
    }
    if (audioIndex > 0) {
        const int src = audioIndex - 1;
        if (src < 0 || src >= audioSources.size()) {
            if (error)
                *error = QStringLiteral("Pick a microphone or system-audio source.");
            return false;
        }
        *audio = sourceFromVariant(audioSources.at(src).toMap());
    }
    if (video->location.isEmpty() && audio->location.isEmpty()) {
        if (error)
            *error = QStringLiteral("Pick at least a video or audio source.");
        return false;
    }
    return true;
}

void AdminController::previewCapture(int video, int audio, QVideoSink *sink)
{
    SourceSpec v,a;
    QString error;
    if (resolveChannelSources(m_videoSources,m_audioSources,video,audio,&v,&a,&error))
        m_preview.capture(v,a,sink);
    else Q_EMIT errorOccurred(error);
}

bool AdminController::addChannel(const QString &name, int videoIndex, int audioIndex,
                                 int bitrateKbps)
{
    auto *svc = m_server->channels();
    if (!svc) {
        Q_EMIT errorOccurred(QStringLiteral("Start the server before adding channels."));
        return false;
    }

    SourceSpec video;
    SourceSpec audio;
    QString resolveError;
    if (!resolveChannelSources(m_videoSources, m_audioSources, videoIndex, audioIndex, &video, &audio,
                               &resolveError)) {
        Q_EMIT errorOccurred(resolveError);
        return false;
    }

    QString error;
    const QString id = svc->addChannel(name, video, audio, bitrateKbps, &error);
    if (id.isEmpty()) {
        Q_EMIT errorOccurred(error.isEmpty() ? QStringLiteral("Failed to add channel") : error);
        return false;
    }
    refreshChannels();
    return true;
}

bool AdminController::updateChannel(const QString &channelId, const QString &name, int videoIndex,
                                    int audioIndex, int bitrateKbps)
{
    auto *svc = m_server->channels();
    if (!svc) {
        Q_EMIT errorOccurred(QStringLiteral("Start the server before editing channels."));
        return false;
    }

    SourceSpec video;
    SourceSpec audio;
    QString resolveError;
    if (!resolveChannelSources(m_videoSources, m_audioSources, videoIndex, audioIndex, &video, &audio,
                               &resolveError)) {
        Q_EMIT errorOccurred(resolveError);
        return false;
    }

    QString error;
    if (!svc->updateChannel(channelId, name, video, audio, bitrateKbps, &error)) {
        Q_EMIT errorOccurred(error.isEmpty() ? QStringLiteral("Failed to update channel") : error);
        return false;
    }
    refreshChannels();
    return true;
}

int AdminController::videoSourceIndexForLocation(const QString &location) const
{
    if (location.isEmpty())
        return 0;
    for (int i = 0; i < m_videoSources.size(); ++i) {
        if (m_videoSources.at(i).toMap().value(QStringLiteral("location")).toString() == location)
            return i + 1;
    }
    return 0;
}

int AdminController::audioSourceIndexForLocation(const QString &location) const
{
    if (location.isEmpty())
        return 0;
    for (int i = 0; i < m_audioSources.size(); ++i) {
        if (m_audioSources.at(i).toMap().value(QStringLiteral("location")).toString() == location)
            return i + 1;
    }
    return 0;
}

bool AdminController::removeChannel(const QString &channelId)
{
    auto *svc = m_server->channels();
    if (!svc)
        return false;
    QString error;
    if (!svc->removeChannel(channelId, &error)) {
        Q_EMIT errorOccurred(error);
        return false;
    }
    refreshChannels();
    return true;
}

bool AdminController::startChannel(const QString &channelId)
{
    auto *svc = m_server->channels();
    if (!svc)
        return false;
    QString error;
    if (!svc->startChannel(channelId, &error)) {
        Q_EMIT errorOccurred(error);
        return false;
    }
    refreshChannels();
    return true;
}

bool AdminController::stopChannel(const QString &channelId)
{
    auto *svc = m_server->channels();
    if (!svc)
        return false;
    QString error;
    if (!svc->stopChannel(channelId, &error)) {
        Q_EMIT errorOccurred(error);
        return false;
    }
    refreshChannels();
    return true;
}

QString AdminController::setStreamHandle(const QString &id,const QString &handle)
{
    QString error;
    auto *svc=m_server->channels();
    if (!svc || !svc->setHandle(id,handle,&error)) return error.isEmpty()?tr("Cannot update the channel ID."):error;
    refreshChannels();
    return {};
}

bool AdminController::allowChannelRecording(const QString &channelId, bool allowed)
{
    auto *svc=m_server->channels();
    QString error;
    if (!svc || !svc->setRecordingAllowed(channelId,allowed,&error)) {
        Q_EMIT errorOccurred(error.isEmpty() ? tr("Could not save the recording permission.") : error);
        return false;
    }
    refreshChannels();
    return true;
}

bool AdminController::setChannelBitrate(const QString &channelId, int bitrateKbps)
{
    auto *svc = m_server->channels();
    if (!svc)
        return false;
    QString error;
    if (!svc->setChannelBitrateKbps(channelId, bitrateKbps, &error)) {
        Q_EMIT errorOccurred(error);
        return false;
    }
    for (int i = 0; i < m_channels.size(); ++i) {
        QVariantMap row = m_channels.at(i).toMap();
        if (row.value(QStringLiteral("id")).toString() != channelId)
            continue;
        row.insert(QStringLiteral("bitrateKbps"), qBound(200, bitrateKbps, 8000));
        m_channels[i] = row;
        break;
    }
    return true;
}

bool AdminController::autoAccept() const { return m_server->settings().autoAccept; }

void AdminController::setAutoAccept(bool enabled)
{
    if (enabled == autoAccept()) return;
    m_server->setAutoAccept(enabled);
    persistSettings();
    Q_EMIT autoAcceptChanged();
}

bool AdminController::approveUser(quint64 user)
{
    if (!running() || !m_server->storage()->approveUser(user).result()) {
        Q_EMIT errorOccurred(tr("Unable to approve this account."));
        return false;
    }
    m_server->storage()->subscribeNews(user).result();
    refreshStats();
    return true;
}

QString AdminController::issueBotKey(const QString &name, qint64 rotate)
{
    if (!running()) return {};
    auto token = m_server->storage()->issueBotKey(name,rotate).result();
    if (token.isEmpty()) Q_EMIT errorOccurred(tr("Could not issue a key."));
    refreshStats();
    return token;
}

void AdminController::bulkUsers(const QVariantList &ids,const QString &action,const QStringList &confirmed)
{
    if (!running() || ids.isEmpty()) return;
    auto *job=new QFutureWatcher<QVariantMap>(this);
    connect(job,&QFutureWatcherBase::finished,this,[this,job,action,epoch=m_spaceSession] {
        job->deleteLater();
        if (!running() || epoch!=m_spaceSession) return;
        const auto state=job->result();
        if (!state.contains("error") && action!="CHECK") {
            if (action=="DELETE" || action=="SKIP") {
                for (const auto &id:state["changed"].toList()) m_server->restrictAccount(id.toULongLong(),-1);
                auto update=EnvelopeFactory::event();
                update.mutable_spaces_changed();
                m_server->sessions()->broadcastAll(update);
            }
            refreshStats();
        }
        Q_EMIT bulkFinished(action,state);
    });
    job->setFuture(m_server->storage()->account(0,{{"op","BULK"},{"ids",ids},{"action",action},{"confirmed",confirmed}},true));
}

bool AdminController::savePermissions(quint64 id,const QString &role,bool groups,bool channels, bool admin)
{
    if (!running() || !m_server->storage()->setCreationRights(id,role,groups,channels,admin).result()) {
        Q_EMIT errorOccurred(tr("Could not save the account permissions."));
        return false;
    }
    refreshStats();
    return true;
}

void AdminController::sendAttachment(quint64 peer, const QUrl &source, quint64 replyTo)
{
    if (!running() || !peer || !source.isLocalFile()) {
        Q_EMIT attachmentFinished(peer,false);
        return;
    }
    const auto folder=m_server->storage()->attachmentRoot(QFileInfo(source.toLocalFile()).size()).result();
    if (folder.isEmpty()) {
        Q_EMIT attachmentFinished(peer,false);
        Q_EMIT errorOccurred(tr("No attachment folder has enough space."));
        return;
    }
    const auto root=folder+"/";
    const auto owner=m_server->adminId();
    auto *job=new QFutureWatcher<FileRecord>(this);
    connect(job,&QFutureWatcherBase::finished,this,[this,job,peer,replyTo,epoch=m_spaceSession] {
        job->deleteLater();
        if (epoch!=m_spaceSession || !running()) return;
        const auto record=job->result();
        const bool sent=record.complete && m_server->sendDirect(peer,{},replyTo,&record);
        Q_EMIT attachmentFinished(peer,sent);
        if (!sent) Q_EMIT errorOccurred(tr("Could not send the attachment. Check the file, recipient and available disk space."));
    });
    // Copy in bounded blocks. Only register the immutable blob on the active server.
    job->setFuture(QtConcurrent::run([source,root,owner]() -> FileRecord {
        QFile input(source.toLocalFile());
        const QFileInfo info(input);
        if (!info.isFile() || !input.open(QIODevice::ReadOnly) || !QDir().mkpath(root+".partial")) return {};
        QTemporaryFile tmp(root+".partial/admin-XXXXXX");
        if (!tmp.open()) return {};
        FileRecord record;
        record.name=info.fileName();
        record.mime=QMimeDatabase().mimeTypeForFileNameAndData(record.name,input.peek(8192)).name();
        QCryptographicHash hash(QCryptographicHash::Sha256);
        QByteArray buffer(256*1024,Qt::Uninitialized);
        for (;;) {
            const auto n=input.read(buffer.data(),buffer.size());
            if (n<0) return {};
            if (!n) break;
            if (tmp.write(buffer.constData(),n)!=n) return {};
            hash.addData(QByteArrayView(buffer.constData(),n));
        }
        if (!tmp.flush() || !tmp.size() || tmp.size()!=info.size()) return {};
        record.size=record.received=tmp.size();
        record.owner=owner;
        record.fileId=QUuid::createUuid().toString(QUuid::WithoutBraces);
        record.sha256=QString::fromLatin1(hash.result().toHex());
        const auto dir=root+record.sha256.left(2);
        record.blobPath=dir+"/"+record.sha256.mid(2);
        tmp.close();
        if (!QDir().mkpath(dir)) return {};
        if (tmp.rename(record.blobPath)) tmp.setAutoRemove(false);
        else if (QFileInfo(record.blobPath).size()!=qint64(record.size)) return {};
        record.complete=true;
        return record;
    }));
}

void AdminController::saveAttachment(quint64 peer, quint64 message, const QUrl &target)
{
    if (!running() || !peer || !message || !target.isLocalFile()) return;
    // Resolve the attachment via the visible direct thread, never an arbitrary file ID.
    auto *store=m_server->storage();
    const auto rows=store->adminThread(m_server->adminId(),peer,message+1).result();
    const auto row=rows.isEmpty() ? QVariantMap{} : rows.last().toMap();
    const auto file=store->fileById(row.value("fileId").toString()).result();
    if (row.value("id").toULongLong()!=message || !file || !file->complete) {
        Q_EMIT errorOccurred(tr("The attachment is no longer available."));
        return;
    }
    auto *job=new QFutureWatcher<bool>(this);
    connect(job,&QFutureWatcherBase::finished,this,[this,job] {
        job->deleteLater();
        if (!job->result()) Q_EMIT errorOccurred(tr("Could not save the attachment."));
    });
    job->setFuture(QtConcurrent::run([source=file->blobPath,target] {
        QFile in(source);
        QSaveFile out(target.toLocalFile());
        if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly)) return false;
        QByteArray buffer(256*1024,Qt::Uninitialized);
        for (;;) {
            const auto n=in.read(buffer.data(),buffer.size());
            if (n<0) return false;
            if (!n) return out.commit();
            if (out.write(buffer.constData(),n)!=n) return false;
        }
    }));
}

void AdminController::directAction(quint64 peer,quint64 message,const QString &action,const QString &emoji)
{
    if (running()) m_server->directAction(peer,message,action,emoji);
}

bool AdminController::sendDirect(quint64 peer,const QString &text,quint64 replyTo)
{
    if (running() && m_server->sendDirect(peer,text,replyTo)) return true;
    Q_EMIT errorOccurred(tr("Could not deliver this message. Check the account and connection."));
    return false;
}

quint64 AdminController::newsAuthor() const
{
    return running() ? m_server->adminId() : 0;
}

void AdminController::loadInbox()
{
    if (!running()) return;
    auto *watcher=new QFutureWatcher<QList<RecentChatRecord>>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,epoch=m_spaceSession] {
        watcher->deleteLater();
        if (!running() || epoch!=m_spaceSession) return;
        QVariantList rows;
        for (const auto &chat:watcher->result())
            rows.append(QVariantMap{{"peer",chat.peer},{"preview",chat.preview},{"time",chat.timestampMs},
                                    {"unread",chat.unread},{"lastId",chat.lastId}});
        Q_EMIT inboxReady(rows);
    });
    watcher->setFuture(m_server->storage()->recentChats(m_server->adminId()));
}

void AdminController::loadThread(quint64 peer,quint64 before)
{
    if (!running() || !peer) return;
    auto *watcher=new QFutureWatcher<QVariantList>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,peer,before,epoch=m_spaceSession,request=++m_threadRequest] {
        watcher->deleteLater();
        if (!running() || epoch!=m_spaceSession || request!=m_threadRequest) return;
        const auto rows=watcher->result();
        if (peer!=newsAuthor() && !before && !rows.isEmpty()) {
            const auto last=rows.last().toMap();
            if (!last["opened"].toBool())
                m_server->directAction(peer,last["id"].toULongLong(),"read",{});
        }
        Q_EMIT threadReady(peer,before,rows);
    });
    watcher->setFuture(m_server->storage()->adminThread(m_server->adminId(),peer,before));
}

bool AdminController::postNews(const QString &message)
{
    if (running() && m_server->postNews(message)) return true;
    Q_EMIT errorOccurred(tr("Could not publish the announcement."));
    return false;
}

bool AdminController::moderate(qint64 id, int hours)
{
    if (!running() || (hours!=-1 && hours!=0 && hours!=6)) return false;
    const qint64 until = hours==6 ? QDateTime::currentMSecsSinceEpoch()+21600000 : hours;
    if (!m_server->restrictAccount(id,until)) {
        Q_EMIT errorOccurred(tr("Could not update access."));
        return false;
    }
    refreshStats();
    return true;
}

bool AdminController::resetPassword(quint64 user, const QString &password)
{
    if (!running() || !m_server->resetPassword(user, password)) {
        Q_EMIT errorOccurred(tr("Unable to reset the password."));
        return false;
    }
    return true;
}

void AdminController::refreshStats()
{
    if (starting() || m_loadingStats) return;
    auto *store=m_server->storage();
    if (!store) { applyStats({}); return; }
    m_loadingStats=true;
    store->searchUsers(QString(),-1,0,true).then(this,[this,epoch=m_spaceSession](const QList<UserRecord> &rows) {
        if (epoch!=m_spaceSession) return;
        m_loadingStats=false;
        if (running()) applyStats(rows);
    });
}

void AdminController::applyStats(const QList<UserRecord> &found)
{
    QVariantList users, bots;
    int conns = 0;
    SessionRegistry *sessions = m_server->sessions();
    StorageManager *storage = m_server->storage();

    if (storage) {
        QSet<UserId> seen;
        for (const UserRecord &user : found) {
            const bool online = sessions && sessions->chatActive(user.id);
            auto row = userRow(user.id, user.displayName, user.username, online, user.approved);
            row["roleName"] = user.roleName;
            row["isAdmin"]=user.admin;
            row["avatarRevision"]=user.avatarRevision;
            row["premium"]=user.premium;
            row["frame"]=user.premiumFrame;
            row["organization"]=user.organization;
            row["canGroup"] = user.canCreateGroup;
            row["canChannel"] = user.canCreateChannel;
            row["rate"] = sessions ? sessions->activity(user.id) : 0;
            row["until"] = user.restrictedUntil;
            row["restricted"] = user.restrictedUntil<0 || user.restrictedUntil>QDateTime::currentMSecsSinceEpoch();
            if (user.service=="bot") bots.append(row);
            else users.append(row);
            seen.insert(user.id);
        }
        // Include anyone currently online who might not match the search (shouldn't happen).
        if (sessions) {
            for (UserId id : sessions->onlineUsers()) {
                if (seen.contains(id))
                    continue;
                users.append(userRow(id, sessions->displayName(id), sessions->username(id), sessions->chatActive(id)));
            }
        }
    } else if (sessions) {
        for (UserId id : sessions->onlineUsers())
            users.append(userRow(id, sessions->displayName(id), sessions->username(id), sessions->chatActive(id)));
    }

    if (auto *cm = m_server->connections())
        conns = cm->connectionCount();

    // Stable order: online first, then by display name.
    std::sort(users.begin(), users.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap ma = a.toMap();
        const QVariantMap mb = b.toMap();
        const bool oa = ma.value(QStringLiteral("online")).toBool();
        const bool ob = mb.value(QStringLiteral("online")).toBool();
        if (oa != ob)
            return oa && !ob;
        return ma.value(QStringLiteral("name")).toString().compare(
                   mb.value(QStringLiteral("name")).toString(), Qt::CaseInsensitive)
               < 0;
    });

    if (bots != m_bots) {
        m_bots = bots;
        Q_EMIT botsChanged();
    }
    if (users != m_onlineUsers || conns != m_connectionCount) {
        m_onlineUsers = users;
        m_connectionCount = conns;
        Q_EMIT statsChanged();
    }
}

void AdminController::bindChannelSignals()
{
    if (auto *svc = m_server->channels()) {
        connect(svc, &ChannelService::channelsChanged, this, &AdminController::refreshChannels,
                Qt::UniqueConnection);
        refreshChannels();
    }
}

void AdminController::bindSessionSignals()
{
    if (auto *store=m_server->storage())
        connect(store,&StorageManager::messageChanged,this,&AdminController::directChanged,Qt::UniqueConnection);
    if (auto *sessions = m_server->sessions()) {
        connect(sessions, &SessionRegistry::chatActivityChanged, this, &AdminController::refreshStats,Qt::QueuedConnection);
        connect(sessions, &SessionRegistry::userOnline, this, &AdminController::refreshStats,
                Qt::UniqueConnection);
        connect(sessions, &SessionRegistry::userOffline, this, &AdminController::refreshStats,
                Qt::UniqueConnection);
        refreshStats();
    }
}

void AdminController::persistSettings()
{
    if (m_configPath.isEmpty())
        return;
    AppConfig cfg;
    cfg.load(m_configPath);
    ServerSettings s = m_server->settings();
    // Keep non-runtime fields from disk if present.
    const ServerSettings previous = cfg.server();
    if (s.certFile.isEmpty())
        s.certFile = previous.certFile;
    if (s.keyFile.isEmpty())
        s.keyFile = previous.keyFile;
    if (s.dataDir.isEmpty())
        s.dataDir = previous.dataDir;
    // Always persist the current hosted folder (including clearing it).
    s.hostedFolder = m_server->hostedFolder();
    // Tray hotkey is owned by DesktopShell / ini — don't clobber it here.
    if (!previous.showHotkey.isEmpty())
        s.showHotkey = previous.showHotkey;
    cfg.setServer(s);
    cfg.save(m_configPath);
}

} // namespace qm
