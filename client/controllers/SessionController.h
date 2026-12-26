#pragma once
#include <QVariantMap>
#include <QCache>
#include <QSet>
#include <QTimer>
#include <QUrl>

#include <QObject>
#include <functional>
#include <QString>

#include "common/Ids.h"
#include "core/LoginStore.h"
#include "core/RetryCountdown.h"
#include "messages.pb.h"

namespace qm {

class NetworkClient;

/// Aim: login / register / logout and "who am I" for QML; holds the session token and HTTP
/// base url other controllers need.
class SessionController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool locked READ locked NOTIFY lockChanged)
    Q_PROPERTY(int idleMinutes READ idleMinutes WRITE setIdleMinutes NOTIFY idleChanged)
    Q_PROPERTY(QString loginName READ loginName NOTIFY sessionChanged)
    Q_PROPERTY(QVariantMap account READ account NOTIFY accountChanged)
    Q_PROPERTY(bool accountBusy READ accountBusy NOTIFY accountChanged)
    Q_PROPERTY(bool loggedIn READ loggedIn NOTIFY sessionChanged)
    Q_PROPERTY(bool canRemember READ canRemember NOTIFY savedLoginChanged)
    Q_PROPERTY(QString savedUsername READ savedUsername NOTIFY savedLoginChanged)
    Q_PROPERTY(bool autoLogin READ autoLogin NOTIFY savedLoginChanged)
    Q_PROPERTY(int retrySeconds READ retrySeconds NOTIFY retryChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(qint64 userId READ userIdForQml NOTIFY sessionChanged)
    Q_PROPERTY(QString displayName READ displayName NOTIFY sessionChanged)
    Q_PROPERTY(QString serverHost READ serverHost WRITE setServerHost NOTIFY serverHostChanged)
    Q_PROPERTY(int serverPort READ serverPort WRITE setServerPort NOTIFY serverHostChanged)
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY errorChanged)
    Q_PROPERTY(int transportMode READ transportMode NOTIFY sessionChanged)
    Q_PROPERTY(QString transportModeLabel READ transportModeLabel NOTIFY sessionChanged)
    Q_PROPERTY(int defaultCallBitrateKbps READ defaultCallBitrateKbps NOTIFY sessionChanged)
    Q_PROPERTY(int defaultMeetingBitrateKbps READ defaultMeetingBitrateKbps NOTIFY sessionChanged)

public:
    explicit SessionController(NetworkClient *network, QObject *parent = nullptr);

    Q_INVOKABLE void setChatFocused(QObject *source,bool active);
    bool    loggedIn() const;
    QString loginName() const { return QString::fromStdString(m_me.username()); }
    bool locked() const { return m_locked; }
    int idleMinutes() const { return m_idleMinutes; }
    void setIdleMinutes(int minutes);
    Q_INVOKABLE void lock();
    Q_INVOKABLE void unlock(const QString &password);
    QVariantMap account() const { return m_account; }
    bool accountBusy() const { return m_accountBusy; }
    Q_INVOKABLE QVariantMap portrait(qint64 peer,qint64 version);
    Q_INVOKABLE void requestGifts(qint64 peer);
    Q_INVOKABLE void accountAction(const QVariantMap &request);
    Q_INVOKABLE QUrl noticeUrl(const QString &asset) const;
    Q_INVOKABLE QUrl collectibleUrl(const QString &asset) const;
    bool    busy() const;
    UserId  userId() const;
    qint64  userIdForQml() const;
    QString displayName() const;
    QString serverHost() const;
    void    setServerHost(const QString &host);
    int     serverPort() const;
    void    setServerPort(int port);
    bool    connected() const;
    QString errorString() const;

    QString sessionToken() const;
    QString httpBaseUrl() const;
    quint16 rtcPortMin() const;
    quint16 rtcPortMax() const;
    int     transportMode() const;
    QString transportModeLabel() const;
    int     defaultCallBitrateKbps() const;
    int     defaultMeetingBitrateKbps() const;

    void restoreLogin(const QString &profile);
    bool canRemember() const { return m_store.available(); }
    QString savedUsername() const { return m_saved.username; }
    bool autoLogin() const { return m_saved.automatic; }
    int retrySeconds() const { return m_retry.seconds(); }
    Q_INVOKABLE bool matchesSaved(const QString &host, int port, const QString &user) const
    {
        return !m_saved.username.isEmpty() && m_saved.username == user.trimmed()
               && m_saved.host == host.trimmed() && m_saved.port == port;
    }
    Q_INVOKABLE void startAutoLogin();
    Q_INVOKABLE bool forgetLogin();
    Q_INVOKABLE bool changeAutoLogin(bool enabled);
    Q_INVOKABLE void cancelLogin();
    Q_INVOKABLE void retryNow();
    Q_INVOKABLE void signIn(const QString &username, const QString &password,
                            bool remember, bool automatic, bool useSaved);
    Q_INVOKABLE void login(const QString &username, const QString &password);
    Q_INVOKABLE void registerUser(const QString &username, const QString &displayName, const QString &password, const QString &birthday = {}, const QString &organization = {});
    Q_INVOKABLE void logout();

Q_SIGNALS:
    void lockChanged();
    void idleChanged();
    void unlockFailed(const QString &reason);
    void recentChat(const qm::proto::RecentChat &chat);
    void sessionChanged();
    void distinctionsReady(qint64 peer,const QVariantList &awards,const QVariantMap &level);
    void giftsReady(qint64 peer,const QVariantList &items,const QVariantList &receipts);
    void accountChanged();
    void portraitReady(qint64 peer,qint64 version,const QVariantMap &data);
    void accountResult(const QString &message,bool error);
    void busyChanged();
    void serverHostChanged();
    void connectedChanged();
    void errorChanged();
    void loginFailed(const QString &reason);
    void savedLoginChanged();
    void retryChanged();
    void storageError(const QString &message);

private:
    bool eventFilter(QObject *object, QEvent *event) override;
    void resetIdle();
    QTimer m_idle;
    bool m_locked=false, m_unlocking=false;
    int m_idleMinutes=0;
    QString m_lockKey;
    void clearSession();
    void failLogin(const QString &reason, bool transient = false);
    void dial();
    bool prepareSaved();
    void storageFailure(const QString &message);
    LoginStore m_store;
    LoginRecord m_saved; // Metadata only. The protected password is read on demand.
    LoginRecord m_pending;
    bool m_remember = false;
    bool m_registering = false;
    bool m_usingSaved = false;
    bool m_autoStarted = false;
    bool m_reconnect = false;
    QString m_registrationName, m_birthday, m_organization;
    RetryCountdown m_retry;
    std::function<void()> m_onConnected;
    quint64 m_attempt = 0;
    void onLoginReply(const proto::Envelope &reply);

    QCache<QString,QVariantMap> m_portraits{128};
    QSet<QString> m_loadingPortraits;
    QVariantMap m_account;
    bool m_accountBusy=false;
    bool m_refreshAccount=false;
    quint64 m_accountSession=0;
    void publishChatFocus();
    void chatViewDestroyed(QObject *source);
    QSet<QObject *> m_focusedChats;
    QTimer *m_presenceHeartbeat=nullptr;
    NetworkClient  *m_network = nullptr;
    proto::UserInfo m_me;
    QString         m_serverHost;
    quint16         m_serverPort = 7400;
    QString         m_token;
    QString         m_httpBaseUrl;
    QString         m_error;
    quint16         m_rtcPortMin = 40000;
    quint16         m_rtcPortMax = 40100;
    int             m_transportMode = 0; // 0 Direct, 1 Multicast
    int             m_defaultCallBitrateKbps = 1200;
    int             m_defaultMeetingBitrateKbps = 1200;
    bool            m_loggedIn = false;
    bool            m_busy = false;
};

} // namespace qm
