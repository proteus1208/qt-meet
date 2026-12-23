#include <QtTest>
#include <algorithm>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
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
