#include "SoftwareVideo.h"
#include <QPainter>
#include <QVideoFrame>

namespace qm {

void SoftwareVideo::setSink(QVideoSink *sink)
{
    if (sink == m_sink) return;
    if (m_sink) disconnect(m_sink, nullptr, this, nullptr);
    m_sink = sink;
    if (sink) {
        // Queue only the repaint. Read the latest available frame once per paint.
        connect(sink, &QVideoSink::videoFrameChanged, this, [this] { update(); });
    }
    update();
    Q_EMIT sinkChanged();
}

void SoftwareVideo::paint(QPainter *painter)
{
    if (!m_sink) return;
    const auto frame = m_sink->videoFrame();
    if (!frame.isValid()) return;
    const auto image = frame.toImage();
    if (image.isNull()) return;
    QRectF target(QPointF(), QSizeF(image.size()).scaled(boundingRect().size(), Qt::KeepAspectRatio));
    target.moveCenter(boundingRect().center());
    painter->drawImage(target, image);
}

} // namespace qm
