// Build with Qt Core, Gui and Svg. Usage: MakeIcon source.svg destination.ico
#include <QBuffer>
#include <QDataStream>
#include <QImage>
#include <QPainter>
#include <QSaveFile>
#include <QSvgRenderer>

int main(int argc, char **argv)
{
    if (argc != 3)
        return 1;
    QSvgRenderer svg(QString::fromLocal8Bit(argv[1]));
    QSaveFile output(QString::fromLocal8Bit(argv[2]));
    if (!svg.isValid() || !output.open(QIODevice::WriteOnly))
        return 1;

    // ICO uses a directory of little-endian entries followed by the PNG frames.
    constexpr int sizes[] = {16, 20, 24, 32, 40, 48, 64, 96, 128, 256};
    constexpr auto count = sizeof(sizes) / sizeof(sizes[0]);
    QDataStream directory(&output);
    directory.setByteOrder(QDataStream::LittleEndian);
    directory << quint16(0) << quint16(1) << quint16(count);
    QByteArray frames;
    for (int size : sizes) {
        QImage image(size * 4, size * 4, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        svg.render(&painter);
        painter.end();
        QBuffer png;
        if (!png.open(QIODevice::WriteOnly)
            || !image.scaled(size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).save(&png, "PNG"))
            return 1;
        const quint8 side = size == 256 ? 0 : size;
        directory << side << side << quint8(0) << quint8(0) << quint16(1) << quint16(32)
                  << quint32(png.size()) << quint32(6 + 16 * count + frames.size());
        frames.append(png.data());
    }
    return directory.status() == QDataStream::Ok && output.write(frames) == frames.size()
           && output.commit() ? 0 : 1;
}
