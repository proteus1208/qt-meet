#include <QCommandLineParser>
#include <QCoreApplication>
#include <QApplication>
#include <QFileInfo>
#include <QProcess>
#include <QSharedMemory>
#include <QElapsedTimer>
#include <QThread>
#include <QUuid>
#include "admin/ActivityHistory.h"
#include <QDir>
#include <QTemporaryDir>
#include <QSystemTrayIcon>
#include <QQmlApplicationEngine>
#include "../client/core/EmojiProvider.h"
#include <QQuickStyle>
#include <QtQml>

#include <memory>

#include "admin/AdminController.h"
#include "../client/core/SoftwareVideo.h"
#include "common/AppConfig.h"
#include "common/BuildMode.h"
#include "common/DesktopShell.h"
#include "common/Logger.h"
#include "common/ResourceMonitor.h"
#include "common/SingleInstance.h"
#include "ServerApp.h"

namespace {

bool hasArg(int argc, char *argv[], const char *name)
{
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], name) == 0)
            return true;
    }
    return false;
}

// The launcher never binds a port. Its one-byte state is scoped to this launch,
// so a stopped service cannot be restarted by a stale flag from a previous run.
int supervise(const QString &dataDir)
{
    const auto key=QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSharedMemory shared(key);
    if (!shared.create(1)) {
        qCritical() << "Cannot start recovery monitor:" << shared.errorString();
        return 1;
    }
    auto *status=static_cast<volatile char *>(shared.data());
    *status=0;
    int attempts=0;
    bool resume=false;
    for (;;) {
        QProcess child;
        auto env=QProcessEnvironment::systemEnvironment();
        env.insert("QTMEET_WATCH_ID",key);
        env.insert("QTMEET_RESUME",resume ? "1" : "0");
        child.setProcessEnvironment(env);
        child.setProcessChannelMode(QProcess::ForwardedChannels);
        QElapsedTimer age;
        age.start();
        child.start(QCoreApplication::applicationFilePath(),QCoreApplication::arguments().mid(1));
        if (!child.waitForStarted() || !child.waitForFinished(-1)) return 1;
        if (*status==2 || (child.exitStatus()==QProcess::NormalExit && child.exitCode()==0)) return child.exitCode();
        if (child.exitStatus()==QProcess::NormalExit && child.exitCode()==1 && *status==0)
            return 1; // invalid configuration or port already in use
        qm::ActivityHistory(dataDir).unexpectedExit();
        resume=*status==1;
        if (age.elapsed()>=300000) attempts=0;
        if (attempts>=3) {
            qCritical("Stopped after three recovery attempts within short runs.");
            return 1;
        }
        QThread::sleep(2u << attempts++);
    }
}

} // namespace

int main(int argc, char *argv[])
{
    const bool headless = hasArg(argc, argv, "--headless");

    const auto watchId=qEnvironmentVariable("QTMEET_WATCH_ID");
    const bool recover=qEnvironmentVariableIntValue("QTMEET_RESUME")==1;
    qunsetenv("QTMEET_WATCH_ID");
    qunsetenv("QTMEET_RESUME");
    const bool monitor=watchId.isEmpty() && !qm::isDevelopmentMode(hasArg(argc,argv,"--dev"),hasArg(argc,argv,"--production"));
    std::unique_ptr<QCoreApplication> app;
    if (headless || monitor) {
        app = std::make_unique<QCoreApplication>(argc, argv);
    } else {
        auto *gui = new QApplication(argc, argv);
        QApplication::setQuitOnLastWindowClosed(!QSystemTrayIcon::isSystemTrayAvailable());
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        app.reset(gui);
    }

    QCoreApplication::setOrganizationName(QStringLiteral("QtMeet"));
    QCoreApplication::setApplicationName(QStringLiteral("QtMeetServer"));

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption({QStringLiteral("config"), QStringLiteral("Path to server ini file."), QStringLiteral("file")});
    parser.addOption({QStringLiteral("headless"), QStringLiteral("Run without the admin window.")});
    parser.addOption({QStringLiteral("dev"), QStringLiteral("Development mode: allow multiple server instances.")});
    parser.addOption({QStringLiteral("production"),
                      QStringLiteral("Production mode: single-instance (second launch raises the first).")});
    parser.process(*app);

    const bool development = qm::isDevelopmentMode(parser.isSet(QStringLiteral("dev")),
                                                   parser.isSet(QStringLiteral("production")));

    qm::Logger::install();
    qInfo("QtMeetServer mode: %s", development ? "development (multi-instance)" : "production (single-instance)");

    qm::AppConfig config;
    const QString configPath = parser.isSet(QStringLiteral("config"))
                                   ? parser.value(QStringLiteral("config"))
                                   : qm::AppConfig::defaultPath(QStringLiteral("server"));
    config.load(configPath);

    if (monitor) {
        const auto dataDir=config.server().dataDir;
        return supervise(dataDir.isEmpty() ? QDir::homePath()+"/.qtmeet/data" : dataDir);
    }
    QSharedMemory shared(watchId);
    if (!watchId.isEmpty() && !shared.attach()) {
        qCritical() << "Recovery channel unavailable:" << shared.errorString();
        return 1;
    }
    std::unique_ptr<qm::SingleInstance> instance;
    if (!headless && !development) {
        instance = std::make_unique<qm::SingleInstance>(QStringLiteral("QtMeet.Server.SingleInstance"));
        if (!instance->tryBecomePrimary()) {
            qm::SingleInstance::notifyPrimary(QStringLiteral("QtMeet.Server.SingleInstance"));
            return 0;
        }
    }

    if (!headless)
        qm::ResourceMonitor::configureGraphics();
    auto settings = config.server();
#ifdef Q_OS_WIN
    const auto installDir = QCoreApplication::applicationDirPath();
    if (settings.certFile.isEmpty() && settings.keyFile.isEmpty()
            && QFileInfo::exists(installDir + "/qtmeet-server.installed")) {
        const auto dir = settings.dataDir + "/identity";
        settings.certFile = dir + "/server.crt";
        settings.keyFile = dir + "/server.key";
        if (!QFileInfo::exists(dir)) {
            QDir().mkpath(settings.dataDir);
            QTemporaryDir staging(settings.dataDir + "/identity-XXXXXX");
            if (!staging.isValid()) {
                qCritical("Cannot write the server identity in the data directory.");
                return 1;
            }
            QProcess openssl;
            openssl.start(installDir + "/openssl.exe", {"req", "-config", installDir + "/qtmeet.cnf",
                "-x509", "-newkey", "rsa:3072", "-noenc", "-days", "825",
                "-subj", "/CN=QtMeet Server", "-keyout", staging.filePath("server.key"),
                "-out", staging.filePath("server.crt")});
            if (!openssl.waitForFinished(30000)
                    || openssl.exitStatus() != QProcess::NormalExit || openssl.exitCode() != 0
                    || !QDir().rename(staging.path(),dir))
                qCritical("Could not create the local QtMeet server identity.");
        }
        config.setServer(settings);
    }
#endif
    qm::ServerApp server(settings);
#ifdef Q_OS_WIN
    if (QFileInfo::exists(installDir+"/qtmeet-server.installed") &&
        !QFileInfo::exists(configPath) && !QFileInfo::exists(settings.dataDir+"/qtmeet.db")) {
        server.preferPostgresOnInstall();
        QObject::connect(&server,&qm::ServerApp::runningChanged,&server,[&] {
            if (!server.isRunning()) return;
            config.setServer(server.settings());
            if (!config.save(configPath)) qWarning("Cannot save the initial database selection.");
        },Qt::SingleShotConnection);
    }
#endif
    if (shared.isAttached()) {
        auto *status=static_cast<volatile char *>(shared.data());
        QObject::connect(&server,&qm::ServerApp::runningChanged,&server,[&server,status] {
            if (*status!=2) *status=server.isRunning() ? 1 : 0;
        });
        QObject::connect(app.get(),&QCoreApplication::aboutToQuit,app.get(),[status] { *status=2; });
    }
    QObject::connect(&server, &qm::ServerApp::errorOccurred, &server,
                     [](const QString &message) { qWarning().noquote() << message; });

    if (headless) {
        if (!server.start())
            return 1;
        return app->exec();
    }

    qmlRegisterType<qm::SoftwareVideo>("QtMeet", 1, 0, "SoftwareVideo");
    qm::AdminController admin(&server, configPath);
    qmlRegisterSingletonInstance("QtMeet.Server", 1, 0, "Admin", &admin);

    qm::DesktopShell shell(QStringLiteral("QtMeet Server"));
    shell.setShowHotkey(config.server().showHotkey);
    qmlRegisterSingletonInstance("QtMeet", 1, 0, "Shell", &shell);

    if (instance) {
        QObject::connect(instance.get(), &qm::SingleInstance::activationRequested, &shell,
                         &qm::DesktopShell::showWindow);
    }
    QObject::connect(&shell, &qm::DesktopShell::showHotkeyChanged, &shell, [&] {
        qm::AppConfig cfg;
        cfg.load(configPath);
        qm::ServerSettings s = server.settings();
        s.showHotkey = shell.showHotkey();
        const qm::ServerSettings previous = cfg.server();
        if (s.certFile.isEmpty())
            s.certFile = previous.certFile;
        if (s.keyFile.isEmpty())
            s.keyFile = previous.keyFile;
        if (s.dataDir.isEmpty())
            s.dataDir = previous.dataDir;
        s.hostedFolder = server.hostedFolder();
        cfg.setServer(s);
        cfg.save(configPath);
    });

    QQmlApplicationEngine engine;
    engine.addImageProvider("emoji",new EmojiProvider);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                     app.get(), [] { QCoreApplication::exit(-1); }, Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/qml/AdminMain.qml")));

    if (!engine.rootObjects().isEmpty()) {
        shell.attachWindow(engine.rootObjects().constFirst());
        if (recover) {
            qWarning("Recovering the previously running service after an unexpected exit.");
            server.startAsync();
        } else qInfo("Admin window ready. Service stopped. Click Start server to accept connections.");
    }

    return app->exec();
}
