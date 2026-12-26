#pragma once

#include <QByteArray>
#include <QObject>
#include <QRect>
#include <QString>

class QAction;
class QEvent;
class QMenu;
class QSystemTrayIcon;
class QWindow;

namespace qm {

/// Aim: system tray + global show hotkey for client/server admin windows.
class DesktopShell : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString showHotkey READ showHotkey WRITE setShowHotkey NOTIFY showHotkeyChanged)
    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY preferencesChanged)
    Q_PROPERTY(int chatScrollSpeed READ chatScrollSpeed WRITE setChatScrollSpeed NOTIFY preferencesChanged)
    Q_PROPERTY(bool notificationsEnabled READ notificationsEnabled WRITE setNotificationsEnabled NOTIFY preferencesChanged)
    Q_PROPERTY(bool installedClient READ installedClient CONSTANT)
    Q_PROPERTY(bool startAtLogin READ startAtLogin WRITE setStartAtLogin NOTIFY preferencesChanged)
    Q_PROPERTY(bool trayAvailable READ trayAvailable CONSTANT)

public:
    explicit DesktopShell(const QString &appTitle, QObject *parent = nullptr);
    ~DesktopShell() override;

    bool installedClient() const;
    bool startAtLogin() const;
    void setStartAtLogin(bool value);
    QString showHotkey() const;
    void    setShowHotkey(const QString &sequence);
    bool darkMode() const { return m_dark; }
    bool notificationsEnabled() const { return m_notify; }
    void setDarkMode(bool value);
    void setNotificationsEnabled(bool value);
    Q_INVOKABLE qreal playerVolume() const;
    Q_INVOKABLE void setPlayerVolume(qreal level);
    int chatScrollSpeed() const { return m_chatScrollSpeed; }
    void setChatScrollSpeed(int value);
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE QString clipboardText() const;
    bool    trayAvailable() const;

    /// Bind the QML ApplicationWindow / QQuickWindow so raise/hide work.
    Q_INVOKABLE bool protectVideo(QObject *windowObject,bool protect);
    Q_INVOKABLE QRect snapArea(QObject *windowObject) const;
    Q_INVOKABLE void setMaximized(QObject *windowObject, bool maximized);
    Q_INVOKABLE void installFrame(QObject *windowObject, QObject *bar);
    Q_INVOKABLE void applyWindowShadow(QObject *windowObject);
    Q_INVOKABLE void attachWindow(QObject *windowObject);
    Q_INVOKABLE void showNotification(QObject *object);
    Q_INVOKABLE void showWindow();
    Q_INVOKABLE void hideToTray();
    Q_INVOKABLE bool quitModifier() const;
    Q_INVOKABLE void quitApp();

    bool eventFilter(QObject *watched, QEvent *event) override;

Q_SIGNALS:
    void preferencesChanged();
    void showHotkeyChanged();
    void showHotkeyFailed(const QString &reason);

protected:
    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result);

private:
    class HotkeyFilter;

    void setupTray();
    bool  registerHotkey();
    void  unregisterHotkey();
    bool  parseHotkey(const QString &sequence, int *modifiers, int *vk) const;

    bool m_dark = true;
    bool m_notify = true;
    int m_chatScrollSpeed=100;
    QString          m_title;
    QString          m_showHotkey = QStringLiteral("Ctrl+Shift+Q");
    QWindow         *m_window = nullptr;
    QSystemTrayIcon *m_tray = nullptr;
    QMenu           *m_trayMenu = nullptr;
    HotkeyFilter    *m_filter = nullptr;
    int              m_hotkeyId = 1;
    bool             m_hotkeyRegistered = false;
};

} // namespace qm
