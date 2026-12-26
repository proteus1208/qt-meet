#include "core/EmojiProvider.h"
#include <QtTest>
#include "WindowChecks.h"
#include <QApplication>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QScopeGuard>
#include <QSqlError>
#include <QElapsedTimer>
#include <algorithm>
#include <QPainter>
#include <QScreen>
#include <QWidget>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif
#include "core/DesktopShare.h"
#include <QQuickStyle>
#include <QQuickWindow>
#include <QWheelEvent>
#include <QContextMenuEvent>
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
#include <QMimeData>
#include <QJsonArray>
#include <QJSValue>
#include <QPdfWriter>
#include "../client/core/PlaybackCache.h"
#include <QPainter>
#include "core/LocalStore.h"
#include <QMediaPlayer>
#include "core/VoiceWriter.h"
#include <QMediaDevices>
#include <cmath>
#include "media/AudioOutput.h"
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
#include "streamer/StationController.h"
#include <QSslCertificate>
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
    int audio, video, screen;
    QList<proto::TrackInfo> tracks;
    QList<QByteArray> received;

    static RtcConfig localConfig() {
        RtcConfig cfg;
        cfg.bindAddress = QStringLiteral("127.0.0.1");
        return cfg;
    }

    TestPeer(NetworkClient &net, const QString &id) : peer(localConfig(), RtcPeer::Role::Client, id) {
        QObject::connect(&net, &NetworkClient::envelopeReceived, &peer, [this](const proto::Envelope &env) {
            if (env.has_participant_evt() && env.participant_evt().meeting_id()==peer.sessionId().toStdString()) {
                const auto &person=env.participant_evt().participant();
                if (person.tracks_size()) {
                    tracks.clear();
                    for (const auto &track:person.tracks()) tracks.append(track);
                }
            }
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
        screen = peer.addTrack(RtcPeer::TrackKind::Video, "screen", 0, RtcPeer::Direction::SendRecv);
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
    QVideoFrame channelFrame;

private Q_SLOTS:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        ResourceMonitor::configureGraphics();
        // "ClientTests offlineEmoji" must work with no server or sockets.
        const auto args=QCoreApplication::arguments();
        if (args.size()==2 && args.at(1)=="offlineEmoji") return;
        HwDetector::startBenchmark();
        QVERIFY(temp.isValid());
        qputenv("QTMEET_DATA_DIR", temp.path().toUtf8());
        QCoreApplication::setOrganizationName("QtMeetTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());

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
            QVariantMap row{{"name","Preview test"},{"id","program-a"},{"video",track(258)},{"audio",track(257)},
                            {"recordingAllowed",true}};
            QFile store(temp.filePath("db/channels.json"));
            QVERIFY(store.open(QIODevice::WriteOnly));
            QVariantList channels{row};
            if (args.contains("channelAudioSwitch")) {
                auto fileTrack=[&](int id) {
                    auto spec=track(id);
                    spec["kind"]="file";
                    spec["format"]="";
                    spec["location"]=qEnvironmentVariable("QTMEET_TEST_TS");
                    return spec;
                };
                channels.append(QVariantMap{{"name","Loop test"},{"id","program-loop"},
                                            {"video",fileTrack(258)},{"audio",fileTrack(257)}});
            }
            QVERIFY(store.write(QJsonDocument::fromVariant(channels).toJson()) > 0);
        }
        if (args.contains("streamingServer")) {
            QVERIFY(QDir().mkpath(temp.filePath("db")));
            QFile keys(temp.filePath("db/streaming-servers.json"));
            QVERIFY(keys.open(QIODevice::WriteOnly));
            const auto digest=QCryptographicHash::hash(QByteArray(64,'a'),QCryptographicHash::Sha256).toHex();
            const QVariantMap s{{"id","test-studio"},{"name","Studio A"},{"digest",QString::fromLatin1(digest)}};
            QVERIFY(keys.write(QJsonDocument::fromVariant(QVariantList{s}).toJson())>0);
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

private:
    void checkRecording(QSignalSpy &saved) {
        QTRY_COMPARE_WITH_TIMEOUT(saved.size(),1,6000);
        const auto file=saved.first().first().toString();
        QVERIFY(QFileInfo(file).size()>1024);
        if (qEnvironmentVariableIsSet("QTMEET_FFMPEG")) {
            QProcess decode;
            decode.start(qEnvironmentVariable("QTMEET_FFMPEG"),{"-v","error","-xerror","-i",file,
                         "-map","0:v:0","-map","0:a:0","-f","null","-"});
            QVERIFY(decode.waitForFinished(15000));
            QVERIFY2(decode.exitCode()==0,decode.readAllStandardError().constData());
        }
    }

private Q_SLOTS:
    void streamingServer() {
#ifdef QM_HAVE_DATACHANNEL
        if (!QCoreApplication::arguments().contains("streamingServer") || inputUrl.isEmpty())
            QSKIP("Run streamingServer explicitly with QTMEET_TEST_CHANNELS and QTMEET_TEST_TS");
        // Pacing the test inputs over loopback exercises the real capture, codecs,
        // pinned TLS connection, SFU and subscriber without opening any host devices.
        struct Studio : StationController {
            QString videoUrl,audioUrl;
            QList<SourceSpec> inputs(bool video) const override {
                SourceSpec spec;
                spec.kind=SourceKind::Url;
                spec.location=video ? videoUrl : audioUrl;
                spec.format="mpegts";
                spec.displayName=video ? "Camera A" : "Microphone A";
                spec.options["reuse"]="1";
                return {spec};
            }
        } station;
        QCOMPARE(station.port(),7400);
        QUdpSocket videoPort,audioPort;
        QVERIFY(videoPort.bind(QHostAddress::LocalHost,0));
        QVERIFY(audioPort.bind(QHostAddress::LocalHost,0));
        station.videoUrl=QString("udp://127.0.0.1:%1").arg(videoPort.localPort());
        station.audioUrl=QString("udp://127.0.0.1:%1").arg(audioPort.localPort());
        videoPort.close(); audioPort.close();
        QFile crt(QCoreApplication::applicationDirPath()+"/certs/server.crt");
        QVERIFY(crt.open(QIODevice::ReadOnly));
        auto pin=QSslCertificate(crt.readAll()).digest(QCryptographicHash::Sha256).toHex();
        const auto code="QMS1."+QString::fromLatin1(pin)+"."+QString(64,'a');
        const auto host=QStringLiteral("127.0.0.1");
        station.connectStation(host,port,"QMS1."+QString(64,'0')+"."+QString(64,'a'),false);
        QTRY_VERIFY(station.status().contains("mismatch"));
        station.connectStation(host,port,code.left(70)+QString(64,'b'),false);
        QTRY_VERIFY(station.status().contains("revoked"));
        Client viewer(port,true);
        viewer.session.registerUser("studioviewer","Studio viewer","test");
        QTRY_VERIFY(viewer.session.loggedIn());
        viewer.call.refreshChannels();
        QTRY_COMPARE(viewer.call.streamingServers().size(),1);
        QVERIFY(!viewer.call.streamingServers().first().toMap()["online"].toBool());
        station.connectStation(host,port,code,false);
        QTRY_VERIFY(station.online());
        QCOMPARE(station.name(),"Studio A");
        QTRY_VERIFY(viewer.call.streamingServers().first().toMap()["online"].toBool());
        QVERIFY(!station.publish("","Desk",0,0).isEmpty());
        QProcess stream;
        stream.start(qEnvironmentVariable("QTMEET_FFMPEG","ffmpeg"),
            {"-loglevel","error","-re","-stream_loop","-1","-i",qEnvironmentVariable("QTMEET_TEST_TS"),
             "-map","0:v:0","-c","copy","-f","mpegts",station.videoUrl,
             "-map","0:a:0","-c","copy","-f","mpegts",station.audioUrl});
        QVERIFY(stream.waitForStarted());
        const auto cleanup=qScopeGuard([&] { stream.kill(); stream.waitForFinished(); });
        QCOMPARE(station.publish("","Desk",1,1),QString());
        auto info=[&] {
            for (const auto &row:viewer.call.channels())
                if (row.toMap()["stationId"]=="test-studio") return row.toMap();
            return QVariantMap{};
        };
        QTRY_VERIFY_WITH_TIMEOUT(info()["running"].toBool(),15000);
        QCOMPARE(info()["stationName"],"Studio A");
        QCOMPARE(info()["videoLabel"],"H.264");
        QCOMPARE(info()["audioLabel"],"Opus");
        const auto channel=info()["id"].toString();
        QVERIFY(!channel.isEmpty());
        viewer.call.setSpeakerVolume(0);
        viewer.call.joinChannel(channel);
        QTRY_COMPARE(viewer.call.state(),CallController::State::Watching);
        QVideoSink output;
        const auto uid=viewer.participants.index(0).data(ParticipantModel::UserIdRole).toLongLong();
        viewer.call.attachVideoSink(uid,&output);
        int decodedPeak=0;
        connect(viewer.media.get(),&CallEngine::voiceLevel,&output,[&](UserId,int level,bool local) {
            if (!local) decodedPeak=qMax(decodedPeak,level);
        });
        QTRY_VERIFY_WITH_TIMEOUT(output.videoFrame().isValid(),18000);
        QTRY_VERIFY(decodedPeak>0);
        QTRY_COMPARE(station.channels().first().toMap()["viewers"].toInt(),1);
        QTRY_VERIFY(!station.channels().first().toMap()["poster"].toString().isEmpty());
        viewer.call.hangup();
        QTRY_COMPARE(station.channels().first().toMap()["viewers"].toInt(),0);
        station.disconnectStation();
        QTRY_VERIFY(!info()["running"].toBool());
        QTRY_VERIFY(!viewer.call.streamingServers().first().toMap()["online"].toBool());
        station.connectStation(host,port,code,false);
        QTRY_VERIFY(station.online());
        QCOMPARE(station.channels().size(),1);
        const auto id=station.channels().first().toMap()["id"].toString();
        QCOMPARE(station.publish(id,"Audio desk",0,1),QString());
        QTRY_VERIFY_WITH_TIMEOUT(info()["running"].toBool(),15000);
        QCOMPARE(info()["id"].toString(),channel);
        QVERIFY(!info()["hasVideo"].toBool());
        station.stop(id);
        QTRY_VERIFY(!info()["running"].toBool() && !station.channels().first().toMap()["busy"].toBool());
        station.remove(id);
        QTRY_VERIFY(station.channels().isEmpty() && info().isEmpty());
        station.disconnectStation();
#ifdef Q_OS_WIN
        // Test opt-in publishing against the temporary DPAPI profile. No
        // desktop capture and no changes to the Windows Run key are needed.
        QTRY_VERIFY(!viewer.call.streamingServers().first().toMap()["online"].toBool());
        {
            Studio publisher;
            publisher.audioUrl=station.audioUrl;
            publisher.videoUrl=station.videoUrl;
            publisher.connectStation(host,port,code,true);
            QTRY_VERIFY(publisher.online() && publisher.remembered());
            QVERIFY(!publisher.resumeOnLaunch());
            publisher.setResumeOnLaunch(true);
            QVERIFY(publisher.resumeOnLaunch());
            QCOMPARE(publisher.publish("","On startup",0,1),QString());
            QTRY_VERIFY_WITH_TIMEOUT(info()["running"].toBool(),15000);
        }
        QTRY_VERIFY(!viewer.call.streamingServers().first().toMap()["online"].toBool());
        Studio resumed;
        resumed.audioUrl=station.audioUrl;
        resumed.videoUrl=station.videoUrl;
        QVERIFY(resumed.resumeOnLaunch());
        resumed.restoreSession();
        QTRY_VERIFY(resumed.online());
        QTRY_VERIFY_WITH_TIMEOUT(info()["running"].toBool(),15000);
        QCOMPARE(resumed.channels().size(),1);
        // Remove the published fixture before the next test inspects the server catalog.
        const auto resumedId=resumed.channels().first().toMap()["id"].toString();
        resumed.stop(resumedId);
        QTRY_VERIFY(!info()["running"].toBool() && !resumed.channels().first().toMap()["busy"].toBool());
        resumed.remove(resumedId);
        QTRY_VERIFY(resumed.channels().isEmpty() && info().isEmpty());
        resumed.disconnectStation();
        Studio disabled;
        QVERIFY(!disabled.resumeOnLaunch());
        disabled.forget();
#endif
#endif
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
        const bool loop=QCoreApplication::arguments().contains("channelAudioSwitch");
        QTRY_COMPARE(viewer.call.channels().size(),loop?2:1);
        QVariantMap info;
        for (const auto &c:viewer.call.channels())
            if (c.toMap()["id"]=="program-a") info=c.toMap();
        QVERIFY(!info.isEmpty());
        QCOMPARE(info["videoLabel"].toString(),QString("H.264"));
        QVERIFY(!info["audioLabel"].toString().contains(inputUrl));
        QVERIFY(!viewer.call.startRecording(nullptr,temp.path()));
        viewer.call.setSpeakerVolume(0);
        QVERIFY(info["handle"].toString().startsWith("live-"));
        viewer.call.refreshChannels(info["handle"].toString());
        QTRY_COMPARE(viewer.call.state(),CallController::State::Watching);
        auto watching=[&] {
            for (const auto &channel:viewer.call.channels())
                if(channel.toMap()["id"]==viewer.call.channelId()) return channel.toMap()["viewers"].toInt();
            return 0;
        };
        QTRY_VERIFY(watching()>0);
        QVERIFY(!viewer.call.channels().first().toMap().contains("viewerNames"));
        QCOMPARE(viewer.call.property("channelAudioChoices").toStringList(),QStringList({"First","Second"}));
        QVideoSink output;
        const auto uid = viewer.participants.index(0).data(ParticipantModel::UserIdRole).toLongLong();
        viewer.call.attachVideoSink(uid,&output);
        auto *peer = viewer.media->findChild<RtcPeer *>();
        QVERIFY(peer);
        int audio = 0, decodedPeak=0;
        connect(viewer.media.get(),&CallEngine::voiceLevel,&output,[&](UserId,int level,bool local) {
            if (!local) decodedPeak=qMax(decodedPeak,level);
        });
        connect(peer,&RtcPeer::rtpReceived,&output,[&](int,const QByteArray &packet) {
            RtpInfo info;
            if (RtpUtil::parse(packet,info) && !info.isRtcp && info.payloadType == RtpPacketizer::OpusPayloadType)
                ++audio;
        });
        QTRY_VERIFY_WITH_TIMEOUT(output.videoFrame().isValid(),15000);
        QTRY_VERIFY(audio > 10);
        auto checkOutput=[&] {
            if (QMediaDevices::defaultAudioOutput().isNull()) return;
            auto *out=viewer.media->findChild<AudioOutput *>();
            QVERIFY(out);
            QTRY_VERIFY(out->bufferedUs()>0);
        };
        checkOutput();
        QVERIFY(viewer.call.recordingAllowed());
        QSignalSpy saved(&viewer.call,&CallController::recordingSaved);
        QSignalSpy errors(&viewer.call,&CallController::errorOccurred);
        QVERIFY(viewer.call.startRecording(nullptr,temp.path()));
        QTest::qWait(3200);
        QVERIFY2(viewer.call.recording(),errors.isEmpty() ? "Recording stopped" : qPrintable(errors.last().first().toString()));
        channelFrame=QVideoFrame(output.videoFrame().toImage());
        auto policy=EnvelopeFactory::event();
        auto *changed=policy.mutable_channel_evt();
        changed->set_change(proto::ChannelEvt::UPDATED);
        auto *channel=changed->mutable_channel();
        channel->set_id("program-a");
        channel->set_name("Preview test");
        channel->set_has_video(true);
        channel->set_has_audio(true);
        channel->set_running(true);
        channel->add_audio_choices("First");
        channel->add_audio_choices("Second");
        channel->set_recording_allowed(false);
        Q_EMIT viewer.network.envelopeReceived(policy);
        QTRY_VERIFY(!viewer.call.recording() && !viewer.call.recordingAllowed());
        checkRecording(saved);
        QVERIFY(!viewer.call.startRecording(nullptr,temp.path()));
        for (int track : {1,0}) {
            viewer.call.selectChannelAudio(track);
            QCOMPARE(viewer.call.property("channelAudioIndex").toInt(),track);
            QSignalSpy received(&output,&QVideoSink::videoFrameChanged);
            QTest::qWait(300);
            audio = decodedPeak = 0;
            QTRY_VERIFY_WITH_TIMEOUT(audio > 20 && received.size() >= 3,5500);
            QTRY_VERIFY(decodedPeak>0);
        }
        viewer.call.leaveChannel();
        stream.write("q");
        QVERIFY(stream.waitForFinished(4000));
        if (loop) {
            QTRY_COMPARE(viewer.call.state(),CallController::State::Idle);
            decodedPeak=0;
            viewer.call.joinChannel("program-loop");
            QTRY_COMPARE(viewer.call.state(),CallController::State::Watching);
            QTRY_VERIFY(watching()>0);
        QVERIFY(!viewer.call.channels().first().toMap().contains("viewerNames"));
            QTRY_VERIFY_WITH_TIMEOUT(decodedPeak>0,8000);
            checkOutput();
            viewer.call.leaveChannel();
        }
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

        // Send synthetic shared stereo through the Opus encoder, SFU and
        // second client's decoder without activating a real input device.
        SourceSpec generated;
        generated.kind=SourceKind::Microphone;
        generated.displayName="Synthetic";
        a.media->setMicrophone(generated);
        a.media->setMicEnabled(true);
        auto samples=makeFrame();
        samples->format=AV_SAMPLE_FMT_FLT;
        samples->sample_rate=48000;
        samples->nb_samples=960;
        av_channel_layout_default(&samples->ch_layout,2);
        QVERIFY(av_frame_get_buffer(samples.get(),0)>=0);
        auto *signal=reinterpret_cast<float *>(samples->data[0]);
        for (int i=0;i<960;++i) signal[2*i]=signal[2*i+1]=float(std::sin(i*0.06544984695)*0.3);
        int remotePeak=0;
        QTimer audio;
        ShareAudioMixer mixer;
        connect(b.media.get(),&CallEngine::voiceLevel,&audio,[&](UserId,int level,bool local) {
            if (!local) remotePeak=qMax(remotePeak,level);
        });
        connect(&audio,&QTimer::timeout,&audio,[&] {
            mixer.append(true,samples.get());
            capture->audioFrame(mixer.take());
        });
        audio.start(20);
        QTRY_VERIFY_WITH_TIMEOUT(remotePeak>0,6000);
        QTest::qWait(350);
        audio.stop();
        b.call.leaveMeeting();
        a.call.leaveMeeting();
        QDir audit(temp.filePath("db/audio-audit"));
        const QStringList filter{QString("*_meetings_*_%1_*.opus").arg(a.session.userId())};
        QTRY_VERIFY(!audit.entryList(filter,QDir::Files).isEmpty());
        const auto path=audit.filePath(audit.entryList(filter,QDir::Files).last());
        QVERIFY(QFileInfo(path).size()>200);
        if (qEnvironmentVariableIsSet("QTMEET_FFMPEG"))
            QCOMPARE(QProcess::execute(qEnvironmentVariable("QTMEET_FFMPEG"),
                {"-nostdin","-v","error","-xerror","-i",path,"-f","null","-"}),0);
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

    void sharedAudioMix() {
        ShareAudioMixer mixer;
        const auto pcm=[](short level,int size) {
            auto f=makeFrame();
            f->format=AV_SAMPLE_FMT_S16;
            f->sample_rate=48000;
            f->nb_samples=size;
            av_channel_layout_default(&f->ch_layout,1);
            if (av_frame_get_buffer(f.get(),0)<0) return FrameRef{};
            std::fill_n(reinterpret_cast<short *>(f->data[0]),size,level);
            return f;
        };
        QVERIFY(!mixer.take());
        mixer.append(false,pcm(5000,1920).get());
        mixer.append(true,pcm(30000,480).get());
        mixer.append(true,pcm(800,1440).get());
        auto out=mixer.take();
        QVERIFY(out);
        QCOMPARE(out->nb_samples,960);
        QCOMPARE(reinterpret_cast<short *>(out->data[0])[0],32767);
        QCOMPARE(reinterpret_cast<short *>(out->data[0])[959],5800);
        mixer.clearMicrophone();
        out=mixer.take();
        QVERIFY(out);
        QCOMPARE(reinterpret_cast<short *>(out->data[0])[0],800);
        QVERIFY(!mixer.take());
        mixer.append(false,pcm(310,9600).get());
        int n=0;
        while (mixer.take()) ++n;
        QCOMPARE(n,5);
        CallEngine disabled(nullptr,nullptr,{});
        disabled.setShareAudio(true);
        QVERIFY(!disabled.shareAudio());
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
        auto native=BandwidthProfile::fromVideoBitrateKbps(1200,true,Mode::Quality);
        native.preserveDetail(3840,2160,1200);
        QCOMPARE(native.width,3840);
        QCOMPARE(native.height,2160);
        QCOMPARE(native.fps,1);
        native.preserveDetail(2561,1441,8000);
        QCOMPARE(native.width,2560);
        QCOMPARE(native.height,1440);
        QVERIFY(native.fps>1 && native.fps<=12);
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
        // Screen capture samples the visible desktop. Check our synthetic
        // target before starting capture on a locked or occluded desktop.
        QRect rect;
        for (auto *screen : QGuiApplication::screens()) {
            source.setScreen(screen);
            source.setPosition(screen->availableGeometry().center() - QPoint(190,120));
            source.raise();
            const HWND handle = reinterpret_cast<HWND>(source.winId());
            auto unobscured = [&] {
                POINT origin{};
                if (!ClientToScreen(handle,&origin)) return false;
                const QRect area(origin.x+40,origin.y+40,180,96);
                for (auto point : {area.center(), area.topLeft(), area.topRight(), area.bottomLeft(), area.bottomRight()}) {
                    if (WindowFromPoint(POINT{point.x(), point.y()}) != handle) return false;
                }
                rect = area;
                return true;
            };
            if (QTest::qWaitFor(unobscured, 1000)) break;
        }
        if (rect.isEmpty()) QSKIP("Screen-area test needs its colored window visible on an unlocked desktop");
        auto spec = DesktopShare::boundedSource(desktop.source("all",-1),rect,desktop.bounds());
        spec.displayName = "Synthetic area";
        spec.options["draw_mouse"] = "0";
        QVERIFY(!spec.location.isEmpty());
        CallEngine engine(nullptr,nullptr,{});
        engine.setCameraEnabled(false);
        engine.setMicEnabled(false);
        engine.setSpeakerEnabled(false);
        QVERIFY(engine.startSession("area-test",true,false));
        QVideoSink sink;
        QVideoSink camera;
        engine.setLocalPreview(&camera);
        engine.setScreenPreview(&sink);
        engine.setCamera(spec);
        QVERIFY(engine.isScreenSharing());
        QTRY_COMPARE_WITH_TIMEOUT(sink.videoFrame().size(),rect.size(),6000);
        QTRY_VERIFY(sink.videoFrame().toImage().pixelColor(90,48).green() > 200);
        engine.setScreenMode(BandwidthProfile::ScreenMode::Responsive);
        source.setColor(Qt::red);
        QTRY_VERIFY_WITH_TIMEOUT(sink.videoFrame().toImage().pixelColor(90,48).red() > 200,6000);
        QCOMPARE(sink.videoFrame().size(),rect.size());
        QVERIFY(!camera.videoFrame().isValid());
        auto *capture = engine.findChild<CaptureSource *>("screenCapture");
        QVERIFY(capture);
        QCOMPARE(capture->videoSpec().options["offset_x"].toInt(),rect.x());
        QCOMPARE(capture->videoSpec().options["offset_y"].toInt(),rect.y());
        engine.setScreenSharing(false);
        QVERIFY(!engine.isScreenSharing());
        QVERIFY(!engine.findChild<CaptureSource *>("screenCapture"));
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
            DesktopShare desktop;
            QQmlComponent preview(&qml,QUrl("qrc:/qml/components/WindowSharePreview.qml"));
            QVERIFY2(preview.isReady(),qPrintable(preview.errorString()));
            std::unique_ptr<QObject> local(preview.createWithInitialProperties({
                {"desktop",QVariant::fromValue(&desktop)},{"targetWindow",QVariant::fromValue(selected)}}));
            QVERIFY2(local,qPrintable(preview.errorString()));
            QTRY_VERIFY(local->property("ready").toBool());
            auto *previewSink=local->property("videoSink").value<QVideoSink *>();
            QVERIFY(previewSink && previewSink->videoFrame().isValid());
            QVERIFY(previewSink->videoFrame().width()<=400);
            QVideoSink cancelled;
            desktop.previewWindow(selected,&cancelled);
            desktop.cancelPreviews();
            QTest::qWait(100);
            QVERIFY(!cancelled.videoFrame().isValid());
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
        engine.setScreenPreview(&preview);
        engine.shareWindow(selected);
        QVERIFY(engine.isScreenSharing());
        QTRY_VERIFY_WITH_TIMEOUT(preview.videoFrame().isValid(),6500);
        auto center = [&] {
            const QImage img = preview.videoFrame().toImage();
            return img.pixelColor(img.width()/2,img.height()/2);
        };
        QTRY_VERIFY(center().green() > 180 && center().red() < 50);
        // Quality tracks the captured pixels, including any non-client frame,
        // at even 4:2:0 dimensions. 1080p is only the pre-capture fallback.
        const auto pixels = preview.videoFrame().size();
        engine.setScreenMode(BandwidthProfile::ScreenMode::Quality);
        QCOMPARE(engine.bandwidthProfile().width, pixels.width() & ~1);
        QCOMPARE(engine.bandwidthProfile().height, pixels.height() & ~1);
        source.setColor(Qt::red);
        QTRY_VERIFY(center().red() > 180 && center().green() < 50);
        engine.setScreenMode(BandwidthProfile::ScreenMode::Responsive);
        QCOMPARE(engine.bandwidthProfile().fps,24);
        auto *presentation=engine.findChild<CaptureSource *>("screenCapture");
        QVERIFY(presentation && presentation!=capture && presentation->capturingWindow());
        SourceSpec synthetic;
        synthetic.kind = SourceKind::Camera;
        synthetic.format = "test";
        engine.setCamera(synthetic);
        engine.setCameraEnabled(true);
        QVERIFY(engine.isScreenSharing() && presentation->capturingWindow());
        engine.setCameraEnabled(false);
        QVERIFY(engine.isScreenSharing() && !capture->isVideoEnabled());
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

    void lateVideoJoin() {
        const auto sets = QByteArray::fromHex("000000016742c01f00000168ce06");
        const auto idr = QByteArray::fromHex("0000000165aabbcc");
        const auto delta = QByteArray::fromHex("00000141ddff");
        H264Headers sender;
        auto unit = sets + idr;
        QVERIFY(sender.prepare(unit));
        QCOMPARE(unit, sets + idr);
        unit = delta;
        QVERIFY(!sender.prepare(unit));
        QCOMPARE(unit, delta);
        unit = idr;
        QVERIFY(sender.prepare(unit));
        H264Headers newViewer;
        QVERIFY(newViewer.prepare(unit)); // second IDR includes both headers
        unit = QByteArray::fromHex("0000016742c020") + idr;
        QVERIFY(!sender.prepare(unit)); // never pair changed SPS with stale PPS

        VideoReceiver receiver;
        receiver.submit(delta, 3000, false);
        QVERIFY(receiver.takeKeyFrameRequest());
        receiver.submit(idr, 6000, true);
        QVERIFY(receiver.takeKeyFrameRequest());
        QVERIFY(receiver.decoderName().isEmpty());
        if (keyframes.contains(480)) {
            QSignalSpy frames(&receiver, &VideoReceiver::frameReady);
            receiver.submit(keyframes.value(480), 9000, true);
            QTRY_COMPARE(frames.size(), 1);
            QVERIFY(!receiver.takeKeyFrameRequest());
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

    void pendingOrder() {
        ChatModel model;
        model.setContext(42,5);
        proto::ChatSend draft;
        draft.set_client_msg_id("first");
        model.appendLocal(draft,1000,{});
        draft.set_client_msg_id("second");
        model.appendLocal(draft,1001,{});
        proto::ChatEvt first,second,third;
        first.set_from_user_id(5);
        first.set_client_msg_id("first");
        first.set_message_id(101);
        second.set_from_user_id(5);
        second.set_client_msg_id("second");
        second.set_message_id(102);
        third.set_from_user_id(7);
        third.set_message_id(103);
        model.appendOrConfirm(second);
        model.prependHistory({first,second,third},false);
        QCOMPARE(model.rowCount(),3);
        for (int i=0;i<3;++i) {
            QCOMPARE(model.rowForMessage(101+i),i);
            QVERIFY(!model.index(i).data(ChatModel::PendingRole).toBool());
        }
    }

    void attachmentExpiry() {
        Client a(port),b(port);
        a.session.registerUser("files_s","Morgan","test");
        b.session.registerUser("files_r","Taylor","test");
        QTRY_VERIFY(a.session.loggedIn() && b.session.loggedIn());
        a.chat.openConversationWith(b.session.userId(),"Taylor");
        b.chat.openConversationWith(a.session.userId(),"Morgan");
        QTRY_VERIFY(a.chat.activeConversationId() && b.chat.activeConversationId());
        const auto path=temp.filePath("quota.txt");
        const auto send=[&](QByteArray bytes) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(bytes),bytes.size());
            file.close();
            a.chat.sendFile(QUrl::fromLocalFile(path));
        };
        send("original");
        QTRY_COMPARE(b.messages.rowCount(),1);
        QVERIFY(!b.messages.index(0).data(ChatModel::FileIdRole).toString().isEmpty());
        // Lower the limit in the private test DB for one upload only.
        {
            auto db=QSqlDatabase::addDatabase("QSQLITE","attachment-expiry");
            db.setDatabaseName(temp.filePath("db/qtmeet.db"));
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("UPDATE plan_price SET storage_free=10"));
            const auto restore=qScopeGuard([&]{ q.exec("UPDATE plan_price SET storage_free=3000000000"); });
            send("updated");
            QTRY_COMPARE(b.messages.rowCount(),2);
            QTRY_VERIFY(b.messages.index(0).data(ChatModel::FileIdRole).toString().isEmpty());
            QVERIFY(b.messages.index(0).data(ChatModel::TextRole).toString().contains("storage limit"));
            QTRY_VERIFY(!b.messages.index(1).data(ChatModel::FileIdRole).toString().isEmpty());
            QTRY_COMPARE(a.session.account()["storageUsed"].toLongLong(),7LL);
        }
        QSqlDatabase::removeDatabase("attachment-expiry");
    }

    void pendingDelivery() {
        Client a(port),b(port);
        a.session.registerUser("outbox_s","Sender","test");
        b.session.registerUser("outbox_r","Recipient","test");
        QTRY_VERIFY(a.session.loggedIn() && b.session.loggedIn());
        const auto sender=a.session.userId(),peer=b.session.userId();
        a.chat.openConversationWith(peer,"Recipient");
        b.chat.openConversationWith(sender,"Sender");
        QTRY_VERIFY(a.chat.activeConversationId() && b.chat.activeConversationId());
        QueuedMessage lost;
        lost.send.set_conversation_id(a.chat.activeConversationId());
        lost.send.set_to_user_id(peer);
        lost.send.set_client_msg_id("lost-ack");
        lost.send.set_text("Only once");
        lost.created=QDateTime::currentMSecsSinceEpoch();
        QVERIFY(a.transfer.store()->saveOutgoing(lost));
        a.session.logout();
        QTRY_VERIFY(!a.session.loggedIn());
        QTest::qWait(150);
        a.session.login("outbox_s","test");
        QTRY_VERIFY(a.session.loggedIn());
        QTRY_COMPARE(b.messages.rowCount(),1);
        QTRY_VERIFY(a.transfer.store()->outgoing().isEmpty());
        const auto first=b.messages.index(0).data(ChatModel::MessageIdRole).toLongLong();
        QVERIFY(first>0);
        // Simulate a restart after the server committed but before local acknowledgement.
        QVERIFY(a.transfer.store()->saveOutgoing(lost));
        a.session.logout();
        QTest::qWait(150);
        QSignalSpy events(&b.network,&NetworkClient::envelopeReceived);
        a.session.login("outbox_s","test");
        QTRY_VERIFY(a.session.loggedIn());
        QTRY_VERIFY(a.transfer.store()->outgoing().isEmpty());
        a.chat.openConversationWith(peer,"Recipient");
        QTRY_COMPARE(a.messages.rowCount(),1);
        QCOMPARE(a.messages.index(0).data(ChatModel::MessageIdRole).toLongLong(),first);
        for (const auto &event:events) QVERIFY(!event.at(0).value<proto::Envelope>().has_chat_evt());
        a.chat.sendText("Follow up");
        QCOMPARE(a.messages.rowCount(),2);
        QVERIFY(a.messages.index(1).data(ChatModel::PendingRole).toBool());
        QCOMPARE(a.transfer.store()->outgoing().size(),1);
        QVERIFY(!a.messages.index(0).data(ChatModel::EndsGroupRole).toBool());
        QTRY_VERIFY(!a.messages.index(1).data(ChatModel::PendingRole).toBool());
        QTRY_COMPARE(b.messages.rowCount(),2);
        QVERIFY(a.transfer.store()->outgoing().isEmpty());
        QObject reader;
        b.chat.setVisibleThread(&reader);
        QTRY_VERIFY(a.messages.index(1).data(ChatModel::SeenRole).toBool());
        b.chat.setVisibleThread(nullptr);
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
        b.session.setChatFocused(&b.chat,true);
        QTRY_COMPARE(a.chat.activePeerPresence(),int(proto::PRESENCE_ONLINE));
        a.chat.personal("BLOCK",peer);
        QTRY_VERIFY(!a.chat.canSend());
        QTRY_COMPARE(a.chat.presenceTimes()[QString::number(peer)].toLongLong(),-1);
        QTRY_COMPARE(b.chat.presenceTimes()[QString::number(a.session.userId())].toLongLong(),-1);
        QTRY_COMPARE(a.chat.activePeerPresence(),int(proto::PRESENCE_OFFLINE));
        QCOMPARE(reminders.count(),1);
        QSignalSpy errors(&b.chat,&ChatController::errorOccurred);
        b.chat.sendText("Rejected");
        QTRY_VERIFY(errors.count()>0);
        QCOMPARE(b.messages.rowCount(),2);
        QVERIFY(!b.messages.index(1).data(ChatModel::FailureRole).toString().isEmpty());
        const auto rejected=b.messages.index(1).data(ChatModel::ClientIdRole).toString();
        b.chat.retryMessage(rejected);
        QTRY_VERIFY(errors.count()>1);
        b.chat.discardFailed(rejected);
        QCOMPARE(b.messages.rowCount(),1);
        QVERIFY(b.transfer.store()->outgoing().isEmpty());
        a.chat.personal("UNBLOCK",peer);
        QTRY_COMPARE(a.chat.activePeerPresence(),int(proto::PRESENCE_ONLINE));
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
        EmojiProvider provider;
        QVERIFY(QFile::exists(":/emoji/noto128.rcc"));
        QVERIFY(!QFile::exists(":/emoji/google32.png"));
        QFile catalogue(":/qml/components/EmojiData.js");
        QVERIFY(catalogue.open(QIODevice::ReadOnly));
        const auto bytes=catalogue.readAll();
        QVERIFY(bytes.count("\n")>3700);
        QVERIFY(!bytes.contains("https://") && !bytes.contains("http://"));
        QQmlEngine engine;
        QQmlComponent roundTrip(&engine);
        roundTrip.setData(R"(
            import QtQuick
            import "qrc:/qml/components/Emoji.js" as Emoji
            QtObject {
                readonly property bool reversible: Array.from(Emoji.symbols.keys()).every(
                    s=>Emoji.expand(Emoji.portable(s),[])===s)
                readonly property var urls: Array.from(Emoji.symbols.keys(), s=>Emoji.source(s,[]))
                readonly property var preview: Emoji.inlineMessage("<img src=bad> 😀👩‍💻❤️",[],19)
                readonly property bool escaped: preview.tokens.length===3 && preview.html.includes("&lt;img") &&
                    preview.html.includes("32-47") && !preview.html.includes("<img src=bad")
                    && !Emoji.inlineMessage(":foo:",[{pattern:"foo",picture:"qrc:/invalid.png"}],19)
                    && Emoji.onlyEmoji("😀 👩‍💻❤️",[]) && !Emoji.onlyEmoji("hello 😀",[])
                readonly property bool clean: !Emoji.entries.some(
                    s=>s.includes("skin tone") || s.startsWith("🇯🇵") || s.startsWith("🇺🇸"))
            }
        )",QUrl("qrc:/emojiCheck.qml"));
        std::unique_ptr<QObject> check(roundTrip.create());
        QVERIFY2(check,qPrintable(roundTrip.errorString()));
        QVERIFY(check->property("reversible").toBool());
        QVERIFY(check->property("escaped").toBool());
        QVERIFY(check->property("clean").toBool());
        const auto urls=check->property("urls").value<QJSValue>().toVariant().toStringList();
        QCOMPARE(urls.size(),3786);
        int count=0;
        for (auto line:bytes.split('\n')) {
            if (!line.startsWith("[\"")) continue;
            line=line.trimmed();
            if (line.endsWith(',')) line.chop(1);
            const auto entry=QJsonDocument::fromJson(line).array();
            QCOMPARE(entry.size(),5);
            const auto key=QString("%1-%2").arg(entry[2].toInt()).arg(entry[3].toInt());
            QVERIFY(count<urls.size());
            QCOMPARE(urls.at(count),"image://emoji/"+key);
            QVERIFY2(provider.requestImage(key,nullptr,{}).size()==QSize(128,128),qPrintable(key));
            ++count;
        }
        QCOMPARE(count,3786);
        QCOMPARE(provider.requestImage("32-47",nullptr,{19,19}).size(),QSize(19,19));
        QCOMPARE(provider.requestImage("32-47/40",nullptr,{}).size(),QSize(40,40));
        QVERIFY(provider.requestImage("999-999",nullptr,{}).isNull());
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

    void navigationAndFiles() {
        Client owner(port),reader(port),other(port);
        owner.session.registerUser("fileowner","File Owner","test","02-29","Team Atlas");
        reader.session.registerUser("filereader","File Reader","test");
        QTRY_VERIFY(owner.session.loggedIn() && reader.session.loggedIn());
        QTRY_COMPARE(owner.session.account()["permissions"].toMap()["organization"].toString(),"Team Atlas");
        QTRY_COMPARE(owner.chat.birthday(),"02-29");
        other.session.login("fileowner","test");
        QTRY_VERIFY(other.session.loggedIn());
        QFile sample(temp.filePath("library/session-check.txt"));
        QVERIFY(sample.open(QIODevice::WriteOnly));
        QCOMPARE(sample.write("available"),9);
        sample.close();
        owner.explorer.openPath("/");
        QTRY_VERIFY(owner.files.rowCount()>=2);
        QUrl url;
        for (int i=0;i<owner.files.rowCount();++i)
            if (owner.files.nameOf(i)=="session-check.txt") url=owner.files.urlOf(i);
        QVERIFY(!url.isEmpty());
        QNetworkAccessManager network;
        for (int iteration=0;iteration<3;++iteration) {
            if (iteration==1) {
                other.session.logout();
                QTRY_VERIFY(!other.session.loggedIn());
                QTest::qWait(200);
            }
            auto *fetch=network.get(QNetworkRequest(url));
            QTRY_VERIFY(fetch->isFinished());
            QCOMPARE(fetch->error(),QNetworkReply::NoError);
            QCOMPARE(fetch->readAll(),"available");
        }
        QVERIFY(sample.remove());
        owner.chat.openConversationWith(reader.session.userId(),"File Reader");
        QTRY_VERIFY(owner.chat.activeConversationId());
        owner.chat.sendText("Root");
        QTRY_VERIFY(owner.messages.latestEditable()["id"].toLongLong()>0);
        const auto root=owner.messages.latestEditable()["id"].toLongLong();
        owner.chat.sendText("Reply",root);
        QTRY_VERIFY(owner.messages.latestEditable()["id"].toLongLong()>root);
        const auto reply=owner.messages.latestEditable()["id"].toLongLong();
        owner.chat.sendText("Nested",reply);
        QTRY_VERIFY(owner.messages.latestEditable()["id"].toLongLong()>reply);
        owner.chat.sendText("Unrelated");
        QTRY_COMPARE(owner.messages.rowCount(),4);
        QSignalSpy thread(&owner.chat,&ChatController::threadReady);
        owner.chat.browseHistory(root);
        QTRY_COMPARE(thread.count(),1);
        const auto rows=thread.first()[1].toList();
        QCOMPARE(rows.size(),3);
        QCOMPARE(rows.last().toMap()["body"].toString(),"Nested");
        QSignalSpy calendar(&owner.chat,&ChatController::calendarReady);
        owner.chat.browseHistory();
        QTRY_COMPARE(calendar.count(),1);
        QCOMPARE(calendar.first().first().toMap().first().toLongLong(),root);
    }

    void sessionPrivacy() {
        Client a(port);
        a.session.registerUser("privacycheck","Privacy","password");
        QTRY_VERIFY(a.session.loggedIn());
        a.session.setIdleMinutes(5);
        a.session.lock();
        QVERIFY(a.session.locked());
        QSignalSpy failed(&a.session,&SessionController::unlockFailed);
        a.session.unlock("wrong");
        QTRY_COMPARE(failed.size(),1);
        QVERIFY(a.session.locked());
        QTest::qWait(3100);
        a.session.unlock("password");
        QTRY_VERIFY(!a.session.locked());
        a.session.setIdleMinutes(0);
    }

    void huddles() {
        Client a(port),b(port),outsider(port);
        a.session.registerUser("creatoruser","Creator","test");
        b.session.registerUser("teamuser","Member","test");
        outsider.session.registerUser("nonmember","Nonmember","test");
        QTRY_VERIFY(a.session.loggedIn() && b.session.loggedIn() && outsider.session.loggedIn());
        QSignalSpy created(&a.chat,&ChatController::spaceCreated);
        a.chat.spaceAction("CREATE",0,0,"Team room",false);
        QTRY_COMPARE(created.size(),1);
        const auto group=created.first().first().toLongLong();
        const auto key=QString::number(group);
        b.chat.spaceAction("APPLY",group);
        auto applied=[&] {
            for (const auto &r:a.chat.spaces())
                if(r.toMap()["id"].toLongLong()==group && r.toMap()["applicants"].toList().size()) return true;
            return false;
        };
        QTRY_VERIFY(applied());
        a.chat.spaceAction("APPROVE",group,b.session.userId());
        auto joined=[&] {
            for (const auto &r:b.chat.spaces())
                if (r.toMap()["id"].toLongLong()==group && r.toMap()["member"].toBool()) return true;
            return false;
        };
        QTRY_VERIFY(joined());
        a.chat.openConversation(group,"Team room");
        b.chat.toggleImportant("c"+key);
        QVERIFY(b.chat.important().contains("c"+key));
        a.chat.sendText("Hi @teamuser, please join");
        QTRY_VERIFY(b.chat.mentioned().contains(key));
        QSignalSpy found(&b.chat,&ChatController::mentionFound);
        b.chat.resolveMention("creatoruser");
        QTRY_COMPARE(found.size(),1);
        QCOMPARE(found.first().first().toLongLong(),a.session.userId());
        b.chat.openConversation(group,"Team room");
        QVERIFY(!b.chat.mentioned().contains(key));
        a.call.createMeeting("Team huddle",false,false,group);
        QTRY_COMPARE(a.call.state(),CallController::State::InMeeting);
        QTRY_COMPARE(b.chat.huddles().size(),1);
        const auto card=b.chat.huddles().firstKey();
        const auto code=b.chat.huddles()[card].toMap()["code"].toString();
        QVERIFY(!code.isEmpty());
        QSignalSpy denied(&outsider.call,&CallController::errorOccurred);
        outsider.call.joinMeeting(code,false,false);
        QTRY_VERIFY(!denied.isEmpty());
        QCOMPARE(outsider.call.state(),CallController::State::Idle);
        b.call.joinMeeting(code,false,false);
        QTRY_COMPARE(b.call.state(),CallController::State::InMeeting);
        QTRY_COMPARE(a.chat.huddles()[card].toMap()["count"].toInt(),2);
        a.call.leaveMeeting();
        QTRY_COMPARE(b.chat.huddles()[card].toMap()["count"].toInt(),1);
        b.call.leaveMeeting();
        QTRY_VERIFY(a.chat.huddles().isEmpty() && b.chat.huddles().isEmpty());
        QSignalSpy expired(&a.call,&CallController::errorOccurred);
        a.call.joinMeeting(code,false,false);
        QTRY_VERIFY(!expired.isEmpty());
        b.chat.toggleImportant("c"+key);
        QVERIFY(!b.chat.important().contains("c"+key));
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
        b.chat.setTyping(true);
        QTRY_COMPARE(a.chat.typingByRoom().value(QString::number(group)).toString(),QString("Sage Jones"));
        QVERIFY(c.chat.typingByRoom().isEmpty());
        QVERIFY(a.chat.typingName().isEmpty());
        c.chat.spaceAction("APPLY",group);
        QTRY_COMPARE(row(a,group)["applicants"].toList().size(),1);
        a.chat.spaceAction("APPROVE",group,c.session.userId());
        QTRY_VERIFY(row(c,group)["writable"].toBool());
        c.chat.openConversation(group,"Product team");
        b.chat.setTyping(false);
        b.chat.setTyping(true);
        c.chat.setTyping(true);
        QTRY_COMPARE(a.chat.typingByRoom().value(QString::number(group)).toString(),QString("2 users"));
        c.chat.setTyping(false);
        QTRY_COMPARE(a.chat.typingByRoom().value(QString::number(group)).toString(),QString("Sage Jones"));
        b.chat.sendText("Meeting notes");
        QTRY_VERIFY(a.chat.typingByRoom().isEmpty());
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
            if (QString(file)=="PlayerPage") {
                const auto saved=shell.playerVolume();
                auto *level=instance->findChild<QObject *>("playerVolume");
                QVERIFY(level);
                level->setProperty("value",0.37);
                QVERIFY(QMetaObject::invokeMethod(level,"moved"));
                QCOMPARE(shell.playerVolume(),0.37);
                std::unique_ptr<QObject> second(view.createWithInitialProperties(props));
                QVERIFY(second);
                QCOMPARE(second->findChild<QObject *>("playerVolume")->property("value").toDouble(),0.37);
                shell.setPlayerVolume(saved);
            }
        }
        for (const auto &effect:{"msg_incoming","call_incoming","call_outgoing"})
            QVERIFY(QFile::exists(QString(":/sounds/%1.wav").arg(effect)));
        engine.load(QUrl("qrc:/qml/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        checkDesktopFrame(window);
        shell.attachWindow(window);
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
        QTRY_VERIFY(a.users.rowCount()>0);
        QCOMPARE(a.users.presenceOf(b.session.userId()),proto::PRESENCE_OFFLINE);
        QObject otherChat;
        b.session.setChatFocused(&b.chat,true);
        QTRY_COMPARE(a.users.presenceOf(b.session.userId()),proto::PRESENCE_ONLINE);
        b.session.setChatFocused(&otherChat,true);
        b.session.setChatFocused(&b.chat,false);
        QCOMPARE(a.users.presenceOf(b.session.userId()),proto::PRESENCE_ONLINE);
        b.session.setChatFocused(&otherChat,false);
        QTRY_COMPARE(a.users.presenceOf(b.session.userId()),proto::PRESENCE_OFFLINE);
        QTRY_VERIFY(a.chat.presenceTimes().value(QString::number(b.session.userId())).toLongLong()>0);
        b.session.setChatFocused(&b.chat,true);
        QTRY_COMPARE(a.users.presenceOf(b.session.userId()),proto::PRESENCE_ONLINE);
        snapshot("compact");
        window->resize(1240, 800);
        snapshot("home");
        if (qEnvironmentVariableIsSet("QTMEET_NOTICES_TEST")) {
            shell.setNotificationsEnabled(true);
            window->requestActivate();
            QTRY_VERIFY(window->isActive());
            auto *stack=item("notificationStack");
            QVERIFY(stack);
            for (int i=1;i<=4;++i)
                Q_EMIT a.chat.incomingMessage("River Chen",QString("Project update %1").arg(i),0,b.session.userId(),"River Chen");
            QTest::qWait(350);
            QCOMPARE(stack->property("count").toInt(),3);
            QCOMPARE(QGuiApplication::focusWindow(),window);
            QSet<int> positions;
            QQuickWindow *latest=nullptr;
            for (auto *w:QGuiApplication::topLevelWindows()) {
                if (!w->isVisible() || w->objectName()!="messageNotification") continue;
                positions.insert(w->y());
                if (w->property("body")=="Project update 4") latest=qobject_cast<QQuickWindow *>(w);
            }
            QCOMPARE(positions.size(),3);
            QVERIFY(latest);
            latest->grabWindow().save("notification.png");
            QTest::mouseClick(latest,Qt::LeftButton,Qt::NoModifier,QPoint(100,42));
            QTRY_COMPARE(a.chat.activePeerId(),qint64(b.session.userId()));
            shell.setNotificationsEnabled(false);
            QTRY_COMPARE(stack->property("count").toInt(),0);
            QCOMPARE(warnings.count(),0);
            return;
        }
        QTRY_COMPARE(a.session.account()["price"].toInt(),100);
        QVERIFY(QMetaObject::invokeMethod(item("nav6"),"click"));
        QTRY_VERIFY(item("walletPage")->property("visible").toBool());
        QTRY_VERIFY(!a.session.accountBusy());
        QTRY_VERIFY(item("storageUsage") && item("storageUsage")->property("text").toString().contains("3 GB"));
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
            QVERIFY(seed.exec(QString("UPDATE wallets SET credits=50000 WHERE uid=%1").arg(a.session.userId())));
            QVERIFY(seed.exec(QString("INSERT INTO collectibles(title,asset,media,supply,original_price) VALUES('Night sky','%1','image',10,25)").arg(asset)));
            QVERIFY(seed.exec("INSERT INTO inventory(item,seller,owned,listed,price) VALUES(1,0,10,10,25)"));
            QVERIFY(seed.exec("INSERT INTO custom_emoji(pattern,glyph,picture) VALUES('myrocket','🚀','')"));
            QFile artwork(":/emoji/tiles/32-47.png");
            QVERIFY(artwork.open(QIODevice::ReadOnly));
            QVERIFY(seed.prepare("INSERT INTO custom_emoji(pattern,glyph,picture) VALUES('teamface','',?)"));
            seed.addBindValue("data:image/png;base64,"+QString::fromLatin1(artwork.readAll().toBase64()));
            QVERIFY(seed.exec());
            db.close();
        }
        QSqlDatabase::removeDatabase("wallet-fixture");
        a.session.accountAction({});
        QTRY_COMPARE(a.session.account()["credits"].toInt(),500);
        QVERIFY(QMetaObject::invokeMethod(item("walletTab-1"),"click"));
        QTRY_VERIFY(item("giftCard-0"));
        snapshot("gift-grid");
        auto *card=qobject_cast<QQuickItem *>(item("giftCard-0"));
        QVERIFY(card);
        QTest::mouseClick(window,Qt::RightButton,{},card->mapToScene({48,48}).toPoint());
        QTRY_VERIFY(item("giftActions")->property("visible").toBool());
        snapshot("gift-actions");
        QVERIFY(QMetaObject::invokeMethod(item("giftActions"),"close"));
        QTRY_VERIFY(!item("giftActions")->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(item("giftCard-0"),"click"));
        QTRY_VERIFY(item("giftDetails")->property("visible").toBool());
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
        QTRY_VERIFY(item("giftCard-0"));
        QTRY_VERIFY(item("giftCard-1"));
        snapshot("gift-grid");
        QVERIFY(QMetaObject::invokeMethod(item("giftCard-0"),"click"));
        QTRY_VERIFY(item("giftDetails")->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(item("listGift"),"click"));
        QTRY_VERIFY(item("listPrice") && item("listPrice")->property("visible").toBool());
        item("listPrice")->setProperty("text","45");
        snapshot("gift-listing");
        QVERIFY(QMetaObject::invokeMethod(item("saveListing"),"click"));
        QTRY_COMPARE(a.session.account()["items"].toList().first().toMap()["listed"].toInt(),1);
        QTRY_VERIFY(!a.session.accountBusy());
        snapshot("collection");
        QTRY_VERIFY(item("giftCard-0")->property("listed").toBool());
        QVERIFY(!item("giftCard-1")->property("listed").toBool());
        QTRY_VERIFY(!b.session.accountBusy());
        b.session.accountAction({});
        const auto seesListing=[&] {
            for (const auto &offer:b.session.account()["offers"].toList()) {
                const auto row=offer.toMap();
                if (row["seller"].toULongLong()==a.session.userId() && row["price"].toInt()==45) return true;
            }
            return false;
        };
        QTRY_VERIFY(seesListing());
        QVERIFY(QMetaObject::invokeMethod(item("walletTab-1"),"click"));
        QTRY_VERIFY(item("giftCard-1"));
        QTRY_COMPARE(item("giftCard-1")->property("seller").toULongLong(),a.session.userId());
        item("giftPriceOrder")->setProperty("currentIndex",1);
        QTRY_COMPARE(item("giftCard-0")->property("seller").toULongLong(),a.session.userId());
        snapshot("gift-grid");
        QVERIFY(QMetaObject::invokeMethod(item("giftCard-0"),"click"));
        QTRY_VERIFY(item("giftDetails")->property("visible").toBool());
        QTRY_VERIFY(item("buyGift-"+QString::number(a.session.userId())));
        snapshot("market-resale");
        QVERIFY(QMetaObject::invokeMethod(item("walletTab-0"),"click"));
        QVERIFY(QMetaObject::invokeMethod(item("buyPremium"),"click"));
        QTRY_VERIFY(item("confirmPayment") && item("confirmPayment")->property("visible").toBool());
        QVERIFY(item("renewPremium")->property("checked").toBool());
        snapshot("buy-premium");
        QVERIFY(QMetaObject::invokeMethod(item("confirmPayment"),"click"));
        QTRY_COMPARE(a.session.account()["credits"].toInt(),350);
        QCOMPARE(a.session.account()["renewal"].toInt(),100);
        QTRY_VERIFY(!a.session.accountBusy());
        a.session.accountAction({{"op","BADGE"},{"badge",QStringLiteral("🔥")}});
        QTRY_COMPARE(a.session.account()["badge"].toString(),QStringLiteral("🔥"));
        QTRY_VERIFY(!a.session.accountBusy());
        QCOMPARE(b.session.account()["credits"].toInt(),0);
        QVERIFY(QMetaObject::invokeMethod(item("walletTab-0"),"click"));
        QTRY_COMPARE(item("walletBalance")->property("text").toString(),QStringLiteral("350 credits"));
        snapshot("premium");
        // Keep both laurel branches centered even with odd pixel widths.
        QQmlComponent profile(&engine,QUrl("qrc:/qml/components/Avatar.qml"));
        std::unique_ptr<QObject> portrait(profile.createWithInitialProperties({{"userId",a.session.userId()}}));
        QVERIFY2(portrait,qPrintable(profile.errorString()));
        auto *face=qobject_cast<QQuickItem *>(portrait.get());
        QVERIFY(face && face->property("framed").toBool());
        auto *crown=face->findChild<QQuickItem *>("premiumFrame");
        QVERIFY(crown);
        for (int edge : {32,42,52,82,128}) {
            face->setProperty("size",edge);
            QTRY_COMPARE(crown->property("status").toInt(),1);
            const auto center=crown->mapToItem(face,{crown->width()/2,crown->height()/2});
            QVERIFY(qAbs(center.x()-edge/2.0)<0.5 && qAbs(center.y()-edge/2.0)<0.5);
        }
        QTRY_VERIFY(!a.session.accountBusy());
        const auto frameFile=temp.filePath("frame.png");
        QVERIFY(QFile::copy(":/qml/theme/Laurel.png",frameFile));
        a.session.accountAction({{"op","OVERLAY"},{"preset",12},{"source",QUrl::fromLocalFile(frameFile)},
                                  {"scale",1.1},{"x",0.12},{"y",-0.1}});
        QTRY_VERIFY(crown->property("source").toString().startsWith("data:image/png;base64,"));
        QTRY_VERIFY(qAbs(crown->width()-128*1.1)<0.1);
        const auto mapped=crown->mapToItem(face,{crown->width()/2,crown->height()/2});
        QVERIFY(qAbs(mapped.x()-128*0.62)<0.1 && qAbs(mapped.y()-128*0.4)<0.1);
        QTRY_VERIFY(!a.session.accountBusy());
        a.session.accountAction({{"op","OVERLAY"},{"preset",6}});
        QTRY_VERIFY(crown->property("source").toString().endsWith("frames/6.svg"));
        QTRY_COMPARE(crown->property("status").toInt(),1);
        QTRY_VERIFY(!a.session.accountBusy());
        a.session.accountAction({{"op","OVERLAY"},{"preset",0}});
        QTRY_VERIFY(crown->property("source").toString().endsWith("Laurel.png"));
        portrait.reset();
        QVERIFY(QMetaObject::invokeMethod(item("nav0"),"click"));
        QVERIFY(QMetaObject::invokeMethod(item("openSettings"), "click"));
        QTRY_VERIFY(item("settingsDialog")->property("visible").toBool());
        QVERIFY(item("chooseFrame"));
        QVERIFY(QMetaObject::invokeMethod(item("chooseFrame"),"click"));
        QTRY_VERIFY(item("framePicker")->property("visible").toBool());
        QTest::qWait(260);
        snapshot("avatar-frames");
        QVERIFY(QMetaObject::invokeMethod(item("framePicker"),"close"));
        QVERIFY(item("startAtLogin"));
        QVERIFY(!item("startAtLogin")->property("enabled").toBool());
        auto *shortcut=qobject_cast<QQuickItem *>(item("showShortcut"));
        QVERIFY(shortcut);
        shortcut->forceActiveFocus();
        QTest::keyClick(window,Qt::Key_K,Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(shortcut->property("text").toString(),"Ctrl+Shift+K");
        QTest::keyClick(window,Qt::Key_Backspace);
        QVERIFY(shortcut->property("text").toString().isEmpty());
        snapshot("preferences");
        QVERIFY(item("chooseBirthday"));
        QVERIFY(QMetaObject::invokeMethod(item("chooseBirthday"),"click"));
        QTRY_VERIFY(item("birthdayCalendar")->property("visible").toBool());
        snapshot("birthday-calendar");
        QVERIFY(QMetaObject::invokeMethod(item("birthdayCalendar"),"close"));
        QVERIFY(QMetaObject::invokeMethod(item("settingsDialog"), "close"));
        QVERIFY(QMetaObject::invokeMethod(item("spacesPopup"),"createNew",Q_ARG(QVariant,QVariant(false))));
        QTRY_VERIFY(item("spacesPopup")->property("visible").toBool());
        QVERIFY(item("newSpaceIdentity"));
        item("newSpaceName")->setProperty("text","Design team");
        item("newSpaceIdentity")->setProperty("text","@River");
        QTRY_VERIFY(item("newSpaceIdentity")->property("checked").toBool());
        QVERIFY(!item("newSpaceIdentity")->property("valid").toBool());
        item("newSpaceIdentity")->setProperty("text","@Design_team");
        QTRY_VERIFY(item("newSpaceIdentity")->property("valid").toBool());
        auto *members=qobject_cast<QQuickItem *>(item("initialMembersSearch"));
        QVERIFY(members && members->isVisible());
        members->forceActiveFocus();
        members->setProperty("text","@riv");
        QTRY_VERIFY(item("initialMembersResults") && item("initialMembersResults")->property("count").toInt()==1);
        snapshot("invite-search");
        QTest::keyClick(window,Qt::Key_Return);
        QTRY_COMPARE(item("initialMembers")->property("text").toString(),"river");
        QVERIFY(QMetaObject::invokeMethod(item("spacePrivacy"),"click"));
        QTRY_VERIFY(item("spacePrivacy")->property("text").toString().startsWith("Private"));
        snapshot("new-group");
        QVERIFY(QMetaObject::invokeMethod(item("spacesPopup"),"close"));
        QVERIFY(QMetaObject::invokeMethod(item("multiGroups"),"createNew"));
        QTRY_VERIFY(item("multiGroups")->property("editing").toBool());
        snapshot("new-multi-group");
        QVERIFY(QMetaObject::invokeMethod(item("multiGroups"),"close"));
        a.chat.openConversationWith(b.session.userId(), b.session.displayName());
        QTRY_VERIFY(a.chat.activeConversationId());
        QVERIFY(QMetaObject::invokeMethod(item("nav1"),"click"));
        QTRY_VERIFY(item("sendGift")->property("visible").toBool());
        auto *avatar=qobject_cast<QQuickItem *>(item("peerAvatar"));
        QVERIFY(avatar);
        QTRY_VERIFY(!b.session.accountBusy());
        b.session.accountAction({{"op","AVATAR"},{"source",QUrl::fromLocalFile(temp.filePath("db/blobs/collectibles/"+asset))}});
        QTRY_VERIFY(avatar->property("picture").toString().startsWith("data:image/png;base64,"));
        snapshot("people");
        const auto originalPhoto=avatar->property("picture").toString();
        QTRY_VERIFY(!b.session.accountBusy());
        b.session.accountAction({{"op","AVATAR"},{"source",QUrl("image://emoji/32-47")}});
        QTRY_VERIFY(avatar->property("picture").toString()!=originalPhoto && avatar->property("picture").toString().startsWith("data:image/png;base64,"));
        QTRY_VERIFY(!b.session.accountBusy());
        b.session.accountAction({{"op","AVATAR"}});
        QTRY_VERIFY(avatar->property("picture").toString().isEmpty());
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
        QTRY_COMPARE(b.session.account()["credits"].toDouble(),11.76);
        QSignalSpy gifts(&a.session,&qm::SessionController::giftsReady);
        a.session.requestGifts(b.session.userId());
        QTRY_VERIFY(!gifts.isEmpty());
        QCOMPARE(gifts.last().at(2).toList().size(),1);
        QVERIFY(QMetaObject::invokeMethod(item("sharedToggle"),"click"));
        QTRY_COMPARE(item("profileGifts")->property("count").toInt(),1);
        snapshot("gift-info");
        QVERIFY(QMetaObject::invokeMethod(item("sharedToggle"),"click"));
        QVERIFY(QMetaObject::invokeMethod(item("nav0"),"click"));
        a.chat.sendText("Hi @river, are you free for a call?");
        QTRY_COMPARE(b.chats.rowCount(), 2);
        b.chat.openConversationWith(a.session.userId(), a.session.displayName());
        QTRY_COMPARE(b.messages.rowCount(), 1);
        {
            QTRY_VERIFY(item("messageBody-0"));
            auto *body=qobject_cast<QQuickItem *>(item("messageBody-0"));
            QTRY_VERIFY(body && body->isVisible() && body->width()>40);
            QTest::qWait(200);
            const auto linkPoint=body->mapToScene({34,body->height()/2}).toPoint();
            QTest::mouseMove(window,linkPoint);
            QTRY_COMPARE(body->property("hoveredLink").toString(),QString("mention:river"));
            QSignalSpy contactHit(&a.chat,&ChatController::mentionFound);
            QTest::mouseClick(window,Qt::LeftButton,{},linkPoint);
            QTRY_COMPARE(contactHit.count(),1);
            QTRY_VERIFY(item("mentionProfile")->property("visible").toBool());
            snapshot("contact-link");
            QCOMPARE(item("mentionProfile")->property("peer").toLongLong(),b.session.userId());
            QVERIFY(QMetaObject::invokeMethod(item("mentionProfile"),"close"));
            auto *calendar=item("chatCalendar");
            QVERIFY(calendar);
            const auto day=QDate::currentDate().toString(Qt::ISODate);
            QVERIFY(QMetaObject::invokeMethod(calendar,"showDate",Q_ARG(QVariant,QVariant(day))));
            QTRY_VERIFY(calendar->property("visible").toBool());
            QTRY_VERIFY(calendar->property("dates").toMap().contains(day));
            QTRY_VERIFY(item("calendar-"+day) && item("calendar-"+day)->property("enabled").toBool());
            snapshot("chat-calendar");
            QVERIFY(QMetaObject::invokeMethod(calendar,"close"));
            auto *thread=item("replyThread");
            QVERIFY(thread);
            const auto root=b.messages.index(0).data(ChatModel::MessageIdRole);
            QVERIFY(QMetaObject::invokeMethod(thread,"showThread",Q_ARG(QVariant,root)));
            QTRY_VERIFY(item("threadInput") && item("threadInput")->property("visible").toBool());
            snapshot("reply-thread");
            QVERIFY(QMetaObject::invokeMethod(thread,"close"));
            QVERIFY(QMetaObject::invokeMethod(item("multiGroups"),"open"));
            QTRY_VERIFY(item("multiGroups")->property("visible").toBool());
            snapshot("multi-groups");
            QVERIFY(QMetaObject::invokeMethod(item("multiGroups"),"close"));
        }
        auto exerciseEmoji=[&] {
            const auto smile=QStringLiteral("\U0001F600");
            QImage photo(48,48,QImage::Format_RGB32);
            photo.fill(Qt::red);
            // A rich clipboard can advertise both Unicode and a raster fallback.
            const int previous=b.messages.rowCount();
            const auto files=a.chat.shared("image",50).size();
            auto *mime=new QMimeData;
            mime->setText(smile);
            mime->setImageData(photo);
            QGuiApplication::clipboard()->setMimeData(mime);
            auto *composer=qobject_cast<QQuickItem *>(item("composer"));
            QVERIFY(composer);
            QCOMPARE(QGuiApplication::clipboard()->text(),smile);
            QVERIFY(QGuiApplication::clipboard()->mimeData()->hasImage());
            window->requestActivate();
            composer->forceActiveFocus();
            QTRY_VERIFY(composer->hasActiveFocus());
            QTest::keyClick(window,Qt::Key_V,Qt::ControlModifier);
            QTRY_COMPARE(composer->property("text").toString(),smile);
            QVERIFY(!item("mainChatThread")->property("hasImage").toBool());
            QTest::keyClick(window,Qt::Key_Return);
            QTRY_COMPARE(b.messages.rowCount(),previous+1);
            QCOMPARE(b.messages.index(previous).data(ChatModel::TextRole).toString(),smile);
            QVERIFY(b.messages.index(previous).data(ChatModel::FileIdRole).toString().isEmpty());
            const auto last="lastMessage-"+QString::number(a.chat.activeConversationId());
            QTRY_VERIFY(item(last) && item(last)->property("text").toString().contains("image://emoji/32-47"));
            QTest::qWait(350);
            snapshot("emoji-preview");
            const auto mixed=QStringLiteral("Nice work 😀 👩‍💻 ❤️");
            b.chat.sendText(mixed);
            QTRY_COMPARE(a.messages.index(previous+1).data(ChatModel::TextRole).toString(),mixed);
            QTRY_VERIFY(item(last) && item(last)->property("text").toString().contains("Nice work")
                        && item(last)->property("text").toString().count("image://emoji/")==3);
            QTest::qWait(350);
            snapshot("emoji-mixed");
            // A catalog picture should round-trip solely as its short code.
            const auto custom=QStringLiteral(":teamface:");
            composer->setProperty("text",custom);
            composer->forceActiveFocus();
            QTest::keyClick(window,Qt::Key_Return);
            QTRY_COMPARE(b.messages.rowCount(),previous+3);
            QCOMPARE(b.messages.index(previous+2).data(ChatModel::TextRole).toString(),custom);
            QVERIFY(b.messages.index(previous+2).data(ChatModel::FileIdRole).toString().isEmpty());
            QTRY_VERIFY(item(last) && item(last)->property("text").toString().contains("data:image/png;base64,"));
            QCOMPARE(a.chat.shared("image",50).size(),files);
            QSqlDatabase sql=QSqlDatabase::addDatabase("QSQLITE","emoji-text-storage");
            sql.setDatabaseName(temp.filePath("db/qtmeet.db"));
            QVERIFY(sql.open());
            {
                QSqlQuery stored(sql);
                stored.prepare("SELECT text,file_id FROM messages WHERE id=?");
                for (int offset : {0,2}) {
                    stored.bindValue(0,b.messages.index(previous+offset).data(ChatModel::MessageIdRole));
                    QVERIFY(stored.exec() && stored.next());
                    QCOMPARE(stored.value(0).toString(),offset==0 ? smile : custom);
                    QVERIFY(stored.value(1).toString().isEmpty());
                    stored.finish();
                }
            }
            sql.close();
            sql=QSqlDatabase();
            QSqlDatabase::removeDatabase("emoji-text-storage");
        };
        if (QGuiApplication::platformName()=="offscreen" && qEnvironmentVariableIsSet("QTMEET_EMOJI_TEST")) {
            exerciseEmoji();
            return;
        }
        if (qEnvironmentVariableIsSet("QTMEET_SCROLL_TEST")) {
            auto *input=qobject_cast<QQuickItem *>(item("composer"));
            auto *list=qobject_cast<QQuickItem *>(item("messageList"));
            QVERIFY(input && list);
            window->requestActivate();
            input->forceActiveFocus();
            QTRY_VERIFY(input->hasActiveFocus());
            QStringList burst;
            for (int i=0;i<24;++i) {
                const auto body=QString("burst %1  <b>test</b> & %2").arg(i).arg(i%2 ? "plain" : "😀");
                burst.append(body);
                input->setProperty("text",body);
                QTest::keyClick(window,Qt::Key_Return);
            }
            QTRY_COMPARE_WITH_TIMEOUT(b.messages.rowCount(),1+burst.size(),15000);
            QTRY_VERIFY(a.messages.index(burst.size()).data(ChatModel::MessageIdRole).toLongLong()>0);
            QCOMPARE(a.messages.rowCount(),1+burst.size());
            for (int i=0;i<burst.size();++i) {
                QCOMPARE(a.messages.index(1+i).data(ChatModel::TextRole).toString(),burst.at(i));
                QCOMPARE(b.messages.index(1+i).data(ChatModel::TextRole).toString(),burst.at(i));
            }
            QTest::qWait(450);
            QVERIFY(QMetaObject::invokeMethod(list,"positionViewAtEnd"));
            snapshot("chat-burst");
            auto *body=item("messageBody-24");
            QVERIFY(body);
            QString plain;
            QVERIFY(QMetaObject::invokeMethod(body,"getText",Q_RETURN_ARG(QString,plain),Q_ARG(int,0),
                                               Q_ARG(int,body->property("length").toInt())));
            QCOMPARE(plain,burst.last());
            qInfo()<<"BENCH 24 rapid sends verified in order on both clients";
            const auto room=a.chat.activeConversationId();
            const auto peer=b.session.userId();
            {
                auto db=QSqlDatabase::addDatabase("QSQLITE","history-load");
                db.setDatabaseName(temp.filePath("db/qtmeet.db"));
                QVERIFY(db.open());
                QSqlQuery seed(db);
                QVERIFY(seed.exec("INSERT INTO notices(id,title,body,attachments,updated_ms) VALUES('demo','Local network service · Maintenance at 8 AM','Schedule','[]',1798099200000),('other','Second notice','Details','[]',1798012800000)"));
                QVERIFY(QDir().mkpath(temp.filePath("db/blobs/notices")));
                QImage banner(400,240,QImage::Format_RGB32);
                banner.fill(Qt::cyan);
                QVERIFY(banner.save(temp.filePath("db/blobs/notices/19ed803d-be7f-4fca-91df-54bd69f886ef.png")));
                banner.fill(Qt::red);
                QVERIFY(banner.save(temp.filePath("db/blobs/notices/29ed803d-be7f-4fca-91df-54bd69f886ef.png")));
                QVERIFY(seed.exec(R"(UPDATE notices SET attachments='[{"asset":"19ed803d-be7f-4fca-91df-54bd69f886ef.png","name":"First.png","image":true},{"asset":"29ed803d-be7f-4fca-91df-54bd69f886ef.png","name":"Second.png","image":true}]' WHERE id='demo')"));
                QVERIFY(seed.prepare("WITH RECURSIVE seq(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM seq WHERE i<100000) "
                    "INSERT INTO messages(conversation_id,from_user,client_msg_id,text,timestamp_ms) "
                    "SELECT ?,?, 'scroll-'||i, 'History '||i, ?+i*1000 FROM seq"));
                seed.addBindValue(qint64(room));
                seed.addBindValue(qint64(peer));
                seed.addBindValue(QDateTime::currentMSecsSinceEpoch()-100000000);
                QVERIFY2(seed.exec(),qPrintable(seed.lastError().text()));
            }
            QSqlDatabase::removeDatabase("history-load");
            QTRY_VERIFY(!a.session.accountBusy());
            const QString asset="d23b803d-be7f-4fca-91df-54bd69f886ef.bin";
            QVERIFY(QDir().mkpath(temp.filePath("db/blobs/notices")));
            QFile dataFile(temp.filePath("db/blobs/notices/"+asset));
            QVERIFY(dataFile.open(QIODevice::WriteOnly));
            QCOMPARE(dataFile.write("document"),8);
            dataFile.close();
            QNetworkAccessManager downloads;
            auto link=a.session.noticeUrl(asset);
            QVERIFY(!link.isEmpty());
            auto *document=downloads.get(QNetworkRequest(link));
            QTRY_VERIFY(document->isFinished());
            QCOMPARE(document->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),200);
            QCOMPARE(document->readAll(),QByteArray("document"));
            link.setQuery(QString());
            auto *noAccess=downloads.get(QNetworkRequest(link));
            QTRY_VERIFY(noAccess->isFinished());
            QCOMPARE(noAccess->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),403);
            a.session.accountAction({});
            QTRY_VERIFY(item("headerAnnouncement") && item("headerAnnouncement")->property("visible").toBool());
            QTRY_COMPARE(item("noticeHeadline")->property("text").toString(),QString("Local network service · Maintenance at 8 AM"));
            QVERIFY(QMetaObject::invokeMethod(item("headerNoticeButton"),"click"));
            QTRY_VERIFY(item("noticeArticle")->property("visible").toBool());
            auto *carousel=qobject_cast<QQuickItem *>(item("noticeCarousel"));
            QVERIFY(carousel);
            QTRY_COMPARE(carousel->property("slide").toInt(),0);
            snapshot("notice-client");
            QTest::mouseDClick(window,Qt::LeftButton,{},carousel->mapToScene(carousel->boundingRect().center()).toPoint());
            QTRY_VERIFY(floating("ImageView"));
            auto *gallery=floating("ImageView");
            QTRY_COMPARE(gallery->property("mediaName").toString(),"First.png");
            QVERIFY(QMetaObject::invokeMethod(gallery->findChild<QObject *>("nextImage"),"click"));
            QTRY_COMPARE(gallery->property("mediaName").toString(),"Second.png");
            gallery->close();
            QTRY_VERIFY(!floating("ImageView"));
            QTRY_COMPARE_WITH_TIMEOUT(item("noticeHeadline")->property("text").toString(),QString("Second notice"),6500);
            QVERIFY(QMetaObject::invokeMethod(item("headerNoticeButton"),"click"));
            QTRY_VERIFY(item("articleTitle"));
            QCOMPARE(item("articleTitle")->property("text").toString(),QString("Second notice"));
            QVERIFY(QMetaObject::invokeMethod(item("nav0"),"click"));
            QVERIFY(item("chatsUnread"));
            QCOMPARE(item("chatsUnread")->property("total").toInt(),a.chats.totalUnread());
            a.chat.openConversationWith(peer,b.session.displayName());
            QTRY_VERIFY(a.messages.rowCount()>=50);
            QTest::qWait(400);
            QCOMPARE(a.messages.index(a.messages.rowCount()-1).data(ChatModel::TextRole).toString(),"History 100000");
            const int before=a.messages.rowCount();
            QVERIFY(before<=150);
            const auto top=list->property("originY").toReal()+300;
            list->setProperty("contentY",top);
            QVERIFY(QMetaObject::invokeMethod(list,"forceLayout"));
            auto *anchor=qobject_cast<QQuickItem *>(item("chatRow-12"));
            QVERIFY(anchor);
            const qreal y=anchor->mapToScene({0,0}).y();
            QTRY_COMPARE(a.messages.rowCount(),before+100);
            QTest::qWait(150);
            auto *after=qobject_cast<QQuickItem *>(item("chatRow-112"));
            QVERIFY(after);
            const qreal drift=qAbs(after->mapToScene({0,0}).y()-y);
            qInfo()<<"BENCH auto page"<<before<<"->"<<a.messages.rowCount()<<"anchor drift px"<<drift;
            QVERIFY(drift<3);

            // Keep mouse capture while the view prepends a second page, then
            // reverse direction without pressing the new, smaller thumb.
            auto *scroll=qobject_cast<QQuickItem *>(item("chatScroll"));
            QVERIFY(scroll);
            const auto handle=scroll->property("visualPosition").toReal()+scroll->property("visualSize").toReal()/2;
            const QPoint grip=scroll->mapToScene({scroll->width()/2,scroll->height()*handle}).toPoint();
            QTest::mousePress(window,Qt::LeftButton,{},grip);
            QVERIFY(scroll->property("pressed").toBool());
            const QPoint nearTop=scroll->mapToScene({scroll->width()/2,scroll->height()*scroll->property("visualSize").toReal()/2+8}).toPoint();
            QTest::mouseMove(window,nearTop,50);
            QTRY_COMPARE(a.messages.rowCount(),before+200);
            QTest::qWait(120);
            QVERIFY(scroll->property("pressed").toBool());
            const auto anchored=list->property("contentY").toReal();
            QTest::mouseMove(window,nearTop+QPoint(0,44),50);
            QTRY_VERIFY(list->property("contentY").toReal()>anchored+30);
            QTest::mouseRelease(window,Qt::LeftButton,{},nearTop+QPoint(0,44));
            QVERIFY(!scroll->property("pressed").toBool());
            // Stress the same QML view with every row resident, independently
            // of network timing. The pages above exercise the real server.
            a.messages.clear();
            a.messages.setContext(room,a.session.userId());
            QElapsedTimer timer;
            timer.start();
            const auto base=QDateTime::currentMSecsSinceEpoch()-100000000;
            for (int last=100000;last>0;last-=100) {
                QList<proto::ChatEvt> page;
                page.reserve(100);
                for (int i=last-99;i<=last;++i) {
                    auto &m=page.emplaceBack();
                    m.set_conversation_id(room);
                    m.set_message_id(i);
                    m.set_client_msg_id(std::to_string(i));
                    m.set_timestamp_ms(base+i*1000);
                    m.set_from_user_id((i/4)%2 ? peer : a.session.userId());
                    m.set_text(QString("Message %1%2").arg(i).arg(i%9 ? "" : " 😀\nAnother line").toStdString());
                }
                a.messages.prependHistory(page,false);
            }
            QCOMPARE(a.messages.rowCount(),100000);
            for (int i=1;i<=100000;i+=317) QCOMPARE(a.messages.rowForMessage(i),i-1);
            qInfo()<<"BENCH 100000 model rows in 1000 pages ms"<<timer.elapsed();
            QVERIFY(QMetaObject::invokeMethod(list,"positionViewAtBeginning"));
            QTest::qWait(300);
            auto *content=list->property("contentItem").value<QQuickItem *>();
            QVERIFY(content);
            int peak=0;
            QList<double> times;
            const qreal start=list->property("contentY").toReal();
            for (int i=1;i<=150;++i) {
                timer.restart();
                list->setProperty("contentY",start+42*i);
                QCoreApplication::processEvents();
                const auto frame=window->grabWindow();
                times.append(timer.nsecsElapsed()/1e6);
                QVERIFY(!frame.isNull());
                int count=0;
                for (auto *child:content->childItems())
                    if (child->objectName().startsWith("chatRow-")) ++count;
                QVERIFY(count>0);
                peak=qMax(peak,count);
            }
            std::sort(times.begin(),times.end());
            qInfo()<<"BENCH 150 x 42px scroll incl. grab ms median"<<times[75]<<"p95"<<times[142]
                   <<"max"<<times.last()<<"peak row delegates"<<peak<<"window"<<window->size();
            QVERIFY(peak<200);
            QVERIFY(list->property("contentY").toReal()>start+6000);
            QVERIFY(QMetaObject::invokeMethod(list,"positionViewAtEnd"));
            QTRY_VERIFY(item("chatRow-99999"));
            snapshot("scroll-end");
            for (int i=100;i<180;++i) {
                auto path=temp.filePath("library/folder"+QString::number(i));
                if (i==143) path+="/child";
                QVERIFY(QDir().mkpath(path));
            }
            QVERIFY(QMetaObject::invokeMethod(item("nav3"),"click"));
            auto *tree=item("folderTree");
            QVERIFY(tree);
            QTRY_COMPARE(tree->property("count").toInt(),82);
            const auto scrollTop=[&] {return tree->property("contentY").toReal()-tree->property("originY").toReal();};
            tree->setProperty("contentY",tree->property("originY").toReal()+40*46);
            QTest::qWait(150);
            const auto offset=scrollTop();
            QVERIFY(offset>1000);
            const auto branch=QStringLiteral("branch-/folder143");
            QTRY_VERIFY(item(branch));
            QVERIFY(QMetaObject::invokeMethod(item(branch),"click"));
            QTRY_COMPARE(tree->property("count").toInt(),83);
            QTRY_COMPARE(a.explorer.currentPath(),QString("/folder143"));
            QTest::qWait(120);
            QVERIFY(qAbs(scrollTop()-offset)<1);
            QVERIFY(item(branch+"/child"));
            snapshot("folder-expanded");
            QVERIFY(QMetaObject::invokeMethod(item(branch),"click"));
            QTRY_COMPARE(tree->property("count").toInt(),82);
            QTest::qWait(150);
            QVERIFY(qAbs(scrollTop()-offset)<1);
            qInfo()<<"BENCH tree toggle at offset"<<offset<<"drift"<<scrollTop()-offset;
            QCOMPARE(warnings.count(),0);
            return;
        }
        b.chat.setTyping(true);
        const auto typingRow="typing-"+QString::number(b.chat.activeConversationId());
        QTRY_VERIFY(item(typingRow) && item(typingRow)->property("visible").toBool());
        QCOMPARE(item(typingRow)->property("sender").toString(),QString("River Chen"));
        snapshot("typing-list");
        QSignalSpy sounds(&a.chat,&ChatController::messageArrived);
        b.chat.sendText("Yes! Let's go over the design notes together.");
        QTRY_COMPARE(sounds.size(),1);
        QTRY_VERIFY(a.chat.typingName().isEmpty());
        auto *tone=qobject_cast<QMediaPlayer *>(item("messageSound"));
        QVERIFY(tone);
        QTRY_VERIFY(tone->hasAudio());
        QTRY_COMPARE(a.messages.rowCount(), 2);
        a.chat.sendText("Great. I'll share my screen.\nSee you in a minute!");
        QTRY_COMPARE(b.messages.rowCount(), 3);
        {
            auto *input=qobject_cast<QQuickItem *>(item("composer"));
            QVERIFY(input);
            input->forceActiveFocus();
            QTRY_VERIFY(input->hasActiveFocus());
            QTRY_VERIFY(a.messages.latestEditable()["id"].toLongLong()==b.messages.index(2).data(ChatModel::MessageIdRole).toLongLong());
            const auto click=input->mapToScene({30,12}).toPoint();
            QContextMenuEvent context(QContextMenuEvent::Mouse,click,window->mapToGlobal(click));
            QCoreApplication::sendEvent(window,&context);
            QTRY_VERIFY(item("composerContext") && item("composerContext")->property("visible").toBool());
            snapshot("text-menu");
            QTest::keyClick(window,Qt::Key_Escape);
            QTRY_VERIFY(!item("composerContext")->property("visible").toBool());
            input->forceActiveFocus();
            const auto original=a.messages.latestEditable()["body"].toString();
            QTest::keyClick(window,Qt::Key_Up);
            QTRY_COMPARE(input->property("text").toString(),original);
            input->setProperty("text",QStringLiteral("Revised from the keyboard"));
            QTest::keyClick(window,Qt::Key_Return);
            QTRY_COMPARE(b.messages.index(2).data(ChatModel::TextRole).toString(),"Revised from the keyboard");
            QTRY_VERIFY(a.messages.index(2).data(ChatModel::EditedRole).toBool());
            QCOMPARE(a.messages.rowCount(),3);
            QTest::keyClick(window,Qt::Key_Up);
            input->setProperty("text",original);
            QTest::keyClick(window,Qt::Key_Return);
            QTRY_COMPARE(b.messages.index(2).data(ChatModel::TextRole).toString(),original);
            QTRY_VERIFY(input->property("text").toString().isEmpty());
        }
        snapshot("thread");
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) {
            const auto peerId=b.session.userId();
            const auto day=QDate::currentDate();
            auto fixture=[&](int row, bool mine, int days, QTime time, QString text, bool read=false) {
                proto::ChatEvt evt;
                evt.set_conversation_id(a.chat.activeConversationId());
                evt.set_message_id(9000+row);
                evt.set_from_user_id(mine?a.session.userId():peerId);
                evt.set_text(text.toStdString());
                evt.set_timestamp_ms(QDateTime(day.addDays(days),time).toMSecsSinceEpoch());
                evt.set_seen(read);
                a.messages.appendOrConfirm(evt);
            };
            a.messages.clear();
            a.messages.setContext(a.chat.activeConversationId(),a.session.userId());
            fixture(0,true,-2,{9,40},"hi",true);
            fixture(1,true,-2,{9,40},"wsg, g?",true);
            fixture(2,true,-1,{0,15},"hallo",true);
            fixture(3,false,-1,{16,22},"?");
            fixture(4,true,0,{4,31},"Hello");
            fixture(5,true,0,{4,31},"How are you");
            proto::ChatSend draft;
            draft.set_text("First line\nThis message is still waiting for confirmation.");
            draft.set_client_msg_id("preview-pending");
            a.messages.appendLocal(draft,QDateTime(day,QTime(6,16)).toMSecsSinceEpoch(),{});
            QCOMPARE(a.messages.index(0).data(ChatModel::EndsGroupRole).toBool(),false);
            QVERIFY(a.messages.index(1).data(ChatModel::EndsGroupRole).toBool());
            QVERIFY(a.messages.index(2).data(ChatModel::StartsGroupRole).toBool());
            QTest::qWait(340);
            snapshot("chat-delivery");
            for (const auto &[idx, icon] : QList<QPair<int,QString>>{{0,"receipt"},{4,"sent"},{6,"clock"}}) {
                auto *glyph = item(QString("delivery-%1").arg(idx));
                QVERIFY(glyph);
                QCOMPARE(glyph->property("name").toString(),icon);
            }
            auto *thread=item("mainChatThread");
            QVERIFY(thread);
            thread->setProperty("chosen", QVariantMap{{"9005",true}});
            QTRY_COMPARE(thread->property("selectedCount").toInt(),1);
            QTest::qWait(250);
            snapshot("chat-selection");
            thread->setProperty("chosen", QVariantMap{});
            fixture(7,true,0,{7,7},QStringLiteral("😀"),true);
            QTest::qWait(350);
            // Pending local rows remain after all confirmed messages.
            const auto symbolRow=a.messages.rowForMessage(9007);
            const auto symbolBubble=QString("bubble-%1").arg(symbolRow);
            snapshot("single-emoji");
            QTRY_VERIFY(item(symbolBubble) && item(symbolBubble)->property("color").value<QColor>().alpha()==0);
            thread->setProperty("chosen",QVariantMap{{"9007",true}});
            QTRY_VERIFY(item(symbolBubble)->property("color").value<QColor>().alpha()==255);
            thread->setProperty("chosen",QVariantMap{});
            for (int i=8;i<42;++i)
                fixture(i,i%2==1,0,{7,i},QString("Message %1").arg(i));
            auto *history=item("messageList");
            QVERIFY(history);
            QTest::qWait(350);
            QVERIFY(QMetaObject::invokeMethod(history,"positionViewAtEnd"));
            QTRY_COMPARE(history->property("currentSection").toString(),day.toString(Qt::ISODate));
            snapshot("chat-sticky");
            auto *middle=qobject_cast<QQuickItem *>(item("chatMiddle"));
            QVERIFY(middle);
            const auto center=middle->mapToScene({middle->width()/2,middle->height()/2}).toPoint();
            const auto bottom=history->property("contentY").toReal();
            QTest::mousePress(window,Qt::MiddleButton,{},center);
            QTest::mouseMove(window,center-QPoint(0,98),30);
            QTRY_VERIFY(history->property("contentY").toReal()<bottom-2);
            QTest::mouseRelease(window,Qt::MiddleButton,{},center-QPoint(0,98));
            QVERIFY(!middle->property("scrolling").toBool());
            QTest::mouseClick(window,Qt::MiddleButton,{},center);
            QVERIFY(middle->property("latched").toBool());
            const auto start=history->property("contentY").toReal();
            QTest::mouseMove(window,center+QPoint(0,92),30);
            QTRY_VERIFY(history->property("contentY").toReal()>start);
            QTest::mouseClick(window,Qt::LeftButton,{},center+QPoint(0,92));
            QVERIFY(!middle->property("scrolling").toBool());
            const auto stopped=history->property("contentY").toReal();
            QTest::qWait(80);
            QCOMPARE(history->property("contentY").toReal(),stopped);
            QTest::mouseClick(window,Qt::MiddleButton,{},center);
            QVERIFY(middle->property("latched").toBool());
            QTest::mouseClick(window,Qt::MiddleButton,{},center+QPoint(0,92));
            QVERIFY(!middle->property("scrolling").toBool());
            auto *bar=qobject_cast<QQuickItem *>(item("chatScroll"));
            QVERIFY(bar);
            const auto thumb=bar->property("visualPosition").toReal()+bar->property("visualSize").toReal()/2;
            const auto grip=bar->mapToScene({bar->width()/2,bar->height()*thumb}).toPoint();
            QTest::mousePress(window,Qt::LeftButton,{},grip);
            QVERIFY(bar->property("pressed").toBool());
            QTest::mouseMove(window,grip-QPoint(0,100),50);
            QTest::mouseRelease(window,Qt::LeftButton,{},grip-QPoint(0,100));
            QTRY_VERIFY(history->property("contentY").toReal()<bottom-10);
            a.chat.openConversationWith(peerId,b.session.displayName());
            QTRY_COMPARE(a.messages.rowCount(),3);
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
            search->setProperty("text","design notes");
            QTRY_VERIFY(item("searchHit-0"));
            QVERIFY(QMetaObject::invokeMethod(item("searchHit-0"),"click"));
            QTRY_VERIFY(a.chat.searchAnchor());
            QTest::mouseClick(window,Qt::LeftButton,{},avatar->mapToScene({18,18}).toPoint());
            QTRY_VERIFY(item("personProfile")->property("visible").toBool());
            QVERIFY(QMetaObject::invokeMethod(item("personProfile-action-0"),"click"));
            QTRY_VERIFY(!item("personProfile")->property("visible").toBool());
            QTRY_VERIFY(search->property("text").toString().isEmpty());
            QTRY_VERIFY(!a.chat.searchAnchor());
            QTRY_COMPARE(a.messages.rowCount(),3);
            QVERIFY(QMetaObject::invokeMethod(item("searchInChat"),"click"));
            QVERIFY(!item("searchMine"));
            QVERIFY(search->property("text").toString().isEmpty());
            search->setProperty("text","design notes");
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
            const auto second=a.messages.index(1).data(ChatModel::MessageIdRole).toLongLong();
            a.chat.pinMessage(second,true);
            QTRY_COMPARE(a.chat.messagePins().size(),2);
            QTRY_VERIFY(item("managePins") && item("managePins")->property("visible").toBool());
            QVERIFY(QMetaObject::invokeMethod(item("managePins"),"click"));
            QTRY_VERIFY(item("pinMessageGrip-1"));
            snapshot("pin-order");
            auto *grip=qobject_cast<QQuickItem *>(item("pinMessageGrip-0"));
            auto *next=qobject_cast<QQuickItem *>(item("pinMessageGrip-1"));
            QVERIFY(grip && next);
            const auto start=grip->mapToScene({12,12}).toPoint(), end=next->mapToScene({12,12}).toPoint();
            QTest::mousePress(window,Qt::LeftButton,{},start);
            QVERIFY(grip->property("pressed").toBool());
            QTest::mouseMove(window,(start+end)/2,28);
            QTest::mouseMove(window,end,28);
            snapshot("pin-drag");
            QVERIFY(grip->property("moving").toBool());
            QCOMPARE(grip->property("destination").toInt(),1);
            QTest::mouseRelease(window,Qt::LeftButton,{},end);
            QTRY_COMPARE(a.chat.messagePins().first().toMap()["id"].toLongLong(),pin);
            QVERIFY(QMetaObject::invokeMethod(item("pinPopup"),"close"));
            a.chat.pinMessage(second,false);
            a.chat.pinMessage(pin,false);
            QTRY_VERIFY(a.chat.messagePins().isEmpty());
            QTRY_VERIFY(a.messages.latestPin().isEmpty());
            QTRY_VERIFY(a.chats.rowCount()>=2);
            const auto one=a.chats.index(0).data(ConversationModel::ConversationIdRole).toLongLong();
            const auto two=a.chats.index(1).data(ConversationModel::ConversationIdRole).toLongLong();
            a.chat.movePin(two,0);
            a.chat.movePin(one,0);
            QTRY_VERIFY(item("pinGrip-"+QString::number(two)));
            QTest::qWait(140);
            auto *chatGrip=qobject_cast<QQuickItem *>(item("pinGrip-"+QString::number(one)));
            auto *chatTarget=qobject_cast<QQuickItem *>(item("pinGrip-"+QString::number(two)));
            QVERIFY(chatGrip && chatTarget);
            const auto from=chatGrip->mapToScene({12,12}).toPoint(), to=chatTarget->mapToScene({12,12}).toPoint();
            QTest::mousePress(window,Qt::LeftButton,{},from);
            QTest::mouseMove(window,(from+to)/2,28);
            QTest::mouseMove(window,to,28);
            QTest::mouseRelease(window,Qt::LeftButton,{},to);
            QTRY_COMPARE(a.chat.pins().first(),QString::number(two));
            a.chat.movePin(one,-1);
            a.chat.movePin(two,-1);
        }
        {
            auto *input = qobject_cast<QQuickItem *>(item("composer"));
            auto *toggle = qobject_cast<QQuickItem *>(item("emojiToggle"));
            QVERIFY(input && toggle);
            QTRY_VERIFY(window->isActive());
            input->forceActiveFocus();
            QTRY_VERIFY(input->hasActiveFocus());
            input->setProperty("text","word:rocket");
            input->setProperty("cursorPosition",11);
            QTRY_VERIFY(item("completions")->property("visible").toBool());
            QTest::keyClick(window,Qt::Key_Tab);
            QTRY_COMPARE(input->property("text").toString(),QStringLiteral("word🚀"));
            QTRY_VERIFY(item("composerEmoji-4"));
            input->setProperty("text",QStringLiteral("@river hello 🚀😀"));
            input->setProperty("cursorPosition",input->property("text").toString().size());
            QTRY_VERIFY(item("composerEmoji-13"));
            QTest::qWait(180);
            snapshot("inline-draft");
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
            QVERIFY(QMetaObject::invokeMethod(input,"selectAll"));
            QTest::keyClick(window,Qt::Key_C,Qt::ControlModifier);
            QCOMPARE(QGuiApplication::clipboard()->text(),QStringLiteral("Hi :rocket:"));
            QTest::keyClick(window,Qt::Key_V,Qt::ControlModifier);
            QCOMPARE(input->property("text").toString(),QStringLiteral("Hi 🚀"));
            input->setProperty("text",":s");
            input->setProperty("cursorPosition",2);
            QTRY_VERIFY(item("completions")->property("visible").toBool());
            QCOMPARE(item("completions")->property("height").toInt(),54);
            snapshot("emoji-complete");
            input->setProperty("text", "@riv");
            input->setProperty("cursorPosition", 4);
            QTRY_VERIFY(item("completions")->property("visible").toBool());
            QTRY_VERIFY(item("mentionAvatar") && qobject_cast<QQuickItem *>(item("mentionAvatar"))->isVisible());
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
        // Reactions change bubble height and bottom alignment. Use the current
        // location after each layout instead of clicking a stale screen point.
        const auto bubblePoint = [&] {
            auto *bubble=qobject_cast<QQuickItem *>(item("bubble-0"));
            return bubble->mapToScene({bubble->width()/2,12}).toPoint();
        };
        QTest::mouseClick(window,Qt::RightButton,{},bubblePoint());
        QTRY_VERIFY(item("messageActions") && item("messageActions")->property("visible").toBool());
        QTest::qWait(320);
        snapshot("reaction-picker");
        auto *editAction=item("editMessage");
        QVERIFY(editAction && editAction->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(editAction,"click"));
        QTRY_COMPARE(item("composer")->property("text").toString(),a.messages.index(0).data(ChatModel::TextRole).toString());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(item("composer")->property("text").toString().isEmpty());
        QTest::mouseClick(window,Qt::RightButton,{},bubblePoint());
        QTRY_VERIFY(item("messageActions")->property("visible").toBool());
        {
            auto clickAt = [&](const char *name, int x=-1) {
                auto *control=qobject_cast<QQuickItem *>(item(name));
                QVERIFY(control && control->isVisible());
                const auto p=control->mapToScene({x<0 ? control->width()/2 : qreal(x),control->height()/2}).toPoint();
                QVERIFY(window->contentItem()->contains(p));
                QTest::mouseClick(window,Qt::LeftButton,{},p);
            };
            auto wheel = [&](const char *name) {
                auto *control=qobject_cast<QQuickItem *>(item(name));
                QVERIFY(control && control->isVisible());
                const auto p=control->mapToScene({control->width()/2,control->height()/2}).toPoint();
                QWheelEvent event(p,window->mapToGlobal(p),{},{0,-120},Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
                QCoreApplication::sendEvent(window,&event);
            };
            wheel("quickReactions");
            QTRY_VERIFY(item("quickReactions")->property("contentX").toReal()>10);
            clickAt("expandReactions");
            QTRY_VERIFY(item("reactionGrid") && item("reactionGrid")->property("count").toInt()>1000);
            QTest::qWait(250);
            snapshot("reaction-expanded");
            wheel("reactionShortcuts");
            QTRY_VERIFY(item("reactionShortcuts")->property("contentX").toReal()>10);
            clickAt("reactionTab-3");
            QTRY_VERIFY(item("reactionGrid")->property("count").toInt()<1000);
            clickAt("reactionSearch",15);
            QTRY_VERIFY(item("reactionSearch")->property("activeFocus").toBool());
            wheel("reactionSearch");
            QTRY_VERIFY(item("reactionGrid")->property("contentY").toReal()>10);
            item("reactionSearch")->setProperty("text","no-such-emoji-123");
            QTRY_COMPARE(item("reactionGrid")->property("count").toInt(),0);
            clickAt("clearReactionSearch");
            for (const char ch : QByteArray("dolphin")) QTest::keyClick(window,ch);
            QTRY_COMPARE(item("reactionGrid")->property("count").toInt(),1);
            snapshot("reaction-search");
            QTest::keyClick(window,Qt::Key_Return);
            QTRY_COMPARE(a.messages.index(0).data(ChatModel::MyReactionRole).toString(),QStringLiteral("🐬"));
            QTRY_COMPARE(b.messages.index(0).data(ChatModel::ReactionsRole).toList().size(),1);
            QTRY_VERIFY(!item("messageActions")->property("visible").toBool());
            QTest::mouseClick(window,Qt::RightButton,{},bubblePoint());
            QTRY_VERIFY(item("messageActions")->property("visible").toBool());
            clickAt("expandReactions");
            QTRY_VERIFY(item("reaction-🐬"));
            QTest::qWait(220);
            clickAt("reaction-🐬");
            QTRY_VERIFY(b.messages.index(0).data(ChatModel::ReactionsRole).toList().isEmpty());
            QTRY_VERIFY(!item("messageActions")->property("visible").toBool());
            QTRY_VERIFY(a.messages.index(0).data(ChatModel::ReactionsRole).toList().isEmpty());
            QTest::qWait(180);
            QTest::mouseClick(window,Qt::RightButton,{},bubblePoint());
            QTRY_VERIFY(item("messageActions")->property("visible").toBool());
            QTest::qWait(250);
            clickAt("selectMessage");
            QTRY_COMPARE(item("mainChatThread")->property("selectedCount").toInt(),1);
            QTRY_VERIFY(!item("messageActions")->property("visible").toBool());
            QTest::keyClick(window,Qt::Key_Escape);
            QTRY_COMPARE(item("mainChatThread")->property("selectedCount").toInt(),0);
            QTest::qWait(250);
            QTest::mouseClick(window,Qt::RightButton,{},bubblePoint());
            QTest::qWait(300);
        }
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
            auto *icon=qobject_cast<QQuickItem *>(item("reactionIcon"));
            auto *mini=qobject_cast<QQuickItem *>(item("reactionAvatar"));
            QVERIFY(icon && mini);
            QCOMPARE(mini->property("userId").toLongLong(),qint64(a.session.userId()));
            QVERIFY(!mini->property("framed").toBool());
            QVERIFY(!mini->findChild<QQuickItem *>("premiumFrame"));
            for (auto *part : {icon,mini})
                QCOMPARE(part->mapToItem(chip,part->boundingRect().center()).y(),chip->height()/2);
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
        shell.setNotificationsEnabled(true);
        auto *stack=item("notificationStack");
        QVERIFY(stack);
        for (int n=0;n<5;n++) Q_EMIT a.chat.incomingMessage("Notification",QString::number(n));
        QTRY_COMPARE(stack->property("count").toInt(),3);
        QTest::qWait(260);
        int visibleNotices=0;
        for (auto *w : QGuiApplication::topLevelWindows()) {
            if (w->objectName()!="messageNotification" || !w->isVisible()) continue;
            ++visibleNotices;
            QVERIFY(w->property("body").toString().toInt()>=2);
        }
        QCOMPARE(visibleNotices,3);
        shell.setNotificationsEnabled(false);
        QTRY_COMPARE(stack->property("count").toInt(),0);
        QVERIFY(!shell.notificationsEnabled());
        shell.setNotificationsEnabled(true);
        a.session.lock();
        QTRY_VERIFY(item("privacyLock")->property("visible").toBool());
        const auto importantKey="p"+QString::number(b.session.userId());
        a.chat.toggleImportant(importantKey);
        b.chat.sendText("Private note @jules");
        QTRY_VERIFY(a.chat.mentioned().contains(QString::number(a.chat.activeConversationId())));
        auto *bubble=qobject_cast<QQuickWindow *>(item("importantNotification"));
        QVERIFY(bubble);
        QTRY_VERIFY(bubble->isVisible());
        QTest::mouseClick(bubble,Qt::LeftButton,{},QPoint(50,50));
        QTRY_VERIFY(!bubble->isVisible());
        QVERIFY(a.session.locked());
        snapshot("privacy-lock");
        a.session.unlock("test");
        QTRY_VERIFY(!a.session.locked());
        QTRY_VERIFY(window->isActive());
        QTRY_VERIFY(a.chat.visibleThread());
        QTRY_VERIFY(a.chat.mentioned().isEmpty());
        a.chat.toggleImportant(importantKey);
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
        QCOMPARE(item("home")->property("currentNav").toInt(),3);
        item("folderSearch")->setProperty("text","unmatched");
        QTRY_COMPARE(item("folderTiles")->property("count").toInt(),0);
        item("folderSearch")->setProperty("text","ALB");
        QTRY_COMPARE(item("folderTiles")->property("count").toInt(),1);
        QCOMPARE(a.explorer.folderTree().size(), 2);
        QVERIFY(a.explorer.folderTree().first().toMap()["expandable"].toBool());
        QVERIFY(!a.explorer.folderTree().last().toMap()["expandable"].toBool());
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
        QTRY_VERIFY(item("pauseIndicator")->property("visible").toBool());
        QTest::keyClick(window,Qt::Key_Right);
        QTRY_VERIFY(player->position()>=4950);
        QTest::keyClick(window,Qt::Key_Left);
        QTRY_VERIFY(player->position()<1700);
        const auto oldVolume=shell.playerVolume();
        QTest::keyClick(window,Qt::Key_Down);
        QTRY_COMPARE(shell.playerVolume(),qMax(0.0,oldVolume-0.05));
        QTest::keyClick(window,Qt::Key_Up);
        QTRY_COMPARE(shell.playerVolume(),qMin(1.0,qMax(0.0,oldVolume-0.05)+0.05));
        QTest::keyClick(window,Qt::Key_Space);
        QTRY_COMPARE(player->playbackState(),QMediaPlayer::PlayingState);
        QTest::keyClick(window,Qt::Key_Space);
        QTRY_COMPARE(player->playbackState(),QMediaPlayer::PausedState);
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
        QVERIFY(photo.save(temp.filePath("library/other.png")));
        {
            QPdfWriter pdf(temp.filePath("library/plan.pdf"));
            QPainter p(&pdf);
            p.drawImage(QRect(0, 0, pdf.width(), pdf.height()/3), photo);
            QVERIFY(pdf.newPage());
            p.drawText(QPoint(300,300),"Second page");
        }
        a.explorer.goUp();
        QTRY_COMPARE(a.explorer.currentPath(), "/");
        QTRY_COMPARE(a.files.rowCount(), 4);
        for (int i = 0; i < 4; ++i) {
            if (a.files.isDir(i) || a.files.nameOf(i)=="other.png") continue;
            a.explorer.selectEntry(i);
            QTRY_VERIFY_WITH_TIMEOUT(!a.explorer.selection().value("loading").toBool(), 8000);
            const auto cover = a.explorer.selection().value("image").toUrl();
            QVERIFY(cover.isLocalFile());
            QVERIFY(!QImage(cover.toLocalFile()).isNull());
            snapshot(a.files.nameOf(i).endsWith(".pdf") ? "pdf" : "photo");
            a.explorer.openEntry(i);
            QTRY_VERIFY(floating("ImageView"));
            auto *viewer = floating("ImageView");
            QVERIFY(viewer != mainWindow);
            if (a.files.nameOf(i).endsWith(".pdf")) {
                auto *next=viewer->findChild<QQuickItem *>("nextPdfPage");
                QVERIFY(next);
                QTRY_VERIFY(next->isEnabled());
                QVERIFY(QMetaObject::invokeMethod(next,"click"));
                QTRY_VERIFY(!next->isEnabled());
                viewer->close();
                QTRY_VERIFY(!floating("ImageView"));
                continue;
            }
            QTest::qWait(300);
            if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) viewer->grabWindow().save("image-window.png");
            auto *nextImage=viewer->findChild<QQuickItem *>("nextImage");
            QVERIFY(nextImage && nextImage->isVisible());
            QVERIFY(QMetaObject::invokeMethod(nextImage,"click"));
            QTRY_COMPARE(viewer->property("mediaName").toString(),"other.png");
            QTest::qWait(160);
            auto *vp=viewer->findChild<QQuickItem *>("imageViewport");
            QVERIFY(vp);
            const QPoint cursor(212,178);
            for(int i=1;i<=2;++i) {
                const auto p=vp->mapToScene(cursor).toPoint();
                QWheelEvent event(p,viewer->mapToGlobal(p),{},{0,120},Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
                QCoreApplication::sendEvent(viewer,&event);
                const double ratio=i==1 ? 1.2 : 1.44;
                QTRY_VERIFY(qAbs(vp->property("contentX").toDouble()-cursor.x()*(ratio-1))<1.5);
                QTRY_VERIFY(qAbs(vp->property("contentY").toDouble()-cursor.y()*(ratio-1))<1.5);
            }
            auto *page=viewer->findChild<QQuickItem *>("ImageView");
            QVERIFY(page);
            const auto p=vp->mapToScene(cursor).toPoint();
            QWheelEvent out(p,viewer->mapToGlobal(p),{},{0,-1200},Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
            QCoreApplication::sendEvent(viewer,&out);
            QTRY_COMPARE(page->property("zoom").toReal(),0.5);
            QCOMPARE(vp->property("contentX").toReal(),0.0);
            QCOMPARE(vp->property("contentY").toReal(),0.0);
            QVERIFY(QMetaObject::invokeMethod(viewer->findChild<QObject *>("imageFullscreen"),"click"));
            QTRY_COMPARE(viewer->visibility(),QWindow::FullScreen);
            auto *close=viewer->findChild<QQuickItem *>("closeImage");
            QTRY_VERIFY(close && close->isVisible());
            QVERIFY(QMetaObject::invokeMethod(close,"click"));
            QTRY_VERIFY(!floating("ImageView"));
        }
        const auto clip = qEnvironmentVariable("QTMEET_TEST_VIDEO");
        if (!clip.isEmpty()) {
            QVERIFY(QFile::copy(clip, temp.filePath("library/clip.mp4")));
            QVERIFY(QFile::copy(clip, temp.filePath("library/next.mp4")));
            a.explorer.refresh();
            QTRY_COMPARE(a.files.rowCount(), 6);
            int row = 0;
            while (row < 6 && a.files.nameOf(row) != "clip.mp4") ++row;
            QVERIFY(row < 6);
            QTRY_VERIFY(item("fileTile-"+QString::number(row)));
            auto *tile=qobject_cast<QQuickItem *>(item("fileTile-"+QString::number(row)));
            const auto center=tile->mapToScene(tile->boundingRect().center()).toPoint();
            QTest::mouseClick(window,Qt::LeftButton,{},center);
            QCOMPARE(item("folderTiles")->property("currentIndex").toInt(),row);
            QVERIFY(!item("previewPlayer") && !floating("PlayerPage"));
            snapshot("folder-video");
            QTest::mouseDClick(window,Qt::LeftButton,{},center);
            QTRY_VERIFY(floating("PlayerPage"));
        window = floating("PlayerPage");
        QVERIFY(window != mainWindow);
        QTRY_VERIFY(item("PlayerPage"));
            auto *movie = qobject_cast<QMediaPlayer *>(item("mediaPlayer"));
            QVERIFY(movie);
            QTRY_VERIFY(movie->hasVideo());
            QTRY_VERIFY(movie->position() > 600);
            QVERIFY(movie->videoSink()->videoFrame().isValid());
            QTRY_VERIFY(!a.explorer.bufferedRanges(movie).isEmpty());
            auto *cache=dynamic_cast<const qm::PlaybackCache *>(movie->sourceDevice());
            QVERIFY(cache);
            if (qEnvironmentVariableIsSet("QTMEET_TEST_PATTERN")) QTRY_VERIFY(cache->indexed());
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
            QCOMPARE(item("folderVideos")->property("text").toString(),"2");
            QVERIFY(QMetaObject::invokeMethod(item("nextVideo"),"click"));
            QTRY_COMPARE(window->property("mediaName").toString(),"next.mp4");
            QTRY_VERIFY(qobject_cast<QMediaPlayer *>(item("mediaPlayer"))->hasVideo());
            QVERIFY(QMetaObject::invokeMethod(item("folderVideos"),"click"));
            snapshot("video-list");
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
        QTRY_VERIFY(floating("CallView"));
        auto *dialing=floating("CallView")->findChild<QMediaPlayer *>("callTone");
        QVERIFY(dialing);
        QTRY_VERIFY(dialing->source().fileName()=="call_outgoing.wav" && dialing->hasAudio());
#ifdef QM_HAVE_DATACHANNEL
        TestPeer alice(a.network, callId), bob(b.network, callId);
#endif
        b.call.acceptCall();
        QTRY_COMPARE(a.call.state(), CallController::State::InCall);
        QTRY_VERIFY(floating("CallView"));
        window = floating("CallView");
        QVERIFY(item("CallView"));
        QTRY_VERIFY(dialing->source().isEmpty());
        snapshot("call");
        const QSize regularSize=window->size();
        window->resize(520,470);
        QTest::qWait(120);
        snapshot("call-small");
        for (auto name : {"micToggle","cameraSources","volumeSlider","recordSession","toggleChat","shareScreen","endSession"}) {
            auto *control=qobject_cast<QQuickItem *>(item(name));
            QVERIFY2(control && control->isVisible() && control->width()>=20,name);
            const auto pos=control->mapToScene({0,0});
            QVERIFY2(pos.x()>=0 && pos.x()+control->width()<=window->width(),name);
        }
        window->resize(regularSize);
        QTest::qWait(120);
        QVERIFY(item("volumeSlider") && item("volumeSlider")->property("visible").toBool());
        for (const auto name : {"micSources","cameraSources"}) {
            QVERIFY(item(name));
            QVERIFY(QMetaObject::invokeMethod(item(name),"click"));
            QTRY_VERIFY(item("sourceMenu") && item("sourceMenu")->property("visible").toBool());
            if (QString(name)=="micSources") snapshot("mic-select");
            QVERIFY(QMetaObject::invokeMethod(item("sourceMenu"),"close"));
        }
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
        {
            auto *stage=qobject_cast<QQuickItem *>(item("callStage"));
            QVERIFY(stage);
            QSignalSpy saved(&a.call,&CallController::recordingSaved);
            QVERIFY(a.call.startRecording(stage,temp.path()));
            QTRY_VERIFY(!b.call.recordingPeers().isEmpty());
            QTest::qWait(1200);
            snapshot("call-recording");
            a.call.stopRecording();
            QTRY_VERIFY(b.call.recordingPeers().isEmpty());
            checkRecording(saved);
        }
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
        const auto callGeometry=window->geometry();
        doubleClick("callStage");
        QTRY_VERIFY(item("callStage")->property("focused").toBool());
        QCOMPARE(window->geometry(),callGeometry);
        QTest::qWait(520);
        doubleClick("callStage");
        QTRY_VERIFY(!item("callStage")->property("focused").toBool());
        QCOMPARE(window->geometry(),callGeometry);
        QVERIFY(QMetaObject::invokeMethod(item("shareScreen"),"click"));
        QTRY_VERIFY(item("shareDesktop") && item("shareDesktop")->property("visible").toBool());
        QVERIFY(!item("confirmSharing")->property("enabled").toBool());
        if (QGuiApplication::platformName()=="offscreen") {
            // Populate a full grid with local UI fixtures without opening desktop windows.
            auto *picker=item("sharePicker");
            QVERIFY(picker);
            const QStringList titles{"Project brief","Design review","Team chat","People","Settings","Gift shop"};
            const QStringList images{"pdf","player","thread-light","people","preferences","market"};
            picker->setProperty("windows",titles);
            QTRY_VERIFY(item("appThumb-5") && item("shareApp-1"));
            a.call.desktopShare()->cancelPreviews();
            for (int i=0;i<titles.size();++i) {
                auto *thumbnail=item("appThumb-"+QString::number(i));
                QVERIFY(thumbnail);
                auto *target=thumbnail->property("videoSink").value<QVideoSink *>();
                QVERIFY(target);
                auto img=qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS") ? QImage(images.at(i)+".png") : QImage{};
                if (img.isNull()) img=mainWindow->grabWindow();
                target->setVideoFrame(QVideoFrame(img.scaled(400,240,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
            }
            QVERIFY(QMetaObject::invokeMethod(item("shareApp-1"),"click"));
            QTRY_VERIFY(item("confirmSharing")->property("enabled").toBool());
            QTest::qWait(320);
            snapshot("window-tiles");
            picker->setProperty("choice",-1);
            picker->setProperty("windows",QStringList{});
        }
        QVERIFY(QMetaObject::invokeMethod(item("shareDisplay"),"click"));
        QTRY_VERIFY(item("shareMonitor-0"));
        QVERIFY(QMetaObject::invokeMethod(item("shareMonitor-0"),"click"));
        QVERIFY(item("confirmSharing")->property("enabled").toBool());
        QTRY_VERIFY(item("displayThumb-0"));
        if (QGuiApplication::platformName()=="offscreen")
            QTRY_VERIFY(item("displayThumb-0")->property("ready").toBool());
        QTest::qWait(340);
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
        QTRY_VERIFY(item("desktopThumb"));
        if (QGuiApplication::platformName()=="offscreen")
            QTRY_VERIFY(item("desktopThumb")->property("ready").toBool());
        QVERIFY(item("shareMode-1") && item("prioritySlider"));
        auto *priority=qobject_cast<QQuickItem *>(item("prioritySlider"));
        QVERIFY(priority);
        QTest::mouseClick(window,Qt::LeftButton,{},priority->mapToScene(QPointF(priority->width()-12,15)).toPoint());
        QTRY_COMPARE(priority->property("value").toInt(),2);
        QVERIFY(QMetaObject::invokeMethod(item("shareMode-1"),"click"));
        QCOMPARE(item("prioritySlider")->property("value").toInt(),0);
        QVERIFY(item("shareSound"));
        QVERIFY(QMetaObject::invokeMethod(item("shareSound"),"click"));
        QVERIFY(!a.call.shareAudio());
        QVERIFY(item("confirmSharing")->property("enabled").toBool());
        QTest::qWait(330);
        snapshot("share-picker");
        const auto fullSize=window->size();
        window->resize(520,470);
        QTest::qWait(100);
        snapshot("share-small");
        window->resize(fullSize);
        QTest::qWait(120);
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
        const auto present=[&](const QString &room,bool on) {
            auto env=EnvelopeFactory::request();
            auto *state=env.mutable_media_state();
            state->set_session_id(room.toStdString());
            state->set_screen_on(on);
            state->set_video_on(on);
            b.network.post(env);
        };
        const auto screenName="presentation-"+QString::number(b.session.userId());
        const QVideoFrame desktopFrame(mainWindow->grabWindow().convertToFormat(QImage::Format_RGBA8888));
        QVERIFY(desktopFrame.isValid());
        const auto showDesktop=[&] {
            auto *sink=item(screenName)->property("videoSink").value<QVideoSink *>();
            QVERIFY(sink);
            sink->setVideoFrame(desktopFrame);
            QTRY_VERIFY(qAbs(item(screenName)->property("contentAspect").toReal() -
                             double(desktopFrame.width())/desktopFrame.height()) < 0.01);
        };
        present(callId,true);
        QTRY_VERIFY(item(screenName) && item(screenName)->property("visible").toBool());
        showDesktop();
        QTRY_VERIFY(item("remoteVideo")->property("videoOn").toBool());
        QVERIFY(!item("remoteVideo")->property("screenShare").toBool());
        QTest::qWait(370);
        QVERIFY(item(screenName)->property("width").toReal()>item("remoteVideo")->property("width").toReal());
        snapshot("call-presentation");
        present(callId,false);
        QTRY_VERIFY(!item(screenName) || !item(screenName)->property("visible").toBool());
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
            QVideoSink display,screen;
            a.call.setMicEnabled(false);
            auto update=EnvelopeFactory::request();
            update.mutable_media_state()->set_session_id(callId.toStdString());
            update.mutable_media_state()->set_screen_on(true);
            a.network.post(update);
            QTest::qWait(120);
            QTRY_COMPARE(bob.tracks.size(),3);
            rx.setRemoteTracks(a.session.userId(),bob.tracks);
            rx.attachRemoteSink(a.session.userId(), &display);
            rx.attachScreenSink(a.session.userId(), &screen);
            connect(&bob.peer, &RtcPeer::rtpReceived, inputPeer, &RtcPeer::rtpReceived);
            for (const int h : {tx.bandwidthProfile().height, 720}) {
                QVERIFY(alice.peer.sendFrame(alice.video, keyframes.value(h), 100000 + 90 * h));
                QTRY_COMPARE_WITH_TIMEOUT(display.videoFrame().height(), h, 3500);
            }
            QVERIFY(alice.peer.sendFrame(alice.screen,keyframes.value(480),6000));
            QTRY_COMPARE_WITH_TIMEOUT(screen.videoFrame().height(),480,3500);
            QCOMPARE(display.videoFrame().height(),720);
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
            auto *ring=qobject_cast<QMediaPlayer *>(item("callTone"));
            QVERIFY(ring);
            QTRY_VERIFY(ring->source().fileName()=="call_incoming.wav" && ring->hasAudio());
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
        voice.set_screen_on(true);
        a.participants.upsert(voice);
        QTRY_VERIFY(item(screenName) && item(screenName)->property("visible").toBool());
        showDesktop();
        QTest::qWait(360);
        snapshot("meeting-presentation");
        const auto localScreen="presentation-"+QString::number(a.session.userId());
        a.participants.setLocalPresentation(true);
        QTRY_VERIFY(item(localScreen) && item(screenName));
        QCOMPARE(a.participants.presenters().size(),2);
        a.participants.setLocalPresentation(false);
        QTRY_VERIFY(!item(localScreen) && item(screenName));
        voice.set_screen_on(false);
        a.participants.upsert(voice);
        QTRY_VERIFY(!item(screenName) || !item(screenName)->property("visible").toBool());
        {
            auto *stage=qobject_cast<QQuickItem *>(item("meetingStage"));
            QVERIFY(stage);
            QSignalSpy saved(&a.call,&CallController::recordingSaved);
            QSignalSpy errors(&a.call,&CallController::errorOccurred);
            QVERIFY(a.call.startRecording(stage,temp.path()));
            QTRY_VERIFY(!b.call.recordingPeers().isEmpty());
            QTest::qWait(1450);
            snapshot("meeting-recording");
            QVERIFY2(a.call.recording(),errors.isEmpty() ? "Recording stopped" : qPrintable(errors.last().first().toString()));
            a.call.stopRecording();
            QTRY_VERIFY(b.call.recordingPeers().isEmpty());
            checkRecording(saved);
        }
        compactWindow();
        const auto remoteTile = "meetingTile-" + QString::number(b.session.userId());
        const auto meetingGeometry=window->geometry();
        doubleClick(remoteTile);
        QCOMPARE(window->geometry(),meetingGeometry);
        QTRY_VERIFY(item("meetingSpotlight")->property("visible").toBool());
        QTRY_VERIFY(item(remoteTile)->property("width").toReal() > window->width()*0.85);
        snapshot("meeting-focus");
        doubleClick(remoteTile);
        QCOMPARE(window->geometry(),meetingGeometry);
        QTRY_VERIFY(window->visibility() != QWindow::FullScreen);
        QTRY_VERIFY(!item("meetingSpotlight")->property("visible").toBool());
        QTRY_VERIFY(item(remoteTile)->property("width").toReal() < window->width()*0.60);
        b.chat.openConversation(b.call.meetingConversationId(), "Design review");
        QSignalSpy incoming(&a.chat, &ChatController::incomingMessage);
        const auto chatCount=a.chats.rowCount();
        const auto beforeChat=a.chat.activeConversationId();
        const auto roomId=a.call.meetingConversationId();
        b.chat.sendText("Check the whiteboard");
        QTRY_COMPARE(meetingChat->activeUnread(), 1);
        QCOMPARE(incoming.size(), 1);
        QVERIFY(item("chatBadge")->property("visible").toBool());
        snapshot("badge");
        QCOMPARE(a.chats.rowCount(),chatCount);
        QCOMPARE(a.chats.unread(roomId),0);
        auto *notifications=mainWindow->findChild<QObject *>("notificationStack");
        QVERIFY(notifications);
        QVERIFY(QMetaObject::invokeMethod(notifications,"openChat",Q_ARG(double,double(roomId)),
            Q_ARG(double,0.0),Q_ARG(QString,QString("Design review"))));
        QTRY_VERIFY(item("sessionChatPanel")->property("visible").toBool());
        QCOMPARE(a.chat.activeConversationId(),beforeChat);
        auto *divider=qobject_cast<QQuickItem *>(item("sessionChatHandle"));
        QVERIFY(divider);
        const auto oldWidth=item("sessionChatPanel")->property("width").toReal();
        const auto handlePoint=divider->mapToScene({0,divider->height()/2}).toPoint();
        QTest::mousePress(window,Qt::LeftButton,{},handlePoint);
        QTest::mouseMove(window,handlePoint-QPoint(48,0),30);
        QTest::mouseRelease(window,Qt::LeftButton,{},handlePoint-QPoint(48,0));
        QTRY_VERIFY(item("sessionChatPanel")->property("width").toReal()>oldWidth+30);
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
        QVERIFY(b.messages.index(2).data(ChatModel::FileIdRole).toString().isEmpty());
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
        const auto meetingPicture=temp.filePath("meeting-only.png");
        QImage slide(96,64,QImage::Format_RGB32);
        slide.fill(Qt::cyan);
        QVERIFY(slide.save(meetingPicture));
        const auto previousTransfers=b.transfers.rowCount();
        b.chat.sendFile(QUrl::fromLocalFile(meetingPicture));
        QTRY_COMPARE(meetingMessages.rowCount(),5);
        const auto slideId=meetingMessages.index(4).data(ChatModel::FileIdRole).toString();
        QVERIFY(!slideId.isEmpty());
        QTRY_VERIFY(meetingChat->preview(slideId).isLocalFile());
        const auto thumbnail=meetingChat->preview(slideId).toLocalFile();
        QVERIFY(QFileInfo::exists(thumbnail));
        QCOMPARE(b.transfers.rowCount(),previousTransfers+1);
        b.chat.openConversationWith(a.session.userId(), a.session.displayName());
        QCOMPARE(b.transfers.rowCount(),previousTransfers);
        // The locked-session mention belongs to the direct thread.
        constexpr int directRows=4;
        QTRY_COMPARE(b.messages.rowCount(), directRows);
        QCOMPARE(b.messages.index(directRows-1).data(ChatModel::TextRole).toString(),QString("Private note @jules"));
        b.call.leaveMeeting();
        QTRY_COMPARE(a.participants.rowCount(), 1);
        a.call.leaveMeeting();
        window = mainWindow;
        QTRY_VERIFY(!floating("MeetingView"));
        QCOMPARE(a.chats.rowCount(),chatCount);
        QTRY_VERIFY(!QFileInfo::exists(thumbnail));
        {
            const int notificationsBefore=incoming.size();
            const auto pendingBefore=a.chat.outbox();
            proto::Envelope delayed;
            auto *event=delayed.mutable_chat_evt();
            event->set_message_id(mid);
            event->set_conversation_id(roomId);
            event->set_from_user_id(b.session.userId());
            event->set_text("Delayed meeting message");
            Q_EMIT a.network.envelopeReceived(delayed);
            proto::ChatAttachment delayedFile;
            delayedFile.set_file_id(slideId.toStdString());
            Q_EMIT a.transfer.uploaded("late-upload",delayedFile,roomId,0);
            QCOMPARE(a.chat.outbox(),pendingBefore);
            QCOMPARE(a.chats.rowCount(),chatCount);
            QCOMPARE(incoming.size(),notificationsBefore);
        }
        {
            auto db=QSqlDatabase::addDatabase("QSQLITE","meeting-cleanup");
            db.setDatabaseName(temp.filePath("db/qtmeet.db"));
            QVERIFY(db.open());
            auto cleaned=[&] {
                QSqlQuery query(db);
                const auto sql=QString("SELECT (SELECT count(*) FROM conversations WHERE id=%1) + "
                    "(SELECT count(*) FROM messages WHERE conversation_id=%1) + (SELECT count(*) FROM audit_deleted WHERE conversation_id=%1)").arg(roomId);
                return query.exec(sql) && query.next() && query.value(0).toInt()==0;
            };
            QTRY_VERIFY(cleaned());
        }
        QSqlDatabase::removeDatabase("meeting-cleanup");
        window->requestActivate();
        const auto file = temp.filePath("notes.txt");
        QFile notes(file);
        QVERIFY(notes.open(QIODevice::WriteOnly));
        notes.write("test contents");
        notes.close();
        a.chat.openConversationWith(b.session.userId(), b.session.displayName());
        QTRY_COMPARE(a.messages.rowCount(), directRows);
        a.chat.sendFile(QUrl::fromLocalFile(file));
        a.chat.openConversationWith(0, {});
        QTRY_COMPARE(b.messages.rowCount(), directRows+1);
        QCOMPARE(a.messages.rowCount(), 0);
        const auto fileId = b.messages.index(directRows).data(ChatModel::FileIdRole).toString();
        QVERIFY(!fileId.isEmpty());
        QSignalSpy saved(&b.transfer, &FileTransfer::downloaded);
        b.transfer.download(fileId, "notes.txt", temp.path());
        QTRY_COMPARE(saved.size(), 1);
        QVERIFY(QFileInfo::exists(temp.filePath("notes (1).txt")));
        QCOMPARE(b.transfers.index(0).data(TransferModel::TotalRole).toInt(), 13);
        navigate(0);
        a.chat.openConversationWith(b.session.userId(), b.session.displayName());
        QTRY_COMPARE(a.messages.rowCount(), directRows+1);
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
            QTRY_COMPARE(b.messages.rowCount(), directRows+3);
            const auto imageId = b.messages.index(directRows+2).data(ChatModel::FileIdRole).toString();
            QVERIFY(!imageId.isEmpty());
            QTRY_COMPARE(a.chat.shared("image", 50).size(), 1);
            QTRY_VERIFY_WITH_TIMEOUT(a.chat.preview(imageId).isLocalFile(), 6000);
            QTRY_VERIFY_WITH_TIMEOUT(b.chat.preview(imageId).isLocalFile(), 6000);
            QCOMPARE(QImage(b.chat.preview(imageId).toLocalFile()).size(), photo.size());
            snapshot("images");
            exerciseEmoji();
            if (QTest::currentTestFailed()) return;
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
            auto *surface=qobject_cast<QQuickItem *>(item("openChatVideo"));
            QVERIFY(surface && surface->isVisible() && surface->width()>0);
            QSignalSpy openedVideo(&a.explorer,&ExplorerController::playRequested);
            QTest::mouseClick(window,Qt::LeftButton,{},surface->mapToScene(surface->boundingRect().center()).toPoint());
            QTRY_COMPARE(openedVideo.size(),1);
            QTRY_VERIFY(floating("PlayerPage"));
            auto *screen=floating("PlayerPage");
            QTRY_VERIFY(screen->findChild<QMediaPlayer *>("mediaPlayer"));
            QTRY_VERIFY(screen->findChild<QMediaPlayer *>("mediaPlayer")->hasVideo());
            screen->close();
            QTRY_VERIFY(!floating("PlayerPage"));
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
        QVERIFY(!item("openSpace")->property("visible").toBool());
        snapshot("channel-profile");
        QVERIFY(QMetaObject::invokeMethod(item("spacesPopup"),"close"));
        QTRY_VERIFY(item("searchRoom-0"));
        QVERIFY(QMetaObject::invokeMethod(item("searchRoom-0"),"click"));
        QTRY_COMPARE(a.chat.activeConversationId(),news);
        QTRY_COMPARE(a.messages.rowCount(),1);
        QVERIFY(!a.chat.canSend());
        QTRY_VERIFY(!item("inlinePlayer"));
        snapshot("spaces-channel");
        a.chat.spaceAction("LEAVE",news);
        QTRY_VERIFY(!a.chat.canRead());
        navigate(5);
        snapshot("transfers");
        QProcess tileStream;
        if (!inputUrl.isEmpty()) {
            tileStream.start(qEnvironmentVariable("QTMEET_FFMPEG","ffmpeg"),
                {"-loglevel","error","-re","-stream_loop","-1","-i",qEnvironmentVariable("QTMEET_TEST_TS"),
                 "-map","0","-c","copy","-f","mpegts",inputUrl});
            QVERIFY(tileStream.waitForStarted());
        }
        navigate(4);
        QVERIFY(item("channelTiles"));
        if (!inputUrl.isEmpty()) {
            QTRY_VERIFY_WITH_TIMEOUT(item("poster-program-a") && !item("poster-program-a")->property("poster").toString().isEmpty(),10000);
        }
        snapshot("channels");
        {
            auto directory=EnvelopeFactory::event();
            auto *station=directory.mutable_station_directory()->add_stations();
            station->set_id("studio-a");
            station->set_name("Studio A");
            station->set_online(true);
            Q_EMIT a.network.envelopeReceived(directory);
            auto *filter=item("streamingServerFilter");
            QVERIFY(filter);
            QTRY_COMPARE(filter->property("count").toInt(),3);
            QVERIFY(QMetaObject::invokeMethod(filter,"activated",Q_ARG(int,2)));
            QTRY_COMPARE(item("channelTiles")->property("count").toInt(),0);
            QVERIFY(filter->property("currentText").toString().contains("Studio A"));
            directory.mutable_station_directory()->clear_stations();
            Q_EMIT a.network.envelopeReceived(directory);
            QTRY_COMPARE(filter->property("currentIndex").toInt(),0);
        }
        if (!inputUrl.isEmpty()) {
            tileStream.kill();
            tileStream.waitForFinished();
            auto *main=window;
            a.call.joinChannel("program-a");
            QTRY_VERIFY(floating("ChannelWatchView"));
            window=floating("ChannelWatchView");
            QVERIFY(a.call.recordingAllowed());
            QTRY_VERIFY(item("recordSession") && item("recordSession")->property("enabled").toBool());
            QTRY_VERIFY(item("channelAudio") && item("channelAudio")->property("visible").toBool());
            if (channelFrame.isValid()) {
                // Reuse the actual decoded fixture from channelAudioSwitch.
                auto *picture=item("channelPicture");
                QVERIFY(picture);
                auto *sink=picture->property("videoSink").value<QVideoSink *>();
                QVERIFY(sink);
                sink->setVideoFrame(channelFrame);
            }
            snapshot("channel-viewer");
            auto update=EnvelopeFactory::event();
            auto *channel=update.mutable_channel_evt();
            channel->set_change(proto::ChannelEvt::UPDATED);
            channel->mutable_channel()->set_running(true);
            channel->mutable_channel()->set_id("program-a");
            channel->mutable_channel()->set_has_video(true);
            Q_EMIT a.network.envelopeReceived(update);
            QTRY_VERIFY(!a.call.recordingAllowed());
            QVERIFY(!a.call.startRecording(nullptr,temp.path()));
            a.call.leaveChannel();
            window=main;
        }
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
