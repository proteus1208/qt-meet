#include "PdfPreview.h"
#include <QCoreApplication>
#include <QLibrary>
#include <QMutex>
#include <cmath>

namespace qm {

// Windows Qt kits can omit Qt PDF. Load only the packaged PDFium library.
QImage pdfCover(const QByteArray &data)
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
        if (auto page = FPDF_LoadPage(doc, 0)) {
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
} // namespace qm
