#include <QApplication>
#include "core/SoftwareVideo.h"
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include "common/DesktopShell.h"
#include "common/SingleInstance.h"
#include "common/ResourceMonitor.h"
#include "media/HwDetector.h"
#include "StationController.h"

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    app.setOrganizationName("QtMeet");
    app.setApplicationName("QtMeetStreamingServer");
    app.setWindowIcon(QIcon(":/qml/theme/AppIcon.svg"));
    QQuickStyle::setStyle("Basic");
    const auto key=QStringLiteral("QtMeet.StreamingServer.SingleInstance");
    qm::SingleInstance instance(key);
    if (!instance.tryBecomePrimary()) {
        qm::SingleInstance::notifyPrimary(key);
        return 0;
    }
    qm::ResourceMonitor::configureGraphics();
    qm::HwDetector::startBenchmark();
    qm::DesktopShell shell("QtMeet Streaming Server");
    QObject::connect(&instance,&qm::SingleInstance::activationRequested,&shell,&qm::DesktopShell::showWindow);
    qm::StationController station;
    qmlRegisterType<qm::SoftwareVideo>("QtMeet",1,0,"SoftwareVideo");
    qmlRegisterSingletonInstance("QtMeet",1,0,"Shell",&shell);
    qmlRegisterSingletonInstance("QtMeet",1,0,"Station",&station);
    QQmlApplicationEngine engine;
    engine.load(QUrl("qrc:/qml/Station.qml"));
    if (engine.rootObjects().isEmpty()) return 1;
    shell.attachWindow(engine.rootObjects().first());
    return app.exec();
}
