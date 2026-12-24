#pragma once
#include <QQuickImageProvider>

// One decoded atlas per engine. Qt Quick caches only the requested tiles as textures.
class EmojiProvider final : public QQuickImageProvider
{
public:
    EmojiProvider() : QQuickImageProvider(Image) {}
    QImage requestImage(const QString &key, QSize *size, const QSize &) override
    {
        static const QImage atlas(QStringLiteral(":/emoji/google32.png"));
        const auto parts=key.split('-');
        if (parts.size()!=2) return {};
        bool okX=false, okY=false;
        int x=parts[0].toInt(&okX), y=parts[1].toInt(&okY);
        if (!okX || !okY || x<0 || y<0 || x>=atlas.width()/34 || y>=atlas.height()/34) return {};
        if (size) *size=QSize(32,32);
        return atlas.copy(x*34+1,y*34+1,32,32);
    }
};
