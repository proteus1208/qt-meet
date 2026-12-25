#pragma once

#include <QHostAddress>
#include <QString>

namespace qm {

enum class TransportMode {
    Direct = 0,     // unicast SFU relay to each participant / viewer
    Multicast = 1,  // legacy INI value for viewer-driven channel processing
};

struct DatabaseSettings
{
    bool postgres = false;
    QString host = QStringLiteral("127.0.0.1");
    int port = 5432;
    QString name = QStringLiteral("qtmeet");
    QString user = QStringLiteral("qtmeet");
    bool verifyTls = false;
    QString password; // Protected with Windows DPAPI on save. Empty uses libpq defaults.
};

struct ServerSettings
{
    DatabaseSettings database;
    QHostAddress bindAddress = QHostAddress::Any;
    quint16 tcpPort        = 7400;
    quint16 httpPort       = 7401;
    quint16 rtcPortMin     = 40000;
    quint16 rtcPortMax     = 40100;
    QString hostedFolder;
    QString dataDir;          // sqlite db + file blobs
    QString certFile;
    QString keyFile;
    int     netThreads     = 0;   // 0 = auto (cores / 2)
    int     handlerThreads = 0;   // 0 = auto (cores)
    TransportMode transportMode = TransportMode::Direct;
    bool multicastVideo = false;
    int multicastTtl = 1;
    int     defaultChannelBitrateKbps = 1200;
    bool    autoAccept = true;
    int     defaultCallBitrateKbps = 1200;
    int     defaultMeetingBitrateKbps = 1200;
    QString showHotkey = QStringLiteral("Ctrl+Shift+S");
};

struct ClientSettings
{
    QString serverHost;
    quint16 tcpPort = 7400;
    QString caFile;
    QString downloadDir;
    QString preferredCamera;
    QString preferredMicrophone;
    QString preferredSpeaker;
    QString showHotkey = QStringLiteral("Ctrl+Shift+Q");
};

/// Aim: ini-backed application settings for server and client.
class AppConfig
{
public:
    bool load(const QString &path);
    bool save(const QString &path) const;

    ServerSettings server() const;
    ClientSettings client() const;
    void setServer(const ServerSettings &settings);
    void setClient(const ClientSettings &settings);

    static QString defaultPath(const QString &appName);

private:
    ServerSettings m_server;
    ClientSettings m_client;
};

} // namespace qm
