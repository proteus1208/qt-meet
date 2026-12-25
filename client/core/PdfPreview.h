#pragma once
#include <QImage>
#include <QObject>
#include <QUrl>

namespace qm {
QImage pdfCover(const QByteArray &data);
class PdfPreview final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy MEMBER m_busy NOTIFY changed)
    Q_PROPERTY(int pages MEMBER m_pages NOTIFY changed)
    Q_PROPERTY(int number MEMBER m_number NOTIFY changed)
    Q_PROPERTY(QUrl image MEMBER m_image NOTIFY changed)
public:
    PdfPreview(const QUrl &url,QObject *parent);
    Q_INVOKABLE void goTo(int number);
Q_SIGNALS:
    void changed();
private:
    QByteArray m_document;
    QUrl m_image;
    bool m_busy=true;
    int m_pages=1,m_number=1;
};
}
