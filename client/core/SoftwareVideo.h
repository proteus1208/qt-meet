#pragma once

#include <QQuickPaintedItem>
#include <QVideoSink>
#include <QPointer>

namespace qm {

// The software scene graph cannot display Qt Multimedia's shader-based video node.
class SoftwareVideo : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(QVideoSink *sink READ sink WRITE setSink NOTIFY sinkChanged)
public:
    using QQuickPaintedItem::QQuickPaintedItem;
    QVideoSink *sink() const { return m_sink; }
    void setSink(QVideoSink *sink);
    void paint(QPainter *painter) override;

Q_SIGNALS:
    void sinkChanged();

private:
    QPointer<QVideoSink> m_sink;
};

} // namespace qm
