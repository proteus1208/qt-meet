#include "DesktopShell.h"

#include <QAbstractNativeEventFilter>
#include <QAction>
#include <QClipboard>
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
#include <QScreen>
#include <QPointer>
#include <QTimer>

#if defined(Q_OS_WIN)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <commctrl.h>
#  include <QScopedValueRollback>
#  include <dwmapi.h>
#  include <QLibrary>
#endif

namespace qm {

bool DesktopShell::protectVideo(QObject *object,bool protect)
{
#ifdef Q_OS_WIN
    auto *window=qobject_cast<QWindow *>(object);
    if (!window || !window->isTopLevel()) return false;
    auto hwnd=reinterpret_cast<HWND>(window->winId());
    if (SetWindowDisplayAffinity(hwnd,protect ? 0x11 /* WDA_EXCLUDEFROMCAPTURE */ : WDA_NONE)) return true;
    return protect && SetWindowDisplayAffinity(hwnd,WDA_MONITOR);
#else
    Q_UNUSED(object)
    return !protect;
#endif
}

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
    m_chatScrollSpeed=qBound(25,settings.value("ui/chatScrollSpeed",100).toInt(),250);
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

void DesktopShell::setChatScrollSpeed(int value)
{
    value=qBound(25,value,250);
    if (m_chatScrollSpeed==value) return;
    m_chatScrollSpeed=value;
    QSettings().setValue("ui/chatScrollSpeed",value);
    Q_EMIT preferencesChanged();
}

void DesktopShell::setNotificationsEnabled(bool value)
{
    if (m_notify == value) return;
    m_notify = value;
    QSettings().setValue("ui/notifications", value);
    Q_EMIT preferencesChanged();
}

void DesktopShell::showNotification(QObject *object)
{
    auto *toast=qobject_cast<QWindow *>(object);
    if (!toast || !toast->flags().testFlag(Qt::WindowDoesNotAcceptFocus)) return;
    QPointer<QWindow> previous=QGuiApplication::focusWindow();
    toast->show();
    // Some platform plugins activate tool windows despite WindowDoesNotAcceptFocus.
    // Restore only our own previously focused window if the new toast took its focus.
    if (previous && !previous->flags().testFlag(Qt::WindowDoesNotAcceptFocus)) {
        QTimer::singleShot(0,toast,[toast,previous] {
            if (previous && previous->isVisible() && QGuiApplication::focusWindow()==toast)
                previous->requestActivate();
        });
    }
}

void DesktopShell::copyText(const QString &text)
{
    QGuiApplication::clipboard()->setText(text);
}

QString DesktopShell::clipboardText() const
{
    return QGuiApplication::clipboard()->text();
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

static QString startupName()
{
    return QCoreApplication::applicationName()=="QtMeetStreamingServer" ? "QtMeetStreamingServer" : "QtMeetClient";
}

bool DesktopShell::installedClient() const
{
#ifdef Q_OS_WIN
    const auto marker=startupName()=="QtMeetStreamingServer" ? "/qtmeet-streamingserver.installed" : "/qtmeet-client.installed";
    return QFileInfo::exists(QCoreApplication::applicationDirPath() + marker);
#else
    return false;
#endif
}

bool DesktopShell::startAtLogin() const
{
    if (!installedClient()) return false;
    QSettings run("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    return run.value(startupName()).toString() == QLatin1Char('"') +
        QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + QLatin1Char('"');
}

void DesktopShell::setStartAtLogin(bool value)
{
    if (!installedClient()) return;
    QSettings run("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    if (value)
        run.setValue(startupName(), QLatin1Char('"') + QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + QLatin1Char('"'));
    else if (startAtLogin()) run.remove(startupName());
    run.sync();
    Q_EMIT preferencesChanged();
}

bool DesktopShell::trayAvailable() const
{
    return QSystemTrayIcon::isSystemTrayAvailable();
}

#ifdef Q_OS_WIN
namespace {
// Keep Qt's window procedure for client events. Windows owns the move/size
// loop and Snap flyout, including on monitors with different scale factors.
struct FrameApi {
    QLibrary controls{QStringLiteral("comctl32")};
    decltype(&SetWindowSubclass) install = reinterpret_cast<decltype(install)>(controls.resolve("SetWindowSubclass"));
    decltype(&RemoveWindowSubclass) remove = reinterpret_cast<decltype(remove)>(controls.resolve("RemoveWindowSubclass"));
    decltype(&DefSubclassProc) next = reinterpret_cast<decltype(next)>(controls.resolve("DefSubclassProc"));
};
FrameApi &frameApi() { static FrameApi api; return api; }

class DesktopFrame final : public QObject {
    QPointer<QWindow> window;
    QPointer<QObject> header;
    HWND hwnd = nullptr;
    bool pressed = false;
    bool updating = false;

    void detach() {
        if (hwnd) frameApi().remove(hwnd, procedure, UINT_PTR(this));
        hwnd = nullptr;
    }
    int hit(LPARAM coords) const {
        POINT p{short(LOWORD(coords)), short(HIWORD(coords))};
        RECT r{};
        ScreenToClient(hwnd, &p);
        GetClientRect(hwnd, &r);
        const auto scale = window->devicePixelRatio();
        if (!IsZoomed(hwnd)) {
            const int grip = qRound(6 * scale);
            const bool left = p.x < grip, right = p.x >= r.right - grip;
            if (p.y < grip) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
            if (p.y >= r.bottom - grip) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
            if (left || right) return left ? HTLEFT : HTRIGHT;
        }
        if (p.y >= qRound(header->property("height").toReal() * scale)) return HTCLIENT;
        const auto distance = (r.right - p.x) / scale;
        const auto button = header->property("buttonWidth").toReal();
        if (distance > button && distance <= 2 * button) return HTMAXBUTTON;
        const auto left=header->property("announcementLeft").toReal();
        const auto xInBar=header->property("width").toReal()-distance;
        if (left>=0 && xInBar>=left && xInBar<header->property("announcementRight").toReal()) return HTCLIENT;
        return distance > header->property("controlsWidth").toReal() ? HTCAPTION : HTCLIENT;
    }
    static LRESULT CALLBACK procedure(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
        auto *self = reinterpret_cast<DesktopFrame *>(data);
        if (msg == WM_NCDESTROY) self->detach();
        if (self->hwnd && self->header && self->window && !(self->window->windowStates() & Qt::WindowFullScreen)) {
            auto *bar = self->header.data();
            switch (msg) {
            case WM_NCCALCSIZE:
                // The maximized frame overhangs the monitor. Keep controls in
                // the work area without reserving a second caption or border.
                if (IsZoomed(h) && !IsIconic(h)) {
                    auto *rect = reinterpret_cast<RECT *>(lp);
                    MONITORINFO info{};
                    info.cbSize = sizeof(info);
                    if (GetMonitorInfoW(MonitorFromRect(rect, MONITOR_DEFAULTTONEAREST), &info))
                        *rect = info.rcWork;
                }
                return 0;
            case WM_NCHITTEST:
                return self->hit(lp);
            case WM_NCMOUSEMOVE:
                if (wp == HTMAXBUTTON && !bar->property("maxHovered").toBool()) {
                    TRACKMOUSEEVENT tracking{sizeof(TRACKMOUSEEVENT), TME_NONCLIENT | TME_LEAVE | TME_HOVER, h, HOVER_DEFAULT};
                    TrackMouseEvent(&tracking);
                }
                bar->setProperty("maxHovered", wp == HTMAXBUTTON);
                return DefWindowProcW(h, msg, wp, lp);
            case WM_NCMOUSELEAVE:
                bar->setProperty("maxHovered", false);
                return DefWindowProcW(h, msg, wp, lp);
            case WM_NCMOUSEHOVER:
                return DefWindowProcW(h, msg, wp, lp);
            case WM_NCLBUTTONDBLCLK:
            case WM_NCLBUTTONDOWN:
                if (wp != HTMAXBUTTON) return DefWindowProcW(h, msg, wp, lp);
                self->pressed = true;
                bar->setProperty("maxPressed", true);
                SetCapture(h);
                return 0;
            case WM_CAPTURECHANGED:
            case WM_LBUTTONUP:
                if (self->pressed) {
                    self->pressed = false;
                    bar->setProperty("maxPressed", false);
                    bar->setProperty("maxHovered", false);
                    if (msg == WM_LBUTTONUP) {
                        POINT p{short(LOWORD(lp)), short(HIWORD(lp))};
                        ClientToScreen(h, &p);
                        const bool toggle = self->hit(MAKELPARAM(p.x,p.y)) == HTMAXBUTTON;
                        ReleaseCapture();
                        if (toggle) PostMessageW(h, WM_SYSCOMMAND, IsZoomed(h) ? SC_RESTORE : SC_MAXIMIZE, 0);
                        return 0;
                    }
                }
                break;
            }
        }
        return frameApi().next(h, msg, wp, lp);
    }
    bool eventFilter(QObject *, QEvent *event) override {
        if (event->type() == QEvent::Show || event->type() == QEvent::WindowStateChange)
            QTimer::singleShot(0, this, [this] { refresh(); });
        return false;
    }
public:
    DesktopFrame(QWindow *w, QObject *bar) : QObject(bar), window(w), header(bar) {
        window->installEventFilter(this);
        refresh();
    }
    ~DesktopFrame() override { detach(); }
    void refresh() {
        if (!window || updating || (window->windowStates() & Qt::WindowFullScreen)) return;
        QScopedValueRollback<bool> guard(updating, true);
        auto h = reinterpret_cast<HWND>(window->winId());
        auto &api = frameApi();
        if (!h || !api.install || !api.remove || !api.next) return;
        const bool first = hwnd != h;
        if (first) {
            detach();
            if (!api.install(h, procedure, UINT_PTR(this), DWORD_PTR(this))) return;
            hwnd = h;
        }
        const auto style = GetWindowLongPtrW(h, GWL_STYLE);
        const auto desired = (style & ~LONG_PTR(WS_POPUP)) | WS_OVERLAPPEDWINDOW;
        if (first || style != desired) {
            SetWindowLongPtrW(h, GWL_STYLE, desired);
            SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
    }
};
} // namespace
#endif

QRect DesktopShell::snapArea(QObject *object) const
{
    const auto *window=qobject_cast<QWindow *>(object);
    return window && window->screen() ? window->screen()->availableGeometry() : QRect();
}

qreal DesktopShell::playerVolume() const
{
    return qBound(0.0,QSettings().value("playback/volume",1.0).toDouble(),1.0);
}

void DesktopShell::setPlayerVolume(qreal level)
{
    QSettings().setValue("playback/volume",qBound(0.0,level,1.0));
}

void DesktopShell::setMaximized(QObject *object, bool maximized)
{
    auto *window = qobject_cast<QWindow *>(object);
    if (!window) return;
    if (window->windowStates() & Qt::WindowFullScreen) window->showNormal();
#ifdef Q_OS_WIN
    // Qt emulates maximization for frameless windows. Use the same native
    // placement as a caption double click, drag to top or Snap operation.
    if (QGuiApplication::platformName() == QStringLiteral("windows")) {
        const auto hwnd = reinterpret_cast<HWND>(window->winId());
        if (IsIconic(hwnd) || bool(IsZoomed(hwnd)) != maximized)
            SendMessageW(hwnd, WM_SYSCOMMAND, maximized ? SC_MAXIMIZE : SC_RESTORE, 0);
        return;
    }
#endif
    if (maximized) window->showMaximized();
    else window->showNormal();
}

void DesktopShell::installFrame(QObject *object, QObject *bar)
{
#ifdef Q_OS_WIN
    auto *window = qobject_cast<QWindow *>(object);
    if (!window || !bar || QGuiApplication::platformName() != QStringLiteral("windows")) return;
    auto *frame = new DesktopFrame(window, bar);
    auto refresh = [this,frame,window] {
        frame->refresh();
        applyWindowShadow(window);
    };
    connect(this, &DesktopShell::preferencesChanged, frame, refresh);
    connect(window, &QWindow::flagsChanged, frame, refresh);
    connect(window, &QWindow::activeChanged, frame, refresh);
    connect(window, &QWindow::visibilityChanged, frame, refresh, Qt::QueuedConnection);
    applyWindowShadow(window);
#else
    Q_UNUSED(object)
    Q_UNUSED(bar)
#endif
}

void DesktopShell::applyWindowShadow(QObject *object)
{
#ifdef Q_OS_WIN
    auto *window=qobject_cast<QWindow *>(object);
    if (!window || QGuiApplication::platformName()!=QStringLiteral("windows")) return;
    // Preserve native hit testing, snapping and the user's desktop visual-effects settings.
    static QLibrary dwm(QStringLiteral("dwmapi"));
    static auto setAttribute=reinterpret_cast<decltype(&DwmSetWindowAttribute)>(dwm.resolve("DwmSetWindowAttribute"));
    static auto extendFrame=reinterpret_cast<decltype(&DwmExtendFrameIntoClientArea)>(dwm.resolve("DwmExtendFrameIntoClientArea"));
    const auto hwnd=reinterpret_cast<HWND>(window->winId());
    if (!hwnd || !setAttribute || !extendFrame) return;
    const DWMNCRENDERINGPOLICY policy=DWMNCRP_ENABLED;
    setAttribute(hwnd,DWMWA_NCRENDERING_POLICY,&policy,sizeof(policy));
    const BOOL dark = m_dark;
    const DWORD round = 2;
    const DWORD border = window->visibility()!=QWindow::Windowed ? 0xfffffffe :
        window->isActive() ? (m_dark ? RGB(54,63,83) : RGB(169,174,192))
                           : (m_dark ? RGB(39,46,63) : RGB(151,157,176));
    setAttribute(hwnd,20,&dark,sizeof(dark)); // immersive dark mode
    setAttribute(hwnd,33,&round,sizeof(round)); // DWMWCP_ROUND
    setAttribute(hwnd,34,&border,sizeof(border)); // DWMWA_BORDER_COLOR
    const MARGINS margins{0,0,1,0};
    extendFrame(hwnd,&margins);
#else
    Q_UNUSED(object)
#endif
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
    applyWindowShadow(window);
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
    if (m_window->visibility() == QWindow::Minimized) setMaximized(m_window, false);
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

bool DesktopShell::quitModifier() const
{
    return bool(QGuiApplication::queryKeyboardModifiers() & (Qt::ControlModifier | Qt::ShiftModifier));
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
