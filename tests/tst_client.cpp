#include "core/EmojiProvider.h"
#include <QtTest>
#include "WindowChecks.h"
#include <QApplication>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QPainter>
#include <QScreen>
#include <QWidget>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif
#include "core/DesktopShare.h"
#include <QQuickStyle>
#include <QQuickWindow>
#include <QWindowCapture>
#include <QIcon>
#include <QQuickItem>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QTcpServer>
#include <QUdpSocket>
#include <QJsonDocument>
#include "rtc/RtpPacketizer.h"
#include <QProcess>
#include <QTemporaryDir>
#include <QClipboard>
#include <QPdfWriter>
#include <QPainter>
#include "core/LocalStore.h"
#include <QMediaPlayer>
#include "core/VoiceWriter.h"
#include <QMediaDevices>
#include <QAudioDevice>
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
    std::unique_ptr<CallEngine> media;
    CallController call{&network, &session, media.get(), &participants};
    ExplorerController explorer{&network, &session, &transfer, &files};

    explicit Client(int port, bool withMedia = false)
        : media(withMedia ? std::make_unique<CallEngine>(&network,nullptr,RtcConfig{}) : nullptr) {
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
    QString inputUrl;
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
        if (qEnvironmentVariableIsSet("QTMEET_TEST_CHANNELS")) {
            QUdpSocket socket;
            QVERIFY(socket.bind(QHostAddress::LocalHost,0));
            inputUrl = QString("udp://127.0.0.1:%1").arg(socket.localPort());
            settings.setValue("transportMode",1);
            QVERIFY(QDir().mkpath(temp.filePath("db")));
            const auto track = [&](int stream) {
                QVariantMap options{{"qt_stream",QString::number(65536+stream)},{"reuse","1"}};
                if (stream == 257)
                    options["qt_audio"] = R"([{"index":65793,"label":"First"},{"index":65795,"label":"Second"}])";
                return QVariantMap{{"kind","url"},{"location",inputUrl},{"format","mpegts"},{"options",options}};
            };
            QVariantMap row{{"name","Preview test"},{"id","program-a"},{"video",track(258)},{"audio",track(257)}};
            QFile store(temp.filePath("db/channels.json"));
            QVERIFY(store.open(QIODevice::WriteOnly));
            QVERIFY(store.write(QJsonDocument::fromVariant(QVariantList{row}).toJson()) > 0);
        }
        settings.setValue("multicastVideo",qEnvironmentVariableIsSet("QTMEET_TEST_MULTICAST"));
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

    void channelAudioSwitch() {
#ifdef QM_HAVE_DATACHANNEL
        if (inputUrl.isEmpty()) QSKIP("Set QTMEET_TEST_CHANNELS with QTMEET_TEST_TS for UDP playback");
        QProcess stream;
        stream.start(qEnvironmentVariable("QTMEET_FFMPEG","ffmpeg"),
             {"-loglevel","error","-re","-stream_loop","-1","-i",qEnvironmentVariable("QTMEET_TEST_TS"),
              "-map","0","-c","copy","-f","mpegts",inputUrl});
        QVERIFY(stream.waitForStarted());
        Client viewer(port,true);
        viewer.session.registerUser("programviewer","programviewer","test");
        QTRY_VERIFY(viewer.session.loggedIn());
        viewer.call.refreshChannels();
        QTRY_COMPARE(viewer.call.channels().size(),1);
        viewer.call.joinChannel("program-a");
        QTRY_COMPARE(viewer.call.state(),CallController::State::Watching);
        viewer.call.setSpeakerEnabled(false);
        QCOMPARE(viewer.call.property("channelAudioChoices").toStringList(),QStringList({"First","Second"}));
        QVideoSink output;
        const auto uid = viewer.participants.index(0).data(ParticipantModel::UserIdRole).toLongLong();
        viewer.call.attachVideoSink(uid,&output);
        auto *peer = viewer.media->findChild<RtcPeer *>();
        QVERIFY(peer);
        int audio = 0;
        connect(peer,&RtcPeer::rtpReceived,&output,[&](int,const QByteArray &packet) {
            RtpInfo info;
            if (RtpUtil::parse(packet,info) && !info.isRtcp && info.payloadType == RtpPacketizer::OpusPayloadType)
                ++audio;
        });
        QTRY_VERIFY_WITH_TIMEOUT(output.videoFrame().isValid(),15000);
        QTRY_VERIFY(audio > 10);
        for (int track : {1,0}) {
            viewer.call.selectChannelAudio(track);
            QCOMPARE(viewer.call.property("channelAudioIndex").toInt(),track);
            QSignalSpy received(&output,&QVideoSink::videoFrameChanged);
            QTest::qWait(300);
            audio = 0;
            QTRY_VERIFY_WITH_TIMEOUT(audio > 20 && received.size() >= 3,5500);
        }
        viewer.call.leaveChannel();
        stream.write("q");
        QVERIFY(stream.waitForFinished(4000));
#else
        QSKIP("Requires libdatachannel");
#endif
    }

    void multicastMeeting() {
#if defined(QM_HAVE_GROUP_SRTP) && defined(QM_HAVE_DATACHANNEL)
        if (!qEnvironmentVariableIsSet("QTMEET_TEST_MULTICAST"))
            QSKIP("Set QTMEET_TEST_MULTICAST to exercise local IPv4 group delivery");
        Client a(port,true), b(port,true), c(port,true);
        int seq = 0;
        for (auto *p : {&a,&b,&c}) {
            const auto name = "lanuser" + QString::number(++seq);
            p->session.registerUser(name,name,"test");
            QTRY_VERIFY(p->session.loggedIn());
            QCOMPARE(p->session.transportMode(),1);
            p->call.setSpeakerEnabled(false);
        }
        a.call.createMeeting("Group delivery",false,false);
        QTRY_COMPARE(a.call.state(),CallController::State::InMeeting);
        for (auto *p : {&b,&c}) {
            p->call.joinMeeting(a.call.meetingCode(),false,false);
            QTRY_COMPARE(p->call.state(),CallController::State::InMeeting);
        }
        QTRY_COMPARE(a.participants.rowCount(),3);
        QVideoSink first, second;
        b.call.attachVideoSink(a.session.userId(),&first);
        c.call.attachVideoSink(a.session.userId(),&second);
        auto *capture = a.media->findChild<CaptureSource *>();
        QVERIFY(capture && !capture->isVideoEnabled());
        SourceSpec synthetic;
        synthetic.kind = SourceKind::Camera;
        synthetic.format = "test";
        a.media->setCamera(synthetic); // no device location, drive frames from the test
        a.call.setCameraEnabled(true);
        auto frame = makeFrame();
        frame->width = 640; frame->height = 360; frame->format = AV_PIX_FMT_BGRA;
        QVERIFY(av_frame_get_buffer(frame.get(),32) >= 0);
        memset(frame->data[0],210,frame->linesize[0]*frame->height);
        QTimer tick;
        connect(&tick,&QTimer::timeout,&tick,[&] { capture->videoFrame(frame); });
        tick.start(50);
        QTRY_VERIFY_WITH_TIMEOUT(b.media->receivingMulticast() && c.media->receivingMulticast(),8500);
        QVERIFY(!a.media->receivingMulticast());
        QSignalSpy received(&first,&QVideoSink::videoFrameChanged);
        QTRY_VERIFY_WITH_TIMEOUT(received.size() >= 3 && second.videoFrame().isValid(),5500);
        c.call.leaveMeeting();
        QTRY_COMPARE(a.participants.rowCount(),2);
        QTRY_VERIFY(!b.media->receivingMulticast());
        received.clear();
        QTRY_VERIFY(received.size() >= 3);
        tick.stop();
        b.call.leaveMeeting();
        a.call.leaveMeeting();
#else
        QSKIP("Requires libSRTP and libdatachannel");
#endif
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
        QCOMPARE(buffer.takeNackList(), QList<quint16>{65535});
        QVERIFY(buffer.takeNackList().isEmpty());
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
        dep.push(packet(13, "65bb", true));
        QVERIFY(!dep.takeFrame(frame));
        auto nextFrame = packet(14, "65bb", true);
        nextFrame[7] = 2;
        dep.push(nextFrame);
        QVERIFY(dep.takeFrame(frame));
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

    void meetingPreview() {
        const auto sample=qEnvironmentVariable("QTMEET_TEST_VIDEO");
        if (!QFileInfo::exists(sample)) QSKIP("Set QTMEET_TEST_VIDEO to a local test video");
        SourceSpec source;
        source.location=sample;
        QVideoSink sink;
        CaptureSource preview;
        preview.setPreviewSink(&sink);
        preview.setAudioEnabled(false);
        QVERIFY(preview.open(source,{}));
        preview.start();
        QTRY_VERIFY_WITH_TIMEOUT(sink.videoFrame().isValid(),5000);
        preview.stop();
        QVERIFY(!preview.isRunning());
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
        const int level=CallEngine::audioMeter(input.get());
        QVERIFY(level>0 && level<=12);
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
        std::fill_n(samples,2048,0);
        QCOMPARE(CallEngine::audioMeter(input.get()),0);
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

    void desktopSelection() {
        const QRect desktop(-1920,-120,4480,1560);
        const auto area = DesktopShare::selectionRect({180,300},{-320,42},desktop);
        QCOMPARE(area,QRect(-320,42,501,259));
        QCOMPARE(DesktopShare::selectionRect({-2222,-200},{-1701,119},desktop),QRect(-1920,-120,220,240));
        QVERIFY(DesktopShare::selectionRect({0,0},{2,2},desktop).isEmpty());
        SourceSpec base;
        base.kind = SourceKind::Screen;
        base.location = "desktop";
        base.format = "gdigrab";
        const auto partial = DesktopShare::boundedSource(base,area,desktop);
        QCOMPARE(partial.options["video_size"],"501x259");
        QCOMPARE(partial.options["offset_x"],"-320");
        QCOMPARE(partial.options["offset_y"],"42");
        const auto all = DesktopShare::boundedSource(base,desktop,desktop);
        QCOMPARE(all.options["offset_x"],"-1920");
        QCOMPARE(all.options["offset_y"],"-120");
        QCOMPARE(all.options["video_size"],"4480x1560");
        QVERIFY(DesktopShare::boundedSource(base,QRect(-1950,0,180,100),desktop).location.isEmpty());
        base.format = "ddagrab";
        QVERIFY(DesktopShare::boundedSource(base,area,desktop).location.isEmpty());
        DesktopShare picker;
        QVERIFY(!picker.displays().isEmpty());
        QVERIFY(picker.source("area",0).location.isEmpty());
        QVERIFY(picker.source("display",99).location.isEmpty());
        QVERIFY(picker.source("other",0).location.isEmpty());
#ifdef Q_OS_WIN
        QRect combined;
        const auto screens = picker.displays();
        for (int i = 0; i < screens.size(); ++i) {
            const auto one = picker.source("display",i);
            const auto panel = screens[i].toMap()["rect"].toRect();
            QCOMPARE(one.options["video_size"],QString("%1x%2").arg(panel.width()).arg(panel.height()));
            QCOMPARE(one.options["offset_x"].toInt(),panel.x());
            QCOMPARE(one.options["offset_y"].toInt(),panel.y());
            combined = combined.united(panel);
        }
        const auto full = picker.source("all",-1);
        QCOMPARE(full.options["video_size"],QString("%1x%2").arg(combined.width()).arg(combined.height()));
        QCOMPARE(full.options["offset_x"].toInt(),combined.x());
        QCOMPARE(full.options["offset_y"].toInt(),combined.y());
#endif
        if (QGuiApplication::platformName() != "offscreen") return;
        auto layer = [](const QString &name) -> QWidget * {
            for (auto *w : QApplication::topLevelWidgets())
                if (w->isVisible() && w->objectName() == name) return w;
            return nullptr;
        };
        picker.beginSelection();
        QVERIFY(picker.selecting());
        auto *overlay = layer("areaSelector");
        QVERIFY(overlay);
        QTest::keyClick(overlay,Qt::Key_Escape);
        QVERIFY(!picker.selecting());
        QVERIFY(picker.area().isEmpty());
        picker.beginSelection();
        overlay = layer("areaSelector");
        QVERIFY(overlay);
        QTest::mousePress(overlay,Qt::LeftButton,{},QPoint(301,191));
        QTest::mouseMove(overlay,QPoint(60,53));
        QTest::mouseRelease(overlay,Qt::LeftButton,{},QPoint(60,53));
        QVERIFY(!picker.selecting());
        QCOMPARE(picker.area(),QRect(60,53,242,139));
        QVERIFY(!layer("areaSelector"));
        const auto crop = picker.source("area",-1);
        QCOMPARE(crop.options["video_size"],"242x139");
        picker.started(true);
        auto *frame = layer("sharingBorder");
        QVERIFY(frame);
        QVERIFY(frame->windowFlags() & Qt::WindowTransparentForInput);
        QVERIFY(frame->testAttribute(Qt::WA_TransparentForMouseEvents));
        const auto paint = frame->grab().toImage();
        QVERIFY(paint.pixelColor(59,100).green() > 150);
        QCOMPARE(paint.pixelColor(120,100).alpha(),0);
        picker.stop();
        QVERIFY(!layer("sharingBorder"));
        QVERIFY(picker.area().isEmpty());
    }

    void sharingPriorities() {
        using Mode = BandwidthProfile::ScreenMode;
        for (int kbps : {200, 400, 800, 1200, 1800, 2500, 4000}) {
            const auto detail = BandwidthProfile::fromVideoBitrateKbps(kbps,true,Mode::Quality);
            const auto balanced = BandwidthProfile::fromVideoBitrateKbps(kbps,true);
            const auto responsive = BandwidthProfile::fromVideoBitrateKbps(kbps,true,Mode::Responsive);
            QCOMPARE(detail.videoBitrate, kbps*1000);
            QCOMPARE(responsive.videoBitrate, kbps*1000);
            QVERIFY(detail.height >= balanced.height && balanced.height >= responsive.height);
            QVERIFY(detail.fps < balanced.fps && balanced.fps < responsive.fps);
        }
        CallEngine engine(nullptr,nullptr,{});
        engine.setCameraEnabled(false);
        engine.setMicEnabled(false);
        QVERIFY(engine.startSession("invalid-window",true,false));
        QSignalSpy failed(&engine,&CallEngine::errorOccurred);
        engine.shareWindow({});
        QVERIFY(!engine.isScreenSharing());
        QCOMPARE(failed.size(),1);
        auto *capture = engine.findChild<CaptureSource *>();
        QVERIFY(capture && !capture->isVideoEnabled());
        engine.stopSession();
    }

#if QT_VERSION >= QT_VERSION_CHECK(6,10,0)
    void nativeAreaShare() {
#ifdef Q_OS_WIN
        if (!qEnvironmentVariableIsSet("QTMEET_TEST_WINDOW")) QSKIP("Requires a Windows desktop");
        QQuickWindow source;
        source.setFlags(Qt::Window | Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint);
        source.setTitle("QtMeet area capture test");
        source.resize(380,240);
        source.setColor(Qt::green);
        source.show();
        QVERIFY(QTest::qWaitForWindowExposed(&source));
        DesktopShare desktop;
        QVERIFY(!desktop.displays().isEmpty());
        const HWND handle = reinterpret_cast<HWND>(source.winId());
        RECT client{};
        POINT origin{};
        QVERIFY(GetClientRect(handle,&client));
        QVERIFY(ClientToScreen(handle,&origin));
        QVERIFY(client.right > 240 && client.bottom > 165);
        const QRect rect(origin.x+40,origin.y+40,180,96);
        auto spec = DesktopShare::boundedSource(desktop.source("all",-1),rect,desktop.bounds());
        spec.displayName = "Synthetic area";
        QVERIFY(!spec.location.isEmpty());
        CallEngine engine(nullptr,nullptr,{});
        engine.setCameraEnabled(false);
        engine.setMicEnabled(false);
        engine.setSpeakerEnabled(false);
        QVERIFY(engine.startSession("area-test",true,false));
        QVideoSink sink;
        engine.setLocalPreview(&sink);
        engine.setCamera(spec);
        QVERIFY(engine.isScreenSharing());
        QTRY_COMPARE_WITH_TIMEOUT(sink.videoFrame().size(),rect.size(),6000);
        QTRY_VERIFY(sink.videoFrame().toImage().pixelColor(90,48).green() > 200);
        engine.setScreenMode(BandwidthProfile::ScreenMode::Responsive);
        source.setColor(Qt::red);
        QTRY_VERIFY_WITH_TIMEOUT(sink.videoFrame().toImage().pixelColor(90,48).red() > 200,6000);
        QCOMPARE(sink.videoFrame().size(),rect.size());
        auto *capture = engine.findChild<CaptureSource *>();
        QVERIFY(capture);
        QCOMPARE(capture->videoSpec().options["offset_x"].toInt(),rect.x());
        QCOMPARE(capture->videoSpec().options["offset_y"].toInt(),rect.y());
        engine.setScreenSharing(false);
        QVERIFY(!engine.isScreenSharing());
        QVERIFY(!capture->isVideoEnabled());
        QVERIFY(!sink.videoFrame().isValid());
        engine.stopSession();
#else
        QSKIP("Requires Windows");
#endif
    }

    void nativeWindowShare() {
        if (!qEnvironmentVariableIsSet("QTMEET_TEST_WINDOW"))
            QSKIP("Set QTMEET_TEST_WINDOW on a desktop to capture only the synthetic window");
        QQuickWindow source;
        source.setTitle("QtMeet - synthetic capture test");
        source.resize(380,240);
        source.setColor(Qt::green);
        source.show();
        QVERIFY(QTest::qWaitForWindowExposed(&source));
        const QCapturableWindow selected(&source);
        QVERIFY(selected.isValid());
        QTRY_VERIFY(QWindowCapture::capturableWindows().contains(selected));
        {
            qmlRegisterType<SoftwareVideo>("QtMeet",1,0,"SoftwareVideo");
            QQmlEngine qml;
            QQmlComponent preview(&qml,QUrl("qrc:/qml/components/WindowSharePreview.qml"));
            QVERIFY2(preview.isReady(),qPrintable(preview.errorString()));
            std::unique_ptr<QObject> local(preview.createWithInitialProperties({
                {"targetWindow",QVariant::fromValue(selected)}}));
            QVERIFY2(local,qPrintable(preview.errorString()));
            QTRY_VERIFY(local->property("ready").toBool());
            QVERIFY(QMetaObject::invokeMethod(local.get(),"stopPreview"));
            QTRY_VERIFY(!local->property("ready").toBool());
        }
        CallEngine engine(nullptr,nullptr,{});
        engine.setCameraEnabled(false);
        engine.setMicEnabled(false);
        engine.setSpeakerEnabled(false);
        engine.setTargetVideoBitrate(2500000);
        engine.setAutomaticQuality(false);
        QVERIFY(engine.startSession("synthetic-window",true,false));
        auto *capture = engine.findChild<CaptureSource *>();
        QVERIFY(capture);
        QVideoSink preview;
        engine.setLocalPreview(&preview);
        engine.shareWindow(selected);
        QVERIFY(engine.isScreenSharing());
        QTRY_VERIFY_WITH_TIMEOUT(preview.videoFrame().isValid(),6500);
        auto center = [&] {
            const QImage img = preview.videoFrame().toImage();
            return img.pixelColor(img.width()/2,img.height()/2);
        };
        QTRY_VERIFY(center().green() > 180 && center().red() < 50);
        engine.setScreenMode(BandwidthProfile::ScreenMode::Quality);
        QCOMPARE(engine.bandwidthProfile().height,1080);
        source.setColor(Qt::red);
        QTRY_VERIFY(center().red() > 180 && center().green() < 50);
        engine.setScreenMode(BandwidthProfile::ScreenMode::Responsive);
        QCOMPARE(engine.bandwidthProfile().fps,24);
        QVERIFY(capture->capturingWindow());
        source.close();
        source.destroy();
        QTRY_VERIFY_WITH_TIMEOUT(!engine.isScreenSharing(),6500);
        QVERIFY(!capture->capturingWindow() && !capture->isVideoEnabled());
        QVERIFY(!preview.videoFrame().isValid());
        engine.stopSession();
    }
#endif

    void desktopEncoding() {
        const auto profile = BandwidthProfile::fromVideoBitrateKbps(1100, true);
        QCOMPARE(profile.height, 720);
        QCOMPARE(BandwidthProfile::fromVideoBitrateKbps(2400, true).height, 1080);
        if (!avcodec_find_encoder(AV_CODEC_ID_H264)) QSKIP("Requires H.264");
        VideoSender sender;
        QVERIFY(sender.configure(profile));
        QSignalSpy sent(&sender, &VideoSender::encoded);
        auto screen = makeFrame();
        screen->width = 1280;
        screen->height = 720;
        screen->format = AV_PIX_FMT_BGRA;
        QVERIFY(av_frame_get_buffer(screen.get(), 32) >= 0);
        memset(screen->data[0], 255, screen->linesize[0] * screen->height);
        for (int i = 0; i < 15 && sent.isEmpty(); ++i) {
            sender.submit(screen, true);
            QTest::qWait(135);
        }
        QVERIFY(!sent.isEmpty());
        sent.clear();
        sender.submit(screen, true);
        QTest::qWait(160);
        QVERIFY(sent.isEmpty());
        auto changed = cloneFrame(screen.get());
        QVERIFY(av_frame_make_writable(changed.get()) >= 0);
        changed->data[0][changed->linesize[0] * 329 + 1036] = 0;
        sender.submit(changed, true);
        QTRY_VERIFY_WITH_TIMEOUT(!sent.isEmpty(), 800);
        sent.clear();
        QTest::qWait(140);
        sender.requestKeyFrame();
        sender.submit(changed, true);
        QTRY_VERIFY_WITH_TIMEOUT(!sent.isEmpty(), 800);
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

    void personalChats() {
        Client a(port), b(port);
        a.session.registerUser("piper","Piper West","test");
        b.session.registerUser("miriam","Miriam Kim","test");
        QTRY_VERIFY(a.session.loggedIn() && b.session.loggedIn());
        const auto peer=b.session.userId();
        a.chat.openConversationWith(peer,"Miriam Kim");
        b.chat.openConversationWith(a.session.userId(),"Piper West");
        QTRY_VERIFY(a.chat.activeConversationId());
        const auto id=a.chat.activeConversationId();
        a.chat.sendText("Private");
        QTRY_COMPARE(b.messages.rowCount(),1);
        QVERIFY(a.chat.saveContact(peer,{{"name","Mimi"},{"address","Office"},{"note","Travel"}}));
        QCOMPARE(a.chat.activePeerName(),"Mimi");
        QCOMPARE(a.chat.matchingChats("mimi",false).size(),1);
        QSignalSpy found(&a.chat,&ChatController::matchesReady);
        a.chat.searchMessages("private",0,false);
        QTRY_COMPARE(found.count(),1);
        auto hits=found.takeFirst().first().toList();
        QCOMPARE(hits.size(),1);
        QCOMPARE(hits.first().toMap()["title"].toString(),"Mimi");
        QCOMPARE(hits.first().toMap()["chat"].toLongLong(),id);
        a.chat.searchMessages("",id,true);
        QTRY_COMPARE(found.count(),1);
        QCOMPARE(found.takeFirst().first().toList().size(),1);
        a.chat.movePin(id,0);
        QTRY_COMPARE(a.chat.pins().size(),1);
        QSignalSpy reminders(&a.chat,&ChatController::incomingMessage);
        const auto date=QDate::currentDate().toString("MM-dd");
        b.chat.personal("BIRTHDAY",0,false,date);
        QTRY_COMPARE(b.chat.birthday(),date);
        a.chat.personal("LIST");
        QTRY_COMPARE(reminders.count(),1);
        a.chat.personal("LIST");
        a.chat.personal("BLOCK",peer);
        QTRY_VERIFY(!a.chat.canSend());
        QCOMPARE(reminders.count(),1);
        QSignalSpy errors(&b.chat,&ChatController::errorOccurred);
        b.chat.sendText("Rejected");
        QTRY_VERIFY(errors.count()>0);
        QCOMPARE(b.messages.rowCount(),1);
        a.chat.personal("UNBLOCK",peer);
        QTRY_VERIFY(a.chat.canSend());
        a.chat.personal("CLEAR",peer);
        QTRY_COMPARE(a.messages.rowCount(),0);
        QCOMPARE(b.messages.rowCount(),1);
        a.chat.searchMessages("Private",0,false);
        QTRY_COMPARE(found.count(),1);
        QCOMPARE(found.first().last().toString(),QString{});
        QVERIFY(found.takeFirst().first().toList().isEmpty());
        b.chat.sendText("New");
        QTRY_COMPARE(a.messages.rowCount(),1);
        a.chat.personal("DELETE_CHAT",peer,true);
        QTRY_VERIFY(!a.chat.canRead() && !b.chat.canRead());
        QVERIFY(a.chat.pins().isEmpty());
        if (QMediaDevices::defaultAudioInput().isNull()) {
            a.chat.openConversationWith(peer,"Miriam Kim");
            QSignalSpy missing(&a.chat,&ChatController::errorOccurred);
            a.chat.startVoice();
            QVERIFY(!a.chat.recording() && !missing.isEmpty());
        }
    }

    void offlineEmoji() {
        QVERIFY(QFile::exists(":/emoji/google32.png"));
        QFile catalogue(":/qml/components/EmojiData.js");
        QVERIFY(catalogue.open(QIODevice::ReadOnly));
        const auto bytes=catalogue.readAll();
        QVERIFY(bytes.count("\n")>3700);
        QVERIFY(!bytes.contains("https://") && !bytes.contains("http://"));
        EmojiProvider provider;
        QCOMPARE(provider.requestImage("0-0",nullptr,{}).size(),QSize(32,32));
        ChatModel model;
        model.setContext(1,5);
        proto::ChatEvt msg;
        msg.set_message_id(1);
        msg.set_conversation_id(1);
        for (int i=1;i<=4;++i) {
            (*msg.mutable_reactions())[i]="👍";
            (*msg.mutable_reaction_names())[i]="Reactor"+std::to_string(i);
        }
        model.appendOrConfirm(msg);
        const auto group=model.index(0).data(ChatModel::ReactionsRole).toList().first().toMap();
        QCOMPARE(group["count"].toInt(),4);
        QCOMPARE(group["users"].toList().last().toMap()["name"].toString(),"Reactor4");
    }

    void chatSpaces() {
        Client a(port), b(port), c(port);
        a.session.registerUser("moderator", "Morgan Lee", "test");
        b.session.registerUser("reader", "Sage Jones", "test");
        c.session.registerUser("guest", "Sam Fox", "test");
        QTRY_VERIFY(a.session.loggedIn() && b.session.loggedIn() && c.session.loggedIn());
        const auto reader = b.session.userId();
        auto row = [](Client &client, qint64 id) -> QVariantMap {
            for (const auto &entry : client.chat.spaces())
                if (entry.toMap().value("id").toLongLong() == id) return entry.toMap();
            return {};
        };
        QSignalSpy created(&a.chat, &ChatController::spaceCreated);
        QSignalSpy errors(&a.chat, &ChatController::spaceError);
        a.chat.spaceAction("CREATE",0,0,"Newsroom",true);
        QTRY_COMPARE(created.size(),1);
        const auto id = created.takeFirst().first().toLongLong();
        QVERIFY(row(a,id)["mine"].toBool());
        QImage avatar(240,180,QImage::Format_RGB32);
        avatar.fill(QColor("#00a9a4"));
        const auto path = temp.filePath("channel.png");
        QVERIFY(avatar.save(path));
        a.chat.spacePhoto(id,QUrl::fromLocalFile(path));
        QTRY_VERIFY(row(b,id)["picture"].toString().startsWith("data:image/png;base64,"));
        auto change = EnvelopeFactory::request();
        change.mutable_space_request()->set_id(id);
        change.mutable_space_request()->set_action(proto::SpaceRequest::PHOTO);
        auto forbidden = b.network.request(change);
        QTRY_VERIFY(forbidden.isFinished());
        QCOMPARE(forbidden.result().error().code(),proto::ERR_FORBIDDEN);
        a.chat.openConversation(id,"Newsroom");
        a.chat.sendText("Launch at 9");
        QTRY_COMPARE(a.messages.rowCount(),1);
        QTRY_VERIFY(!a.messages.index(0).data(ChatModel::PendingRole).toBool());
        QTRY_VERIFY(row(b,id)["channel"].toBool());
        b.chat.spaceAction("APPLY",id);
        QTRY_VERIFY(row(b,id)["pending"].toBool());
        QVERIFY(!row(b,id)["member"].toBool());
        QVERIFY(row(b,id)["preview"].toString().isEmpty());
        QTRY_COMPARE(b.chats.rowCount(),1); // Admin news
        b.chat.openConversation(id,"Newsroom");
        QVERIFY(!b.chat.canRead());
        auto history = EnvelopeFactory::request();
        history.mutable_chat_history_req()->set_conversation_id(id);
        auto denied = b.network.request(history);
        QTRY_VERIFY(denied.isFinished());
        QCOMPARE(denied.result().error().code(),proto::ERR_FORBIDDEN);
        QTRY_COMPARE(row(a,id)["applicants"].toList().size(),1);
        a.chat.spaceAction("APPROVE",id,reader);
        QTRY_VERIFY(row(b,id)["member"].toBool());
        b.chat.openConversation(id,"Newsroom");
        QVERIFY(b.chat.canRead() && !b.chat.canSend());
        QTRY_COMPARE(b.messages.rowCount(),1);
        QCOMPARE(b.chat.nameForUser(a.session.userId()),QString("Morgan Lee"));
        const auto announcement=b.messages.index(0).data(ChatModel::MessageIdRole).toLongLong();
        b.chat.react(announcement,"🐬");
        QTRY_COMPARE(b.messages.index(0).data(ChatModel::MyReactionRole).toString(),QStringLiteral("🐬"));
        QVERIFY(!b.chat.canSend());
        auto send = EnvelopeFactory::request();
        send.mutable_chat_send()->set_conversation_id(id);
        send.mutable_chat_send()->set_text("Unauthorized");
        auto blocked = b.network.request(send);
        QTRY_VERIFY(blocked.isFinished());
        QCOMPARE(blocked.result().error().code(),proto::ERR_FORBIDDEN);
        auto upload = EnvelopeFactory::request();
        auto *offer = upload.mutable_file_offer();
        offer->set_conversation_id(id);
        offer->set_transfer_id("restricted");
        offer->set_name("test.mp4");
        offer->set_size(1024);
        offer->set_sha256(std::string(64,'a'));
        auto refused = b.network.request(upload);
        QTRY_VERIFY(refused.isFinished());
        QCOMPARE(refused.result().error().code(),proto::ERR_FORBIDDEN);
        a.chat.spaceAction("GRANT",id,reader);
        QTRY_VERIFY(b.chat.canSend());
        b.chat.sendText("Update");
        QTRY_COMPARE(a.messages.rowCount(),2);
        QTRY_COMPARE(c.chats.rowCount(),1); // Admin news
        a.chat.spaceAction("REVOKE",id,reader);
        QTRY_VERIFY(!b.chat.canSend());
        a.chat.spaceAction("RENAME",id,0,"Project news");
        QTRY_COMPARE(b.chat.activePeerName(),QString("Project news"));
        a.chat.spaceAction("REMOVE",id,reader);
        QTRY_VERIFY(!b.chat.canRead());
        QCOMPARE(b.messages.rowCount(),0);
        QTRY_COMPARE(b.chats.rowCount(),1); // Admin news
        a.chat.spaceAction("CREATE",0,0,"Product team",false);
        QTRY_COMPARE(created.size(),1);
        const auto group = created.takeFirst().first().toLongLong();
        b.chat.spaceAction("APPLY",group);
        QTRY_COMPARE(row(a,group)["applicants"].toList().size(),1);
        a.chat.spaceAction("REJECT",group,reader);
        QTRY_VERIFY(!row(b,group)["pending"].toBool());
        b.chat.spaceAction("APPLY",group);
        QTRY_COMPARE(row(a,group)["applicants"].toList().size(),1);
        a.chat.spaceAction("APPROVE",group,reader);
        QTRY_VERIFY(row(b,group)["writable"].toBool());
        b.chat.openConversation(group,"Product team");
        b.chat.sendText("Meeting notes");
        QTRY_COMPARE(a.chats.index(0).data(ConversationModel::LastTextRole).toString(),QString("Meeting notes"));
        a.chat.spaceAction("TRANSFER",group,reader);
        QTRY_VERIFY(row(b,group)["mine"].toBool());
        QTRY_VERIFY(!row(a,group)["mine"].toBool());
        QCOMPARE(errors.count(),0);
        a.chat.spaceAction("LEAVE",group);
        QTRY_VERIFY(!row(a,group)["member"].toBool());

        // New client instances rebuild every badge from the server read cursor.
        a.chat.openConversationWith(reader,"Sage Jones");
        a.chat.sendText("Direct update");
        QTRY_COMPARE(b.chats.rowCount(),3);
        Client fresh(port);
        fresh.session.login("reader","test");
        QTRY_VERIFY(fresh.session.loggedIn());
        QTRY_COMPARE(fresh.chats.rowCount(),3);
        QTRY_COMPARE(fresh.chats.index(0).data(ConversationModel::UnreadRole).toInt(),1);
        QCOMPARE(fresh.chats.index(0).data(ConversationModel::TitleRole).toString(),QString("Morgan Lee"));
        QTRY_COMPARE(fresh.chats.unread(group),0); // only the reader's own message
        b.chat.spaceAction("APPLY",id);
        QTRY_COMPARE(row(a,id)["applicants"].toList().size(),1);
        a.chat.spaceAction("APPROVE",id,reader);
        QTRY_COMPARE(fresh.chats.unread(id),1);
        QCOMPARE(row(fresh,id)["unread"].toInt(),1);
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
        engine.addImageProvider("emoji",new EmojiProvider);
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        for (const auto &file : {"PlayerPage", "ChannelWatchView"}) {
            QQmlComponent view(&engine, QUrl(QStringLiteral("qrc:/qml/%1.qml").arg(file)));
            QVERIFY2(view.isReady(), qPrintable(view.errorString()));
            QVariantMap props;
            if (QString(file) == "PlayerPage") props["sourceUrl"] = QUrl{};
            else {
                props["sessionCall"] = QVariant::fromValue<QObject *>(&a.call);
                props["conversation"] = QVariant::fromValue<QObject *>(&a.chat);
            }
            std::unique_ptr<QObject> instance(view.createWithInitialProperties(props));
            QVERIFY2(instance, qPrintable(view.errorString()));
        }
        engine.load(QUrl("qrc:/qml/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        checkDesktopFrame(window);
        if (qEnvironmentVariableIsSet("QTMEET_CHROME_TEST")) {
            QCOMPARE(warnings.count(),0);
            return;
        }
        // Repeater delegates belong to the visual tree, not the QObject parent tree.
        auto *mainWindow = window;
        const auto floating = [](const QString &kind, QWindow *except = nullptr) -> QQuickWindow * {
            for (auto *w : QGuiApplication::topLevelWindows())
                if (w != except && w->objectName() == "sessionWindow" && w->isVisible() && w->property("kind") == kind)
                    return qobject_cast<QQuickWindow *>(w);
            return nullptr;
        };
        auto item = [&window](const QString &name) -> QObject * {
            QList<QQuickItem *> items{window->contentItem()};
            while (!items.isEmpty()) {
                auto *current = items.takeLast();
                if (current->objectName() == name)
                    return current;
                items.append(current->childItems());
            }
            return window->findChild<QObject *>(name);
        };
        auto snapshot = [&window](const QString &name) {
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
        QTRY_COMPARE(a.session.account()["price"].toInt(),100);
        QVERIFY(QMetaObject::invokeMethod(item("nav6"),"click"));
        QTRY_VERIFY(item("walletPage")->property("visible").toBool());
        QTRY_VERIFY(!a.session.accountBusy());
        snapshot("wallet");
        // Seed the isolated test server only. The client never gets a grant endpoint.
        const auto asset=QUuid::createUuid().toString(QUuid::WithoutBraces)+".png";
        QVERIFY(QDir().mkpath(temp.filePath("db/blobs/collectibles")));
        QImage gift(220,160,QImage::Format_RGB32);
        gift.fill(QColor("#4938ac"));
        { QPainter painter(&gift); painter.setPen(Qt::white); painter.drawText(gift.rect(),Qt::AlignCenter,"Night sky"); }
        QVERIFY(gift.save(temp.filePath("db/blobs/collectibles/"+asset)));
        {
            auto db=QSqlDatabase::addDatabase("QSQLITE","wallet-fixture");
            db.setDatabaseName(temp.filePath("db/qtmeet.db"));
            QVERIFY(db.open());
            QSqlQuery seed(db);
            QVERIFY(seed.exec(QString("UPDATE wallets SET credits=500 WHERE uid=%1").arg(a.session.userId())));
            QVERIFY(seed.exec(QString("INSERT INTO collectibles(title,asset,media,supply) VALUES('Night sky','%1','image',10)").arg(asset)));
            QVERIFY(seed.exec("INSERT INTO inventory(item,seller,owned,listed,price) VALUES(1,0,10,10,25)"));
            QVERIFY(seed.exec("INSERT INTO custom_emoji(pattern,glyph,picture) VALUES('myrocket','🚀','')"));
            db.close();
        }
        QSqlDatabase::removeDatabase("wallet-fixture");
        a.session.accountAction({});
        QTRY_COMPARE(a.session.account()["credits"].toInt(),500);
        QVERIFY(QMetaObject::invokeMethod(item("walletTab-1"),"click"));
        QTRY_VERIFY(item("giftPreview") && item("giftPreview")->property("imageStatus").toInt()==1);
        snapshot("market");
        QTRY_VERIFY(item("buyQty-0"));
        item("buyQty-0")->setProperty("text","2");
        QVERIFY(QMetaObject::invokeMethod(item("buyGift-0"),"click"));
        QTRY_VERIFY(item("confirmPayment") && item("confirmPayment")->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(item("confirmPayment"),"click"));
        QTRY_COMPARE(a.session.account()["credits"].toInt(),450);
        QTRY_VERIFY(!a.session.accountBusy());
        QVERIFY(QMetaObject::invokeMethod(item("walletTab-2"),"click"));
        a.session.accountAction({{"op","LIST"},{"item",1},{"quantity",1},{"price",45}});
        QTRY_COMPARE(a.session.account()["items"].toList().first().toMap()["listed"].toInt(),1);
        QTRY_VERIFY(!a.session.accountBusy());
        snapshot("collection");
        QVERIFY(QMetaObject::invokeMethod(item("walletTab-0"),"click"));
        QVERIFY(QMetaObject::invokeMethod(item("buyPremium"),"click"));
        QTRY_VERIFY(item("confirmPayment") && item("confirmPayment")->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(item("confirmPayment"),"click"));
        QTRY_COMPARE(a.session.account()["credits"].toInt(),350);
        QTRY_VERIFY(!a.session.accountBusy());
        a.session.accountAction({{"op","BADGE"},{"badge",QStringLiteral("🔥")}});
        QTRY_COMPARE(a.session.account()["badge"].toString(),QStringLiteral("🔥"));
        QTRY_VERIFY(!a.session.accountBusy());
        QCOMPARE(b.session.account()["credits"].toInt(),0);
        QVERIFY(QMetaObject::invokeMethod(item("walletTab-0"),"click"));
        QTRY_COMPARE(item("walletBalance")->property("text").toString(),QStringLiteral("350 credits"));
        snapshot("premium");
        QVERIFY(QMetaObject::invokeMethod(item("nav0"),"click"));
        QVERIFY(QMetaObject::invokeMethod(item("openSettings"), "click"));
        QTRY_VERIFY(item("settingsDialog")->property("visible").toBool());
        QVERIFY(item("startAtLogin"));
        QVERIFY(!item("startAtLogin")->property("enabled").toBool());
        snapshot("preferences");
        QVERIFY(QMetaObject::invokeMethod(item("settingsDialog"), "close"));
        a.chat.openConversationWith(b.session.userId(), b.session.displayName());
        QTRY_VERIFY(a.chat.activeConversationId());
        QVERIFY(QMetaObject::invokeMethod(item("nav1"),"click"));
        QTRY_VERIFY(item("sendGift")->property("visible").toBool());
        auto *avatar=qobject_cast<QQuickItem *>(item("peerAvatar"));
        QVERIFY(avatar);
        snapshot("people");
        QTest::mouseClick(window,Qt::LeftButton,{},avatar->mapToScene({18,18}).toPoint());
        QTRY_VERIFY(item("personProfile")->property("visible").toBool());
        snapshot("profile");
        QVERIFY(QMetaObject::invokeMethod(item("personProfile"),"close"));
        QVERIFY(QMetaObject::invokeMethod(item("sendGift"),"click"));
        QTRY_VERIFY(item("giftCopy-1") && item("giftCopy-1")->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(item("giftCopy-1"),"click"));
        QTRY_VERIFY(!a.session.accountBusy());
        snapshot("send-gift");
        QVERIFY(QMetaObject::invokeMethod(item("confirmGift"),"click"));
        QTRY_COMPARE(a.session.account()["items"].toList().value(0).toMap()["owned"].toInt(),1);
        QTRY_COMPARE(b.session.account()["items"].toList().value(0).toMap()["owned"].toInt(),1);
        QVERIFY(QMetaObject::invokeMethod(item("giftPicker"),"close"));
        QTRY_VERIFY(item("sendCredits") && item("sendCredits")->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(item("sendCredits"),"click"));
        QTRY_VERIFY(item("creditAmount") && item("creditAmount")->property("visible").toBool());
        item("creditAmount")->setProperty("text","12");
        snapshot("send-credits");
        QVERIFY(QMetaObject::invokeMethod(item("confirmCredits"),"click"));
        QTRY_COMPARE(a.session.account()["credits"].toInt(),338);
        QTRY_COMPARE(b.session.account()["credits"].toInt(),12);
        QSignalSpy gifts(&a.session,&qm::SessionController::giftsReady);
        a.session.requestGifts(b.session.userId());
        QTRY_VERIFY(!gifts.isEmpty());
        QCOMPARE(gifts.last().at(2).toList().size(),1);
        QVERIFY(QMetaObject::invokeMethod(item("sharedToggle"),"click"));
        QTRY_COMPARE(item("profileGifts")->property("count").toInt(),1);
        snapshot("gift-info");
        QVERIFY(QMetaObject::invokeMethod(item("sharedToggle"),"click"));
        QVERIFY(QMetaObject::invokeMethod(item("nav0"),"click"));
        a.chat.sendText("Hi River, are you free for a call?");
        QTRY_COMPARE(b.chats.rowCount(), 2);
        b.chat.openConversationWith(a.session.userId(), a.session.displayName());
        QTRY_COMPARE(b.messages.rowCount(), 1);
        b.chat.sendText("Yes! Let's go over the design notes together.");
        QTRY_COMPARE(a.messages.rowCount(), 2);
        a.chat.sendText("Great. I'll share my screen.\nSee you in a minute!");
        QTRY_COMPARE(b.messages.rowCount(), 3);
        snapshot("thread");
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) {
            window->resize(540, 720);
            snapshot("snapped-chat");
            window->resize(1240,800);
            QTest::qWait(120);
        }
        {
            auto *search=item("search");
            QVERIFY(search);
            search->setProperty("text","design notes");
            QTRY_VERIFY(item("searchHit-0"));
            QVERIFY(QMetaObject::invokeMethod(item("searchHit-0"),"click"));
            QTRY_VERIFY(a.chat.searchAnchor());
            QTRY_COMPARE(a.messages.rowForMessage(a.chat.searchAnchor()),1);
            QTRY_COMPARE(a.messages.rowCount(),3);
            auto *thread=item("mainChatThread");
            QVERIFY(thread);
            QTRY_COMPARE(thread->property("flashed").toLongLong(),a.chat.searchAnchor());
            QCOMPARE(thread->property("highlight").toString(),QString("design notes"));
            snapshot("search-global");
            QTRY_COMPARE_WITH_TIMEOUT(thread->property("flashed").toLongLong(),0,3200);
            QVERIFY(QMetaObject::invokeMethod(item("backToLatest"),"click"));
            QTRY_COMPARE(a.messages.rowCount(),3);
            QCOMPARE(a.chat.searchAnchor(),0);
            QVERIFY(QMetaObject::invokeMethod(item("searchInChat"),"click"));
            QVERIFY(!item("searchMine"));
            QTRY_COMPARE(item("chatSearchResults")->property("count").toInt(),1);
            snapshot("search-chat");
            search->setProperty("text","share my screen");
            QTRY_COMPARE(item("chatSearchResults")->property("count").toInt(),1);
            QVERIFY(QMetaObject::invokeMethod(item("searchClose"),"click"));
            QTRY_VERIFY(!item("chatSearchResults")->property("visible").toBool());
            const auto pin=a.messages.index(0).data(ChatModel::MessageIdRole).toLongLong();
            a.chat.pinMessage(pin,true);
            QTRY_COMPARE(thread->property("flashed").toLongLong(),pin);
            snapshot("pinned");
            a.chat.pinMessage(pin,false);
            QTRY_VERIFY(a.messages.latestPin().isEmpty());
        }
        {
            auto *input = qobject_cast<QQuickItem *>(item("composer"));
            auto *toggle = qobject_cast<QQuickItem *>(item("emojiToggle"));
            QVERIFY(input && toggle);
            input->forceActiveFocus();
            input->setProperty("text", "Hi :myrock");
            input->setProperty("cursorPosition",10);
            QTRY_VERIFY(item("completions")->property("visible").toBool());
            QTest::keyClick(window,Qt::Key_Tab);
            QTRY_COMPARE(input->property("text").toString(),QStringLiteral("Hi 🚀"));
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
            QVERIFY(QMetaObject::invokeMethod(toggle,"pressed"));
            QCOMPARE(ripple->property("waveCount").toInt(),2);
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
        const auto reactId = a.messages.index(0).data(ChatModel::MessageIdRole).toLongLong();
        auto *firstBubble = qobject_cast<QQuickItem *>(item("chatRow-0"));
        QVERIFY(firstBubble && firstBubble->property("mine").toBool());
        const auto bubblePoint = firstBubble->mapToScene({firstBubble->width()-80,firstBubble->height()/2}).toPoint();
        QTest::mouseClick(window,Qt::RightButton,{},bubblePoint);
        QTRY_VERIFY(item("messageActions") && item("messageActions")->property("visible").toBool());
        snapshot("reaction-picker");
        auto reactionButton = [window]() -> QQuickItem * {
            QList<QQuickItem *> pending{window->contentItem()};
            while (!pending.isEmpty()) {
                auto *child = pending.takeLast();
                if (child->isVisible() && child->property("modelData").toString() == QStringLiteral("👍"))
                    return child;
                pending.append(child->childItems());
            }
            return nullptr;
        };
        QTRY_VERIFY(reactionButton());
        QTest::mouseClick(window,Qt::LeftButton,{},reactionButton()->mapToScene({16,17}).toPoint());
        QTRY_COMPARE(b.messages.index(0).data(ChatModel::ReactionsRole).toList().size(), 1);
        QTRY_COMPARE(a.messages.index(0).data(ChatModel::MyReactionRole).toString(), QStringLiteral("👍"));
        const auto selectedRows = a.messages.selection(0,1,{},true);
        QCOMPARE(selectedRows.size(),2);
        QCOMPARE(a.messages.selection(1,1,selectedRows,false).size(),1);
        QVERIFY(!a.messages.selectedText(selectedRows).isEmpty());
        snapshot("reaction");
        {
            auto *chip=qobject_cast<QQuickItem *>(item("reactionChip-👍"));
            QVERIFY(chip);
            QTest::mouseClick(window,Qt::RightButton,{},chip->mapToScene({14,14}).toPoint());
            QTRY_VERIFY(item("reactionMembers") && item("reactionMembers")->property("visible").toBool());
            snapshot("reaction-people");
            QVERIFY(QMetaObject::invokeMethod(item("reactionMembers"),"close"));
            auto *recent=qobject_cast<QQuickItem *>(item("recent-"+QString::number(a.chat.activeConversationId())));
            QVERIFY(recent);
            QTest::mouseClick(window,Qt::RightButton,{},recent->mapToScene({75,30}).toPoint());
            QTRY_VERIFY(item("chatContext") && item("chatContext")->property("visible").toBool());
            snapshot("chat-context");
            QVERIFY(QMetaObject::invokeMethod(item("chatContext"),"close"));
        }
        auto *thread = item("mainChatThread");
        auto *r0 = qobject_cast<QQuickItem *>(item("chatRow-0"));
        auto *r1 = qobject_cast<QQuickItem *>(item("chatRow-1"));
        QVERIFY(thread && r0 && r1);
        auto dragRows = [&] {
            const QPoint start = r0->mapToScene({r0->width()-80,r0->height()/2}).toPoint();
            const QPoint end = r1->mapToScene({r1->width()-80,r1->height()/2}).toPoint();
            QTest::mousePress(window,Qt::LeftButton,{},start);
            QTest::mouseMove(window,(start+end)/2,28);
            QTest::mouseMove(window,end,28);
            QTest::mouseRelease(window,Qt::LeftButton,{},end);
        };
        dragRows();
        QTRY_COMPARE(thread->property("selectedCount").toInt(),2);
        snapshot("selection");
        QTest::mouseClick(window,Qt::LeftButton,{},r0->mapToScene({15,r0->height()/2}).toPoint());
        QTRY_COMPARE(thread->property("selectedCount").toInt(),1);
        QTest::mouseClick(window,Qt::LeftButton,{},r0->mapToScene({44,r0->height()/2}).toPoint());
        QTRY_COMPARE(thread->property("selectedCount").toInt(),2);
        dragRows();
        QTRY_COMPARE(thread->property("selectedCount").toInt(),0);
        a.chat.react(reactId, {});
        QTRY_VERIFY(b.messages.index(0).data(ChatModel::ReactionsRole).toList().isEmpty());
        b.chat.react(reactId,QStringLiteral("👍"));
        QTRY_COMPARE(a.messages.index(0).data(ChatModel::ReactionsRole).toList().size(),1);
        QTRY_VERIFY(a.messages.index(0).data(ChatModel::MyReactionRole).toString().isEmpty());
        snapshot("reaction-other");
        QTRY_VERIFY(item("reactionChip-👍"));
        auto *otherChip=qobject_cast<QQuickItem *>(item("reactionChip-👍"));
        QVERIFY(otherChip && otherChip->isVisible() && !otherChip->property("mine").toBool());
        QVERIFY(thread->property("canReact").toBool());
        QTest::mouseClick(window,Qt::LeftButton,{},otherChip->mapToScene({13,12}).toPoint());
        snapshot("reaction-together");
        QTRY_COMPARE(a.messages.index(0).data(ChatModel::MyReactionRole).toString(),QStringLiteral("👍"));
        QTRY_COMPARE(b.messages.index(0).data(ChatModel::ReactionsRole).toList().value(0).toMap()["count"].toInt(),2);
        a.chat.react(reactId,{}); b.chat.react(reactId,{});
        QTRY_VERIFY(a.messages.index(0).data(ChatModel::ReactionsRole).toList().isEmpty());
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
        item("folderSearch")->setProperty("text","unmatched");
        QTRY_COMPARE(item("folderTiles")->property("count").toInt(),0);
        item("folderSearch")->setProperty("text","ALB");
        QTRY_COMPARE(item("folderTiles")->property("count").toInt(),1);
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
        QTRY_VERIFY(floating("PlayerPage"));
        window = floating("PlayerPage");
        QVERIFY(window != mainWindow);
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
        a.explorer.openEntry(0);
        QTRY_VERIFY(floating("PlayerPage",window));
        auto *firstPlayer = window;
        window = floating("PlayerPage",firstPlayer);
        QTRY_VERIFY(item("mediaPlayer"));
        auto *secondPlayer = qobject_cast<QMediaPlayer *>(item("mediaPlayer"));
        QVERIFY(secondPlayer && secondPlayer != player);
        QTRY_COMPARE(secondPlayer->playbackState(), QMediaPlayer::PlayingState);
        QCOMPARE(player->playbackState(), QMediaPlayer::PausedState);
        window->close();
        window = firstPlayer;
        window->requestActivate();
        QTRY_VERIFY(!floating("PlayerPage",window));
        QVERIFY(window->isVisible());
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
        window = mainWindow;
        QTRY_VERIFY(!floating("PlayerPage"));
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
            if (a.files.nameOf(i).endsWith(".pdf")) continue;
            a.explorer.viewEntry(i);
            QTRY_VERIFY(floating("ImageView"));
            auto *viewer = floating("ImageView");
            QVERIFY(viewer != mainWindow);
            QTest::qWait(300);
            if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) viewer->grabWindow().save("image-window.png");
            viewer->close();
            QTRY_VERIFY(!floating("ImageView"));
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
            QTRY_VERIFY(floating("PlayerPage"));
        window = floating("PlayerPage");
        QVERIFY(window != mainWindow);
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
            window = mainWindow;
        QTRY_VERIFY(!floating("PlayerPage"));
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
        QTRY_VERIFY(floating("CallView"));
        window = floating("CallView");
        QVERIFY(item("CallView"));
        snapshot("call");
        auto *remote = item("remoteVideo");
        QVERIFY(remote);
        const bool wasOn=remote->property("audioOn").toBool();
        proto::Participant voice;
        voice.mutable_user()->set_id(b.session.userId());
        voice.mutable_user()->set_display_name(b.session.displayName().toStdString());
        voice.set_video_on(remote->property("videoOn").toBool());
        voice.set_audio_on(true);
        a.participants.upsert(voice);
        a.participants.setLevel(b.session.userId(),10);
        QTRY_COMPARE(remote->property("voiceLevel").toInt(),10);
        QTRY_VERIFY(remote->property("speaking").toBool());
        QTest::qWait(180);
        snapshot("call-speaking");
        voice.set_audio_on(false);
        a.participants.upsert(voice);
        QTRY_VERIFY(!remote->property("speaking").toBool());
        a.participants.setLevel(b.session.userId(),0);
        voice.set_audio_on(wasOn);
        a.participants.upsert(voice);
        auto compactWindow = [&] {
            const auto size = window->size();
            QVERIFY(QMetaObject::invokeMethod(item("miniMode"),"click"));
            QTRY_VERIFY(window->property("mini").toBool());
            QTRY_VERIFY(window->width() < 440);
            snapshot("mini-" + window->property("kind").toString());
            QVERIFY(QMetaObject::invokeMethod(item("miniMode"),"click"));
            QTRY_COMPARE(window->size(),size);
            QTest::qWait(180); // allow the restored grid layout to settle before hit testing
        };
        compactWindow();
        auto doubleClick = [&](const QString &name) {
            auto *video = qobject_cast<QQuickItem *>(item(name));
            QVERIFY(video && video->isVisible());
            const auto center = video->mapToScene({video->width()/2,video->height()/2}).toPoint();
            QTest::mouseDClick(window,Qt::LeftButton,{},center);
        };
        doubleClick("callStage");
        QTRY_COMPARE(window->visibility(),QWindow::FullScreen);
        QTest::qWait(520);
        doubleClick("callStage");
        QTRY_VERIFY(window->visibility() != QWindow::FullScreen);
        QVERIFY(QMetaObject::invokeMethod(item("shareScreen"),"click"));
        QTRY_VERIFY(item("shareDesktop") && item("shareDesktop")->property("visible").toBool());
        QVERIFY(!item("confirmSharing")->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(item("shareDisplay"),"click"));
        QTRY_VERIFY(item("shareMonitor-0"));
        QVERIFY(QMetaObject::invokeMethod(item("shareMonitor-0"),"click"));
        QVERIFY(item("confirmSharing")->property("enabled").toBool());
        snapshot("display-picker");
        QVERIFY(QMetaObject::invokeMethod(item("shareArea"),"click"));
        QVERIFY(!item("confirmSharing")->property("enabled").toBool());
        if (QGuiApplication::platformName() == "offscreen") {
            QVERIFY(QMetaObject::invokeMethod(item("drawShareArea"),"click"));
            auto *desktop = a.call.desktopShare();
            QTRY_VERIFY(desktop->selecting());
            QWidget *layer = nullptr;
            for (auto *w : QApplication::topLevelWidgets())
                if (w->objectName() == "areaSelector" && w->isVisible()) layer = w;
            QVERIFY(layer);
            QTest::mousePress(layer,Qt::LeftButton,{},QPoint(60,96));
            QTest::mouseMove(layer,QPoint(459,295));
            QTest::mouseRelease(layer,Qt::LeftButton,{},QPoint(459,295));
            QTRY_VERIFY(!desktop->selecting());
            QCOMPARE(desktop->area(),QRect(60,96,400,200));
            QTRY_VERIFY(item("confirmSharing")->property("enabled").toBool());
            QVERIFY(!a.call.screenSharing());
            snapshot("area-picker");
        }
        QVERIFY(QMetaObject::invokeMethod(item("shareWindow"),"click"));
        QVERIFY(!item("confirmSharing")->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(item("shareDesktop"),"click"));
        QVERIFY(QMetaObject::invokeMethod(item("shareMode-1"),"click"));
        QVERIFY(item("confirmSharing")->property("enabled").toBool());
        snapshot("share-picker");
        QVERIFY(QMetaObject::invokeMethod(item("cancelSharing"),"click"));
        QCOMPARE(a.call.shareMode(),0);
        QVERIFY(!a.call.screenSharing());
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
        {
            Client third(port);
            third.session.registerUser("sky", "Sky", "test");
            QTRY_VERIFY(third.session.loggedIn());
            third.call.callUser(a.session.userId(),a.session.displayName(),true);
            QTRY_VERIFY(floating("CallView",window));
            auto *incoming = floating("CallView",window);
            auto *additional = qobject_cast<CallController *>(incoming->property("sessionCall").value<QObject *>());
            QVERIFY(additional && additional != &a.call);
            QCOMPARE(additional->state(),CallController::State::Incoming);
            QVERIFY(!additional->micEnabled() && !additional->cameraEnabled());
            auto *primary = window;
            window = incoming;
            QTRY_VERIFY(item("answerCall"));
            snapshot("incoming");
            QVERIFY(QMetaObject::invokeMethod(item("answerCall"),"click"));
            window = primary;
            QTRY_COMPARE(third.call.state(),CallController::State::InCall);
            QCOMPARE(a.call.state(),CallController::State::InCall);
            third.call.hangup();
            QTRY_VERIFY(!floating("CallView",window));
            QCOMPARE(a.call.state(),CallController::State::InCall);
        }
        a.call.createMeeting("Parallel review", false, false);
        QTRY_VERIFY(floating("MeetingView"));
        auto *parallel = qobject_cast<CallController *>(floating("MeetingView")->property("sessionCall").value<QObject *>());
        QVERIFY(parallel && parallel != &a.call);
        QCOMPARE(parallel->state(), CallController::State::InMeeting);
        QVERIFY(!parallel->micEnabled());
        QCOMPARE(a.call.state(), CallController::State::InCall);
        floating("MeetingView")->close();
        QTRY_VERIFY(!floating("MeetingView"));
        QCOMPARE(a.call.state(), CallController::State::InCall);
#ifdef Q_OS_WIN
        const int output = a.call.microphoneDevices().indexOf("Computer audio — default output");
        QVERIFY(output > 0);
        a.call.setMicrophoneIndex(output);
        a.call.refreshDevices();
        QCOMPARE(a.call.microphoneIndex(),output);
#endif
        a.call.hangup();
        QCOMPARE(a.call.microphoneIndex(),0);
        QTRY_COMPARE(b.call.state(), CallController::State::Idle);
        window = mainWindow;
        QTRY_VERIFY(!floating("CallView"));
        navigate(2);
        QVERIFY(item("meetingPreview") && item("meetingLevel"));
        QVERIFY(!item("meetingMic")->property("checked").toBool());
        QVERIFY(!item("meetingCamera")->property("checked").toBool());
        QVERIFY(!a.call.findChild<CaptureSource *>());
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
        QTRY_VERIFY(floating("MeetingView"));
        window = floating("MeetingView");
        auto *meetingChat = qobject_cast<ChatController *>(window->property("conversation").value<QObject *>());
        QVERIFY(meetingChat && meetingChat != &a.chat);
        auto &meetingMessages = *static_cast<ChatModel *>(meetingChat->messages());
        snapshot("meeting");
        compactWindow();
        const auto remoteTile = "meetingTile-" + QString::number(b.session.userId());
        doubleClick(remoteTile);
        QTRY_COMPARE(window->visibility(),QWindow::FullScreen);
        QTRY_VERIFY(item("meetingSpotlight")->property("visible").toBool());
        QTRY_VERIFY(item(remoteTile)->property("width").toReal() > window->width()*0.85);
        snapshot("meeting-focus");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(window->visibility() != QWindow::FullScreen);
        QTRY_VERIFY(!item("meetingSpotlight")->property("visible").toBool());
        QTRY_VERIFY(item(remoteTile)->property("width").toReal() < window->width()*0.60);
        b.chat.openConversation(b.call.meetingConversationId(), "Design review");
        QSignalSpy incoming(&a.chat, &ChatController::incomingMessage);
        b.chat.sendText("Check the whiteboard");
        QTRY_COMPARE(meetingChat->activeUnread(), 1);
        QCOMPARE(incoming.size(), 1);
        QVERIFY(item("chatBadge")->property("visible").toBool());
        snapshot("badge");
        QVERIFY(QMetaObject::invokeMethod(item("toggleChat"), "click"));
        QTRY_COMPARE(meetingChat->activeUnread(), 0);
        b.chat.sendText("Second message");
        QTRY_COMPARE(meetingMessages.rowCount(), 2);
        QCOMPARE(meetingChat->activeUnread(), 0);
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
        QTRY_VERIFY(meetingMessages.index(2).data(ChatModel::PinnedRole).toBool());
        QCOMPARE(meetingMessages.latestPin().value("preview").toString(), smile);
        b.chat.sendText("Thanks", mid);
        QTRY_COMPARE(meetingMessages.rowCount(), 4);
        QTRY_COMPARE(meetingMessages.index(3).data(ChatModel::ReplyPreviewRole).toString(), smile);
        QTRY_VERIFY(b.messages.index(3).data(ChatModel::SeenRole).toBool());
        meetingChat->deleteMessage(mid);
        QTRY_VERIFY(b.messages.index(2).data(ChatModel::DeletedRole).toBool());
        QVERIFY(b.messages.index(3).data(ChatModel::ReplyPreviewRole).toString().isEmpty());
        QVERIFY(b.messages.latestPin().isEmpty());
        b.chat.openConversation(b.call.meetingConversationId(), "Design review");
        QTRY_COMPARE(b.messages.rowCount(), 4);
        QVERIFY(b.messages.index(2).data(ChatModel::DeletedRole).toBool());
        QVERIFY(b.messages.index(3).data(ChatModel::SeenRole).toBool());
        b.chat.openConversationWith(a.session.userId(), a.session.displayName());
        QTRY_COMPARE(b.messages.rowCount(), 3);
        b.call.leaveMeeting();
        QTRY_COMPARE(a.participants.rowCount(), 1);
        a.call.leaveMeeting();
        window = mainWindow;
        QTRY_VERIFY(!floating("MeetingView"));
        window->requestActivate();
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
            QTRY_VERIFY_WITH_TIMEOUT(a.chat.videoPoster(videoId).isLocalFile(),10000);
            QTRY_VERIFY(item("inlinePlay"));
            snapshot("inline-poster");
            // Visible clips start muted without a click.
            QTRY_VERIFY(item("inlinePlayer"));
            auto *inlinePlayer = item("inlinePlayer")->property("player").value<QMediaPlayer *>();
            QVERIFY(inlinePlayer);
            QTRY_COMPARE(inlinePlayer->playbackState(),QMediaPlayer::PlayingState);
            QTRY_VERIFY(inlinePlayer->position() > 0);
            QVERIFY(QMetaObject::invokeMethod(item("inlinePause"),"click"));
            QTRY_COMPARE(inlinePlayer->playbackState(),QMediaPlayer::PausedState);
            snapshot("inline-video");
            QTRY_VERIFY(inlinePlayer->isSeekable() && inlinePlayer->duration() > 0);
            const auto nearEnd = qMax<qint64>(inlinePlayer->duration() / 2,inlinePlayer->duration() - 1500);
            inlinePlayer->setPosition(nearEnd);
            QTRY_VERIFY(inlinePlayer->position() >= nearEnd - 100);
            QVERIFY(QMetaObject::invokeMethod(item("inlinePause"),"click"));
            QCOMPARE(inlinePlayer->loops(),int(QMediaPlayer::Infinite));
            QTRY_VERIFY_WITH_TIMEOUT(inlinePlayer->position()<nearEnd,8000);
            QCOMPARE(inlinePlayer->error(),QMediaPlayer::NoError);
            QTRY_COMPARE(inlinePlayer->playbackState(),QMediaPlayer::PlayingState);
            QTRY_VERIFY(inlinePlayer->position() > 0 && inlinePlayer->position() < nearEnd);
            QVERIFY(QMetaObject::invokeMethod(item("inlinePause"),"click"));
            QTRY_COMPARE(inlinePlayer->playbackState(),QMediaPlayer::PausedState);
            Client other(port);
            other.session.registerUser("test3", "Other", "test");
            QTRY_VERIFY(other.session.loggedIn());
            auto *denied = http.get(QNetworkRequest(other.chat.attachmentUrl(videoId)));
            QTRY_VERIFY(denied->isFinished());
            QCOMPARE(denied->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 404);
            other.session.logout();
        }
        {
            // Exercise production Opus encoding, transfer and playback without a microphone.
            QAudioFormat format;
            format.setSampleRate(48000);
            format.setChannelCount(1);
            format.setSampleFormat(QAudioFormat::Int16);
            const auto voice=QUrl::fromLocalFile(temp.filePath("Voice-test.ogg"));
            VoiceWriter writer;
            QVERIFY(writer.open(voice.toLocalFile(),format));
            for (int i=0; i<20; ++i) QVERIFY(writer.append(QByteArray(9600,0)));
            QCOMPARE(writer.duration(),2000);
            QVERIFY(!writer.waveform().isEmpty() && writer.waveform().size()<=96);
            QVERIFY(writer.finish());
            QVERIFY(QFileInfo(voice.toLocalFile()).size()>100);
            const auto before=a.messages.rowCount();
            b.chat.openConversationWith(a.session.userId(),a.session.displayName());
            QTRY_VERIFY(b.chat.activeConversationId());
            b.chat.sendFile(voice);
            QTRY_COMPARE(a.messages.rowCount(),before+1);
            QTRY_VERIFY(item("voicePlay"));
            QVERIFY(QMetaObject::invokeMethod(item("voicePlay"),"click"));
            QTRY_VERIFY(item("voicePlay")->property("mediaDuration").toLongLong()>=1900);
            auto *voicePlayer=item("voicePlay")->property("player").value<QMediaPlayer *>();
            QVERIFY(voicePlayer && voicePlayer->source().isLocalFile());
            QTRY_VERIFY(voicePlayer->position()>=300);
            QCOMPARE(voicePlayer->error(),QMediaPlayer::NoError);
            snapshot("voice");
        }
        QSignalSpy created(&b.chat,&ChatController::spaceCreated);
        b.chat.spaceAction("CREATE",0,0,"Design announcements",true);
        QTRY_COMPARE(created.size(),1);
        const auto news = created.first().first().toLongLong();
        QVERIFY(photo.save(temp.filePath("cover.png")));
        b.chat.spacePhoto(news,QUrl::fromLocalFile(temp.filePath("cover.png")));
        b.chat.openConversation(news,"Design announcements");
        b.chat.sendText("New design review on Thursday");
        a.chat.spaceAction("APPLY",news);
        auto joined = [&] {
            for (const auto &s : a.chat.spaces())
                if (s.toMap()["id"].toLongLong()==news) return s.toMap();
            return QVariantMap{};
        };
        QTRY_VERIFY(joined()["pending"].toBool());
        QSignalSpy matches(&a.chat,&ChatController::matchesReady);
        a.chat.searchMessages("Thursday",news,false);
        QTRY_COMPARE(matches.count(),1);
        QVERIFY(matches.first().last().toString().isEmpty());
        QVERIFY(matches.takeFirst().first().toList().isEmpty());
        item("search")->setProperty("text","#" + QString::number(news));
        QVERIFY(QMetaObject::invokeMethod(item("searchTab-1"),"click"));
        QTRY_VERIFY(item("searchRoom-0"));
        snapshot("search-channel");
        QVERIFY(QMetaObject::invokeMethod(item("searchRoom-0"),"click"));
        item("spacesPopup")->setProperty("selectedId",news);
        snapshot("spaces-pending");
        b.chat.spaceAction("APPROVE",news,a.session.userId());
        QTRY_VERIFY(joined()["member"].toBool());
        QVERIFY(QMetaObject::invokeMethod(item("openSpace"),"click"));
        QTRY_COMPARE(a.chat.activeConversationId(),news);
        QTRY_COMPARE(a.messages.rowCount(),1);
        QVERIFY(!a.chat.canSend());
        QTRY_VERIFY(!item("inlinePlayer"));
        snapshot("spaces-channel");
        a.chat.spaceAction("LEAVE",news);
        QTRY_VERIFY(!a.chat.canRead());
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
        QTRY_COMPARE(a.chats.rowCount(), 2);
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
