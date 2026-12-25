#include "PdfPreview.h"
#include <QCoreApplication>
#include <QLibrary>
#include <QMutex>
#include <cmath>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QBuffer>
#include <QtConcurrent>

namespace qm {

// Windows Qt kits can omit Qt PDF. Load only the packaged PDFium library.
static QImage render(const QByteArray &data,int number,int *pages)
{
    static QMutex mutex;
    QMutexLocker lock(&mutex);
    static QLibrary library(QCoreApplication::applicationDirPath() + "/pdfium");
    if (!library.isLoaded() && !library.load()) return {};
    using Handle = void *;
#define PDF_FUNCTION(name, signature) \
    const auto name = reinterpret_cast<signature>(library.resolve(#name)); \
    if (!name) return {}
    PDF_FUNCTION(FPDF_InitLibrary, void(*)());
    PDF_FUNCTION(FPDF_DestroyLibrary, void(*)());
    PDF_FUNCTION(FPDF_LoadMemDocument, Handle(*)(const void *,int,const char *));
    PDF_FUNCTION(FPDF_CloseDocument, void(*)(Handle));
    PDF_FUNCTION(FPDF_GetPageCount, int(*)(Handle));
    PDF_FUNCTION(FPDF_LoadPage, Handle(*)(Handle,int));
    PDF_FUNCTION(FPDF_ClosePage, void(*)(Handle));
    PDF_FUNCTION(FPDF_GetPageWidth, double(*)(Handle));
    PDF_FUNCTION(FPDF_GetPageHeight, double(*)(Handle));
    PDF_FUNCTION(FPDFBitmap_CreateEx, Handle(*)(int,int,int,void *,int));
    PDF_FUNCTION(FPDFBitmap_Destroy, void(*)(Handle));
    PDF_FUNCTION(FPDF_RenderPageBitmap, void(*)(Handle,Handle,int,int,int,int,int,int));
#undef PDF_FUNCTION
    QImage image;
    FPDF_InitLibrary();
    if (auto doc = FPDF_LoadMemDocument(data.constData(), int(data.size()), nullptr)) {
        if (pages) *pages=FPDF_GetPageCount(doc);
        if (auto page = FPDF_LoadPage(doc, number-1)) {
            const double w = FPDF_GetPageWidth(page), h = FPDF_GetPageHeight(page);
            if (std::isfinite(w) && std::isfinite(h) && w > 0 && h > 0) {
                const QSize size(qMax(1, qRound(w / qMax(w,h) * 1200)),
                                 qMax(1, qRound(h / qMax(w,h) * 1200)));
                QImage result(size, QImage::Format_ARGB32);
                result.fill(Qt::white);
                if (auto bmp = FPDFBitmap_CreateEx(size.width(), size.height(), 4,
                                                     result.bits(), int(result.bytesPerLine()))) {
                    FPDF_RenderPageBitmap(bmp, page, 0, 0, size.width(), size.height(), 0, 1);
                    FPDFBitmap_Destroy(bmp);
                    image = result;
                }
            }
            FPDF_ClosePage(page);
        }
        FPDF_CloseDocument(doc);
    }
    FPDF_DestroyLibrary();
    return image;
}
QImage pdfCover(const QByteArray &data) { return render(data,1,nullptr); }

PdfPreview::PdfPreview(const QUrl &url,QObject *parent) : QObject(parent)
{
    auto *manager=new QNetworkAccessManager(this);
    QNetworkRequest request(url);
    request.setTransferTimeout(30000);
    auto *reply=manager->get(request);
    connect(reply,&QNetworkReply::readyRead,this,[this,reply]{
        if (reply->bytesAvailable()>32*1024*1024-m_document.size()) reply->abort();
        else m_document+=reply->readAll();
    });
    connect(reply,&QNetworkReply::finished,this,[this,reply]{
        reply->deleteLater();
        m_busy=false;
        if (reply->error()==QNetworkReply::NoError && !m_document.isEmpty()) goTo(1);
        else Q_EMIT changed();
    });
}

void PdfPreview::goTo(int number)
{
    if (m_busy || number<1 || number>m_pages || m_document.isEmpty()) return;
    m_busy=true;
    Q_EMIT changed();
    using Page=QPair<QUrl,int>;
    auto *job=new QFutureWatcher<Page>(this);
    connect(job,&QFutureWatcherBase::finished,this,[this,job,number]{
        job->deleteLater();
        m_image=job->result().first;
        m_pages=job->result().second;
        m_number=number;
        m_busy=false;
        Q_EMIT changed();
    });
    job->setFuture(QtConcurrent::run([data=m_document,number]{
        int pages=1;
        const auto picture=render(data,number,&pages);
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        if (!picture.save(&buffer,"PNG")) return Page({},pages);
        return Page(QUrl::fromEncoded("data:image/png;base64,"+bytes.toBase64()),pages);
    }));
}
} // namespace qm
