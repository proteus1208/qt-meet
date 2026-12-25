#pragma once
#include <QImageReader>
#include <QPainter>
#include <QQuickImageProvider>
#include <QResource>

// Each URL addresses one PNG. Keep the RCC bytes in the executable's read-only
// resource section and let Qt Quick cache the tiles that actually appear.
class EmojiProvider final : public QQuickImageProvider
{
public:
    EmojiProvider() : QQuickImageProvider(Image, QQmlImageProviderBase::ForceAsynchronousImageLoading)
    {
        static const bool ready=[] {
            Q_INIT_RESOURCE(qmemoji);
            static const QResource bundle(QStringLiteral(":/emoji/noto128.rcc"));
            return bundle.isValid() && bundle.compressionAlgorithm()==QResource::NoCompression &&
                   QResource::registerResource(bundle.data());
        }();
        if (!ready) qWarning("Offline emoji resources are unavailable");
    }

    QImage requestImage(const QString &key, QSize *size, const QSize &requested) override
    {
        // Rich text supplies layout dimensions but no requestedSize. Its URLs
        // include the physical edge so it gets the same filtered pixels as Image.
        const auto parts=key.section('/',0,0).split('-');
        if (parts.size()!=2) return {};
        bool okX=false, okY=false;
        const int x=parts[0].toInt(&okX), y=parts[1].toInt(&okY);
        if (!okX || !okY || x<0 || y<0 || x>=62 || y>=62) return {};
        const int edge=qMax(qMax(requested.width(),requested.height()),key.section('/',1,1).toInt());
        const int pixels=edge>0 ? qMin(128,edge) : 128;
        QImageReader reader(QStringLiteral(":/emoji/tiles/%1-%2.png").arg(x).arg(y),"png");
        const auto natural=reader.size();
        if (!natural.isValid()) return {};
        reader.setScaledSize(natural.scaled(pixels,pixels,Qt::KeepAspectRatio));
        const auto tile=reader.read();
        if (tile.isNull()) return {};
        if (size) *size=QSize(128,128);
        if (tile.width()==tile.height()) return tile;
        // Historical region flags have different aspect ratios.
        QImage square(pixels,pixels,QImage::Format_ARGB32_Premultiplied);
        square.fill(Qt::transparent);
        QPainter painter(&square);
        painter.drawImage((pixels-tile.width())/2,(pixels-tile.height())/2,tile);
        return square;
    }
};
