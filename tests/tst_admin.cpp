#include <QtTest>
#include <algorithm>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QIcon>
#include <QUdpSocket>
#include <QProcess>
#include "streaming/NetworkFeed.h"
#include "services/ChannelService.h"
#include <QTemporaryDir>

#include "admin/AdminController.h"
#include "common/DesktopShell.h"
#include "media/MediaSource.h"
#include "ServerApp.h"
#include "storage/StorageManager.h"
#include "services/AuthService.h"
#include "net/SessionRegistry.h"
#include "net/NetWorker.h"
#include "services/FileService.h"
#include <QSqlQuery>
#include <QSqlDatabase>
#include "streaming/Sfu.h"
#include "streaming/ChannelPublisher.h"
extern "C" {
#include <libavcodec/avcodec.h>
}

class AdminTests : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
    }

    void offlineChannels() {
        QTemporaryDir temp;
        qm::ServerSettings settings;
        settings.dataDir = temp.path();
        const QString url = "udp://239.5.4.3:5000";
        QString id;
        {
            qm::ServerApp server(settings);
            qm::AdminController admin(&server, temp.filePath("server.ini"));
            QVERIFY(!admin.running());
            QVERIFY(admin.saveFeed({}, "Broadcast", url, "mpegts", 0, 1, 1800));
            id = admin.channels().first().toMap()["id"].toString();
            QVERIFY(admin.saveFeed(id, "Other", url, "mpegts", 2, 3, 1800));
        }
        qm::ServerApp server(settings);
        qm::AdminController admin(&server, temp.filePath("server.ini"));
        QCOMPARE(admin.channels().size(),1);
        const auto row = admin.channels().first().toMap();
        QCOMPARE(row["name"].toString(), QString("Other"));
        QCOMPARE(row["videoTrack"].toInt(), 2);
        QVERIFY(!row["running"].toBool());
        QVERIFY(admin.removeChannel(id));
        QVERIFY(admin.channels().isEmpty());
    }

    void networkInput() {
        const QString fixture = qEnvironmentVariable("QTMEET_TEST_TS");
        if (fixture.isEmpty()) QSKIP("Set QTMEET_TEST_TS to the two-program MPEG-TS fixture");
        QUdpSocket port;
        QVERIFY(port.bind(QHostAddress::LocalHost, 0));
        const auto url = QString("udp://127.0.0.1:%1").arg(port.localPort());
        port.close();
        QProcess stream;
        stream.start(qEnvironmentVariable("QTMEET_FFMPEG", "ffmpeg"),
            {"-loglevel","error","-re","-stream_loop","-1","-i",fixture,"-map","0","-c","copy",
             "-program","program_num=101:st=0:st=1","-program","program_num=102:st=2:st=3","-f","mpegts",url});
        QVERIFY(stream.waitForStarted());
        auto spec = qm::NetworkFeed::source(url, "");
        const auto info = qm::NetworkFeed::probe(spec);
        QVERIFY2(info["format"].toString() == "mpegts", qPrintable(info["error"].toString()));
        QCOMPARE(info["tracks"].toList().size(),4);
        auto reader = qm::NetworkFeed::acquire(spec);
        auto second = qm::NetworkFeed::acquire(spec);
        QCOMPARE(reader.get(), second.get());
        QSet<int> received;
        connect(reader.get(), &qm::NetworkFeed::frame, this, [&](int i, const qm::FrameRef &) { received.insert(i); });
        for (int i=0;i<4;++i) reader->select(i,true);
        reader->start();
        QTRY_COMPARE_WITH_TIMEOUT(received.size(),4,14000);
        QCOMPARE(qm::NetworkFeed::probe(spec)["tracks"].toList().size(),4);
        stream.write("q");
        QVERIFY(stream.waitForFinished(4000));
        reader.reset();
        second.reset();
    }

    void postgres() {
        const int port = qEnvironmentVariableIntValue("QTMEET_TEST_PG");
        if (!port) QSKIP("Set QTMEET_TEST_PG to an isolated PostgreSQL test port");
        qm::DatabaseSettings settings;
        settings.postgres = true;
        settings.port = port;
        settings.password = qEnvironmentVariable("PGPASSWORD");
        qm::StorageManager db(QString{});
        db.setDatabase(settings);
        QVERIFY(db.start().result());
        qm::UserRecord user;
        user.username = QUuid::createUuid().toString(QUuid::Id128);
        user.displayName = "River Chen";
        user.salt = QByteArray::fromHex("00ff91");
        user.passwordHash = QByteArray::fromHex("01f0a000b5");
        auto first = db.createUser(user).result();
        QVERIFY(first && first->id);
        QCOMPARE(db.userByName(user.username.toUpper()).result()->salt, user.salt);
        QVERIFY(!db.searchUsers("river", 10).result().isEmpty());
        user.username += "2";
        auto second = db.createUser(user).result();
        QVERIFY(second && second->id);
        qm::MessageRecord message;
        message.conversationId = db.directConversation(first->id,second->id).result();
        QVERIFY(message.conversationId);
        message.fromUser = first->id;
        message.text = "Original";
        message = db.saveMessage(message).result();
        QVERIFY(message.id);
        QVERIFY(db.changeMessage(message.conversationId,message.id,second->id,qm::StorageManager::MarkRead).result());
        QVERIFY(!db.changeMessage(message.conversationId,message.id,second->id,qm::StorageManager::Delete).result());
        QVERIFY(db.changeMessage(message.conversationId,message.id,second->id,qm::StorageManager::Pin).result());
        const auto history = db.history(message.conversationId,0,50).result();
        QCOMPARE(history.size(), 1);
        QVERIFY(history.first().pinned && history.first().seen);
        QCOMPARE(db.recentChats(first->id).result().size(), 1);
        QVERIFY(db.createMeetingConversation({first->id, second->id}).result());
    }

    void existingAccounts() {
        QTemporaryDir temp;
        const auto path = temp.filePath("old.sqlite");
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", "v1");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("CREATE TABLE users(id INTEGER PRIMARY KEY, username TEXT, display_name TEXT,"
                           " password_hash BLOB, salt BLOB, created_ms INTEGER)"));
            QVERIFY(q.exec("CREATE TABLE messages(file_id TEXT)"));
            QVERIFY(q.exec("INSERT INTO users VALUES(3, 'original', 'Original', X'41', X'42', 1)"));
            QVERIFY(q.exec("PRAGMA user_version=1"));
        }
        QSqlDatabase::removeDatabase("v1");
        qm::StorageManager db(path);
        QVERIFY(db.start().result());
        const auto user = db.userById(3).result();
        QVERIFY(user && user->approved);
        QCOMPARE(user->passwordHash, QByteArray("A"));
        db.stop();
    }

    void cancelledUploads() {
        QTemporaryDir temp;
        qm::StorageManager db(temp.filePath("users.sqlite"));
        QVERIFY(db.start().result());
        qm::SessionRegistry sessions;
        qm::FileService files(&db, &sessions, temp.path());
        qm::RequestContext ctx{};
        ctx.conn = 42;
        ctx.user = 5;
        qm::proto::Envelope message;
        auto *offer = message.mutable_file_offer();
        offer->set_transfer_id("cancel-test");
        offer->set_name("report.txt");
        offer->set_sha256(std::string(64, 'a'));
        offer->set_size(1024);
        files.handle(ctx, message);
        QDir staging(temp.filePath(".partial"));
        QCOMPARE(staging.entryList(QDir::Files).size(), 1);
        qm::proto::Envelope cancel;
        cancel.mutable_file_done()->set_transfer_id("cancel-test");
        files.handle(ctx, cancel);
        QVERIFY(staging.entryList(QDir::Files).isEmpty());
        files.handle(ctx, message);
        QCOMPARE(staging.entryList(QDir::Files).size(), 1);
        files.abortUploadsOf(ctx.conn);
        QVERIFY(staging.entryList(QDir::Files).isEmpty());
        QVERIFY(!db.fileBySha(QString(64, 'a')).result());
        db.stop();
    }

    void service() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        qm::ServerSettings settings;
        settings.bindAddress = QHostAddress::LocalHost;
        settings.dataDir = temp.path();
        settings.netThreads = 1;
        settings.tcpPort = settings.httpPort = 0;
        const auto bin = QCoreApplication::applicationDirPath();
        settings.certFile = bin + "/certs/server.crt";
        settings.keyFile = bin + "/certs/server.key";
        qm::ServerApp server(settings);
        qm::AdminController admin(&server, temp.filePath("server.ini"));
        QVERIFY(admin.videoSourceLabels().isEmpty());
        QVERIFY(admin.audioSourceLabels().isEmpty());
        QSignalSpy scans(&admin, &qm::AdminController::sourcesChanged);
        qm::DesktopShell shell("Admin test");
        QVERIFY(!QGuiApplication::windowIcon().pixmap(32, 32).isNull());
        qmlRegisterSingletonInstance("QtMeet.Server", 1, 0, "Admin", &admin);
        qmlRegisterSingletonInstance("QtMeet", 1, 0, "Shell", &shell);
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.load(QUrl("qrc:/qml/AdminMain.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        auto *toggle = window->findChild<QObject *>("toggleService");
        QVERIFY(toggle);
        QVERIFY(QMetaObject::invokeMethod(toggle, "click"));
        QTRY_VERIFY(admin.running());
        QVERIFY(server.httpMediaListening());
        QVERIFY(admin.autoAccept());
        admin.setAutoAccept(false);
        qm::AppConfig saved;
        saved.load(temp.filePath("server.ini"));
        QVERIFY(!saved.server().autoAccept);
        qm::AuthService auth(server.storage(), server.sessions(), nullptr, server.settings());
        qm::proto::Envelope request;
        auto *login = request.mutable_login_req();
        login->set_register_new(true);
        login->set_username("pending");
        login->set_password("before");
        qm::RequestContext ctx{};
        ctx.conn = 888;
        qm::NetWorker worker(QSslConfiguration::defaultConfiguration());
        server.sessions()->registerConnection(ctx.conn, &worker);
        auth.handle(ctx, request);
        const auto user = server.storage()->userByName("pending").result();
        QVERIFY(user && !user->approved);
        QCOMPARE(server.sessions()->userOf(ctx.conn), 0ULL);
        QVERIFY(server.storage()->searchUsers("", 10).result().isEmpty());
        login->set_register_new(false);
        auth.handle(ctx, request);
        QCOMPARE(server.sessions()->userOf(ctx.conn), 0ULL);
        QVERIFY(admin.approveUser(user->id));
        QCOMPARE(server.storage()->searchUsers("", 10).result().size(), 1);
        QVERIFY(!auth.resetPassword(user->id, ""));
        QVERIFY(admin.resetPassword(user->id, "after"));
        const auto reset = server.storage()->userById(user->id).result();
        QVERIFY(reset && reset->approved && reset->salt != user->salt);
        QCOMPARE(reset->passwordHash, qm::AuthService::hashPassword("after", reset->salt));
        QVERIFY(reset->passwordHash != qm::AuthService::hashPassword("before", reset->salt));
        auth.handle(ctx, request);
        QCOMPARE(server.sessions()->userOf(ctx.conn), 0ULL);
        login->set_password("after");
        auth.handle(ctx, request);
        QCOMPARE(server.sessions()->userOf(ctx.conn), user->id);
        server.sessions()->unregisterConnection(ctx.conn);
        admin.setAutoAccept(true);
        QCOMPARE(scans.size(), 0);
        for (int i = 0; i < 5; ++i) {
            window->setProperty("currentPage", i);
            QTest::qWait(120);
            if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS"))
                window->grabWindow().save(QString("admin%1.png").arg(i));
        }
        QCOMPARE(scans.size(), 0);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("openDatabase"), "click"));
        auto *databaseDialog = window->findChild<QObject *>("databaseDialog");
        QVERIFY(databaseDialog);
        auto *databaseEngine = databaseDialog->findChild<QObject *>("databaseEngine");
        QVERIFY(databaseEngine);
        databaseEngine->setProperty("currentIndex",1);
        QTest::qWait(120);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("postgres.png");
        QVERIFY(QMetaObject::invokeMethod(databaseDialog,"close"));
        auto *choice = window->findChild<QQuickItem *>("deliveryMode");
        QVERIFY(choice);
        QTest::mouseClick(window, Qt::LeftButton, {}, choice->mapToScene({20, 20}).toPoint());
        QTRY_VERIFY(choice->property("down").toBool());
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) {
            QTest::qWait(160);
            window->grabWindow().save("delivery-mode.png");
        }
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!choice->property("down").toBool());
        window->setProperty("currentPage", 2);
        auto *editor = window->findChild<QObject *>("channelEditor");
        QVERIFY(editor);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("addChannel"), "click"));
        QTRY_VERIFY(editor->property("visible").toBool());
        QCOMPARE(scans.size(), 1);
        QVERIFY(!admin.videoSourceLabels().isEmpty());
        QVERIFY(!admin.audioSourceLabels().isEmpty());
        const auto inputs = qm::MediaSource::enumerateMicrophones();
        const auto system = qm::MediaSource::enumerateSystemAudio(inputs);
        for (const auto &device : system) {
            if (device.format != "dshow")
                continue;
            QVERIFY(std::any_of(inputs.cbegin(), inputs.cend(), [&](const qm::SourceSpec &input) {
                return device.location == input.location;
            }));
        }
        if (inputs.isEmpty() && system.isEmpty())
            QCOMPARE(admin.audioSourceLabels().size(), 1); // Only "None".
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) {
            QTest::qWait(300);
            window->grabWindow().save("channel-editor.png");
        }
        auto *refresh = editor->findChild<QObject *>("refreshDevices");
        QVERIFY(refresh);
        QVERIFY(QMetaObject::invokeMethod(refresh, "click"));
        QCOMPARE(scans.size(), 2);
        QVERIFY(QMetaObject::invokeMethod(editor, "close"));
        window->setProperty("currentPage", 0);
        QVERIFY(QMetaObject::invokeMethod(toggle, "click"));
        QTRY_VERIFY(!admin.running());
        QCOMPARE(warnings.count(), 0);
    }

#ifdef QM_HAVE_DATACHANNEL
    void channelFeedback() {
        if (!avcodec_find_encoder(AV_CODEC_ID_H264))
            QSKIP("No H.264 encoder in this FFmpeg build");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        qm::RtcConfig cfg;
        cfg.bindAddress = "127.0.0.1";
        qm::Sfu sfu(cfg);
        qm::SourceSpec source;
        source.kind = qm::SourceKind::Url; // Read one frame without looping or using hardware.
        source.location = temp.filePath("slide.bmp");
        QImage frame(320, 180, QImage::Format_RGB32);
        frame.fill(Qt::darkBlue);
        QVERIFY(frame.save(source.location));
        const QString room = "test-channel";
        qm::ChannelPublisher publisher(&sfu, room, 42, source, {});
        QSignalSpy failures(&publisher, &qm::ChannelPublisher::errorOccurred);
        publisher.setVideoBitrate(2500000);
        QVERIFY(publisher.start());
        sfu.addParticipant(room, 5);
        sfu.addParticipant(room, 7);
        sfu.removeParticipant(room, 7);
        qm::proto::RtcSignal signal;
        signal.set_session_id(room.toStdString());
        auto *report = signal.mutable_reception();
        report->set_received(80);
        report->set_lost(20);
        report->set_receiver_id(7);
        for (const auto &track : sfu.tracksOf(room, 42))
            if (track.kind() == qm::proto::MEDIA_VIDEO)
                report->set_ssrc(track.ssrc());
        QVERIFY(report->ssrc() != 0);
        QSignalSpy routed(&sfu, &qm::Sfu::localReception);
        sfu.applySignal(7, signal);
        QCOMPARE(routed.size(), 0);
        sfu.applySignal(5, signal);
        QCOMPARE(routed.size(), 1);
        const auto forwarded = routed.first().first().value<qm::proto::RtcSignal>();
        QCOMPARE(forwarded.reception().receiver_id(), 5ULL);
        QCOMPARE(forwarded.reception().kind(), qm::proto::MEDIA_VIDEO);
        QTRY_COMPARE_WITH_TIMEOUT(publisher.videoBitrate(), 1375000, 3000);
        QCOMPARE(publisher.profile().height, 480);
        publisher.stop();
        QCOMPARE(failures.size(), 0);
        sfu.removeParticipant(room, 5);
    }
#endif
};

QTEST_MAIN(AdminTests)
#include "tst_admin.moc"
