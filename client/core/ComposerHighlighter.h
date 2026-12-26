#pragma once
#include <QSyntaxHighlighter>
#include <QTextDocument>
#include <QTextBlock>
#include <QRegularExpression>
#include <QVariant>
#include <QFontMetricsF>

namespace qm {
// A display-only format layer. No HTML, image objects or link handlers are
// inserted into the editable document. Positions are UTF-16 offsets as in QML.
class ComposerHighlighter final : public QSyntaxHighlighter
{
public:
    static void apply(QTextDocument *doc,const QVariantList &tiles,const QColor &link)
    {
        auto *style=static_cast<ComposerHighlighter *>(doc->findChild<QSyntaxHighlighter *>("draftStyle"));
        if (!style) style=new ComposerHighlighter(doc);
        if (style->m_tiles==tiles && style->m_link==link) return;
        style->m_tiles=tiles;
        style->m_link=link;
        style->rehighlight();
    }
private:
    explicit ComposerHighlighter(QTextDocument *doc):QSyntaxHighlighter(doc) { setObjectName("draftStyle"); }
    void highlightBlock(const QString &text) override
    {
        static const QRegularExpression account(R"((?:^|[^\w.])(@[a-zA-Z0-9_][a-zA-Z0-9_-]{0,63})(?![\w-]))");
        auto mentions=account.globalMatch(text);
        QTextCharFormat link;
        link.setForeground(m_link);
        link.setFontUnderline(true);
        while (mentions.hasNext()) {
            const auto m=mentions.next();
            setFormat(m.capturedStart(1),m.capturedLength(1),link);
        }
        const int base=currentBlock().position();
        for (const auto &tile:m_tiles) {
            const auto span=tile.toMap();
            const int start=span["start"].toInt()-base, end=span["end"].toInt()-base;
            if (start>=text.size()) break;
            if (start<0 || end>text.size()) continue;
            // Reserve a square for the image. Disable native color-font
            // fallback, which can ignore transparent foreground brushes.
            auto font=document()->defaultFont();
            font.setStyleStrategy(QFont::NoFontMerging);
            font.setPixelSize(17);
            const auto token=text.mid(start,end-start);
            const qreal advance=QFontMetricsF(font).horizontalAdvance(token);
            if (advance>0) font.setStretch(qBound(1,qRound(2000/advance),400));
            QTextCharFormat fmt;
            fmt.setFont(font);
            fmt.setForeground(Qt::transparent);
            setFormat(start,end-start,fmt);
        }
    }
    QVariantList m_tiles;
    QColor m_link;
};
}
