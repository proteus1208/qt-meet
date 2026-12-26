#pragma once

#include <QObject>
#include <QPointer>
#include <QRect>
#include <QCapturableWindow>
#include <QVideoSink>
#include <QQueue>
#include <QTimer>
#include <QVariantList>
#include "media/MediaTypes.h"

class QScreen;
class QWidget;

namespace qm {

// One picker per call. All rectangles outside the paint code are desktop
// pixels, including monitors with negative origins or different scale factors.
class DesktopShare final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList displays READ displays NOTIFY layoutChanged)
    Q_PROPERTY(QRect bounds READ bounds NOTIFY layoutChanged)
    Q_PROPERTY(QRect area READ area NOTIFY areaChanged)
    Q_PROPERTY(bool selecting READ selecting NOTIFY selectingChanged)
public:
    explicit DesktopShare(QObject *parent = nullptr);
    ~DesktopShare() override;
    QVariantList displays() const { return m_displays; }
    QRect bounds() const { return m_bounds; }
    QRect area() const { return m_area; }
    bool selecting() const { return m_selecting; }
    Q_INVOKABLE void previewWindow(const QCapturableWindow &window,QVideoSink *target);
    Q_INVOKABLE void previewDisplay(int index,QVideoSink *target);
    Q_INVOKABLE void cancelPreviews();
    Q_INVOKABLE void beginSelection();
    Q_INVOKABLE void cancelSelection();
    Q_INVOKABLE void resetSelection();
    SourceSpec source(const QString &type, int index) const;
    void started(bool outline);
    void pause();
    void stop();
    static QRect selectionRect(QPoint start, QPoint end, const QRect &bounds);
    static SourceSpec boundedSource(const SourceSpec &base, const QRect &rect, const QRect &desktop);

Q_SIGNALS:
    void layoutChanged();
    void areaChanged();
    void selectingChanged();
    void shareInvalidated();

private:
    struct Request { QCapturableWindow window; QPointer<QVideoSink> sink; int display; };
    QQueue<Request> m_previews;
    QPointer<QObject> m_reader;
    QTimer m_next;
    void nextPreview();
    void finishPreview(QObject *reader);
    friend class SelectionLayer;
    void watch(QScreen *screen);
    void refresh();
    void clearLayers();
    void showLayers(bool outline);
    void drag(QPoint pixel);
    void finish(QPoint pixel);
    QList<QPointer<QWidget>> m_layers;
    QVariantList m_displays;
    QRect m_bounds, m_area, m_drag;
    QPoint m_start;
    bool m_selecting = false;
    bool m_dragging = false;
    bool m_sharing = false;
};
} // namespace qm
