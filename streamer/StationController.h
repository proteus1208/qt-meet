#pragma once

#include "common/ResourceMonitor.h"
#include "core/LoginStore.h"
#include "core/DesktopShare.h"
#include "core/NetworkClient.h"
#include "media/MediaTypes.h"
#include <QElapsedTimer>
#include <QSettings>
#include <QTimer>
#include <QVariantList>

namespace qm {
class DeviceFeed;

class StationController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool resumeOnLaunch READ resumeOnLaunch WRITE setResumeOnLaunch NOTIFY connectionChanged)
    Q_PROPERTY(bool online READ online NOTIFY connectionChanged)
    Q_PROPERTY(bool connecting READ connecting NOTIFY connectionChanged)
    Q_PROPERTY(QString name READ name NOTIFY connectionChanged)
    Q_PROPERTY(QString status READ status NOTIFY connectionChanged)
    Q_PROPERTY(QString host READ host NOTIFY connectionChanged)
    Q_PROPERTY(int port READ port NOTIFY connectionChanged)
    Q_PROPERTY(bool remembered READ remembered NOTIFY connectionChanged)
    Q_PROPERTY(bool canRemember READ canRemember CONSTANT)
    Q_PROPERTY(QVariantList channels READ channels NOTIFY channelsChanged)
    Q_PROPERTY(DesktopShare* desktopShare READ desktopShare NOTIFY pickerChanged)
    Q_PROPERTY(QStringList cameras READ cameras NOTIFY devicesChanged)
    Q_PROPERTY(QStringList microphones READ microphones NOTIFY devicesChanged)
public:
    explicit StationController(QObject *parent=nullptr);
    ~StationController() override;
    bool resumeOnLaunch() const;
    void setResumeOnLaunch(bool enabled);
    Q_INVOKABLE void restoreSession();
    bool online() const { return m_online; }
    bool connecting() const { return m_wanted && !m_online; }
    QString name() const { return m_login.username; }
    QString status() const { return m_status; }
    QString host() const { return m_login.host; }
    int port() const { return m_login.port; }
    bool remembered() const { return m_saved.valid(); }
    bool canRemember() const { return m_store.available(); }
    QVariantList channels() const;
    QStringList cameras() const;
    QStringList microphones() const;
    Q_INVOKABLE void connectStation(const QString &host,int port,const QString &code,bool remember);
    Q_INVOKABLE void disconnectStation();
    Q_INVOKABLE void forget();
    Q_INVOKABLE void refreshDevices();
    DesktopShare *desktopShare() const { return m_picker.get(); }
    Q_INVOKABLE QStringList listShareWindows();
    Q_INVOKABLE QCapturableWindow shareWindowAt(int index) const;
    Q_INVOKABLE QString publishScreen(const QString &id,const QString &title,const QString &kind,int index,int priority,bool audio);
    Q_INVOKABLE QString publish(const QString &id,const QString &title,int camera,int microphone);
    Q_INVOKABLE void start(const QString &id);
    Q_INVOKABLE void stop(const QString &id);
    Q_INVOKABLE void remove(const QString &id);

Q_SIGNALS:
    void pickerChanged();
    void connectionChanged();
    void devicesChanged();
    void channelsChanged();

protected:
    virtual QList<SourceSpec> inputs(bool video) const;

private:
    struct Channel {
        QString id,title,camera,mic,handle,message,poster;
        QString screen;
        int priority=0;
        SourceSpec selection;
        QCapturableWindow window;
        std::unique_ptr<DesktopShare> desktop;
        std::unique_ptr<DeviceFeed> feed;
        void release();
        int viewers=0,limit=1200;
        bool wanted=false,live=false,removing=false,stopping=false,dropped=false;
    };
    std::unique_ptr<DesktopShare> m_picker=std::make_unique<DesktopShare>();
    QList<QCapturableWindow> m_windows;
    QString publishSource(const QString &id,const QString &title,int camera,int mic,const QString &kind,
                          int priority,const SourceSpec &selection,const QCapturableWindow &window);
    void connectNow();
    void reset(const QString &reason,bool retry);
    void tick();
    void receive(const proto::StationStatus &status);
    void push(proto::StationPush::Kind kind,const Channel *c=nullptr,const QByteArray &bytes={},quint32 time=0);
    void fail(Channel *c,const QString &reason);
    void activate(Channel *c);
    void watchDesktop(Channel *c);
    void loadChannels();
    void saveChannels();
    QString profile() const;
    NetworkClient m_network;
    ResourceMonitor m_resources;
    QTimer m_timer,m_retry;
    QElapsedTimer m_received;
    quint64 m_sent=0,m_ack=0;
    bool m_restoring=false;
    bool m_online=false,m_wanted=false,m_remember=false;
    QString m_status;
    LoginRecord m_saved,m_login;
    LoginStore m_store;
    QSettings m_settings;
    QList<SourceSpec> m_cameras,m_mics;
    QMap<QString,Channel *> m_channels;
};
}
