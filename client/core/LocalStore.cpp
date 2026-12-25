#include "LocalStore.h"
#include <QJsonDocument>
#include "PdfPreview.h"
#include "common/Ids.h"

#include <QBuffer>
#include <QVideoSink>
#include <QVideoFrame>
#include <QTimer>
#include <QCryptographicHash>
#include <QDir>
#include <QFutureWatcher>
#include <QImageReader>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QtConcurrentRun>

namespace qm {
namespace {
QString digest(const QString &key)
{
    return QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex());
}

QUrl savePreview(const QImage &image, const QString &path);

QUrl render(const QByteArray &data, const QString &path, bool pdf)
{
    QImage image;
    if (pdf) {
        image = pdfCover(data);
    } else {
        QBuffer input;
        input.setData(data);
        input.open(QIODevice::ReadOnly);
        QImageReader reader(&input);
        reader.setAutoTransform(true);
        const auto size = reader.size();
        if (!size.isValid() || qint64(size.width()) * size.height() > 64000000) return {};
        if (qMax(size.width(),size.height()) > 1440)
            reader.setScaledSize(size.scaled(1440, 1440, Qt::KeepAspectRatio));
        image = reader.read();
    }
    return savePreview(image,path);
}

QUrl savePreview(const QImage &image, const QString &path)
{
    QSaveFile output(path);
    if (image.isNull() || !output.open(QIODevice::WriteOnly) || !image.save(&output, "PNG")
        || !output.commit()) return {};

    // Evict old derived thumbnails only. Original downloads and drafts live elsewhere.
    qint64 bytes = 0;
    const auto files = QFileInfo(path).dir().entryInfoList({"*.png"}, QDir::Files, QDir::Time);
    for (const auto &file : files) {
        bytes += file.size();
        if (bytes > 256 * 1024 * 1024 && file.absoluteFilePath() != path)
            QFile::remove(file.absoluteFilePath());
    }
    return QUrl::fromLocalFile(path);
}
} // namespace

LocalStore::LocalStore(QObject *parent) : QObject(parent) {}
LocalStore::~LocalStore() { close(); }

void LocalStore::close()
{
    ++m_epoch;
    m_pending.clear();
    m_posters.clear();
    if (m_decoder) {
        m_decoder->deleteLater();
        m_decoder = nullptr;
    }
    for (auto *reply : m_http.findChildren<QNetworkReply *>())
        if (reply->isRunning()) reply->abort();
    m_drafts.clear();
    m_staging.reset();
    m_root.clear();
    if (m_db.isValid()) {
        const auto name = m_db.connectionName();
        m_db.close();
        m_db = {};
        QSqlDatabase::removeDatabase(name);
    }
}

void LocalStore::openTemporaryPreviews()
{
    close();
    // The meeting panel owns this cache. No account index, drafts or durable thumbnails.
    m_staging=std::make_unique<QTemporaryDir>();
    if (m_staging->isValid() && QDir(m_staging->path()).mkdir("previews"))
        m_root=m_staging->path();
}

void LocalStore::open(const QString &server, quint64 user)
{
    close();
    if (!user) return;
    m_root = qEnvironmentVariable("QTMEET_DATA_DIR",
                                  QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
           + "/accounts/" + digest(server + "/" + QString::number(user));
    if (!QDir().mkpath(m_root + "/previews")) {
        m_root.clear();
        return;
    }
    m_staging = std::make_unique<QTemporaryDir>(m_root + "/outgoing-XXXXXX");
    m_db = QSqlDatabase::addDatabase("QSQLITE", Ids::uuid());
    m_db.setDatabaseName(m_root + "/index.sqlite");
    if (!m_db.open()) return;
    QSqlQuery q(m_db);
    q.exec("PRAGMA journal_mode=WAL");
    q.exec("CREATE TABLE IF NOT EXISTS outbox (id TEXT PRIMARY KEY, payload BLOB NOT NULL, created INTEGER NOT NULL, failure TEXT)");
    q.exec("CREATE TABLE IF NOT EXISTS preferences (key TEXT PRIMARY KEY, value BLOB NOT NULL)");
    q.exec("CREATE TABLE IF NOT EXISTS shared (conversation INTEGER, message INTEGER, kind TEXT,"
           " value TEXT, name TEXT, bytes INTEGER, PRIMARY KEY(conversation,kind,message,value))");
}

bool LocalStore::saveOutgoing(const QueuedMessage &item)
{
    if (!m_db.isOpen()) return false;
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO outbox(id,payload,created,failure) VALUES(?,?,?,?) "
              "ON CONFLICT(id) DO UPDATE SET failure=excluded.failure");
    q.addBindValue(QString::fromStdString(item.send.client_msg_id()));
    q.addBindValue(QByteArray::fromStdString(item.send.SerializeAsString()));
    q.addBindValue(item.created);
    q.addBindValue(item.failure);
    return q.exec();
}

QList<QueuedMessage> LocalStore::outgoing() const
{
    QList<QueuedMessage> result;
    if (!m_db.isOpen()) return result;
    QSqlQuery q(m_db);
    if (!q.exec("SELECT id,payload,created,failure FROM outbox ORDER BY rowid")) return result;
    while (q.next()) {
        QueuedMessage item;
        const auto bytes=q.value(1).toByteArray();
        if (!item.send.ParseFromArray(bytes.constData(),bytes.size()) || item.send.client_msg_id().empty()
            || item.send.client_msg_id()!=q.value(0).toString().toStdString()) continue;
        item.created=q.value(2).toLongLong();
        item.failure=q.value(3).toString();
        result.append(item);
    }
    return result;
}

void LocalStore::removeOutgoing(const QString &id)
{
    if (!m_db.isOpen()) return;
    QSqlQuery q(m_db);
    q.prepare("DELETE FROM outbox WHERE id=?");
    q.addBindValue(id);
    q.exec();
}

QVariantMap LocalStore::preferences(const QString &key) const
{
    if (!m_db.isOpen()) return {};
    QSqlQuery q(m_db);
    q.prepare("SELECT value FROM preferences WHERE key=?");
    q.addBindValue(key);
    if (!q.exec() || !q.next()) return {};
    return QJsonDocument::fromJson(q.value(0).toByteArray()).toVariant().toMap();
}

bool LocalStore::savePreferences(const QString &key, const QVariantMap &data)
{
    if (!m_db.isOpen()) return false;
    QSqlQuery q(m_db);
    q.prepare("INSERT OR REPLACE INTO preferences(key,value) VALUES(?,?)");
    q.addBindValue(key);
    q.addBindValue(QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact));
    return q.exec();
}

void LocalStore::clearShared(quint64 conversation, quint64 through)
{
    if (!m_db.isOpen()) return;
    QSqlQuery q(m_db);
    q.prepare("DELETE FROM shared WHERE conversation=? AND message<=?");
    q.addBindValue(qint64(conversation));
    q.addBindValue(qint64(through));
    if (q.exec() && q.numRowsAffected()) Q_EMIT indexChanged();
}

QUrl LocalStore::voiceDraft()
{
    if (!m_staging || !m_staging->isValid()) return {};
    auto url=QUrl::fromLocalFile(m_staging->filePath("Voice-"+Ids::uuid().left(12)+".ogg"));
    m_drafts.insert(url);
    return url;
}

void LocalStore::index(const QList<proto::ChatEvt> &messages)
{
    if (!m_db.isOpen() || messages.isEmpty()) return;
    static const QRegularExpression links(R"(https?://[^\s<>"']+)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression trailing(R"([.,;:!?)\]]+$)");
    m_db.transaction();
    QSqlQuery q(m_db);
    q.prepare("INSERT OR IGNORE INTO shared VALUES (?,?,?,?,?,?)");
    bool changed = false;
    for (const auto &msg : messages) {
        // History can replace an attachment with a retention notice while offline.
        if (msg.deleted() || !msg.has_attachment()) {
            QSqlQuery remove(m_db);
            remove.prepare("DELETE FROM shared WHERE conversation=? AND message=?");
            remove.addBindValue(qint64(msg.conversation_id()));
            remove.addBindValue(qint64(msg.message_id()));
            if (remove.exec() && remove.numRowsAffected()) changed=true;
            if (msg.deleted()) continue;
        }
        auto add = [&](const QString &kind, const QString &value, const QString &name, qint64 bytes) {
            q.bindValue(0, qint64(msg.conversation_id()));
            q.bindValue(1, qint64(msg.message_id()));
            q.bindValue(2, kind);
            q.bindValue(3, value);
            q.bindValue(4, name);
            q.bindValue(5, bytes);
            if (q.exec() && q.numRowsAffected()) changed = true;
        };
        const auto &file = msg.attachment();
        if (!file.file_id().empty()) {
            const auto mime = QString::fromStdString(file.mime());
            add(mime.startsWith("image/") ? "image" : mime.startsWith("video/") ? "video" : "file",
                QString::fromStdString(file.file_id()), QString::fromStdString(file.name()), file.size());
        }
        auto matches = links.globalMatch(QString::fromStdString(msg.text()));
        while (matches.hasNext()) {
            const QUrl url(matches.next().captured().remove(trailing));
            if (url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty())
                add("link", url.toString(), url.host(), 0);
        }
    }
    if (m_db.commit() && changed) Q_EMIT indexChanged();
}

QVariantList LocalStore::shared(quint64 conversation, const QString &kind, int limit) const
{
    QVariantList rows;
    if (!conversation || !m_db.isOpen()) return rows;
    QSqlQuery q(m_db);
    q.prepare("SELECT value,name,bytes FROM shared WHERE conversation=? AND kind=? ORDER BY message DESC LIMIT ?");
    q.addBindValue(qint64(conversation));
    q.addBindValue(kind);
    q.addBindValue(limit);
    if (q.exec()) while (q.next())
        rows.append(QVariantMap{{"value",q.value(0)}, {"name",q.value(1)}, {"bytes",q.value(2)}});
    return rows;
}

QUrl LocalStore::stage(const QImage &image)
{
    if (!m_staging || !m_staging->isValid() || image.isNull()) return {};
    const auto path = m_staging->filePath("Image-" + Ids::uuid().left(12) + ".png");
    if (!image.save(path, "PNG")) return {};
    const auto url = QUrl::fromLocalFile(path);
    m_drafts.insert(url);
    return url;
}

bool LocalStore::isDraft(const QUrl &url) const { return m_drafts.contains(url); }

void LocalStore::discard(const QUrl &url)
{
    if (m_drafts.remove(url)) QFile::remove(url.toLocalFile());
}

QUrl LocalStore::videoPoster(const QString &key, const QUrl &source)
{
    if (m_root.isEmpty() || source.isEmpty() || key.isEmpty()) return {};
    const auto path = m_root + "/previews/" + digest("video/" + key) + ".png";
    if (QFileInfo::exists(path)) return QUrl::fromLocalFile(path);
    if (m_pending.contains(key)) return {};
    // Favor the current viewport if the user scrolls faster than the decoder.
    if (m_posters.size() >= 8) m_pending.remove(m_posters.dequeue().key);
    m_pending.insert(key);
    m_posters.enqueue({key,source,path});
    nextPoster();
    return {};
}

void LocalStore::nextPoster()
{
    if (m_decoder || m_posters.isEmpty()) return;
    const auto task = m_posters.dequeue();
    auto *player = m_decoder = new QMediaPlayer(this);
    auto *sink = new QVideoSink(player);
    player->setVideoSink(sink); // No audio output while producing covers.
    auto finish = [this,player,task,epoch=m_epoch](const QVideoFrame &frame) {
        if (epoch != m_epoch || player != m_decoder) return;
        m_decoder = nullptr;
        player->stop();
        player->deleteLater();
        auto *job = new QFutureWatcher<QUrl>(this);
        connect(job,&QFutureWatcherBase::finished,this,[this,job,epoch,key=task.key] {
            job->deleteLater();
            if (epoch != m_epoch) return;
            m_pending.remove(key);
            Q_EMIT previewReady(key,job->result());
            nextPoster();
        });
        const auto image = frame.toImage();
        job->setFuture(QtConcurrent::run([path=task.path,image] {
            if (image.isNull()) return QUrl{};
            return savePreview(image.scaled(512,384,Qt::KeepAspectRatio,Qt::SmoothTransformation),path);
        }));
    };
    connect(sink,&QVideoSink::videoFrameChanged,player,[finish](const QVideoFrame &frame) {
        if (frame.isValid()) finish(frame);
    },Qt::QueuedConnection);
    connect(player,&QMediaPlayer::errorOccurred,player,[finish] { finish({}); },Qt::QueuedConnection);
    QTimer::singleShot(8000,player,[finish] { finish({}); });
    player->setSource(task.source);
    player->play();
}

QUrl LocalStore::voiceNote(const QString &key,const QUrl &source)
{
    // A short Opus note needs the end of the Ogg stream to seek accurately.
    // Keep only a session-local copy and reuse it for subsequent plays.
    if (!m_staging || !m_staging->isValid()) return source;
    return fetchPreview("voice:"+key,source,false,true);
}

QUrl LocalStore::preview(const QString &key, const QUrl &source, bool pdf)
{
    return fetchPreview(key,source,pdf,false);
}

QUrl LocalStore::fetchPreview(const QString &key,const QUrl &source,bool pdf,bool voice)
{
    if (m_root.isEmpty() || source.isEmpty() || key.isEmpty()) {
        QMetaObject::invokeMethod(this, [this, key] { Q_EMIT previewReady(key, {}); }, Qt::QueuedConnection);
        return {};
    }
    const auto path = voice ? m_staging->filePath(digest(key)+".ogg")
                            : m_root + "/previews/" + digest(key) + ".png";
    if (QFileInfo::exists(path)) return QUrl::fromLocalFile(path);
    if (m_pending.contains(key)) return {};
    m_pending.insert(key);
    QNetworkRequest request(source);
    request.setTransferTimeout(30000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    auto *reply = m_http.get(request);
    const int maxBytes = (voice ? 4 : 32) * 1024 * 1024;
    reply->setReadBufferSize(maxBytes + 1);
    connect(reply, &QNetworkReply::readyRead, reply, [reply,maxBytes] {
        if (reply->bytesAvailable() > maxBytes) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, path, key, pdf, voice, maxBytes, epoch = m_epoch] {
        reply->deleteLater();
        if (epoch != m_epoch) return;
        if (reply->error() != QNetworkReply::NoError || reply->bytesAvailable() > maxBytes) {
            m_pending.remove(key);
            Q_EMIT previewReady(key, {});
            return;
        }
        auto *job = new QFutureWatcher<QUrl>(this);
        connect(job, &QFutureWatcher<QUrl>::finished, this, [this, job, key, epoch] {
            job->deleteLater();
            if (epoch != m_epoch) return;
            m_pending.remove(key);
            Q_EMIT previewReady(key, job->result());
        });
        job->setFuture(QtConcurrent::run([data=reply->readAll(),path,pdf,voice] {
            if (!voice) return render(data,path,pdf);
            QSaveFile note(path);
            if (!data.startsWith("OggS") || !note.open(QIODevice::WriteOnly)
                || note.write(data)!=data.size() || !note.commit()) return QUrl{};
            return QUrl::fromLocalFile(path);
        }));
    });
    return {};
}
} // namespace qm
