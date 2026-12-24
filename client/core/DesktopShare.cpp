#include "DesktopShare.h"
#include "media/MediaSource.h"
#include <QApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QWidget>
#include <QWindow>
#include <QtMath>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <QtGui/qscreen_platform.h>
#endif

namespace qm {
namespace {
QRect pixels(QScreen *screen)
{
#ifdef Q_OS_WIN
    if (QGuiApplication::platformName() == "windows") {
        auto *native = screen->nativeInterface<QNativeInterface::QWindowsScreen>();
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (!native || !GetMonitorInfoW(native->handle(),&info)) return {};
        const auto &r = info.rcMonitor;
        return {r.left,r.top,r.right-r.left,r.bottom-r.top};
    }
#endif
    const auto g = screen->geometry();
    const auto dpr = screen->devicePixelRatio();
    return {g.topLeft()*dpr, g.size()*dpr};
}

QRect displayRect(const QVariantMap &entry)
{
    return entry.value("rect").toRect();
}

QRect dragRect(QPoint a, QPoint b)
{
    // Treat both cursor pixels as inclusive in every drag direction.
    return QRect(QPoint(qMin(a.x(),b.x()),qMin(a.y(),b.y())),
                 QPoint(qMax(a.x(),b.x()),qMax(a.y(),b.y())));
}

constexpr int minimumSize = 16;
}

class SelectionLayer final : public QWidget
{
public:
    SelectionLayer(DesktopShare *owner, QScreen *screen, const QRect &panel, bool outline)
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                  Qt::NoDropShadowWindowHint), m_owner(owner), m_panel(panel), m_outline(outline)
    {
        setObjectName(outline ? "sharingBorder" : "areaSelector");
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_QuitOnClose,false);
        if (outline) {
            setWindowFlag(Qt::WindowTransparentForInput);
            setWindowFlag(Qt::WindowDoesNotAcceptFocus);
            setAttribute(Qt::WA_ShowWithoutActivating);
            setAttribute(Qt::WA_TransparentForMouseEvents);
        } else {
            setFocusPolicy(Qt::StrongFocus);
            setCursor(Qt::CrossCursor);
        }
        setScreen(screen);
        setGeometry(screen->geometry());
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        if (!m_owner) return;
        QPainter p(this);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(),m_outline ? QColor(Qt::transparent) : QColor(8,12,25,135));
        const auto selection = m_outline ? m_owner->m_area : m_owner->m_drag;
        const qreal sx = qreal(width()) / m_panel.width();
        const qreal sy = qreal(height()) / m_panel.height();
        const QRectF box((selection.x()-m_panel.x()) * sx, (selection.y()-m_panel.y()) * sy,
                         selection.width() * sx, selection.height() * sy);
        if (!selection.isEmpty()) {
            p.fillRect(box,Qt::transparent);
            p.setPen(QPen(QColor("#28ddaa"),3));
            // Keep the line outside the captured pixels, except at an outer
            // desktop edge where it would otherwise be invisible.
            auto edge = box.adjusted(-1.5,-1.5,1.5,1.5);
            const auto desktop = m_owner->bounds();
            if (selection.left() == desktop.left()) edge.setLeft(box.left()+1.5);
            if (selection.top() == desktop.top()) edge.setTop(box.top()+1.5);
            if (selection.right() == desktop.right()) edge.setRight(box.right()-1.5);
            if (selection.bottom() == desktop.bottom()) edge.setBottom(box.bottom()-1.5);
            p.drawRect(edge);
        }
        if (m_outline) return;
        const auto text = selection.isEmpty()
            ? tr("Drag to select an area   ·   Esc to cancel")
            : tr("%1 × %2 px   ·   Release to review").arg(selection.width()).arg(selection.height());
        QFont label = font();
        label.setPixelSize(15);
        label.setWeight(QFont::DemiBold);
        p.setFont(label);
        const int w = qMin(width()-8,p.fontMetrics().horizontalAdvance(text)+36);
        const int x = selection.isEmpty() ? (width()-w)/2 : qBound(4,int(box.center().x())-w/2,width()-w-4);
        const int y = selection.isEmpty() ? 36 : qBound(4,int(box.top())-54,qMax(4,height()-48));
        QRect banner(x,y,w,42);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#171b2b"));
        p.drawRoundedRect(banner,10,10);
        p.setPen(Qt::white);
        p.drawText(banner,Qt::AlignCenter,text);
    }

    QPoint point(QMouseEvent *event) const
    {
#ifdef Q_OS_WIN
        // Qt's logical desktop can contain gaps on mixed-DPI Windows setups.
        // A mouse grab can cross displays, so use physical cursor coordinates.
        POINT point;
        if (QGuiApplication::platformName() == "windows" && GetCursorPos(&point))
            return {point.x,point.y};
#endif
        const auto local = event->position();
        return m_panel.topLeft() + QPoint(qFloor(local.x()*m_panel.width()/width()),
                                           qFloor(local.y()*m_panel.height()/height()));
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        if (!m_owner || !m_owner->selecting() || m_outline) return;
        if (event->button() == Qt::RightButton) return m_owner->cancelSelection();
        if (event->button() != Qt::LeftButton) return;
        m_owner->m_start = point(event);
        m_owner->m_dragging = true;
        m_owner->drag(m_owner->m_start);
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_owner && m_owner->m_dragging) m_owner->drag(point(event));
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_owner && m_owner->m_dragging && event->button() == Qt::LeftButton)
            m_owner->finish(point(event));
    }
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Escape && m_owner) m_owner->cancelSelection();
    }
    void closeEvent(QCloseEvent *event) override
    {
        event->ignore();
        if (m_owner && !m_outline) m_owner->cancelSelection();
    }
private:
    QPointer<DesktopShare> m_owner;
    QRect m_panel;
    bool m_outline;
};

DesktopShare::DesktopShare(QObject *parent) : QObject(parent)
{
    connect(qGuiApp,&QGuiApplication::screenAdded,this,[this](QScreen *s) { watch(s); refresh(); });
    connect(qGuiApp,&QGuiApplication::screenRemoved,this,&DesktopShare::refresh);
    connect(qGuiApp,&QGuiApplication::primaryScreenChanged,this,&DesktopShare::refresh);
    connect(qGuiApp,&QGuiApplication::applicationStateChanged,this,[this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive) cancelSelection();
    });
    for (auto *s : QGuiApplication::screens()) watch(s);
    refresh();
}

DesktopShare::~DesktopShare() { clearLayers(); }

void DesktopShare::watch(QScreen *s)
{
    connect(s,&QScreen::geometryChanged,this,&DesktopShare::refresh);
    connect(s,&QScreen::logicalDotsPerInchChanged,this,&DesktopShare::refresh);
    connect(s,&QScreen::orientationChanged,this,&DesktopShare::refresh);
}

void DesktopShare::refresh()
{
    QVariantList screens;
    QRect bounds;
    for (auto *screen : QGuiApplication::screens()) {
        const auto r = pixels(screen);
        if (r.isEmpty()) { screens.clear(); bounds = {}; break; }
        bounds = bounds.united(r);
        const auto number = screens.size()+1;
        const bool primary = screen == QGuiApplication::primaryScreen();
        screens.append(QVariantMap{{"rect",r},{"name",screen->name()},{"model",screen->model()},
                      {"scale",screen->devicePixelRatio()},{"primary",primary},
                      {"label",primary ? tr("Display %1 · Primary").arg(number) : tr("Display %1").arg(number)}});
    }
    if (screens == m_displays) return;
    if (m_sharing) Q_EMIT shareInvalidated();
    stop();
    m_displays = screens;
    m_bounds = bounds;
    Q_EMIT layoutChanged();
}

QRect DesktopShare::selectionRect(QPoint start, QPoint end, const QRect &bounds)
{
    const auto rect = dragRect(start,end).intersected(bounds);
    return rect.width() >= minimumSize && rect.height() >= minimumSize ? rect : QRect{};
}

SourceSpec DesktopShare::boundedSource(const SourceSpec &base, const QRect &rect, const QRect &desktop)
{
    if (base.kind != SourceKind::Screen || base.location.isEmpty() || rect.isEmpty()
        || !desktop.contains(rect) || (base.format != "gdigrab" && base.format != "x11grab")) return {};
    auto source = base;
    source.options["video_size"] = QString("%1x%2").arg(rect.width()).arg(rect.height());
    const bool gdi = base.format == "gdigrab";
    source.options[gdi ? "offset_x" : "grab_x"] = QString::number(rect.x());
    source.options[gdi ? "offset_y" : "grab_y"] = QString::number(rect.y());
    return source;
}

SourceSpec DesktopShare::source(const QString &type, int index) const
{
    if (m_selecting || m_bounds.isEmpty()) return {};
    const auto current = QGuiApplication::screens();
    if (current.size() != m_displays.size()) return {};
    for (int i = 0; i < current.size(); ++i) {
        const auto entry = m_displays.at(i).toMap();
        if (current[i]->name() != entry["name"].toString() || pixels(current[i]) != displayRect(entry))
            return {};
    }
    QRect rect;
    QString label;
    if (type == "area") {
        rect = m_area;
        label = tr("Area");
    } else if (type == "display" && index >= 0 && index < m_displays.size()) {
        const auto entry = m_displays.at(index).toMap();
        rect = displayRect(entry);
        label = entry["label"].toString();
    } else if (type == "all") {
        rect = m_bounds;
        label = m_displays.size() == 1 ? tr("Entire desktop") : tr("All %1 displays").arg(m_displays.size());
    } else return {};
    auto result = boundedSource(MediaSource::defaultScreen(),rect,m_bounds);
    if (!result.location.isEmpty())
        result.displayName = tr("%1 · %2 × %3").arg(label).arg(rect.width()).arg(rect.height());
    return result;
}

void DesktopShare::showLayers(bool outline)
{
    const auto screens = QGuiApplication::screens();
    if (screens.size() != m_displays.size()) return;
    QWidget *focus = nullptr;
    for (int i = 0; i < screens.size(); ++i) {
        const auto rect = displayRect(m_displays.at(i).toMap());
        if (outline && !rect.intersects(m_area.adjusted(-5,-5,5,5))) continue;
        auto *layer = new SelectionLayer(this,screens[i],rect,outline);
        m_layers.append(layer);
        layer->show();
        if (!outline && (!focus || screens[i] == QGuiApplication::screenAt(QCursor::pos()))) focus = layer;
    }
    if (focus) {
        focus->raise();
        focus->activateWindow();
        focus->setFocus();
    }
}

void DesktopShare::clearLayers()
{
    for (auto &w : m_layers) {
        if (!w) continue;
        w->hide();
        w->deleteLater();
    }
    m_layers.clear();
}

void DesktopShare::beginSelection()
{
    if (m_selecting || m_sharing || m_bounds.isEmpty()) return;
    m_selecting = true;
    m_drag = {};
    Q_EMIT selectingChanged();
    showLayers(false);
    if (m_layers.isEmpty()) cancelSelection();
}

void DesktopShare::drag(QPoint pixel)
{
    m_drag = dragRect(m_start,pixel).intersected(m_bounds);
    for (const auto &layer : m_layers) if (layer) layer->update();
}

void DesktopShare::finish(QPoint pixel)
{
    const auto rect = selectionRect(m_start,pixel,m_bounds);
    if (rect != m_area) {
        m_area = rect;
        Q_EMIT areaChanged();
    }
    cancelSelection();
}

void DesktopShare::cancelSelection()
{
    if (!m_selecting) return;
    m_selecting = m_dragging = false;
    clearLayers();
    Q_EMIT selectingChanged();
}

void DesktopShare::resetSelection()
{
    cancelSelection();
    if (m_sharing || m_area.isEmpty()) return;
    m_area = {};
    Q_EMIT areaChanged();
}

void DesktopShare::started(bool outline)
{
    m_sharing = true;
    if (outline && !m_area.isEmpty()) showLayers(true);
}

void DesktopShare::stop()
{
    m_sharing = false;
    clearLayers();
    resetSelection();
}
} // namespace qm
