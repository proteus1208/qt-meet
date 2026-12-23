#include <QtTest>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QIcon>
#include <QQuickItem>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QTcpServer>
#include <QProcess>
#include <QTemporaryDir>
#include <QClipboard>
#include <QPdfWriter>
#include <QPainter>
#include "core/LocalStore.h"
#include <QMediaPlayer>
#include <QVideoFrame>
#include <QNetworkAccessManager>
#include <QNetworkReply>

#include "common/DesktopShell.h"
#include "common/ResourceMonitor.h"
#include "media/HwDetector.h"
#include "common/EnvelopeFactory.h"
#include "media/BandwidthProfile.h"
#include "media/CaptureSource.h"
#include "core/CallEngine.h"
#include "media/Encoder.h"
#include "media/VideoSender.h"
#include "media/VideoReceiver.h"
#include "media/Decoder.h"
#include "rtc/JitterBuffer.h"
#include "rtc/AdaptiveBitrate.h"
#include <QtEndian>
#include "rtc/RtcPeer.h"
#include "rtc/RtpDepacketizer.h"
#include "rtc/RtpUtil.h"

extern "C" {
#include <libavcodec/avcodec.h>
}
#include "controllers/CallController.h"
#include "controllers/ChatController.h"
#include "controllers/ExplorerController.h"
#include "controllers/SessionController.h"
#include "core/FileTransfer.h"
#include "core/SoftwareVideo.h"
#include "core/RetryCountdown.h"
#include "core/NetworkClient.h"
#include "models/ChatModel.h"
#include "models/ConversationModel.h"
#include "models/ParticipantModel.h"
#include "models/RemoteFsModel.h"
#include "models/TransferModel.h"
#include "models/UserListModel.h"

using namespace qm;

struct Client {
    NetworkClient network;
    SessionController session{&network};
    UserListModel users;
    ConversationModel chats;
    ChatModel messages;
    TransferModel transfers;
    ParticipantModel participants;
    RemoteFsModel files;
    FileTransfer transfer{&network, &transfers};
    ChatController chat{&network, &session, &transfer, &users, &chats, &messages, &transfers};
    CallController call{&network, &session, nullptr, &participants}; // No hardware capture in tests
    ExplorerController explorer{&network, &session, &transfer, &files};

    explicit Client(int port) {
        session.setServerHost("127.0.0.1");
        session.setServerPort(port);
        network.start();
    }
    ~Client() { network.shutdown(); }
};

#ifdef QM_HAVE_DATACHANNEL
// Drive both legs of a real SFU call with deterministic payloads, without
// accessing a microphone, camera or desktop.
struct TestPeer {
    RtcPeer peer;
    int audio, video;
    QList<QByteArray> received;

    static RtcConfig localConfig() {
        RtcConfig cfg;
        cfg.bindAddress = QStringLiteral("127.0.0.1");
        return cfg;
    }

    TestPeer(NetworkClient &net, const QString &id) : peer(localConfig(), RtcPeer::Role::Client, id) {
        QObject::connect(&net, &NetworkClient::envelopeReceived, &peer, [this](const proto::Envelope &env) {
            if (env.has_rtc_signal() && env.rtc_signal().session_id() == peer.sessionId().toStdString())
                peer.applyRemoteSignal(env.rtc_signal());
        });
        QObject::connect(&peer, &RtcPeer::localSignal, &net, [&net](const proto::RtcSignal &signal) {
            auto event = EnvelopeFactory::event();
            *event.mutable_rtc_signal() = signal;
            net.post(event);
        });
        QObject::connect(&peer, &RtcPeer::rtpReceived, &peer, [this](int, const QByteArray &rtp) {
            RtpInfo info;
            if (RtpUtil::parse(rtp, info) && !info.isRtcp)
                received.append(rtp);
        });
        audio = peer.addTrack(RtcPeer::TrackKind::Audio, "audio", 0, RtcPeer::Direction::SendRecv);
        video = peer.addTrack(RtcPeer::TrackKind::Video, "video", 0, RtcPeer::Direction::SendRecv);
    }
};
#endif

class ClientTests : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    QProcess server;
    int port = 0;
    QMap<int, QByteArray> keyframes;

private Q_SLOTS:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        ResourceMonitor::configureGraphics();
        HwDetector::startBenchmark();
        QVERIFY(temp.isValid());
        qputenv("QTMEET_DATA_DIR", temp.path().toUtf8());

        QTcpServer control, media;
        QVERIFY(control.listen(QHostAddress::LocalHost));
        QVERIFY(media.listen(QHostAddress::LocalHost));
        port = control.serverPort();
        const auto bin = QCoreApplication::applicationDirPath();
        const auto ini = temp.filePath("server.ini");
        QSettings settings(ini, QSettings::IniFormat);
        settings.beginGroup("server");
        settings.setValue("bind", "127.0.0.1");
        settings.setValue("tcpPort", port);
        settings.setValue("httpPort", media.serverPort());
        settings.setValue("certFile", bin + "/certs/server.crt");
        settings.setValue("keyFile", bin + "/certs/server.key");
        settings.setValue("dataDir", temp.filePath("db"));
        settings.setValue("hostedFolder", temp.filePath("library"));
        settings.setValue("netThreads", 2);
        settings.endGroup();
        settings.sync();
        QVERIFY(QDir().mkpath(temp.filePath("library/album")));
        control.close();
        media.close();
        server.setProcessChannelMode(QProcess::ForwardedChannels);
        server.start(bin + "/QtMeetServer", {"--headless", "--dev", "--config", ini});
        QVERIFY(server.waitForStarted());
        QTest::qWait(500);
        QCOMPARE(server.state(), QProcess::Running);
    }

    void deviceLoad() {
        ResourceMonitor resources;
        QSignalSpy samples(&resources, &ResourceMonitor::loadChanged);
        resources.start(100);
        QTRY_VERIFY(samples.size() >= 3);
        resources.stop();
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
        QVERIFY(resources.hasCpuSample());
        QVERIFY(resources.cpuLoad() <= 1.0);
        QVERIFY(resources.availableMiB() > 0);
#endif
        VideoBudget budget;
        budget.seed(42000);
        QCOMPARE(budget.limitKbps(), 1400);
        for (int tick = 0; tick < 2; ++tick) {
            for (int frame = 0; frame < 12; ++frame)
                budget.record(73000);
            QCOMPARE(budget.tick(480, 15, false), tick == 1);
        }
        QCOMPARE(budget.limitKbps(), 650);
        for (int i = 0; i < 10; ++i)
            budget.tick(360, 10, false);
        QCOMPARE(budget.limitKbps(), 650);
        for (int i = 0; i < 10; ++i) {
            for (int frame = 0; frame < 10; ++frame)
                budget.record(3000);
            budget.tick(360, 10, false);
        }
        QCOMPARE(budget.limitKbps(), 1400);
        for (int i = 0; i < 2; ++i) {
            budget.record(1500);
            budget.tick(480, 15, true);
        }
        QCOMPARE(budget.limitKbps(), 650);
        AdaptiveBitrate abr;
        abr.reset(2500);
        abr.setDeviceLimit(1400);
        QCOMPARE(abr.targetKbps(), 1400);
        QVERIFY(abr.deviceLimited());
        qm::proto::ReceptionReport report;
        report.set_kind(proto::MEDIA_VIDEO);
        report.set_received(20);
        report.set_decode_limit_kbps(650);
        abr.observe(report);
        report.clear_decode_limit_kbps();
        abr.observe(report);
        abr.tick();
        QVERIFY(abr.receiverLimited());
        QCOMPARE(abr.targetKbps(), 650);
        report.set_receiver_id(99);
        abr.observe(report);
        abr.tick();
        QCOMPARE(abr.targetKbps(), 650);
        report.set_receiver_id(0);
        abr.observe(report);
        abr.tick();
        QCOMPARE(abr.targetKbps(), 1400);
        abr.setAutomatic(false);
        QCOMPARE(abr.targetKbps(), 2500);
    }

    void codecProbe() {
        Encoder unavailable;
        QVERIFY(!unavailable.openNamed(BandwidthProfile::fromTier(1).videoConfig(), "missing_codec"));
        QTRY_VERIFY_WITH_TIMEOUT(HwDetector::performance().ready, 20000);
        if (!avcodec_find_encoder(AV_CODEC_ID_H264))
            QSKIP("No H.264 encoder in this FFmpeg build");
        const auto stats = HwDetector::performance();
        QVERIFY(!stats.encoders.isEmpty());
        QVERIFY(stats.encodeUs.value(stats.encoders.first()) > 0);
        QVERIFY(stats.decodeUs.contains(HwDevice::None));
        QVERIFY(stats.decodeUs.value(stats.decoder) > 0);
        for (const auto us : stats.decodeUs)
            QVERIFY(stats.decodeUs.value(stats.decoder) <= us);
        QCOMPARE(HwDetector::decodeChoice(), stats.decoder);
        QCOMPARE(HwDetector::encoderOrder().first(), stats.encoders.first());
    }

    void packetRecovery() {
        JitterBuffer buffer(90000);
        auto packet = [](quint16 sequence, const char *hex, bool last) {
            auto rtp = QByteArray::fromHex("806600000000000100000001");
            RtpUtil::rewriteSequence(rtp, sequence);
            if (last)
                rtp[1] = char(0xe6);
            return rtp + QByteArray::fromHex(hex);
        };
        buffer.push(packet(65534, "7c85aa", false), 0);
        buffer.push(packet(0, "7c45cc", true), 0);
        buffer.push(packet(65535, "7c05bb", false), 0);
        QByteArray ordered;
        RtpDepacketizer dep(RtpCodec::H264);
        RtpDepacketizer::Frame frame;
        for (int n = 0; n < 3; ++n) {
            QVERIFY(buffer.pop(ordered, 0));
            dep.push(ordered);
            QCOMPARE(dep.takeFrame(frame), n == 2);
        }
        QCOMPARE(frame.data, QByteArray::fromHex("0000000165aabbcc"));
        for (int n = 2; n <= 9; ++n)
            buffer.push(packet(n, "65aa", true), 0);
        QVERIFY(buffer.pop(ordered, 0));
        QCOMPARE(buffer.stats().lost, 1);
        dep.push(packet(10, "7c85aa", false));
        dep.push(packet(12, "7c45cc", true));
        QVERIFY(!dep.takeFrame(frame));
    }

    void networkTiming() {
        JitterBuffer buffer(90000);
        QByteArray packet = QByteArray::fromHex("80660000000000010000000165aa");
        QByteArray ordered;
        for (int i = 0; i < 20; ++i) {
            const auto arrival = qint64(i) * 60000;
            RtpUtil::rewriteSequence(packet, quint16(i));
            qToBigEndian<quint32>(0xfffff000U + 4500 * i, packet.data() + 4);
            buffer.push(packet, arrival);
            buffer.push(packet, arrival); // duplicate
            QVERIFY(buffer.pop(ordered, arrival));
        }
        auto sample = buffer.takeInterval();
        QCOMPARE(sample.received, 20);
        QCOMPARE(sample.lost, 0);
        QCOMPARE(sample.delayGrowthMs, 190);
        QVERIFY(sample.jitterMs > 0);
        QCOMPARE(buffer.takeInterval().received, 0);
        RtpUtil::rewriteSequence(packet, 21);
        buffer.push(packet, 1200000);
        QVERIFY(!buffer.pop(ordered, 1200000));
        QVERIFY(buffer.pop(ordered, 1260000));
        QCOMPARE(buffer.takeInterval().lost, 1);
        QVERIFY(buffer.takeKeyFrameRequest());
        QVERIFY(!buffer.takeKeyFrameRequest());
    }

    void rateControl() {
        AdaptiveBitrate control;
        control.reset(2500);
        proto::ReceptionReport report;
        report.set_kind(proto::MEDIA_VIDEO);
        report.set_received(87);
        report.set_lost(13);
        for (int i = 0; i < 10; ++i) {
            report.set_receiver_id(i + 1);
            control.observe(report);
        }
        control.tick();
        QCOMPARE(control.targetKbps(), 1375);
        auto profile = BandwidthProfile::fromVideoBitrateKbps(control.targetKbps());
        QCOMPARE(profile.height, 480);
        QCOMPARE(profile.fps, 15);
        for (int i = 0; i < 20; ++i) {
            control.observe(report);
            control.tick();
        }
        QCOMPARE(control.targetKbps(), 200);
        QCOMPARE(BandwidthProfile::fromVideoBitrateKbps(control.targetKbps()).height, 240);
        for (int i = 0; i < 8; ++i)
            control.tick();
        QCOMPARE(control.targetKbps(), 200);
        QVERIFY(!control.last().valid);
        report.set_lost(0);
        for (int i = 1; i <= 80; ++i) {
            control.observe(report);
            control.tick();
            if (i < 4)
                QCOMPARE(control.targetKbps(), 200);
            if (i == 4)
                QCOMPARE(control.targetKbps(), 300);
        }
        QCOMPARE(control.targetKbps(), 2500);
        report.set_delay_growth_ms(75);
        control.observe(report);
        control.tick();
        QCOMPARE(control.targetKbps(), 2500);
        control.observe(report);
        control.tick();
        QCOMPARE(control.targetKbps(), 1950);
        control.setCeiling(900);
        QCOMPARE(control.targetKbps(), 900);
        control.setAutomatic(false);
        report.set_lost(30);
        for (int i = 0; i < 5; ++i) {
            control.observe(report);
            control.tick();
        }
        QCOMPARE(control.targetKbps(), 900);
        control.setAutomatic(true);
        control.observe(report);
        control.tick();
        QVERIFY(control.targetKbps() < 900);
        report.set_lost(0);
        report.set_delay_growth_ms(0);
        report.set_kind(proto::MEDIA_AUDIO);
        const int limited = control.targetKbps();
        for (int i = 0; i < 5; ++i) {
            control.observe(report);
            control.tick();
        }
        QCOMPARE(control.targetKbps(), limited);
        for (int i = 0; i < 4; ++i) {
            control.observe(report);
            control.tick(false);
        }
        QVERIFY(control.targetKbps() > limited);
    }

    void opusRoundTrip() {
        const auto profile = BandwidthProfile::fromTier(1);
        Encoder encoder;
        QVERIFY(encoder.open(profile.audioConfig()));
        Decoder decoder;
        QVERIFY(decoder.open(AudioCodec::Opus, 48000, 1));
        auto input = makeFrame();
        input->format = AV_SAMPLE_FMT_S16;
        input->sample_rate = 44100;
        av_channel_layout_default(&input->ch_layout, 2);
        input->nb_samples = 1024;
        QVERIFY(av_frame_get_buffer(input.get(), 0) >= 0);
        auto *samples = reinterpret_cast<qint16 *>(input->data[0]);
        for (int i = 0; i < 2048; ++i)
            samples[i] = (i / 100) % 2 ? 1200 : -1200;
        auto output = makeFrame();
        int decoded = 0;
        for (int n = 0; n < 16; ++n) {
            for (const auto &packet : encoder.encodeAudio(input.get())) {
                QCOMPARE(decoder.send(packet.get()), MediaResult::Ok);
                while (decoder.receive(output.get()) == MediaResult::Ok)
                    decoded += output->nb_samples;
            }
        }
        QVERIFY(decoded > 4800);
    }

    void mutedSession() {
        CallEngine engine(nullptr, nullptr, {});
        engine.setCameraEnabled(false);
        engine.setMicEnabled(false);
        engine.setSpeakerEnabled(false);
        QVERIFY(engine.startSession("muted", true, false));
        auto *capture = engine.findChild<CaptureSource *>();
        QVERIFY(capture);
        QVERIFY(capture->isRunning());
        QVERIFY(!engine.isScreenSharing());
        engine.stopSession();
        QVERIFY(!engine.isActive());
    }

    void videoEncoding() {
        if (!avcodec_find_encoder(AV_CODEC_ID_H264))
            QSKIP("No H.264 encoder in this FFmpeg build");
        auto input = makeFrame();
        input->width = 640;
        input->height = 360;
        input->format = AV_PIX_FMT_YUV420P;
        QVERIFY(av_frame_get_buffer(input.get(), 32) >= 0);
        for (int i = 0; i < 3; ++i)
            memset(input->data[i], i ? 128 : 64, input->linesize[i] * (i ? 180 : 360));

        VideoSender sender;
        QSignalSpy sent(&sender, &VideoSender::encoded);
        Decoder decoder;
        QVERIFY(decoder.open(VideoCodec::H264, HwPolicy::SoftwareOnly));
        qint64 previous = -1;
        for (int rate : {2500, 1200, 500, 200, 2500}) {
            const auto profile = BandwidthProfile::fromVideoBitrateKbps(rate);
            QVERIFY(sender.configure(profile));
            QVERIFY(!sender.encoderName().isEmpty());
            auto decoded = makeFrame();
            bool ready = false;
            for (int i = 0; i < 50 && !ready; ++i) {
                sender.submit(input);
                QTest::qWait(40);
                while (!sent.isEmpty()) {
                    const auto out = sent.takeFirst();
                    const auto bytes = out[0].toByteArray();
                    const auto timestamp = out[1].toUInt();
                    QVERIFY(timestamp > previous);
                    previous = timestamp;
                    QVERIFY(bytes.startsWith(QByteArray::fromHex("00000001"))
                            || bytes.startsWith(QByteArray::fromHex("000001")));
                    keyframes.insert(profile.height, bytes);
                    auto packet = makePacket();
                    QVERIFY(av_new_packet(packet.get(), int(bytes.size())) >= 0);
                    memcpy(packet->data, bytes.data(), bytes.size());
                    QCOMPARE(decoder.send(packet.get()), MediaResult::Ok);
                    ready = decoder.receive(decoded.get()) == MediaResult::Ok;
                }
            }
            QVERIFY2(ready, qPrintable(QString("No decoded video at %1 kbps").arg(rate)));
            QCOMPARE(decoded->width, profile.width);
            QCOMPARE(decoded->height, profile.height);
        }
    }

    void boundedVideoReceiver() {
        if (keyframes.isEmpty())
            QSKIP("Run videoEncoding first to produce sample H.264 frames");
        VideoReceiver receiver;
        QSignalSpy frames(&receiver, &VideoReceiver::frameReady);
        const auto key = keyframes.value(480);
        for (int i = 0; i < 16; ++i)
            receiver.submit(key, 6000 * i, true);
        QVERIFY(receiver.takeKeyFrameRequest());
        QTRY_COMPARE(frames.size(), 3);
        receiver.submit(key, 100000, false);
        receiver.submit(key, 106000, true);
        QTRY_COMPARE(frames.size(), 4);
        QVERIFY(!receiver.takeKeyFrameRequest());
        receiver.updateLimit(false);
        QVERIFY(!receiver.decoderName().isEmpty());
        QVERIFY(receiver.budget().averageUs() > 0);
    }

    void connectionRetry() {
        int delay = 0;
        for (int i = 1; i <= 16; ++i) {
            delay = RetryCountdown::nextDelay(delay);
            QCOMPARE(delay, qMin(60, i * 5));
        }
        QTcpServer closed;
        QVERIFY(closed.listen(QHostAddress::LocalHost));
        Client test(closed.serverPort());
        closed.close();
        QSignalSpy failed(&test.session, &SessionController::loginFailed);
        test.session.login("offline", "test");
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(test.session.retrySeconds(), 5);
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 2, 8000);
        QCOMPARE(test.session.retrySeconds(), 10);
        test.session.retryNow();
        QTRY_COMPARE(failed.count(), 3);
        QCOMPARE(test.session.retrySeconds(), 15);
        test.session.setServerPort(port);
        QCOMPARE(test.session.retrySeconds(), 0);
        test.session.login("missing-name", "test");
        QTRY_VERIFY(!test.session.busy());
        QCOMPARE(test.session.retrySeconds(), 0);
        QVERIFY(test.session.errorString().contains("Incorrect"));
    }

    void rememberedLogin() {
        const auto config = temp.filePath("remember.ini");
        const auto username = QStringLiteral("remembered");
        const auto password = QStringLiteral("temporary-test-pass-856");
        LoginStore store;
        store.setProfile(config);
        if (!store.available()) QSKIP("No credential storage backend on this platform");
        {
            Client first(port);
            first.session.restoreLogin(config);
            first.session.registerUser(username, "Saved Login", password);
            QTRY_VERIFY(first.session.loggedIn());
            first.session.logout();
            first.session.signIn(username, password, true, true, false);
            QTRY_VERIFY(first.session.loggedIn());
            QCOMPARE(first.session.savedUsername(), username);
            QVERIFY(first.session.autoLogin());
            first.session.logout();
            QCOMPARE(first.session.retrySeconds(), 0);
            QVERIFY(!first.session.loggedIn());
        }
#ifdef Q_OS_WIN
        const QDir saved(temp.filePath("sign-in"));
        const auto records = saved.entryList({"*.dat"}, QDir::Files);
        QVERIFY(!records.isEmpty());
        for (const auto &name : records) {
            QFile file(saved.filePath(name));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto bytes = file.readAll();
            QVERIFY(!bytes.isEmpty() && !bytes.contains(password.toUtf8()));
        }
#endif
        {
            Client restored(1);
            restored.session.restoreLogin(config);
            QCOMPARE(restored.session.serverPort(), port);
            QCOMPARE(restored.session.savedUsername(), username);
            restored.session.startAutoLogin();
            QTRY_VERIFY(restored.session.loggedIn());
            restored.session.logout();
            restored.session.startAutoLogin();
            QVERIFY(!restored.session.busy());
            QVERIFY(restored.session.changeAutoLogin(false));
        }
        {
            Client manual(port);
            manual.session.restoreLogin(config);
            manual.session.startAutoLogin();
            QVERIFY(!manual.session.busy());
            manual.session.setServerHost("localhost");
            manual.session.signIn(username, {}, true, false, true);
            QVERIFY(!manual.session.busy());
            QVERIFY(!manual.session.errorString().isEmpty());
            manual.session.setServerHost("127.0.0.1");
            manual.session.signIn(username, {}, true, false, true);
            QTRY_VERIFY(manual.session.loggedIn());
            manual.session.logout();
        }
        LoginRecord record;
        QVERIFY(store.load(record) && record.valid());
        record.certificate.fill('x');
        record.automatic = true;
        QVERIFY(store.save(record));
        Client changed(port);
        changed.session.restoreLogin(config);
        changed.session.startAutoLogin();
        QTRY_VERIFY(!changed.session.busy());
        QVERIFY(!changed.session.loggedIn());
        QVERIFY(changed.session.errorString().contains("certificate"));
        QCOMPARE(changed.session.retrySeconds(), 0);
        QVERIFY(changed.session.forgetLogin());
        QVERIFY(store.load(record) && !record.valid());
    }

    void flows() {
        Client a(port), b(port);
        a.session.restoreLogin(temp.filePath("client.ini"));
        DesktopShell shell("QtMeet test");
        QVERIFY(!QGuiApplication::windowIcon().pixmap(32, 32).isNull());
        qmlRegisterSingletonInstance("QtMeet", 1, 0, "Shell", &shell);
        qmlRegisterType<RetryCountdown>("QtMeet", 1, 0, "RetryCountdown");
        qmlRegisterType<SoftwareVideo>("QtMeet", 1, 0, "SoftwareVideo");
        qmlRegisterSingletonInstance("QtMeet", 1, 0, "Session", &a.session);
        qmlRegisterSingletonInstance("QtMeet", 1, 0, "Chat", &a.chat);
        qmlRegisterSingletonInstance("QtMeet", 1, 0, "Call", &a.call);
        qmlRegisterSingletonInstance("QtMeet", 1, 0, "Explorer", &a.explorer);
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        for (const auto &file : {"PlayerPage", "ChannelWatchView"}) {
            QQmlComponent view(&engine, QUrl(QStringLiteral("qrc:/qml/%1.qml").arg(file)));
            QVERIFY2(view.isReady(), qPrintable(view.errorString()));
            std::unique_ptr<QObject> instance(view.create());
            QVERIFY2(instance, qPrintable(view.errorString()));
        }
        engine.load(QUrl("qrc:/qml/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        // Repeater delegates belong to the visual tree, not the QObject parent tree.
        auto item = [window](const QString &name) -> QObject * {
            QList<QQuickItem *> items{window->contentItem()};
            while (!items.isEmpty()) {
                auto *current = items.takeLast();
                if (current->objectName() == name)
                    return current;
                items.append(current->childItems());
            }
            return window->findChild<QObject *>(name);
        };
        auto snapshot = [window](const QString &name) {
            QTest::qWait(100);
            if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS"))
                window->grabWindow().save(name + ".png");
        };
        window->resize(1240, 800);
        snapshot("login");
        QVERIFY(item("login"));
        QVERIFY(item("rememberLogin"));
        QVERIFY(item("autoLogin"));
        QTcpServer offline;
        QVERIFY(offline.listen(QHostAddress::LocalHost));
        const auto closedPort = offline.serverPort();
        offline.close();
        item("port")->setProperty("text", QString::number(closedPort));
        item("username")->setProperty("text", "river");
        item("password")->setProperty("text", "test");
        QVERIFY(QMetaObject::invokeMethod(item("submit"), "click"));
        QTRY_VERIFY(a.session.retrySeconds() > 0);
        window->resize(900, 620);
        snapshot("retry");
        QVERIFY(QMetaObject::invokeMethod(item("stopRetry"), "click"));
        QCOMPARE(a.session.retrySeconds(), 0);
        a.session.setServerPort(port);
        item("port")->setProperty("text", QString::number(port));
        a.session.login("test", "incorrect");
        QTRY_VERIFY(!a.session.busy());
        QVERIFY(!a.session.loggedIn());
        QVERIFY2(a.session.errorString().contains("Incorrect"), qPrintable(a.session.errorString()));
        b.session.registerUser("river", "River Chen", "test");
        QTRY_VERIFY(b.session.loggedIn());
        QVERIFY(QMetaObject::invokeMethod(item("switchMode"), "click"));
        window->resize(900, 620);
        snapshot("register");
        item("username")->setProperty("text", "jules");
        item("displayName")->setProperty("text", "Jules Patel");
        item("password")->setProperty("text", "test");
        QVERIFY(QMetaObject::invokeMethod(item("submit"), "click"));
        QTRY_VERIFY(a.session.loggedIn());
        QTRY_VERIFY(item("home"));
        QTRY_COMPARE(a.users.presenceOf(b.session.userId()), proto::PRESENCE_ONLINE);
        snapshot("compact");
        window->resize(1240, 800);
        snapshot("home");
        QVERIFY(QMetaObject::invokeMethod(item("openSettings"), "click"));
        QTRY_VERIFY(item("settingsDialog")->property("visible").toBool());
        QVERIFY(item("startAtLogin"));
        QVERIFY(!item("startAtLogin")->property("enabled").toBool());
        snapshot("preferences");
        QVERIFY(QMetaObject::invokeMethod(item("settingsDialog"), "close"));
        a.chat.openConversationWith(b.session.userId(), b.session.displayName());
        QTRY_VERIFY(a.chat.activeConversationId());
        a.chat.sendText("Hi River, are you free for a call?");
        QTRY_COMPARE(b.chats.rowCount(), 1);
        b.chat.openConversationWith(a.session.userId(), a.session.displayName());
        QTRY_COMPARE(b.messages.rowCount(), 1);
        b.chat.sendText("Yes! Let's go over the design notes together.");
        QTRY_COMPARE(a.messages.rowCount(), 2);
        a.chat.sendText("Great. I'll share my screen.\nSee you in a minute!");
        QTRY_COMPARE(b.messages.rowCount(), 3);
        snapshot("thread");
        {
            auto *input = qobject_cast<QQuickItem *>(item("composer"));
            auto *toggle = qobject_cast<QQuickItem *>(item("emojiToggle"));
            QVERIFY(input && toggle);
            input->forceActiveFocus();
            input->setProperty("text", "Hi :rocket");
            input->setProperty("cursorPosition", 10);
            QTRY_VERIFY(item("completions")->property("visible").toBool());
            QTest::keyClick(window, Qt::Key_Tab);
            QTRY_COMPARE(input->property("text").toString(), QStringLiteral("Hi \U0001F680"));
            input->setProperty("text", "@riv");
            input->setProperty("cursorPosition", 4);
            QTRY_VERIFY(item("completions")->property("visible").toBool());
            snapshot("mentions");
            QTest::keyClick(window, Qt::Key_Return);
            QTRY_COMPARE(input->property("text").toString(), QString("@river "));
            QTRY_VERIFY(!b.chat.typingName().isEmpty());
            input->setProperty("text", "Hi there!");
            QVERIFY(QMetaObject::invokeMethod(input, "select", Q_ARG(int, 3), Q_ARG(int, 8)));
            const auto point = toggle->mapToScene({12, 18}).toPoint();
            QTest::mousePress(window, Qt::LeftButton, {}, point);
            auto *ripple = toggle->findChild<QObject *>("pressRipple");
            QVERIFY(ripple);
            QTRY_VERIFY(ripple->property("active").toBool());
            QCOMPARE(toggle->scale(), 1.0);
            QTest::mouseRelease(window, Qt::LeftButton, {}, point);
            QTRY_VERIFY(item("emojiSearch") && item("emojiSearch")->property("activeFocus").toBool());
            snapshot("emoji");
            const auto smile = QStringLiteral("\U0001F600");
            QTRY_VERIFY(item("emoji-" + smile));
            QVERIFY(QMetaObject::invokeMethod(item("emoji-" + smile), "click"));
            QTRY_COMPARE(input->property("text").toString(), "Hi " + smile + "!");
            QCOMPARE(input->property("cursorPosition").toInt(), 3 + smile.size());
            QTRY_VERIFY(input->hasActiveFocus());
            QTest::keyClick(window, Qt::Key_Period, Qt::ControlModifier);
            QTRY_VERIFY(item("emojiSearch")->property("activeFocus").toBool());
            item("emojiSearch")->setProperty("text", "heart on fire");
            QTRY_COMPARE(item("emojiGrid")->property("count").toInt(), 1);
            QTest::keyClick(window, Qt::Key_Return);
            const auto sequence = QStringLiteral("\u2764\uFE0F\u200D\U0001F525");
            QTRY_COMPARE(input->property("text").toString(), "Hi " + smile + sequence + "!");
            QCOMPARE(input->property("cursorPosition").toInt(), 3 + smile.size() + sequence.size());
            QCOMPARE(b.messages.rowCount(), 3);
            QVERIFY(QMetaObject::invokeMethod(toggle, "click"));
            QTRY_VERIFY(item("emojiTab-clock"));
            QVERIFY(QMetaObject::invokeMethod(item("emojiTab-clock"), "click"));
            QTRY_COMPARE(item("emojiGrid")->property("count").toInt(), 2);
            QTest::keyClick(window, Qt::Key_Escape);
            QTRY_VERIFY(!item("emojiPicker")->property("visible").toBool());
            QCOMPARE(input->property("text").toString(), "Hi " + smile + sequence + "!");
            input->setProperty("text", "");
        }
        QVERIFY(item("messageList")->property("reuseItems").toBool());
        const auto dark = window->color();
        shell.setDarkMode(false);
        QTRY_VERIFY(window->color() != dark);
        snapshot("thread-light");
        shell.setDarkMode(true);
        QTRY_COMPARE(window->color(), dark);
        shell.setNotificationsEnabled(false);
        QVERIFY(!shell.notificationsEnabled());
        shell.setNotificationsEnabled(true);
        auto navigate = [&](int index) {
            QVERIFY(QMetaObject::invokeMethod(item("home"), "navigate", Q_ARG(QVariant, QVariant(index))));
        };
        const QString name = QStringLiteral("Audio #50% & +.wav");
        QByteArray wav;
        QDataStream stream(&wav, QIODevice::WriteOnly);
        stream.setByteOrder(QDataStream::LittleEndian);
        const quint32 dataSize = 48000 * 2 * 7;
        stream.writeRawData("RIFF", 4);
        stream << quint32(dataSize + 36);
        stream.writeRawData("WAVEfmt ", 8);
        stream << quint32(16) << quint16(1) << quint16(1) << quint32(48000) << quint32(96000)
               << quint16(2) << quint16(16);
        stream.writeRawData("data", 4);
        stream << dataSize;
        wav.append(QByteArray(dataSize, char(0)));
        QFile sample(temp.filePath("library/album/" + name));
        QVERIFY(sample.open(QIODevice::WriteOnly));
        QCOMPARE(sample.write(wav), wav.size());
        sample.close();
        navigate(3);
        QTRY_COMPARE(a.files.rowCount(), 1);
        snapshot("files");
        QCOMPARE(a.explorer.folderTree().size(), 2);
        a.explorer.toggleFolder("/");
        QCOMPARE(a.explorer.folderTree().size(), 1);
        a.explorer.toggleFolder("/");
        QTRY_COMPARE(a.explorer.folderTree().size(), 2);
        a.explorer.openEntry(0);
        QTRY_COMPARE(a.explorer.currentPath(), "/album");
        QTRY_COMPARE(a.files.rowCount(), 1);
        QCOMPARE(a.files.nameOf(0), name);
        const QUrl url = a.files.urlOf(0);
        QVERIFY(!url.isEmpty());
        QNetworkAccessManager http;
        QNetworkRequest request(url);
        auto *head = http.head(request);
        QTRY_VERIFY(head->isFinished());
        QCOMPARE(head->error(), QNetworkReply::NoError);
        QCOMPARE(head->header(QNetworkRequest::ContentLengthHeader).toLongLong(), wav.size());
        QCOMPARE(head->bytesAvailable(), 0);
        request.setRawHeader("Range", "bytes=12-1000000");
        auto *range = http.get(request);
        QTRY_VERIFY(range->isFinished());
        QCOMPARE(range->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 206);
        QCOMPARE(range->readAll(), wav.mid(12));

        QSignalSpy downloads(&a.transfer, &FileTransfer::downloaded);
        QSignalSpy failures(&a.transfer, &FileTransfer::failed);
        const auto discard = a.transfer.downloadUrl(url, "discard.wav", temp.path());
        QVERIFY(!discard.isEmpty());
        a.transfer.cancel(discard);
        const auto cancelled = a.transfer.upload(sample.fileName(), a.chat.activeConversationId(), b.session.userId());
        QVERIFY(!cancelled.isEmpty());
        a.transfer.cancel(cancelled);
        QVERIFY(!a.transfer.downloadUrl(url, name, temp.path()).isEmpty());
        QTRY_COMPARE(downloads.size(), 1);
        QCOMPARE(failures.size(), 0);
        QVERIFY(!QFileInfo::exists(temp.filePath("discard.wav")));
        QVERIFY(QDir(temp.path()).entryList({".qtmeet-*"}, QDir::Files | QDir::Hidden).isEmpty());
        QFile copy(temp.filePath(name));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), wav);
        a.explorer.openEntry(0);
        QTRY_VERIFY(item("PlayerPage"));
        auto *player = qobject_cast<QMediaPlayer *>(item("mediaPlayer"));
        QVERIFY(player);
        QTRY_COMPARE(player->duration(), 7000);
        QTRY_COMPARE(player->playbackState(), QMediaPlayer::PlayingState);
        QTRY_VERIFY(player->isSeekable());
        QVERIFY(QMetaObject::invokeMethod(item("playPause"), "click"));
        QTRY_COMPARE(player->playbackState(), QMediaPlayer::PausedState);
        QTest::qWait(450);
        auto *seek = qobject_cast<QQuickItem *>(item("seekSlider"));
        QVERIFY(seek);
        const QPointF trackCenter = seek->mapToScene(QPointF(seek->width() / 2, seek->height() / 2));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, trackCenter.toPoint());
        QTRY_VERIFY(qAbs(player->position() - 3500) < 150);
        snapshot("player");
        QTest::mouseDClick(window, Qt::LeftButton, {}, QPoint(480,300));
        QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
        QTest::qWait(510);
        QCOMPARE(player->playbackState(), QMediaPlayer::PausedState);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(window->visibility() != QWindow::FullScreen);
        QTest::mouseClick(window, Qt::LeftButton, {}, QPoint(480,300));
        QTRY_COMPARE(player->playbackState(), QMediaPlayer::PlayingState);
        QVERIFY(QMetaObject::invokeMethod(item("closePlayer"), "click"));
        QTRY_VERIFY(a.explorer.mediaUrl().isEmpty());
        QTRY_VERIFY(!item("PlayerPage"));
        QImage photo(420, 220, QImage::Format_RGB32);
        photo.fill(QColor("#3990d5"));
        {
            QPainter p(&photo);
            p.setPen(Qt::white);
            p.setFont(QFont("Segoe UI", 26));
            p.drawText(photo.rect(), Qt::AlignCenter, "Design review");
        }
        QVERIFY(photo.save(temp.filePath("library/photo.png")));
        {
            QPdfWriter pdf(temp.filePath("library/plan.pdf"));
            QPainter p(&pdf);
            p.drawImage(QRect(0, 0, pdf.width(), pdf.height()/3), photo);
        }
        a.explorer.goUp();
        QTRY_COMPARE(a.explorer.currentPath(), "/");
        QTRY_COMPARE(a.files.rowCount(), 3);
        for (int i = 0; i < 3; ++i) {
            if (a.files.isDir(i)) continue;
            a.explorer.selectEntry(i);
            QTRY_VERIFY_WITH_TIMEOUT(!a.explorer.selection().value("loading").toBool(), 8000);
            const auto cover = a.explorer.selection().value("image").toUrl();
            QVERIFY(cover.isLocalFile());
            QVERIFY(!QImage(cover.toLocalFile()).isNull());
            snapshot(a.files.nameOf(i).endsWith(".pdf") ? "pdf" : "photo");
        }
        const auto clip = qEnvironmentVariable("QTMEET_TEST_VIDEO");
        if (!clip.isEmpty()) {
            QVERIFY(QFile::copy(clip, temp.filePath("library/clip.mp4")));
            a.explorer.refresh();
            QTRY_COMPARE(a.files.rowCount(), 4);
            int row = 0;
            while (row < 4 && a.files.nameOf(row) != "clip.mp4") ++row;
            QVERIFY(row < 4);
            a.explorer.selectEntry(row);
            auto *preview = qobject_cast<QMediaPlayer *>(item("previewPlayer"));
            QVERIFY(preview);
            QTRY_VERIFY_WITH_TIMEOUT(preview->hasVideo(), 7000);
            QTRY_VERIFY(preview->position() > 400);
            QVERIFY(preview->videoSink()->videoFrame().isValid());
            snapshot("video-preview");
            a.explorer.openEntry(row);
            QTRY_VERIFY(item("PlayerPage"));
            auto *movie = qobject_cast<QMediaPlayer *>(item("mediaPlayer"));
            QVERIFY(movie);
            QTRY_VERIFY(movie->hasVideo());
            QTRY_VERIFY(movie->position() > 600);
            QVERIFY(movie->videoSink()->videoFrame().isValid());
            snapshot("movie");
            if (qEnvironmentVariableIsSet("QTMEET_TEST_PATTERN")) {
                const auto rendered = window->grabWindow();
                QVERIFY(!rendered.isNull());
                // The synthetic test video contains saturated color bars across the middle.
                int colors = 0;
                for (int x = 100; x < rendered.width() - 100; x += 16)
                    if (rendered.pixelColor(x, rendered.height()/2).saturation() > 190) ++colors;
                QVERIFY(colors > 15);
            }
            QVERIFY(QMetaObject::invokeMethod(item("closePlayer"), "click"));
            QTRY_VERIFY(!item("PlayerPage"));
        }
        navigate(0);
        QString callId;
        connect(&b.network, &NetworkClient::envelopeReceived, &b.network, [&](const proto::Envelope &env) {
            if (env.has_call_invite())
                callId = QString::fromStdString(env.call_invite().call_id());
        });
        a.call.callUser(b.session.userId(), b.session.displayName(), false);
        QTRY_COMPARE(b.call.state(), CallController::State::Incoming);
        QVERIFY(!a.call.cameraEnabled());
        QVERIFY(!callId.isEmpty());
#ifdef QM_HAVE_DATACHANNEL
        TestPeer alice(a.network, callId), bob(b.network, callId);
#endif
        b.call.acceptCall();
        QTRY_COMPARE(a.call.state(), CallController::State::InCall);
        QVERIFY(item("CallView"));
        snapshot("call");
        QVERIFY(item("showQuality"));
        QVERIFY(QMetaObject::invokeMethod(item("showQuality"), "click"));
        snapshot("quality");
        if (qEnvironmentVariable("QT_QUICK_BACKEND") == "software")
            QCOMPARE(a.call.quality().value("renderer").toString(), QString("CPU"));
        QTRY_VERIFY(item("autoQuality"));
        QVERIFY(item("autoQuality")->property("width").toReal() >= 42);
        QVERIFY(a.call.automaticQuality());
        QVERIFY(QMetaObject::invokeMethod(item("autoQuality"), "click"));
        QVERIFY(!a.call.automaticQuality());
        QVERIFY(QMetaObject::invokeMethod(item("autoQuality"), "click"));
        QVERIFY(a.call.automaticQuality());
        QVERIFY(QMetaObject::invokeMethod(item("qualityPanel"), "close"));
        QTRY_VERIFY(item("remoteVideo"));
        b.call.setMicEnabled(false);
        QTRY_VERIFY(!item("remoteVideo")->property("audioOn").toBool());
        b.call.setCameraEnabled(true);
        QTRY_VERIFY(item("remoteVideo")->property("videoOn").toBool());
        b.call.setCameraEnabled(false);
        QTRY_VERIFY(!item("remoteVideo")->property("videoOn").toBool());
        QVERIFY(QMetaObject::invokeMethod(item("toggleChat"), "click"));
        snapshot("call-chat");
#ifdef QM_HAVE_DATACHANNEL
        QTRY_COMPARE_WITH_TIMEOUT(alice.peer.state(), RtcPeer::State::Connected, 10000);
        QTRY_COMPARE_WITH_TIMEOUT(bob.peer.state(), RtcPeer::State::Connected, 10000);
        const auto audio = QByteArray::fromHex("f8fffe");
        const auto video = QByteArray::fromHex("0000000165") + QByteArray(3100, 'a');
        for (int i = 1; i <= 40 && (alice.received.isEmpty() || bob.received.size() < 3); ++i) {
            bob.peer.sendFrame(bob.audio, audio, 960 * i);
            alice.peer.sendFrame(alice.video, video, 3000 * i);
            QTest::qWait(50);
        }
        QVERIFY(!alice.received.isEmpty());
        QVERIFY(bob.received.size() >= 3);
        RtpDepacketizer audioDep(RtpCodec::Opus), videoDep(RtpCodec::H264);
        RtpDepacketizer::Frame data;
        audioDep.push(alice.received.first());
        QVERIFY(audioDep.takeFrame(data));
        QCOMPARE(data.data, audio);
        for (const auto &packet : bob.received) {
            videoDep.push(packet);
            if (videoDep.takeFrame(data))
                break;
        }
        QCOMPARE(data.data, video);

        // Feed a gapped copy of the negotiated RTP stream into a real receiver.
        // Feedback must traverse TLS and the SFU before the sender can adapt.
        CallEngine tx(&a.network, nullptr, TestPeer::localConfig());
        CallEngine rx(&b.network, nullptr, TestPeer::localConfig());
        tx.setCameraEnabled(false);
        tx.setMicEnabled(false);
        tx.setSpeakerEnabled(false);
        rx.setSpeakerEnabled(false);
        tx.setTargetVideoBitrate(2500000);
        QVERIFY(tx.startSession(callId, true, true));
        QVERIFY(rx.startSession(callId, false, false));
        quint64 receiverId = 0;
        connect(&a.network, &NetworkClient::envelopeReceived, &tx, [&](const proto::Envelope &env) {
            if (env.has_rtc_signal() && env.rtc_signal().has_reception()) {
                const auto &signal = env.rtc_signal();
                receiverId = signal.reception().receiver_id();
                tx.applySignal(signal);
            }
        });
        auto *inputPeer = rx.findChild<RtcPeer *>();
        QVERIFY(inputPeer);
        auto partial = bob.received.first();
        partial[1] = char(quint8(partial[1]) & 0x7f);
        for (int i = 0; i < 50; ++i) {
            if (i % 5 == 1)
                continue;
            RtpUtil::rewriteSequence(partial, quint16(i));
            qToBigEndian<quint32>(i * 1800, partial.data() + 4);
            Q_EMIT inputPeer->rtpReceived(42, partial, i * 20000LL);
        }
        QTRY_COMPARE_WITH_TIMEOUT(receiverId, quint64(b.session.userId()), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(tx.targetVideoBitrate() < 2500000, 3500);
        QCOMPARE(tx.bandwidthProfile().height, 480);
        QVERIFY(tx.outgoingQuality().lossPermille >= 100);
        if (!keyframes.isEmpty()) {
            // Send actual H.264 through SRTP, the SFU and the client's decoder.
            QVideoSink display;
            rx.attachRemoteSink(a.session.userId(), &display);
            connect(&bob.peer, &RtcPeer::rtpReceived, inputPeer, &RtcPeer::rtpReceived);
            for (const int h : {tx.bandwidthProfile().height, 720}) {
                QVERIFY(alice.peer.sendFrame(alice.video, keyframes.value(h), 100000 + 90 * h));
                QTRY_COMPARE_WITH_TIMEOUT(display.videoFrame().height(), h, 3500);
            }
        }
        // Keep a clean stream running for long enough to climb back through
        // the resolution boundary. Do not use a slider or reset the session.
        int sequence = 50;
        QTimer clean;
        clean.setTimerType(Qt::PreciseTimer);
        connect(&clean, &QTimer::timeout, inputPeer, [&] {
            for (int i = 0; i < 10; ++i, ++sequence) {
                RtpUtil::rewriteSequence(partial, quint16(sequence));
                qToBigEndian<quint32>(sequence * 1800, partial.data() + 4);
                Q_EMIT inputPeer->rtpReceived(42, partial, sequence * 20000LL);
            }
        });
        clean.start(200);
        QTRY_COMPARE_WITH_TIMEOUT(tx.bandwidthProfile().height, 720, 12500);
        clean.stop();
        QVERIFY(tx.targetVideoBitrate() > 1375000 && tx.targetVideoBitrate() <= 2500000);
        QCOMPARE(tx.outgoingQuality().lossPermille, 0);
        // A slow receiver can downshift a clean network through the same SFU.
        RtpInfo info;
        QVERIFY(RtpUtil::parse(partial, info));
        auto event = EnvelopeFactory::event();
        auto *feedback = event.mutable_rtc_signal();
        feedback->set_session_id(callId.toStdString());
        auto *r = feedback->mutable_reception();
        r->set_received(20);
        r->set_ssrc(info.ssrc);
        r->set_decode_limit_kbps(650);
        b.network.post(event);
        QTRY_COMPARE_WITH_TIMEOUT(tx.bandwidthProfile().height, 360, 3500);
        QVERIFY(tx.receiverLimited());
        QCOMPARE(tx.outgoingQuality().lossPermille, 0);
        tx.setAutomaticQuality(false);
        QCOMPARE(tx.targetVideoBitrate(), 2500000);
        rx.stopSession();
        tx.stopSession();
        alice.peer.close();
        bob.peer.close();
#endif
        a.call.hangup();
        QTRY_COMPARE(b.call.state(), CallController::State::Idle);
        navigate(2);
        snapshot("meetings");
        item("meetingCode")->setProperty("text", "ZZZZ-ZZZZ");
        QVERIFY(QMetaObject::invokeMethod(item("joinMeeting"), "click"));
        QTRY_VERIFY(item("cancelMeetingRetry")->property("visible").toBool());
        snapshot("meeting-retry");
        QVERIFY(QMetaObject::invokeMethod(item("cancelMeetingRetry"), "click"));
        QTRY_VERIFY(!item("cancelMeetingRetry")->property("visible").toBool());
        a.call.createMeeting("Design review", false, false);
        QVERIFY(!a.call.micEnabled());
        QTRY_COMPARE(a.call.state(), CallController::State::InMeeting);
        b.call.joinMeeting(a.call.meetingCode(), true, false);
        QTRY_COMPARE(a.participants.rowCount(), 2);
        QTRY_COMPARE(b.call.state(), CallController::State::InMeeting);
        QTRY_VERIFY(item("MeetingView"));
        snapshot("meeting");
        b.chat.openConversation(b.call.meetingConversationId(), "Design review");
        QSignalSpy incoming(&a.chat, &ChatController::incomingMessage);
        b.chat.sendText("Check the whiteboard");
        QTRY_COMPARE(a.chat.activeUnread(), 1);
        QCOMPARE(incoming.size(), 1);
        QVERIFY(item("chatBadge")->property("visible").toBool());
        snapshot("badge");
        QVERIFY(QMetaObject::invokeMethod(item("toggleChat"), "click"));
        QTRY_COMPARE(a.chat.activeUnread(), 0);
        b.chat.sendText("Second message");
        QTRY_COMPARE(a.messages.rowCount(), 2);
        QCOMPARE(a.chat.activeUnread(), 0);
        QCOMPARE(incoming.size(), 1);
        QVERIFY(QMetaObject::invokeMethod(item("callEmojiToggle"), "click"));
        QTRY_VERIFY(item("emojiSearch") && item("emojiSearch")->property("activeFocus").toBool());
        snapshot("meeting-emoji");
        const auto smile = QStringLiteral("\U0001F600");
        QTRY_VERIFY(item("emoji-" + smile));
        QVERIFY(QMetaObject::invokeMethod(item("emoji-" + smile), "click"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(b.messages.rowCount(), 3);
        QCOMPARE(b.messages.index(2).data(ChatModel::TextRole).toString(), smile);
        snapshot("meeting-sent");
        const auto mid = b.messages.index(2).data(ChatModel::MessageIdRole).toLongLong();
        b.chat.pinMessage(mid, true);
        QTRY_VERIFY(a.messages.index(2).data(ChatModel::PinnedRole).toBool());
        b.chat.sendText("Thanks", mid);
        QTRY_COMPARE(a.messages.rowCount(), 4);
        QTRY_COMPARE(a.messages.index(3).data(ChatModel::ReplyPreviewRole).toString(), smile);
        QTRY_VERIFY(b.messages.index(3).data(ChatModel::SeenRole).toBool());
        a.chat.deleteMessage(mid);
        QTRY_VERIFY(b.messages.index(2).data(ChatModel::DeletedRole).toBool());
        QVERIFY(b.messages.index(3).data(ChatModel::ReplyPreviewRole).toString().isEmpty());
        b.chat.openConversation(b.call.meetingConversationId(), "Design review");
        QTRY_COMPARE(b.messages.rowCount(), 4);
        QVERIFY(b.messages.index(2).data(ChatModel::DeletedRole).toBool());
        QVERIFY(b.messages.index(3).data(ChatModel::SeenRole).toBool());
        b.chat.openConversationWith(a.session.userId(), a.session.displayName());
        QTRY_COMPARE(b.messages.rowCount(), 3);
        b.call.leaveMeeting();
        QTRY_COMPARE(a.participants.rowCount(), 1);
        a.call.leaveMeeting();
        const auto file = temp.filePath("notes.txt");
        QFile notes(file);
        QVERIFY(notes.open(QIODevice::WriteOnly));
        notes.write("test contents");
        notes.close();
        a.chat.openConversationWith(b.session.userId(), b.session.displayName());
        QTRY_COMPARE(a.messages.rowCount(), 3);
        a.chat.sendFile(QUrl::fromLocalFile(file));
        a.chat.openConversationWith(0, {});
        QTRY_COMPARE(b.messages.rowCount(), 4);
        QCOMPARE(a.messages.rowCount(), 0);
        const auto fileId = b.messages.index(3).data(ChatModel::FileIdRole).toString();
        QVERIFY(!fileId.isEmpty());
        QSignalSpy saved(&b.transfer, &FileTransfer::downloaded);
        b.transfer.download(fileId, "notes.txt", temp.path());
        QTRY_COMPARE(saved.size(), 1);
        QVERIFY(QFileInfo::exists(temp.filePath("notes (1).txt")));
        QCOMPARE(b.transfers.index(0).data(TransferModel::TotalRole).toInt(), 13);
        navigate(0);
        a.chat.openConversationWith(b.session.userId(), b.session.displayName());
        QTRY_COMPARE(a.messages.rowCount(), 4);
        a.chat.sendText("Notes at https://example.org/design.");
        QTRY_COMPARE(a.chat.shared("link", 20).size(), 1);
        QCOMPARE(a.chat.shared("link", 20).first().toMap().value("value").toString(), "https://example.org/design");
        if (QGuiApplication::platformName() == "offscreen") {
            auto *composer = qobject_cast<QQuickItem *>(item("composer"));
            QVERIFY(composer);
            composer->forceActiveFocus();
            QGuiApplication::clipboard()->setImage(photo);
            const auto staged = a.chat.pasteImage();
            QVERIFY(staged.isLocalFile());
            a.chat.discardDraft(staged);
            QVERIFY(!QFileInfo::exists(staged.toLocalFile()));
            QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
            snapshot("paste");
            QTest::keyClick(window, Qt::Key_Return);
            QTRY_COMPARE(b.messages.rowCount(), 6);
            const auto imageId = b.messages.index(5).data(ChatModel::FileIdRole).toString();
            QVERIFY(!imageId.isEmpty());
            QTRY_COMPARE(a.chat.shared("image", 50).size(), 1);
            QTRY_VERIFY_WITH_TIMEOUT(a.chat.preview(imageId).isLocalFile(), 6000);
            QTRY_VERIFY_WITH_TIMEOUT(b.chat.preview(imageId).isLocalFile(), 6000);
            QCOMPARE(QImage(b.chat.preview(imageId).toLocalFile()).size(), photo.size());
            snapshot("images");
        }
        if (!clip.isEmpty()) {
            a.chat.sendFile(QUrl::fromLocalFile(clip));
            QTRY_COMPARE(b.chat.shared("video", 20).size(), 1);
            const auto video = b.chat.shared("video", 20).first().toMap();
            const auto videoId = video.value("value").toString();
            QVERIFY(!videoId.isEmpty());
            Client other(port);
            other.session.registerUser("test3", "Other", "test");
            QTRY_VERIFY(other.session.loggedIn());
            auto *denied = http.get(QNetworkRequest(other.chat.attachmentUrl(videoId)));
            QTRY_VERIFY(denied->isFinished());
            QCOMPARE(denied->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 404);
            other.session.logout();
        }
        navigate(5);
        snapshot("transfers");
        navigate(4);
        snapshot("channels");
        const auto river = b.session.userId();
        b.session.logout();
        QTRY_COMPARE(a.users.presenceOf(river), proto::PRESENCE_OFFLINE);
        a.call.callUser(river, "River Chen", false);
        QTRY_COMPARE(a.call.state(), CallController::State::Idle);
        a.session.logout();
        QCOMPARE(a.transfers.rowCount(), 0);
        QTRY_VERIFY(item("login"));
        item("username")->setProperty("text", "jules");
        item("password")->setProperty("text", "test");
        if (a.session.canRemember()) {
            QVERIFY(QMetaObject::invokeMethod(item("autoLogin"), "click"));
            QVERIFY(item("rememberLogin")->property("checked").toBool());
        }
        QVERIFY(QMetaObject::invokeMethod(item("submit"), "click"));
        QTRY_VERIFY(a.session.loggedIn());
        if (a.session.canRemember()) {
            QTRY_VERIFY(a.session.autoLogin());
            a.session.logout();
            QTRY_VERIFY(item("login"));
            QCOMPARE(item("username")->property("text").toString(), "jules");
            QVERIFY(item("password")->property("text").toString().isEmpty());
            QVERIFY(item("login")->property("useSaved").toBool());
            snapshot("saved-login");
            QVERIFY(QMetaObject::invokeMethod(item("submit"), "click"));
            QTRY_VERIFY(a.session.loggedIn());
        }
        QCOMPARE(a.chats.rowCount(), 1);
        QCOMPARE(a.chats.index(0).data(ConversationModel::TitleRole).toString(), QString("River Chen"));
        server.kill();
        QVERIFY(server.waitForFinished());
        QTRY_VERIFY(!a.session.loggedIn());
        QTRY_VERIFY(item("login"));
        if (a.session.canRemember()) {
            QVERIFY(a.session.retrySeconds() > 0);
            server.start();
            QVERIFY(server.waitForStarted());
            QTRY_VERIFY_WITH_TIMEOUT(a.session.loggedIn(), 12000);
            QCOMPARE(a.session.retrySeconds(), 0);
            QCOMPARE(a.session.displayName(), "Jules Patel");
            a.session.logout();
            QTRY_VERIFY(item("login"));
            QVERIFY(QMetaObject::invokeMethod(item("rememberLogin"), "click"));
            QCOMPARE(a.session.retrySeconds(), 0);
            QVERIFY(!a.session.autoLogin());
            QVERIFY(a.session.savedUsername().isEmpty());
        }
        QCOMPARE(warnings.count(), 0);
    }

    void cleanupTestCase() {
        if (server.state() != QProcess::NotRunning) {
            server.kill();
            server.waitForFinished();
        }
    }
};

QTEST_MAIN(ClientTests)
#include "tst_client.moc"
