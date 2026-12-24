#include "admin/ActivityHistory.h"
#include <QtTest>
#include "WindowChecks.h"
#include <algorithm>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QIcon>
#include <QVideoFrame>
#include <QUdpSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtConcurrent>
#include <QProcess>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include "streaming/NetworkFeed.h"
#include "services/ChannelService.h"
#include <QTemporaryDir>

#include "admin/AdminController.h"
#include "../client/core/SoftwareVideo.h"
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
#include "rtc/RtcPeer.h"
#include "rtc/MulticastVideo.h"
#include "rtc/RtpUtil.h"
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

    void networkHistory() {
        qm::NetworkHistory history;
        history.record(0,{{1,{100,100}}});
        history.record(2000,{{1,{250100,500100}},{2,{8999999,0}}});
        QCOMPARE(history.samples().size(),1);
        QCOMPARE(history.samples().last().toMap()["rx"].toDouble(),1.0);
        QCOMPARE(history.samples().last().toMap()["tx"].toDouble(),2.0);
        history.record(3000,{{1,{0,0}}});
        QCOMPARE(history.samples().last().toMap()["tx"].toDouble(),0.0);
        for (int i = 4; i <= 65; ++i) history.record(i*1000,{{1,{100,200}}});
        QCOMPARE(history.samples().size(),60);
        QCOMPARE(history.samples().first().toMap()["time"].toLongLong(),6000);
        history.record(131000,{});
        QVERIFY(history.samples().isEmpty());
        QVERIFY(!history.available());
    }

    void activityHistory() {
        QTemporaryDir dir;
        {
            qm::ActivityHistory counts(dir.path());
            counts.request();
            counts.request();
            counts.unexpectedExit();
        }
        qm::ActivityHistory reloaded(dir.path());
        for (int days : {1,7,30}) {
            auto report=reloaded.report(days);
            QCOMPARE(report["requests"].toInt(),2);
            QCOMPARE(report["exits"].toInt(),1);
            auto rows=report["rows"].toList();
            if (days==30) QVERIFY(rows.size()>=28 && rows.size()<=31);
            else QCOMPARE(rows.size(),days==1 ? 24 : 7);
        }
    }

    void serverPorts() {
        QTemporaryDir dir;
        qm::ServerSettings config;
        config.dataDir=dir.path();
        qm::ServerApp server(config);
        const auto path=dir.filePath("ports.ini");
        qm::AdminController admin(&server,path);
        QVERIFY(!admin.configurePorts(4000,4000,5000,6000).isEmpty());
        QVERIFY(!admin.configurePorts(4000,4001,6000,5000).isEmpty());
        QVERIFY(!admin.configurePorts(0,4001,5000,6000).isEmpty());
        QVERIFY(admin.configurePorts(4000,4001,5000,6000).isEmpty());
        qm::AppConfig saved;
        saved.load(path);
        QCOMPARE(int(saved.server().tcpPort),4000);
        QCOMPARE(int(saved.server().rtcPortMax),6000);
    }

    void channelGroups() {
        QTemporaryDir dir;
        qm::ServerSettings config;
        config.dataDir = dir.path();
        const QString url = "udp://239.1.1.2:5000";
        QString newsId;
        {
            qm::ServerApp server(config);
            qm::AdminController admin(&server,dir.filePath("settings.ini"));
            const QVariantMap eng{{"index",65793},{"label","English"}};
            const QVariantMap fra{{"index",65794},{"label","French"}};
            const QVariantMap news{{"name","News"},{"videoTrack",65792},{"audioTracks",QVariantList{eng,fra}}};
            const QVariantMap music{{"name","Music"},{"videoTrack",-1},{"audioTracks",QVariantList{fra}}};
            QVERIFY(admin.saveFeedGroup({},url,"mpegts",{news,music}).isEmpty());
            QCOMPARE(admin.channels().size(),2);
            auto first = admin.channels().first().toMap();
            auto second = admin.channels().last().toMap();
            newsId = first["id"].toString();
            first["name"] = "World news";
            first["audioTracks"] = QVariantList{fra,eng};
            first["videoTrack"] = 65800;
            QVERIFY(admin.saveFeedGroup(newsId,url,"mpegts",{second,first}).isEmpty());
            QCOMPARE(admin.channels().first().toMap()["name"].toString(),"Music");
            auto invalid = second;
            invalid["audioTracks"] = QVariantList{fra,fra};
            QVERIFY(!admin.saveFeedGroup(newsId,url,"mpegts",{first,invalid}).isEmpty());
            QVERIFY(!admin.saveFeedGroup({},url,"mpegts",{news}).isEmpty());
        }
        qm::ServerApp server(config);
        qm::AdminController admin(&server,dir.filePath("settings.ini"));
        QCOMPARE(admin.channels().size(),2);
        const auto news = admin.channels().last().toMap();
        QCOMPARE(news["id"].toString(),newsId);
        QCOMPARE(news["name"].toString(),"World news");
        QCOMPARE(news["videoTrack"].toInt(),65800);
        QCOMPARE(news["audioTrack"].toInt(),65794);
        QCOMPARE(news["audioTracks"].toList().size(),2);
        QVERIFY(admin.saveFeedGroup(newsId,url,"mpegts",{news}).isEmpty());
        QCOMPARE(admin.channels().size(),1);
        QCOMPARE(admin.channels().first().toMap()["id"].toString(),newsId);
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
        QMap<int,bool> expected;
        for (const auto &track : info["tracks"].toList()) {
            const auto row = track.toMap();
            const int key = row["index"].toInt();
            QVERIFY(key >= 0x10000);
            expected.insert(key, row["video"].toBool());
            reader->select(key,true);
        }
        QCOMPARE(expected.size(),4);
        connect(reader.get(), &qm::NetworkFeed::frame, this, [&](int i, const qm::FrameRef &frame) {
            QVERIFY(expected.contains(i));
            QCOMPARE(frame->width > 0, expected.value(i));
            received.insert(i);
        });
        reader->start();
        QTRY_COMPARE_WITH_TIMEOUT(received.size(),4,14000);
        QCOMPARE(qm::NetworkFeed::probe(spec)["tracks"].toList().size(),4);
        const auto programs = info["programs"].toList();
        QCOMPARE(programs.size(),2);
        qm::ChannelPreview preview;
        QVideoSink sink;
        QSignalSpy audio(&preview,&qm::ChannelPreview::audioReceived);
        for (int i = 0; i < programs.size(); ++i) {
            const auto program = programs[i].toMap();
            QCOMPARE(program["id"].toInt(),101+i);
            QCOMPARE(program["videos"].toList().size(),1);
            QCOMPARE(program["audios"].toList().size(),1);
            const int videoKey = program["videos"].toList().first().toInt();
            const int audioKey = program["audios"].toList().first().toInt();
            QVERIFY(expected.value(videoKey));
            QVERIFY(!expected.value(audioKey));
            audio.clear();
            preview.play(url,"",videoKey,audioKey,&sink);
            QVERIFY(preview.active());
            QVERIFY(!preview.audible());
            QTRY_VERIFY_WITH_TIMEOUT(sink.videoFrame().isValid(),5000);
            QCOMPARE(sink.videoFrame().size(),QSize(480,270));
            QTRY_VERIFY_WITH_TIMEOUT(!audio.isEmpty(),5000);
        }
        preview.stop();
        QVERIFY(!preview.active());
        QVERIFY(!sink.videoFrame().isValid());
        stream.write("q");
        QVERIFY(stream.waitForFinished(4000));
        reader.reset();
        second.reset();
    }

    void httpIsoProbe() {
        QFile movie(qEnvironmentVariable("QTMEET_TEST_VIDEO"));
        if (movie.fileName().isEmpty()) QSKIP("Set QTMEET_TEST_VIDEO to a small MP4 fixture");
        QVERIFY(movie.open(QIODevice::ReadOnly));
        const auto data = movie.readAll();
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            auto *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [socket,&data] {
                if (!socket->peek(4096).contains("\r\n\r\n")) return;
                const auto request = socket->readAll();
                const auto pos = request.indexOf("Range: bytes=");
                const auto offset = pos < 0 ? 0 : request.mid(pos+13).split('-').first().toLongLong();
                const auto body = data.mid(offset);
                QByteArray headers = "HTTP/1.1 206 Partial Content\r\nContent-Type: video/mp4\r\n";
                headers += "Connection: close\r\nAccept-Ranges: bytes\r\nContent-Range: bytes ";
                headers += QByteArray::number(offset) + "-" + QByteArray::number(data.size()-1) + "/" + QByteArray::number(data.size());
                headers += "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n";
                socket->write(headers + body);
                socket->disconnectFromHost();
            });
        });
        const auto url = QString("http://127.0.0.1:%1/live").arg(server.serverPort());
        for (const auto &demuxer : QStringList{"", "mov"}) {
            auto future = QtConcurrent::run([url,demuxer] {
                return qm::NetworkFeed::probe(qm::NetworkFeed::source(url, demuxer));
            });
            QTRY_VERIFY_WITH_TIMEOUT(future.isFinished(), 12000);
            const auto result = future.result();
            QVERIFY2(result["format"].toString().contains("mp4"), qPrintable(result["error"].toString()));
            QVERIFY(!result["tracks"].toList().isEmpty());
            QVERIFY(result["tracks"].toList().first().toMap()["supported"].toBool());
        }
    }

    void sdpInput() {
        const QString fixture = qEnvironmentVariable("QTMEET_TEST_TS");
        if (fixture.isEmpty()) QSKIP("Set QTMEET_TEST_TS to a two-program MPEG-TS fixture");
        QTemporaryDir dir;
        const auto sdp = dir.filePath("feed.sdp");
        // Each RTP stream also owns the next UDP port for RTCP. Ephemeral
        // ports are often consecutive and may be reused by the sender.
        int base = 0;
        for (int i = 0; i < 20 && !base; ++i) {
            const int candidate = QRandomGenerator::global()->bounded(5000,9000) * 4;
            QUdpSocket sockets[4];
            bool available = true;
            for (int j = 0; j < 4; ++j)
                available &= sockets[j].bind(QHostAddress::AnyIPv4, quint16(candidate + j));
            if (available) base = candidate;
        }
        QVERIFY(base);
        const auto dest = QString("rtp://127.0.0.1:%1");
        const auto v = dest.arg(base);
        const auto a = dest.arg(base + 2);
        QProcess stream;
        stream.start(qEnvironmentVariable("QTMEET_FFMPEG", "ffmpeg"),
            {"-loglevel","error","-re","-stream_loop","-1","-i",fixture,"-sdp_file",sdp,
             "-map","0:v:1","-c","copy","-f","rtp",v,"-map","0:a:0","-c","copy","-f","rtp",a});
        QVERIFY(stream.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(sdp).size() > 0, 3000);
        const auto info = qm::NetworkFeed::probe(qm::NetworkFeed::source(sdp,"sdp"));
        stream.write("q");
        QVERIFY(stream.waitForFinished(4000));
        QVERIFY2(info["format"].toString() == "sdp", qPrintable(info["error"].toString()));
        QCOMPARE(info["tracks"].toList().size(),2);
    }

    void meetingFanout() {
#if __has_include(<rtc/rtc.hpp>)
        using namespace qm;
        RtcConfig config;
        config.bindAddress = "127.0.0.1";
        const QString room = "fanout";
        const int count = qBound(4, qEnvironmentVariableIntValue("QTMEET_TEST_PEERS"), 24);
        QMap<UserId, QSet<quint32>> received, expected;
        Sfu sfu(config);
        sfu.openRoom(room);
        struct Endpoint {
            std::unique_ptr<RtcPeer> peer;
            int video, audio;
        };
        std::vector<Endpoint> endpoints;
        for (int i = 1; i <= count; ++i) {
            const UserId id = i;
            auto &e = endpoints.emplace_back();
            e.peer = std::make_unique<RtcPeer>(config, RtcPeer::Role::Client, room);
            auto *peer = e.peer.get();
            connect(&sfu, &Sfu::signalForUser, peer, [id,peer](UserId user, const proto::RtcSignal &sig) {
                if (user == id) peer->applyRemoteSignal(sig);
            }, Qt::QueuedConnection);
            connect(peer, &RtcPeer::localSignal, &sfu, [id,&sfu](const proto::RtcSignal &sig) {
                sfu.applySignal(id,sig);
            }, Qt::QueuedConnection);
            connect(peer, &RtcPeer::rtpReceived, peer, [id,&received](int, const QByteArray &packet) {
                RtpInfo info;
                if (RtpUtil::parse(packet,info) && !info.isRtcp)
                    received[id].insert(info.ssrc);
            }, Qt::QueuedConnection);
            e.audio = peer->addTrack(RtcPeer::TrackKind::Audio, "audio", 0, RtcPeer::Direction::SendRecv);
            e.video = peer->addTrack(RtcPeer::TrackKind::Video, "video", 0, RtcPeer::Direction::SendRecv);
            sfu.addParticipant(room,id);
            QTRY_COMPARE_WITH_TIMEOUT(peer->state(), RtcPeer::State::Connected, 8000);
            for (const auto &t : sfu.tracksOf(room,id))
                for (int j = 1; j <= count; ++j) if (i != j) expected[j].insert(t.ssrc());
        }
        const auto audio = QByteArray::fromHex("f8fffe");
        const auto video = QByteArray::fromHex("0000000165") + QByteArray(3100, 'a');
        for (int n = 1; n <= 60 && received != expected; ++n) {
            for (const auto &e : endpoints) {
                e.peer->sendFrame(e.video, video, n * 3000);
                e.peer->sendFrame(e.audio, audio, n * 960);
            }
            QTest::qWait(55);
        }
        for (int j = 1; j <= count; ++j) QCOMPARE(received[j], expected[j]);
        qInfo() << count << "peers," << count*(count-1) << "audio and video pairs delivered";
        sfu.closeRoom(room);
#else
        QSKIP("Requires libdatachannel");
#endif
    }

    void multicastVideo() {
#if defined(QM_HAVE_GROUP_SRTP) && defined(QM_HAVE_DATACHANNEL)
        using namespace qm;
        QVERIFY(MulticastVideoSender::supported());
        RtcConfig config;
        config.bindAddress = "127.0.0.1";
        const QString room = "video-group";
        Sfu sfu(config);
        sfu.addLocalPublisher(room,42);
        struct Viewer {
            std::unique_ptr<RtcPeer> peer;
            std::unique_ptr<MulticastVideoReceiver> group;
            // A late fragment from the preceding frame is still valid. Keep
            // the RTP timestamps separate when comparing delivery paths.
            QMap<quint32,QSet<quint16>> direct, shared;
            QList<QByteArray> audio;
            QList<quint32> stamps;
            bool confirm = true;
            int offers = 0;
        };
        Viewer clients[3];
        quint32 ssrc = 0;
        for (const auto &t : sfu.tracksOf(room,42))
            if (t.kind() == proto::MEDIA_VIDEO) ssrc = t.ssrc();
        QVERIFY(ssrc);
        for (int i = 0; i < 3; ++i) {
            auto &c = clients[i];
            const UserId id = i+1;
            c.peer = std::make_unique<RtcPeer>(config,RtcPeer::Role::Client,room);
            connect(&sfu,&Sfu::signalForUser,c.peer.get(),[&,id](UserId recipient,const proto::RtcSignal &sig) {
                if (recipient != id) return;
                if (!sig.has_group_video()) { c.peer->applyRemoteSignal(sig); return; }
                c.group.reset();
                if (!sig.group_video().address() || id == 3) return; // simulate a legacy client
                ++c.offers;
                c.group = std::make_unique<MulticastVideoReceiver>();
                connect(c.group.get(),&MulticastVideoReceiver::receipt,&sfu,[&,id](const QByteArray &token) {
                    if (!c.confirm) return;
                    proto::RtcSignal ack;
                    ack.set_session_id(room.toStdString());
                    ack.set_group_receipt(token.toStdString());
                    sfu.applySignal(id,ack);
                });
                connect(c.group.get(),&MulticastVideoReceiver::videoPacket,&sfu,[&](const QByteArray &packet) {
                    RtpInfo info;
                    if (RtpUtil::parse(packet,info) && info.ssrc == ssrc) c.shared[info.timestamp].insert(info.sequence);
                });
                QVERIFY(c.group->open(sig.group_video(),QHostAddress::LocalHost));
            },Qt::QueuedConnection);
            connect(c.peer.get(),&RtcPeer::localSignal,&sfu,[&,id](const proto::RtcSignal &sig) {
                sfu.applySignal(id,sig);
            },Qt::QueuedConnection);
            connect(c.peer.get(),&RtcPeer::rtpReceived,c.peer.get(),[&](int,const QByteArray &packet) {
                RtpInfo info;
                if (RtpUtil::parse(packet,info) && !info.isRtcp) {
                    if (info.ssrc == ssrc) c.direct[info.timestamp].insert(info.sequence);
                    else {
                        c.audio.append(packet.mid(info.headerSize));
                        c.stamps.append(info.timestamp);
                    }
                }
            },Qt::QueuedConnection);
            sfu.addParticipant(room,id);
            QTRY_COMPARE_WITH_TIMEOUT(c.peer->state(),RtcPeer::State::Connected,8000);
        }
        sfu.selectChannelAudio(room,2,1);
        const auto mainAudio = QByteArray::fromHex("f8fffe");
        const auto altAudio = QByteArray::fromHex("f8fffd");
        QVERIFY(sfu.publishFrame(room,42,false,mainAudio,0,0,960));
        QVERIFY(sfu.publishFrame(room,42,false,altAudio,0,1,960));
        for (int i = 0; i < 3; ++i) {
            QTRY_COMPARE(clients[i].audio.size(),1);
            QCOMPARE(clients[i].audio.first(),i == 1 ? altAudio : mainAudio);
        }
        sfu.selectChannelAudio(room,2,0);
        QVERIFY(sfu.publishFrame(room,42,false,mainAudio,0,0,960));
        QTRY_COMPARE(clients[1].audio.size(),2);
        QCOMPARE(clients[1].audio.last(),mainAudio);
        QCOMPARE(clients[1].stamps.last() - clients[1].stamps.first(),960u);
        const auto frame = QByteArray::fromHex("0000000165")+QByteArray(2800,'a');
        QVERIFY(sfu.publishFrame(room,42,true,frame,3000));
        for (auto &c : clients) {
            QTRY_VERIFY(c.direct.value(3000).size() >= 3);
            QCOMPARE(c.offers,0);
            c.direct.clear();
        }
        sfu.setMulticastVideo(true,1);
        QTRY_COMPARE_WITH_TIMEOUT(sfu.multicastStats()["ready"].toInt(),2,6000);
        QVERIFY(sfu.publishFrame(room,42,true,frame,6000));
        const int packets = sfu.multicastStats()["saved"].toInt();
        QVERIFY(packets >= 3);
        QTRY_COMPARE(clients[0].shared.value(6000).size(),packets);
        QTRY_COMPARE(clients[1].shared.value(6000),clients[0].shared.value(6000));
        QTRY_COMPARE(clients[2].direct.value(6000),clients[0].shared.value(6000));
        QVERIFY(!clients[0].direct.contains(6000) && !clients[1].direct.contains(6000));
        clients[1].confirm = false;
        QTRY_COMPARE_WITH_TIMEOUT(sfu.multicastStats()["ready"].toInt(),1,5000);
        QVERIFY(sfu.publishFrame(room,42,true,frame,9000));
        QTRY_COMPARE(clients[0].direct.value(9000).size(),packets);
        QTRY_COMPARE(clients[1].direct.value(9000).size(),packets);
        clients[1].confirm = true;
        QTRY_COMPARE(sfu.multicastStats()["ready"].toInt(),2);
        sfu.removeParticipant(room,3);
        QTRY_VERIFY(clients[0].offers >= 2);
        QTRY_COMPARE(sfu.multicastStats()["ready"].toInt(),2);
        // Excessive loss must remove a reachable viewer from the group too.
        proto::RtcSignal loss;
        loss.set_session_id(room.toStdString());
        auto *sample = loss.mutable_reception();
        sample->set_ssrc(ssrc);
        sample->set_received(95);
        sample->set_lost(5);
        sfu.applySignal(1,loss);
        QTRY_VERIFY(!clients[0].group);
        QCOMPARE(sfu.multicastStats()["ready"].toInt(),1);
        clients[0].direct.clear();
        clients[1].direct.clear();
        QVERIFY(sfu.publishFrame(room,42,true,frame,12000));
        QTRY_COMPARE(clients[0].direct.value(12000).size(),packets);
        QTRY_COMPARE(clients[1].direct.value(12000).size(),packets);
        sfu.setMulticastVideo(false);
        QTRY_VERIFY(!clients[0].group && !clients[1].group);
        QCOMPARE(sfu.multicastStats()["groups"].toInt(),0);
        sfu.closeRoom(room);
#else
        QSKIP("Requires libSRTP and libdatachannel");
#endif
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
        const auto emoji = QStringLiteral("🔥");
        QVERIFY(db.changeMessage(message.conversationId,message.id,second->id,qm::StorageManager::React,emoji).result());
        const auto history = db.history(message.conversationId,0,50).result();
        QCOMPARE(history.size(), 1);
        QVERIFY(history.first().pinned && history.first().seen);
        QCOMPARE(history.first().reactions.value(second->id),emoji);
        QVERIFY(db.changeMessage(message.conversationId,message.id,second->id,qm::StorageManager::React).result());
        QVERIFY(db.history(message.conversationId,0,50).result().first().reactions.isEmpty());
        QCOMPARE(db.recentChats(first->id).result().size(), 1);
        qm::proto::ChatSearchReq pgSearch;
        pgSearch.set_query("ORIGINAL");
        auto pgMatches=db.searchMessages(second->id,pgSearch).result();
        QVERIFY(pgMatches && pgMatches->hits_size()==1);
        auto toDelete=message;
        toDelete.id=0;
        toDelete.text="Audit only";
        toDelete=db.saveMessage(toDelete).result();
        QVERIFY(toDelete.id);
        QVERIFY(db.changeMessage(message.conversationId,toDelete.id,first->id,qm::StorageManager::Delete).result());
        auto deleted=db.audit(message.conversationId,"Audit only",true).result();
        QCOMPARE(deleted["results"].toList().size(),1);
        QCOMPARE(deleted["results"].toList().first().toMap()["body"].toString(),"Audit only");
        qm::proto::PersonalRequest clear;
        clear.set_peer(second->id);
        clear.set_action(qm::proto::PersonalRequest::CLEAR);
        QVERIFY(db.personal(first->id,clear).result());
        QVERIFY(db.history(message.conversationId,0,50,first->id).result().isEmpty());
        QCOMPARE(db.history(message.conversationId,0,50,second->id).result().size(),2);
        QCOMPARE(db.recentChats(first->id).result().size(),1);
        QVERIFY(db.createMeetingConversation({first->id, second->id}).result());
        using R = qm::proto::SpaceRequest;
        R req;
        req.set_title("PostgreSQL team");
        req.set_channel(true);
        req.set_action(R::CREATE);
        QVERIFY(db.setCreationRights(first->id,"Community member",true,false).result());
        QVERIFY(!db.spaces(first->id,req).result().error().empty());
        QVERIFY(db.setCreationRights(first->id,"Publisher",false,true).result());
        QCOMPARE(db.userById(first->id).result()->roleName,"Publisher");
        QVERIFY(db.adminThread(second->id,first->id,0).result().isEmpty());
        const auto created = db.spaces(first->id,req).result();
        QVERIFY2(created.created(),created.error().c_str());
        req.set_id(created.created());
        req.set_action(R::APPLY);
        QVERIFY(db.spaces(second->id,req).result().error().empty());
        req.set_target(second->id);
        req.set_action(R::APPROVE);
        QVERIFY(db.spaces(first->id,req).result().error().empty());
        QVERIFY(db.isMember(req.id(),second->id).result());
        QVERIFY(!db.isMember(req.id(),second->id,true).result());
        req.set_action(R::GRANT);
        QVERIFY(db.spaces(first->id,req).result().error().empty());
        QVERIFY(db.isMember(req.id(),second->id,true).result());
        const auto identity=db.ensureNews().result();
        const auto news=identity.second;
        qm::MessageRecord direct;
        direct.fromUser=identity.first;
        direct.conversationId=db.directConversation(identity.first,first->id).result();
        direct.text="Private note";
        QVERIFY(db.saveMessage(direct).result().id);
        QCOMPARE(db.adminThread(identity.first,first->id,0).result().size(),1);
        QVERIFY(db.adminThread(identity.first,second->id,0).result().isEmpty());
        QVERIFY(news);
        auto wallet=db.account(first->id,{{"op","CREDIT"},{"amount",500}},true).result();
        QCOMPARE(wallet["credits"].toInt(),500);
        wallet=db.account(first->id,{{"op","BUY_PREMIUM"},{"price",100},{"key","pg1"}}).result();
        QCOMPARE(wallet["credits"].toInt(),400);
        QCOMPARE(db.history(news,0,10,first->id).result().size(),2);
        QVERIFY(db.history(news,0,10,second->id).result().isEmpty());
        auto send=db.account(first->id,{{"op","SEND_CREDITS"},{"recipient",qint64(second->id)},{"amount",5},{"key","pg-send"}}).result();
        QCOMPARE(send["credits"].toInt(),395);
        QCOMPARE(db.account(second->id,{{"op","STATUS"}}).result()["credits"].toInt(),5);
        const auto newsRows=db.history(news,0,10,first->id).result();
        QCOMPARE(newsRows.size(),3);
        const auto newer=db.history(news,newsRows.first().id,10,first->id,true).result();
        QCOMPARE(newer.size(),2);
        QCOMPARE(newer.first().id,newsRows.at(1).id);
        QCOMPARE(db.history(news,newsRows.first().id,10,second->id,true).result().size(),1);
        QVERIFY(!db.audit(0,{},false).result()["rooms"].toList().isEmpty());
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
        QCOMPARE(user->roleName,"Member");
        QVERIFY(user->canCreateGroup && user->canCreateChannel);
        QCOMPARE(user->passwordHash, QByteArray("A"));
        db.stop();
    }

    void allowanceAndGifts() {
        QTemporaryDir temp;
        qm::StorageManager db(temp.filePath("allowance.sqlite"));
        QVERIFY(db.start().result());
        const auto admin=db.ensureNews().result().first;
        QVERIFY(admin);
        qm::UserRecord u;
        u.username="giver"; u.displayName="Sender"; u.salt=u.passwordHash="secret";
        const auto a=db.createUser(u).result()->id;
        u.username="owner"; u.displayName="Owner";
        const auto b=db.createUser(u).result()->id;
        using Map=QVariantMap;
        auto perform=[&](qint64 id,const Map &r,bool local=false){return db.account(id,r,local).result();};
        auto status=[&](qint64 id){return perform(id,{{"op","STATUS"}},!id);};
        auto state=status(a);
        QCOMPARE(state["monthlyBytes"].toLongLong(),5000000000LL);
        QCOMPARE(state["refreshAt"].toLongLong()-state["period"].toLongLong(),30LL*86400000);
        Map rule{{"op","ALLOWANCE"},{"bytes",10},{"resetPrice",20},{"freeMask",4}};
        QVERIFY(perform(a,rule).contains("error"));
        QVERIFY(!perform(0,rule,true).contains("error"));
        QVERIFY(db.meter(a,"channels",0,200).result());
        QVERIFY(db.meter(a,"files",1,6).result());
        QVERIFY(db.meter(a,"images",1,6).result());
        QVERIFY(!db.meter(a,"downloads",0,5).result());
        QCOMPARE(status(a)["networkUsed"].toInt(),6);
        qm::MessageRecord m;
        m.fromUser=a; m.text="last";
        m.conversationId=db.directConversation(a,b).result();
        QVERIFY(db.saveMessage(m).result().id);
        QVERIFY(!db.saveMessage(m).result().id);
        QVERIFY(!db.admitCall(a,b).result());
        QVERIFY(!db.meter(a,"meetings",1,0).result());
        m.conversationId=db.directConversation(admin,a).result();
        QCOMPARE(db.adminDirect(a,0,admin).result(),m.conversationId);
        QVERIFY(db.saveMessage(m).result().id);
        QCOMPARE(status(a)["networkUsed"].toInt(),10);
        QCOMPARE(perform(a,{{"op","CREDIT"},{"amount",100}},true)["credits"].toInt(),100);
        Map reset{{"op","RESET_USAGE"},{"price",15},{"key","bill"}};
        QVERIFY(perform(a,reset).contains("error"));
        reset["price"]=20;
        state=perform(a,reset);
        QCOMPARE(state["networkUsed"].toInt(),0);
        QCOMPARE(state["credits"].toInt(),80);
        QVERIFY(perform(a,reset).contains("error"));
        QVERIFY(db.admitCall(a,b).result());
        const auto issue=perform(0,{{"op","ISSUE"},{"title","Tulip"},{"price",10},{"quantity",2},{"asset","gift.png"},{"media","image"}},true);
        const auto item=issue["items"].toList().value(0).toMap()["id"];
        QVERIFY(item.isValid());
        QCOMPARE(perform(a,{{"op","BUY"},{"item",item},{"price",10},{"seller",0},{"quantity",2},{"key","buy"}})["credits"].toInt(),60);
        Map gift{{"op","GIFT"},{"item",item},{"recipient",qint64(b)},{"quantity",1},{"key","gift"}};
        QVERIFY(!perform(a,gift).contains("error"));
        QVERIFY(perform(a,gift).contains("error"));
        const auto profile=perform(a,{{"op","GIFT_PROFILE"},{"recipient",qint64(b)}});
        QVERIFY(!profile.contains("credits") && !profile.contains("history"));
        QCOMPARE(profile["items"].toList().size(),1);
        const auto receipt=profile["receipts"].toList().value(0).toMap();
        QCOMPARE(receipt["quantity"].toInt(),1);
        QVERIFY(!receipt["sender"].toString().isEmpty() && receipt["received_ms"].toLongLong()>0);
        Map transfer{{"op","SEND_CREDITS"},{"recipient",qint64(b)},{"amount",15},{"key","transfer"}};
        QCOMPARE(perform(a,transfer)["credits"].toInt(),45);
        QVERIFY(perform(a,transfer).contains("error"));
        transfer["key"]="second";
        transfer["amount"]=46;
        QVERIFY(perform(a,transfer).contains("error"));
        transfer["amount"]=-1;
        QVERIFY(perform(a,transfer).contains("error"));
        transfer["recipient"]=qint64(a);
        transfer["amount"]=1;
        QVERIFY(perform(a,transfer).contains("error"));
        QCOMPARE(status(a)["credits"].toInt(),45);
        QCOMPARE(status(b)["credits"].toInt(),15);
        QVERIFY(!perform(b,{{"op","LIST"},{"price",25},{"quantity",1},{"item",item}}).contains("error"));
        qm::proto::SpaceRequest req;
        req.set_title("Owned team"); req.set_action(qm::proto::SpaceRequest::CREATE);
        const auto chat=db.spaces(b,req).result().created();
        QVERIFY(chat);
        m.conversationId=chat; m.fromUser=b; m.text="archive";
        QVERIFY(db.saveMessage(m).result().id);
        const QVariantList ids{qint64(a),qint64(b)};
        auto bulk=[&](QString action,QVariantList users,QStringList owners=QStringList{}){
            return perform(0,{{"op","BULK"},{"ids",users},{"action",action},{"confirmed",owners}},true);
        };
        QCOMPARE(bulk("RESET",ids)["changed"].toList().size(),2);
        QCOMPARE(status(b)["networkUsed"].toInt(),0);
        const auto owners=bulk("CHECK",ids)["owners"].toStringList();
        QCOMPARE(owners.size(),1);
        QVERIFY(bulk("DELETE",ids).contains("error"));
        QCOMPARE(status(0)["items"].toList().value(0).toMap()["owned"].toInt(),0);
        QCOMPARE(bulk("SKIP",ids)["changed"].toList().size(),1);
        QCOMPARE(status(0)["items"].toList().value(0).toMap()["owned"].toInt(),1);
        auto deleted=bulk("DELETE",{qint64(b)},owners);
        QVERIFY2(!deleted.contains("error"),qPrintable(deleted["error"].toString()));
        const auto stock=status(0)["items"].toList().value(0).toMap();
        QCOMPARE(stock["owned"].toInt(),2);
        QCOMPARE(stock["listed"].toInt(),0);
        QCOMPARE(db.audit(0,"archive",true).result()["results"].toList().size(),1);
        QCOMPARE(db.userById(b).result()->service,"removed");
    }

    void economy() {
        QTemporaryDir temp;
        qm::StorageManager db(temp.filePath("economy.sqlite"));
        QVERIFY(db.start().result());
        qm::UserRecord u;
        u.username="sender";
        u.displayName="Sender";
        u.salt=u.passwordHash="secret";
        const auto a=db.createUser(u).result()->id;
        u.username="buyer";
        const auto b=db.createUser(u).result()->id;
        const auto room=db.ensureNews().result().second;
        QVERIFY(room);
        QVERIFY(db.subscribeNews(a).result() && db.subscribeNews(b).result());
        using Map=QVariantMap;
        auto perform=[&](qint64 id,const Map &action,bool admin=false){return db.account(id,action,admin).result();};
        const Map deposit{{"op","CREDIT"},{"amount",500}};
        QVERIFY(perform(a,deposit).contains("error"));
        auto state=perform(a,deposit,true);
        QVERIFY2(!state.contains("error"),qPrintable(state["error"].toString()));
        QCOMPARE(state["credits"].toInt(),500);
        QCOMPARE(db.history(room,0,10,a).result().size(),1);
        QVERIFY(db.history(room,0,10,b).result().isEmpty());
        qm::proto::ChatSearchReq sr;
        sr.set_query("credits");
        auto hits=db.searchMessages(b,sr).result();
        QVERIFY(hits && !hits->hits_size());
        QVERIFY(db.spaces(b,{}).result().spaces(0).preview().empty());
        auto issue=perform(0,{{"op","ISSUE"},{"title","Test gift"},{"price",30},{"quantity",3},{"asset","gift.png"},{"media","image"}},true);
        QVERIFY(!issue.contains("error"));
        const auto id=issue["items"].toList().first().toMap()["id"];
        Map buy{{"op","BUY"},{"item",id},{"price",30},{"seller",0},{"quantity",2},{"key","p1"}};
        QVERIFY(perform(b,buy).contains("error"));
        QCOMPARE(perform(a,buy)["credits"].toInt(),440);
        QVERIFY(perform(a,buy).contains("error"));
        buy["key"]="p2";
        QVERIFY(perform(a,buy).contains("error"));
        QCOMPARE(perform(b,deposit,true)["credits"].toInt(),500);
        Map sell{{"op","LIST"},{"item",id},{"price",80},{"quantity",3}};
        QVERIFY(perform(a,sell).contains("error"));
        sell["quantity"]=1;
        QVERIFY(!perform(a,sell).contains("error"));
        buy["seller"]=qint64(a);
        buy["quantity"]=1;
        QVERIFY(perform(b,buy).contains("error"));
        buy["price"]=80;
        QCOMPARE(perform(b,buy)["credits"].toInt(),420);
        QCOMPARE(perform(a,{})["credits"].toInt(),520);
        QVariantList limits{Map{{"kind","calls"},{"unit",0},{"cap",1}},Map{{"kind","messages"},{"unit",1},{"cap",5}},
                            Map{{"kind","downloads"},{"unit",1},{"cap",2048}},Map{{"kind","meetings"},{"unit",1},{"cap",8000}},
                            Map{{"kind","images"},{"unit",0},{"cap",1}},Map{{"kind","files"},{"unit",1},{"cap",4096}},
                            Map{{"kind","videos"},{"unit",0},{"cap",0}}};
        QVERIFY(!perform(0,{{"op","PLAN"},{"price",120},{"limits",limits}},true).contains("error"));
        QVERIFY(db.meter(a,"downloads",1,1024).result());
        QVERIFY(!db.meter(a,"downloads",1,1025).result());
        QVERIFY(db.meter(a,"downloads",1,1024).result());
        QVERIFY(db.meter(a,"meetings",1,0).result());
        QVERIFY(db.meter(a,"meetings",0,6000).result());
        QVERIFY(!db.meter(a,"meetings",0,2100).result());
        QVERIFY(!db.meter(a,"meetings",1,0).result());
        QVERIFY(db.meter(a,"images",1,2048).result());
        QVERIFY(!db.meter(a,"images",1,4096).result());
        QVERIFY(!db.meter(a,"videos",1,32).result());
        QVERIFY(!db.meter(a,"files",1,4100).result());
        QVERIFY(db.admitCall(a,b).result());
        QVERIFY(!db.admitCall(a,b).result());
        qm::MessageRecord m;
        m.conversationId=db.directConversation(a,b).result();
        m.fromUser=a; m.text="hello"; m.clientMsgId="once";
        const auto sent=db.saveMessage(m).result();
        QVERIFY(sent.id);
        QCOMPARE(db.saveMessage(m).result().id,sent.id);
        m.clientMsgId="twice";
        QVERIFY(!db.saveMessage(m).result().id);
        QVERIFY(!perform(a,{{"op","RESET"}},true).contains("error"));
        QVERIFY(db.saveMessage(m).result().id);
        const Map badge{{"op","BADGE"},{"badge",QStringLiteral("🔥")}};
        QVERIFY(perform(a,badge).contains("error"));
        state=perform(a,{{"op","BUY_PREMIUM"},{"price",120},{"key","p3"}});
        QCOMPARE(state["credits"].toInt(),400);
        QVERIFY(state["premium"].toBool() && !state["renewal"].toInt());
        QVERIFY(!perform(a,badge).contains("error"));
        m.clientMsgId="premium";
        QVERIFY(db.saveMessage(m).result().id);
        QVERIFY(!perform(a,{{"op","TAG"},{"tag","QA"}},true).contains("error"));
        QVERIFY(!perform(0,{{"op","EMOJI"},{"pattern","fire"},{"glyph",QStringLiteral("🔥")}},true).contains("error"));
        QCOMPARE(perform(b,{})["emoji"].toList().size(),1);
        QCOMPARE(perform(b,{})["badges"].toMap()[QString::number(a)].toMap()["tag"].toString(),"QA");
        // Expire memberships in a temporary SQLite fixture to exercise the scheduled worker.
        auto expire=[&] {
            {
                auto clockDb=QSqlDatabase::addDatabase("QSQLITE","expired-wallet");
                clockDb.setDatabaseName(temp.filePath("economy.sqlite"));
                QVERIFY(clockDb.open());
                QSqlQuery tick(clockDb);
                QVERIFY(tick.exec("UPDATE wallets SET until_ms=1 WHERE until_ms>0"));
                clockDb.close();
            }
            QSqlDatabase::removeDatabase("expired-wallet");
            QVERIFY(!perform(0,{{"op","TICK"}},true).contains("error"));
        };
        QCOMPARE(perform(a,{{"op","RENEWAL"},{"enabled",true},{"price",120}})["renewal"].toInt(),120);
        expire();
        QCOMPARE(perform(a,{})["credits"].toInt(),280);
        QVERIFY(perform(a,{})["premium"].toBool());
        QVERIFY(!perform(0,{{"op","PLAN"},{"price",150}},true).contains("error"));
        expire();
        QCOMPARE(perform(a,{})["credits"].toInt(),280);
        QVERIFY(!perform(a,{})["premium"].toBool());
        QVERIFY(perform(a,{{"op","GRANT"},{"days",30}},true)["premium"].toBool());
        QVERIFY(!perform(a,{{"op","GRANT"},{"days",0}},true)["premium"].toBool());
        db.stop();
    }

    void chatSpaces() {
        QTemporaryDir temp;
        const auto file = temp.filePath("spaces.sqlite");
        qm::StorageManager db(file);
        QVERIFY(db.start().result());
        qm::UserRecord u;
        u.username = "owner";
        u.displayName = "Owner";
        u.salt = u.passwordHash = "test";
        const auto a = db.createUser(u).result()->id;
        u.username = "reader";
        u.displayName = "Reader";
        const auto b = db.createUser(u).result()->id;
        using P = qm::proto::PersonalRequest;
        P change;
        change.set_action(P::BIRTHDAY);
        change.set_birthday("02-31");
        QVERIFY(!db.personal(b,change).result());
        change.set_birthday(QDate::currentDate().toString("MM-dd").toStdString());
        QVERIFY(db.personal(b,change).result());
        QVERIFY(db.personal(a).result()->birthdays_today().empty());
        auto direct=db.directConversation(a,b).result();
        qm::MessageRecord note;
        note.fromUser=a;
        note.conversationId=direct;
        note.text="before";
        QVERIFY(db.saveMessage(note).result().id);
        QCOMPARE(db.personal(a).result()->birthdays_today_size(),1);
        change.set_peer(b);
        change.set_action(P::BLOCK);
        QVERIFY(db.personal(a,change).result());
        QVERIFY(db.blocked(b,a).result());
        QVERIFY(!db.saveMessage(note).result().id);
        QVERIFY(db.personal(a).result()->birthdays_today().empty());
        change.set_action(P::UNBLOCK);
        QVERIFY(db.personal(a,change).result());
        change.set_action(P::CLEAR);
        QVERIFY(db.personal(a,change).result());
        QVERIFY(db.history(direct,0,10,a).result().isEmpty());
        QCOMPARE(db.history(direct,0,10,b).result().size(),1);
        QCOMPARE(db.recentChats(a).result().size(),1);
        qm::proto::ChatSearchReq personalQuery;
        personalQuery.set_query("before");
        const auto cleared=db.searchMessages(a,personalQuery).result();
        const auto retained=db.searchMessages(b,personalQuery).result();
        QVERIFY(cleared && cleared->hits_size()==0);
        QVERIFY(retained && retained->hits_size()==1);
        auto trace=db.audit(direct,"OwNeR",true).result();
        QCOMPARE(trace["results"].toList().size(),1);
        QCOMPARE(trace["results"].toList().first().toMap()["cleared"].toInt(),1);
        QCOMPARE(trace["rooms"].toList().first().toMap()["kind"].toString(),"personal");
        change.set_action(P::DELETE_CHAT);
        change.set_both(true);
        QVERIFY(db.personal(a,change).result());
        QVERIFY(db.history(direct,0,10,b).result().isEmpty());
        QVERIFY(db.recentChats(a).result().isEmpty());
        QVERIFY(db.recentChats(b).result().isEmpty());
        trace=db.audit(0,"before",true).result();
        QCOMPARE(trace["results"].toList().size(),1);
        QCOMPARE(trace["results"].toList().first().toMap()["cleared"].toInt(),2);
        QVERIFY(db.saveMessage(note).result().id);
        QCOMPARE(db.history(direct,0,10,b).result().size(),1);
        QCOMPARE(db.recentChats(a).result().size(),1);
        using R = qm::proto::SpaceRequest;
        quint64 id = 0;
        auto act = [&](quint64 actor,R::Action action,quint64 target=0) {
            R request;
            request.set_id(id);
            request.set_title("News");
            request.set_channel(true);
            request.set_action(action);
            request.set_target(target);
            return db.spaces(actor,request,!actor).result();
        };
        const auto result = act(a,R::CREATE);
        QVERIFY2(result.created(),result.error().c_str());
        id = result.created();
        QVERIFY(!act(a,R::LEAVE).error().empty());
        QVERIFY(!act(a,R::APPROVE,b).error().empty());
        QVERIFY(act(b,R::APPLY).spaces(0).pending());
        QVERIFY(!db.isMember(id,b).result());
        QVERIFY(!act(0,R::APPROVE,b).error().empty());
        QVERIFY(!act(b,R::APPROVE,b).error().empty());
        QVERIFY(act(a,R::APPROVE,b).error().empty());
        QVERIFY(db.isMember(id,b).result());
        QVERIFY(!db.isMember(id,b,true).result());
        qm::MessageRecord post;
        post.conversationId = id;
        post.fromUser = b;
        post.text = "Members only";
        QVERIFY(!db.saveMessage(post).result().id);
        QVERIFY(act(a,R::GRANT,b).error().empty());
        QVERIFY(db.saveMessage(post).result().id);
        QVERIFY(act(0,R::LIST).spaces(0).preview().empty());
        QVERIFY(!act(a,R::ARCHIVE).error().empty());
        QVERIFY(act(0,R::ARCHIVE).spaces(0).archived());
        QVERIFY(!db.isMember(id,b).result());
        QCOMPARE(act(a,R::LIST).spaces_size(),0);
        QVERIFY(act(0,R::RESTORE).error().empty());
        QVERIFY(act(a,R::STEP_DOWN).spaces(0).departing());
        QVERIFY(act(0,R::TRANSFER,b).error().empty());
        QVERIFY(!db.isMember(id,a).result());
        QVERIFY(!db.isMember(id,a,true).result());
        QVERIFY(!act(a,R::REMOVE,b).error().empty());
        db.stop();
        qm::StorageManager reopened(file);
        QVERIFY(reopened.start().result());
        const auto saved = reopened.spaces(0,R{},true).result();
        QCOMPARE(saved.spaces_size(),1);
        QCOMPARE(saved.spaces(0).owner(),b);
        QCOMPARE(saved.spaces(0).count(),1u);
        QVERIFY(reopened.isMember(id,b,true).result());
        qm::proto::ChatSearchReq sr;
        sr.set_query("MEMBERS");
        sr.set_conversation_id(id);
        auto hits=reopened.searchMessages(a,sr).result();
        QVERIFY(hits && hits->hits_size()==0);
        hits=reopened.searchMessages(b,sr).result();
        QVERIFY(hits && hits->hits_size()==1);
        const auto mid=hits->hits(0).message_id();
        QVERIFY(reopened.changeMessage(id,mid,b,qm::StorageManager::Delete).result());
        hits=reopened.searchMessages(b,sr).result();
        QVERIFY(hits && hits->hits_size()==0);
        QVERIFY(reopened.history(id,0,20,b).result().first().text.isEmpty());
        auto audit=reopened.audit(id,"MEMBERS",true).result();
        QCOMPARE(audit["results"].toList().size(),1);
        QCOMPARE(audit["results"].toList().first().toMap()["body"].toString(),"Members only");
        post.text="100%_safe";
        QVERIFY(reopened.saveMessage(post).result().id);
        sr.set_query("%_");
        hits=reopened.searchMessages(b,sr).result();
        QVERIFY(hits && hits->hits_size()==1);
        for (int i=0;i<42;++i) {
            post.text=QString::fromUtf8("Привет ")+QString::number(i);
            QVERIFY(reopened.saveMessage(post).result().id);
        }
        sr.set_query("ПРИВЕТ");
        hits=reopened.searchMessages(b,sr).result();
        QVERIFY(hits && hits->hits_size()==40 && hits->next_before());
        sr.set_before_message_id(hits->next_before());
        hits=reopened.searchMessages(b,sr).result();
        QVERIFY(hits && hits->hits_size()==2 && !hits->next_before());
        R erase;
        erase.set_action(R::DELETE_SPACE);
        erase.set_id(id);
        QVERIFY(reopened.spaces(0,erase,true).result().error().empty());
        reopened.stop();
        qm::StorageManager afterDelete(file);
        QVERIFY(afterDelete.start().result());
        audit=afterDelete.audit(id,{},true).result();
        QCOMPARE(audit["results"].toList().size(),40);
        const auto next=audit["next"].toULongLong();
        QVERIFY(next);
        QCOMPARE(afterDelete.audit(id,{},true,next).result()["results"].toList().size(),4);
        QCOMPARE(afterDelete.audit(0,"MEMBERS",true).result()["results"].toList().size(),1);
        hits=afterDelete.searchMessages(b,sr).result();
        QVERIFY(hits && hits->hits_size()==0);
        afterDelete.stop();
    }

    void cancelledUploads() {
        QTemporaryDir temp;
        qm::StorageManager db(temp.filePath("users.sqlite"));
        QVERIFY(db.start().result());
        qm::SessionRegistry sessions;
        qm::FileService files(&db, &sessions, temp.path());
        qm::RequestContext ctx{};
        ctx.conn = 42;
        qm::UserRecord sender;
        sender.username="upload"; sender.displayName="Uploader";
        sender.passwordHash=sender.salt="test";
        auto account=db.createUser(sender).result();
        QVERIFY(account);
        ctx.user=account->id;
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
        QTcpServer reservation;
        QVERIFY(reservation.listen(QHostAddress::LocalHost,0));
        settings.tcpPort = 0;
        settings.httpPort = reservation.serverPort();
        reservation.close();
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
        qmlRegisterType<qm::SoftwareVideo>("QtMeet", 1, 0, "SoftwareVideo");
        qmlRegisterSingletonInstance("QtMeet.Server", 1, 0, "Admin", &admin);
        qmlRegisterSingletonInstance("QtMeet", 1, 0, "Shell", &shell);
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.load(QUrl("qrc:/qml/AdminMain.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        checkDesktopFrame(window);
        if (qEnvironmentVariableIsSet("QTMEET_CHROME_TEST")) {
            QCOMPARE(warnings.count(),0);
            return;
        }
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
        qm::proto::SpaceRequest req;
        req.set_action(qm::proto::SpaceRequest::CREATE);
        req.set_title("Team updates");
        req.set_channel(true);
        QVERIFY(admin.savePermissions(user->id,"Team member",true,false));
        QVERIFY(!server.storage()->setCreationRights(user->id,"  ",true,true).result());
        QVERIFY(!server.storage()->setCreationRights(server.adminId(),"Member",false,false).result());
        QCOMPARE(server.storage()->userById(user->id).result()->roleName,"Team member");
        const auto permissions=server.storage()->account(user->id,{{"op","STATUS"}}).result()["permissions"].toMap();
        QVERIFY(permissions["can_group"].toBool());
        QVERIFY(!permissions["can_channel"].toBool());
        QVERIFY(!server.storage()->spaces(user->id,req).result().error().empty());
        QVERIFY(admin.savePermissions(user->id,"Publisher",false,true));
        req.set_channel(false);
        QVERIFY(!server.storage()->spaces(user->id,req).result().error().empty());
        req.set_channel(true);
        auto created = server.storage()->spaces(user->id,req).result().created();
        QVERIFY(created);
        window->setProperty("currentPage",8);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("adminSpaces"),"click"));
        QTRY_COMPARE(admin.spaces().size(),2);
        QTest::qWait(160);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("spaces.png");
        QCOMPARE(admin.spaces().last().toMap().value("owner").toULongLong(),user->id);
        auto *storage = server.storage();
        const auto news=admin.spaces().first().toMap()["id"].toULongLong();
        QVERIFY(admin.spaces().first().toMap()["news"].toBool());
        QVERIFY(storage->isMember(news,user->id).result());
        QVERIFY(!storage->isMember(news,user->id,true).result());
        auto *post=window->findChild<QObject *>("postNews");
        QVERIFY(post && QMetaObject::invokeMethod(post,"click"));
        auto *newsEditor=window->findChild<QObject *>("newsText");
        QVERIFY(newsEditor);
        QTRY_VERIFY(newsEditor->property("visible").toBool());
        newsEditor->setProperty("text","Office opens at eight");
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) { QTest::qWait(180); window->grabWindow().save("post-news.png"); }
        auto *publish=window->findChild<QObject *>("publishNews");
        QVERIFY(publish && QMetaObject::invokeMethod(publish,"click"));
        QCOMPARE(storage->history(news,0,10).result().first().text,QString("Office opens at eight"));
        auto list=storage->spaces(user->id,{}).result();
        QCOMPARE(list.spaces(0).unread(),1u);
        QVERIFY(admin.moderate(user->id,6));
        QVERIFY(storage->userById(user->id).result()->restrictedUntil>QDateTime::currentMSecsSinceEpoch());
        QVERIFY(!storage->isMember(created,user->id,true).result());
        QVERIFY(admin.moderate(user->id,0));
        QVERIFY(storage->isMember(created,user->id,true).result());
        auto key=admin.issueBotKey("Build monitor");
        QCOMPARE(key.size(),67);
        QCOMPARE(admin.bots().size(),1);
        auto bot=admin.bots().first().toMap()["id"].toULongLong();
        QNetworkAccessManager api;
        auto callApi=[&](const QString &path, const QByteArray &payload=QByteArray{}) {
            QNetworkRequest req(QUrl(QString("http://127.0.0.1:%1/api/v1/").arg(settings.httpPort)+path));
            req.setRawHeader("Authorization","Bearer "+key.toLatin1());
            req.setHeader(QNetworkRequest::ContentTypeHeader,"application/octet-stream");
            req.setTransferTimeout(5000);
            auto *reply=payload.isEmpty()?api.get(req):api.post(req,payload);
            QEventLoop wait;
            connect(reply,&QNetworkReply::finished,&wait,&QEventLoop::quit);
            if (!reply->isFinished()) wait.exec();
            auto result=qMakePair(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),reply->readAll());
            reply->deleteLater();
            return result;
        };
        QCOMPARE(callApi("getMe").first,200);
        const auto room=QString::number(created);
        const auto body=QJsonDocument(QJsonObject{{"chat_id",room},{"text","hello from bot"}}).toJson();
        QCOMPARE(callApi("requestJoin",body).first,200);
        QCOMPARE(callApi("getHistory?chat_id="+room).first,403);
        req.set_id(created);
        req.set_target(bot);
        req.set_action(qm::proto::SpaceRequest::APPROVE);
        QVERIFY(storage->spaces(user->id,req).result().error().empty());
        QCOMPARE(callApi("sendMessage",body).first,403);
        req.set_action(qm::proto::SpaceRequest::GRANT);
        QVERIFY(storage->spaces(user->id,req).result().error().empty());
        QCOMPARE(callApi("sendMessage",body).first,200);
        QByteArray binary(150000,'a');
        binary[101]=0;
        const auto upload=callApi("sendFile?name=sample.bin&chat_id="+room,binary);
        QCOMPARE(upload.first,200);
        const auto fid=QJsonDocument::fromJson(upload.second).object()["result"].toObject()["file_id"].toString();
        QVERIFY(!fid.isEmpty());
        QCOMPARE(callApi("getFile?file_id="+fid).second,binary);
        const auto blob=storage->fileById(fid).result()->blobPath;
        QVERIFY(QFileInfo::exists(blob));
        QVERIFY(callApi("getHistory?chat_id="+room).second.contains("hello from bot"));
        QVERIFY(server.sessions()->activity(bot)>=8);
        req.set_action(qm::proto::SpaceRequest::TRANSFER);
        QVERIFY(!storage->spaces(user->id,req).result().error().empty());
        QVERIFY(admin.moderate(bot,-1));
        QCOMPARE(callApi("getMe").first,401);
        QVERIFY(admin.moderate(bot,0));
        const auto replacement=admin.issueBotKey("",bot);
        QCOMPARE(callApi("getMe").first,401);
        key=replacement;
        QCOMPARE(callApi("getMe").first,200);
        admin.spaceAction("ARCHIVE",created);
        QTRY_VERIFY(admin.spaces().last().toMap().value("archived").toBool());
        QCOMPARE(callApi("getFile?file_id="+fid).first,404);
        window->setProperty("currentPage",5);
        QTest::qWait(120);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("bots.png");
        admin.spaceAction("DELETE_SPACE",created);
        QTRY_COMPARE(admin.spaces().size(),1);
        QVERIFY(storage->history(created,0,10).result().isEmpty());
        QVERIFY(!storage->fileById(fid).result());
        QVERIFY(!QFileInfo::exists(blob));
        QCOMPARE(scans.size(), 0);
        for (int i = 0; i < 5; ++i) {
            window->setProperty("currentPage", i);
            QTest::qWait(120);
            if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS"))
                window->grabWindow().save(QString("admin%1.png").arg(i));
        }
        QCOMPARE(scans.size(), 0);
        auto *permissionEditor=window->findChild<QObject *>("permissionsDialog");
        QVERIFY(permissionEditor);
        window->setProperty("currentPage",3);
        QTest::qWait(140);
        QTest::mouseClick(window,Qt::RightButton,{},QPoint(383,248));
        QTest::qWait(175);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("user-menu.png");
        QTest::keyClick(window,Qt::Key_Escape);
        QTest::qWait(100);
        QVERIFY(QMetaObject::invokeMethod(permissionEditor,"edit",Q_ARG(QVariant,admin.onlineUsers().first())));
        QTest::qWait(150);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("permissions.png");
        QCOMPARE(window->findChild<QObject *>("roleName")->property("text").toString(),"Publisher");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("savePermissions"),"click"));
        window->setProperty("currentPage",6);
        auto *auditEntries=window->findChild<QObject *>("auditEntries");
        QVERIFY(auditEntries);
        QTRY_COMPARE(auditEntries->property("count").toInt(),3);
        QTest::qWait(180);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("audit.png");
        auto *filter=window->findChild<QObject *>("auditSearch");
        QVERIFY(filter);
        filter->setProperty("text","BUILD MONITOR");
        QTRY_COMPARE(auditEntries->property("count").toInt(),2);
        filter->setProperty("text","sample.bin");
        QTRY_COMPARE(auditEntries->property("count").toInt(),1);
        QVERIFY(!server.sendDirect(server.adminId(),"bad"));
        QVERIFY(!server.sendDirect(bot,"bad"));
        QVERIFY(!server.sendDirect(user->id,"  "));
        QVERIFY(admin.sendDirect(user->id,"Your channel is ready."));
        const auto roomId=storage->directConversation(server.adminId(),user->id).result();
        QVERIFY(roomId && roomId!=news);
        QCOMPARE(storage->history(roomId,0,10,user->id).result().first().text,"Your channel is ready.");
        qm::MessageRecord reply;
        reply.conversationId=roomId;
        reply.fromUser=user->id;
        reply.text="Thanks for the update!";
        QVERIFY(storage->saveMessage(reply).result().id);
        const auto messages=storage->adminThread(server.adminId(),user->id,0).result();
        QCOMPARE(messages.size(),2);
        QVERIFY(!messages.last().toMap()["mine"].toBool());
        QVERIFY(storage->adminThread(server.adminId(),bot,0).result().isEmpty());
        QCOMPARE(storage->adminThread(server.adminId(),user->id,messages.last().toMap()["id"].toULongLong()).result().size(),1);
        window->setProperty("currentPage",9);
        auto *chat=window->findChild<QObject *>("adminChat");
        QVERIFY(chat);
        QVERIFY(QMetaObject::invokeMethod(chat,"selectPeer",Q_ARG(QVariant,QVariant(qint64(user->id)))));
        QTRY_COMPARE(window->findChild<QObject *>("adminMessages")->property("count").toInt(),2);
        QTest::qWait(160);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("admin-chat.png");
        window->setProperty("currentPage",7);
        auto *price=window->findChild<QObject *>("premiumPrice");
        QVERIFY(price);
        QTRY_COMPARE(price->property("text").toString(),"100");
        QTest::qWait(160);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("plans.png");
        QImage icon(64,64,QImage::Format_RGB32);
        icon.fill(QColor("#5799e8"));
        const auto art=temp.filePath("art.png");
        QVERIFY(icon.save(art));
        QSignalSpy accountUpdated(&admin,&qm::AdminController::accountReady);
        admin.manageAccount(0,{{"op","ISSUE"},{"source",QUrl::fromLocalFile(art)},{"price",10},{"quantity",4},{"title","Sky"}});
        QTRY_COMPARE(accountUpdated.count(),1);
        auto issued=accountUpdated.takeFirst().last().toMap();
        QVERIFY2(!issued.contains("error"),qPrintable(issued["error"].toString()));
        QCOMPARE(issued["items"].toList().size(),1);
        QVERIFY(QFileInfo::exists(temp.filePath("blobs/collectibles/"+issued["items"].toList().first().toMap()["asset"].toString())));
        admin.manageAccount(0,{{"op","EMOJI"},{"source",QUrl::fromLocalFile(art)},{"pattern","sky"}});
        QTRY_COMPARE(accountUpdated.count(),1);
        auto icons=accountUpdated.takeFirst().last().toMap()["emoji"].toList();
        QCOMPARE(icons.size(),1);
        QVERIFY(icons.first().toMap()["picture"].toString().startsWith("data:image/png;base64,"));
        window->findChild<QObject *>("adminPlans")->setProperty("tab",1);
        QTRY_COMPARE(window->findChild<QObject *>("giftTiles")->property("count").toInt(),1);
        QTest::qWait(120);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("inventory.png");
        auto *addGift=window->findChild<QObject *>("addGift");
        QVERIFY(addGift);
        QVERIFY(QMetaObject::invokeMethod(addGift,"click"));
        auto *issueDialog=window->findChild<QObject *>("issueGift");
        QTRY_VERIFY(issueDialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(issueDialog,"close"));
        window->setProperty("currentPage",3);
        qm::proto::SpaceRequest owned;
        owned.set_title("Review this channel");
        owned.set_channel(true);
        owned.set_action(qm::proto::SpaceRequest::CREATE);
        QVERIFY(storage->spaces(user->id,owned).result().created());
        auto *all=window->findChild<QObject *>("allAccounts");
        QVERIFY(all);
        QVERIFY(QMetaObject::invokeMethod(all,"click"));
        auto *bulk=window->findChild<QObject *>("bulkUsers");
        QTRY_VERIFY(bulk->property("all").toBool());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("deleteUsers"),"click"));
        auto *review=window->findChild<QObject *>("bulkReview");
        QTRY_VERIFY(review->property("visible").toBool());
        QVERIFY(!bulk->property("owners").toStringList().isEmpty());
        QTest::qWait(140);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("review-users.png");
        QVERIFY(QMetaObject::invokeMethod(review,"close"));
        QVERIFY(QMetaObject::invokeMethod(all,"click"));
        auto *manage=window->findChild<QObject *>("manageWallet");
        QVERIFY(manage);
        const QVariantMap person{{"id",qint64(user->id)},{"username","pending"}};
        QVERIFY(QMetaObject::invokeMethod(manage,"showUser",Q_ARG(QVariant,person)));
        QTRY_VERIFY(!manage->property("busy").toBool());
        QTest::qWait(150);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("manage.png");
        window->findChild<QObject *>("creditAmount")->setProperty("text","100");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("creditUser"),"click"));
        auto *change=window->findChild<QObject *>("accountChange");
        QTRY_VERIFY(change->property("visible").toBool());
        QTest::qWait(140);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("confirm-account.png");
        QVERIFY(QMetaObject::invokeMethod(change,"close"));
        QVERIFY(QMetaObject::invokeMethod(manage,"close"));
        window->setProperty("currentPage",4);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("openAllowance"),"click"));
        auto *allowance=window->findChild<QObject *>("allowanceDialog");
        QVERIFY(allowance);
        QTRY_COMPARE(window->findChild<QObject *>("cycleGB")->property("text").toString(),"5");
        QTest::qWait(120);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("allowance.png");
        window->findChild<QObject *>("cycleGB")->setProperty("text","5.25");
        window->findChild<QObject *>("resetPrice")->setProperty("text","35");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("saveAllowance"),"click"));
        QTRY_VERIFY(!allowance->property("visible").toBool());
        const auto newPlan=storage->account(0,{{"op","STATUS"}},true).result();
        QCOMPARE(newPlan["monthlyBytes"].toLongLong(),5250000000LL);
        QCOMPARE(newPlan["resetPrice"].toInt(),35);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("openPorts"),"click"));
        QTest::qWait(150);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("ports.png");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("portsDialog"),"close"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("openActivity"),"click"));
        QTest::qWait(150);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("activity.png");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("activityDialog"),"close"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("openDatabase"), "click"));
        auto *databaseDialog = window->findChild<QObject *>("databaseDialog");
        QVERIFY(databaseDialog);
        auto *databaseEngine = databaseDialog->findChild<QObject *>("databaseEngine");
        QVERIFY(databaseEngine);
        databaseEngine->setProperty("currentIndex",1);
        QTest::qWait(120);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) window->grabWindow().save("postgres.png");
        QVERIFY(QMetaObject::invokeMethod(databaseDialog,"close"));
        if (admin.multicastSupported()) {
            auto *groupSwitch = window->findChild<QObject *>("multicastVideo");
            QVERIFY(groupSwitch);
            QVERIFY(!admin.multicastVideo());
            admin.setTransportMode(1);
            QVERIFY(!admin.multicastVideo()); // "On demand" never opts into multicast.
            QVERIFY(QMetaObject::invokeMethod(groupSwitch,"click"));
            QTRY_VERIFY(admin.multicastVideo());
            admin.setMulticastTtl(4);
            QVERIFY(saved.load(temp.filePath("server.ini")));
            QVERIFY(saved.server().multicastVideo);
            QCOMPARE(saved.server().multicastTtl,4);
            QCOMPARE(admin.transportMode(),1);
            QTest::qWait(180);
            if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS"))
                window->grabWindow().save("multicast-settings.png");
            admin.setMulticastVideo(false);
            admin.setTransportMode(0);
        }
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
#ifdef Q_OS_WIN
        QVERIFY(std::any_of(system.cbegin(),system.cend(),[](const qm::SourceSpec &source) {
            return source.format == "wasapi" && source.location == "default";
        }));
#endif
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
        auto *type = editor->findChild<QObject *>("sourceType");
        auto *url = editor->findChild<QObject *>("feedUrl");
        QVERIFY(type && url);
        type->setProperty("currentIndex", 1);
        const auto fixture = qEnvironmentVariable("QTMEET_TEST_TS");
        QProcess stream;
        if (fixture.isEmpty()) {
            url->setProperty("text", "udp://239.1.1.1:5000");
        } else {
            QUdpSocket socket;
            QVERIFY(socket.bind(QHostAddress::LocalHost,0));
            const auto address = QString("udp://127.0.0.1:%1").arg(socket.localPort());
            socket.close();
            url->setProperty("text",address);
            stream.start(qEnvironmentVariable("QTMEET_FFMPEG","ffmpeg"),
                         {"-loglevel","error","-re","-stream_loop","-1","-i",fixture,
                          "-map","0","-c","copy","-f","mpegts",address});
            QVERIFY(stream.waitForStarted());
        }
        QVERIFY(editor->property("network").toBool());
        QVariantMap result{{"format","mpegts"}, {"tracks",QVariantList{
            QVariantMap{{"index",65792},{"label","MPEG-2 · 1920×1080 · Program 101"},{"supported",true},{"video",true}},
            QVariantMap{{"index",65793},{"label","MP2 · 48000 Hz · Program 101"},{"supported",true},{"video",false}}}}};
        auto tracks = result["tracks"].toList();
        tracks.append(QVariantMap{{"index",65795},{"label","French · MP2 · PID 259"},{"supported",true},{"video",false}});
        tracks.append(QVariantMap{{"index",65794},{"label","MPEG-2 · 320×180 · Program 102"},{"supported",true},{"video",true}});
        result["tracks"] = tracks;
        result["programs"] = QVariantList{
            QVariantMap{{"id",101},{"name","Daily News"},{"videos",QVariantList{65792}},{"audios",QVariantList{65793,65795}}},
            QVariantMap{{"id",102},{"name","Sports"},{"videos",QVariantList{65794}},{"audios",QVariantList{65795}}}};
        Q_EMIT admin.feedAnalyzed(url->property("text").toString(), "", result);
        QTRY_COMPARE(editor->property("videos").toList().size(), 2);
        QTRY_COMPARE(editor->property("audios").toList().size(), 2);
        QTRY_COMPARE(editor->property("rows").toList().size(), 2);
        QCOMPARE(editor->property("choices").toList().size(), 2);
        QCOMPARE(editor->property("selected").toMap()["name"].toString(),"Daily News");
        if (!fixture.isEmpty()) {
            QSignalSpy heard(admin.preview(),&qm::ChannelPreview::audioReceived);
            QVERIFY(QMetaObject::invokeMethod(editor->findChild<QObject *>("togglePreview"),"click"));
            QTRY_COMPARE_WITH_TIMEOUT(admin.preview()->status(),QString("Live preview"),14000);
            QTRY_VERIFY(!heard.isEmpty());
            QVERIFY(!admin.preview()->audible());
        }
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) {
            QTest::qWait(200);
            window->grabWindow().save("network-editor.png");
            window->resize(960,620);
            QTest::qWait(160);
            window->grabWindow().save("group-small.png");
        }
        if (!fixture.isEmpty()) {
            QVERIFY(QMetaObject::invokeMethod(editor->findChild<QObject *>("togglePreview"),"click"));
            QVERIFY(!admin.preview()->active());
            stream.write("q");
            QVERIFY(stream.waitForFinished(4000));
        }
        QVERIFY(QMetaObject::invokeMethod(editor->findChild<QObject *>("moveChannelDown"),"click"));
        QCOMPARE(editor->property("selectedIndex").toInt(),1);
        QCOMPARE(editor->property("rows").toList().first().toMap()["name"].toString(),"Sports");
        QVERIFY(QMetaObject::invokeMethod(editor->findChild<QObject *>("addGroupChannel"),"click"));
        QCOMPARE(editor->property("rows").toList().size(),3);
        QVERIFY(QMetaObject::invokeMethod(editor,"removeRow"));
        QCOMPARE(editor->property("rows").toList().size(),2);
        admin.setTransportMode(1);
        QVERIFY(QMetaObject::invokeMethod(editor->findChild<QObject *>("saveGroup"),"click"));
        QTRY_VERIFY(!editor->property("visible").toBool());
        QCOMPARE(admin.channels().size(),2);
        QCOMPARE(admin.channels().last().toMap()["audioTracks"].toList().size(),2);
        QVERIFY(QMetaObject::invokeMethod(editor,"openEdit",Q_ARG(QVariant,admin.channels().last())));
        QTRY_VERIFY(editor->property("visible").toBool());
        QCOMPARE(editor->property("selectedIndex").toInt(),1);
        QCOMPARE(editor->property("choices").toList().size(),2);
        QVERIFY(QMetaObject::invokeMethod(editor, "close"));
        window->setProperty("currentPage", 0);
        if (qEnvironmentVariableIsSet("QTMEET_SNAPSHOTS")) {
            QTest::qWait(150);
            window->grabWindow().save("network-small.png");
        }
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
        publisher.setAudienceActive(false);
        QVERIFY(publisher.start());
        QCOMPARE(publisher.inputStatus(), QString("Waiting for viewers"));
        publisher.setAudienceActive(true);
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
