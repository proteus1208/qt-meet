#include "DesktopShell.h"

#include <QAbstractNativeEventFilter>
#include <QAction>
#include <QApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QMenu>
#include <QEvent>
#include <QFileInfo>
#include <QDir>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QWindow>

#if defined(Q_OS_WIN)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

namespace qm {

class DesktopShell::HotkeyFilter : public QAbstractNativeEventFilter
{
public:
    explicit HotkeyFilter(DesktopShell *owner)
        : m_owner(owner)
    {
    }

    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override
    {
        return m_owner && m_owner->nativeEventFilter(eventType, message, result);
    }

    DesktopShell *m_owner = nullptr;
};

DesktopShell::DesktopShell(const QString &appTitle, QObject *parent)
    : QObject(parent)
    , m_title(appTitle)
{
    QSettings settings;
    m_dark = settings.value("ui/dark", true).toBool();
    m_notify = settings.value("ui/notifications", true).toBool();
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/qml/theme/AppIcon.svg")));
    setupTray();
    m_filter = new HotkeyFilter(this);
    qApp->installNativeEventFilter(m_filter);
    registerHotkey();
}

void DesktopShell::setDarkMode(bool value)
{
    if (m_dark == value) return;
    m_dark = value;
    QSettings().setValue("ui/dark", value);
    Q_EMIT preferencesChanged();
}

void DesktopShell::setNotificationsEnabled(bool value)
{
    if (m_notify == value) return;
    m_notify = value;
    QSettings().setValue("ui/notifications", value);
    Q_EMIT preferencesChanged();
}

void DesktopShell::notifyMessage(const QString &title, const QString &text)
{
    if (!m_notify) return;
    if (m_tray && QSystemTrayIcon::supportsMessages())
        m_tray->showMessage(title.simplified().left(64), text.simplified().left(160),
                            QSystemTrayIcon::Information, 5000);
    else if (m_window)
        m_window->alert(5000);
}

DesktopShell::~DesktopShell()
{
    unregisterHotkey();
    if (m_filter) {
        qApp->removeNativeEventFilter(m_filter);
        delete m_filter;
        m_filter = nullptr;
    }
}

QString DesktopShell::showHotkey() const
{
    return m_showHotkey;
}

void DesktopShell::setShowHotkey(const QString &sequence)
{
    const QString trimmed = sequence.trimmed();
    if (trimmed == m_showHotkey)
        return;
    unregisterHotkey();
    m_showHotkey = trimmed;
    Q_EMIT showHotkeyChanged();
    if (!m_showHotkey.isEmpty() && !registerHotkey())
        Q_EMIT showHotkeyFailed(QStringLiteral("Could not register hotkey %1").arg(m_showHotkey));
}

bool DesktopShell::installedClient() const
{
#ifdef Q_OS_WIN
    return QFileInfo::exists(QCoreApplication::applicationDirPath() + "/qtmeet-client.installed");
#else
    return false;
#endif
}

bool DesktopShell::startAtLogin() const
{
    if (!installedClient()) return false;
    QSettings run("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    return run.value("QtMeetClient").toString() == QLatin1Char('"') +
        QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + QLatin1Char('"');
}

void DesktopShell::setStartAtLogin(bool value)
{
    if (!installedClient()) return;
    QSettings run("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    if (value)
        run.setValue("QtMeetClient", QLatin1Char('"') + QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + QLatin1Char('"'));
    else if (startAtLogin()) run.remove("QtMeetClient");
    run.sync();
    Q_EMIT preferencesChanged();
}

bool DesktopShell::trayAvailable() const
{
    return QSystemTrayIcon::isSystemTrayAvailable();
}

void DesktopShell::attachWindow(QObject *windowObject)
{
    auto *window = qobject_cast<QWindow *>(windowObject);
    if (!window)
        window = windowObject ? windowObject->findChild<QWindow *>() : nullptr;
    if (!window)
        return;
    if (m_window)
        m_window->removeEventFilter(this);
    m_window = window;
    // Close button hides to tray instead of quitting (avoids QQuickCloseEvent header).
    m_window->installEventFilter(this);
}

bool DesktopShell::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_window && event && event->type() == QEvent::Close) {
        if (m_tray && m_tray->isVisible()) {
            event->ignore();
            hideToTray();
            return true;
        }
    }
    return QObject::eventFilter(watched, event);
}

void DesktopShell::showWindow()
{
    if (!m_window)
        return;
    if (m_window->visibility() == QWindow::Minimized) m_window->showNormal();
    m_window->show();
    m_window->raise();
    m_window->requestActivate();
#if defined(Q_OS_WIN)
    // Force foreground on Windows after hotkey / second-instance raise.
    if (m_window->winId())
        SetForegroundWindow(reinterpret_cast<HWND>(m_window->winId()));
#endif
}

void DesktopShell::hideToTray()
{
    if (m_window)
        m_window->hide();
}

void DesktopShell::quitApp()
{
    unregisterHotkey();
    if (m_tray)
        m_tray->hide();
    QCoreApplication::quit();
}

void DesktopShell::setupTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;

    m_trayMenu = new QMenu;
    QAction *showAction = m_trayMenu->addAction(QStringLiteral("Show %1").arg(m_title));
    connect(showAction, &QAction::triggered, this, &DesktopShell::showWindow);
    m_trayMenu->addSeparator();
    QAction *quitAction = m_trayMenu->addAction(QStringLiteral("Quit"));
    connect(quitAction, &QAction::triggered, this, &DesktopShell::quitApp);

    m_tray = new QSystemTrayIcon(QGuiApplication::windowIcon(), this);
    m_tray->setToolTip(m_title);
    m_tray->setContextMenu(m_trayMenu);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            showWindow();
    });
    connect(m_tray, &QSystemTrayIcon::messageClicked, this, &DesktopShell::showWindow);
    m_tray->show();
}

bool DesktopShell::parseHotkey(const QString &sequence, int *modifiers, int *vk) const
{
#if defined(Q_OS_WIN)
    if (!modifiers || !vk)
        return false;
    *modifiers = 0;
    *vk = 0;
    const QKeySequence seq(sequence);
    if (seq.isEmpty() || seq.count() < 1)
        return false;
    const QKeyCombination comb = seq[0];
    const Qt::KeyboardModifiers mods = comb.keyboardModifiers();
    if (mods & Qt::ControlModifier)
        *modifiers |= MOD_CONTROL;
    if (mods & Qt::ShiftModifier)
        *modifiers |= MOD_SHIFT;
    if (mods & Qt::AltModifier)
        *modifiers |= MOD_ALT;
    if (mods & Qt::MetaModifier)
        *modifiers |= MOD_WIN;
    const int qtKey = int(comb.key());
    if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z)
        *vk = 'A' + (qtKey - Qt::Key_A);
    else if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9)
        *vk = '0' + (qtKey - Qt::Key_0);
    else if (qtKey >= Qt::Key_F1 && qtKey <= Qt::Key_F12)
        *vk = VK_F1 + (qtKey - Qt::Key_F1);
    else
        return false;
    return *vk != 0;
#else
    Q_UNUSED(sequence)
    Q_UNUSED(modifiers)
    Q_UNUSED(vk)
    return false;
#endif
}

bool DesktopShell::registerHotkey()
{
#if defined(Q_OS_WIN)
    int mods = 0;
    int vk = 0;
    if (!parseHotkey(m_showHotkey, &mods, &vk))
        return m_showHotkey.isEmpty();
    if (!RegisterHotKey(nullptr, m_hotkeyId, UINT(mods), UINT(vk)))
        return false;
    m_hotkeyRegistered = true;
    return true;
#else
    // Global hotkeys are Windows-first; other platforms still get tray + in-app raise.
    return true;
#endif
}

void DesktopShell::unregisterHotkey()
{
#if defined(Q_OS_WIN)
    if (m_hotkeyRegistered) {
        UnregisterHotKey(nullptr, m_hotkeyId);
        m_hotkeyRegistered = false;
    }
#endif
}

bool DesktopShell::nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result)
{
    Q_UNUSED(result)
#if defined(Q_OS_WIN)
    if (eventType != "windows_generic_MSG" && eventType != "windows_dispatcher_MSG")
        return false;
    const MSG *msg = static_cast<MSG *>(message);
    if (msg && msg->message == WM_HOTKEY && int(msg->wParam) == m_hotkeyId) {
        showWindow();
        return true;
    }
#else
    Q_UNUSED(eventType)
    Q_UNUSED(message)
#endif
    return false;
}

} // namespace qm
