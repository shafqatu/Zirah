// Drawing pages from model.h's reading (draw.h). Documents are laid out by
// Qt's text engine on A4 pages in the file's own body font (as Zirah has
// it: Carlito for Calibri, Caladea for Cambria); sheets as Calc prints a
// grid; slides in their own shape with the title, the points and the first
// picture. Pictures inside the file are decoded here, capped.
#include "draw.h"

#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QFontMetricsF>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QTextDocument>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace office
{
namespace
{
constexpr double kPageW = 794, kPageH = 1123;   // A4 at 96 dpi
constexpr double kMargin = 76;                  // 2 cm
constexpr qint64 kPixelsCap = 40'000'000;       // a picture inside bigger than this isn't decoded

QImage decode(const QByteArray &bytes, int maxEdge)
{
    QBuffer buf;
    buf.setData(bytes);
    buf.open(QIODevice::ReadOnly);
    QImageReader r(&buf);
    r.setAllocationLimit(256);
    const QSize s = r.size();
    if (!s.isValid() || qint64(s.width()) * s.height() > kPixelsCap) return {};
    if (s.width() > maxEdge || s.height() > maxEdge) r.setScaledSize(s.scaled(maxEdge, maxEdge, Qt::KeepAspectRatio));
    return r.read();
}

QString esc(const QString &s)
{
    QString out = s.toHtmlEscaped();
    out.replace(u'\t', QStringLiteral("&nbsp;&nbsp;&nbsp;&nbsp;"));
    out.replace(u'\n', QStringLiteral("<br>"));
    return out;
}

QString runsHtml(const QList<Run> &runs)
{
    QString h;
    for (const Run &r : runs) {
        QString t = esc(r.text);
        if (r.bold) t = QStringLiteral("<b>") + t + QStringLiteral("</b>");
        if (r.italic) t = QStringLiteral("<i>") + t + QStringLiteral("</i>");
        if (!r.link.isEmpty()) t = QStringLiteral("<span style=\"color:#0563C1; text-decoration:underline\">") + t + QStringLiteral("</span>");
        else if (r.underline) t = QStringLiteral("<u>") + t + QStringLiteral("</u>");
        h += t;
    }
    return h;
}

QString hostAndPath(const QString &url)
{
    const QUrl u(url);
    if (u.host().isEmpty()) return url.left(80);
    return (u.host() + u.path()).left(80);
}

// ---- documents --------------------------------------------------------------------------

struct Laid
{
    QTextDocument doc;
    double contentW = kPageW - 2 * kMargin, contentH = kPageH - 2 * kMargin;
};

void layOut(const Doc &d, Laid &out)
{
    QTextDocument &doc = out.doc;
    doc.setDocumentMargin(0);
    QFont body(d.font.isEmpty() ? QStringLiteral("Carlito") : d.font);
    body.setPointSizeF(11);
    doc.setDefaultFont(body);
    doc.setPageSize(QSizeF(out.contentW, out.contentH));
    doc.setDefaultStyleSheet(QStringLiteral("p { margin-top:0px; margin-bottom:7px; } td { padding:3px; }"));
    QString html;
    int pictureNumber = 0;
    for (const Block &b : d.blocks) {
        const QString align = b.align == 1 ? QStringLiteral(" align=\"center\"") : b.align == 2 ? QStringLiteral(" align=\"right\"") : QString();
        switch (b.kind) {
        case Block::Title:
            html += QStringLiteral("<p%1 style=\"font-size:24pt; color:#1F3864; margin-bottom:4px\">%2</p>").arg(align, runsHtml(b.runs));
            break;
        case Block::Subtitle:
            html += QStringLiteral("<p%1 style=\"font-size:12pt; color:#595959; margin-bottom:12px\">%2</p>").arg(align, runsHtml(b.runs));
            break;
        case Block::Heading: {
            static const char *sizes[] = {"16pt", "13pt", "12pt", "11pt", "11pt", "11pt"};
            html += QStringLiteral("<p%1 style=\"font-size:%2; color:#2F5496; margin-top:12px; margin-bottom:5px; font-weight:%3\">%4</p>")
                        .arg(align, QLatin1String(sizes[qBound(1, b.level, 6) - 1]), b.level <= 2 ? QStringLiteral("600") : QStringLiteral("700"), runsHtml(b.runs));
            break;
        }
        case Block::Bullet:
            html += QStringLiteral("<p style=\"margin-left:%1px; margin-bottom:3px\">•&nbsp;&nbsp;%2</p>").arg(18 * std::max(1, b.level)).arg(runsHtml(b.runs));
            break;
        case Block::Table: {
            html += QStringLiteral("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"3\" border=\"1\" style=\"border-color:#BFBFBF; border-style:solid; margin-bottom:8px\">");
            for (int i = 0; i < b.cells.size(); ++i) {
                html += i == 0 ? QStringLiteral("<tr style=\"background-color:#DEEAF6\">") : QStringLiteral("<tr>");
                for (const QString &c : b.cells[i]) html += QStringLiteral("<td>") + (i == 0 ? QStringLiteral("<b>") + esc(c) + QStringLiteral("</b>") : esc(c)) + QStringLiteral("</td>");
                html += QStringLiteral("</tr>");
            }
            html += QStringLiteral("</table>");
            break;
        }
        case Block::Picture: {
            const QImage img = decode(d.pictures.value(b.picture), 1400);
            if (img.isNull()) {
                html += QStringLiteral("<table width=\"60%\" cellpadding=\"10\" style=\"background-color:#F1F5F9\"><tr><td style=\"color:#64748B\">A picture (%1)</td></tr></table>")
                            .arg(esc(b.picture.section(u'/', -1)));
                break;
            }
            const QString key = QStringLiteral("pic:%1").arg(++pictureNumber);
            doc.addResource(QTextDocument::ImageResource, QUrl(key), img);
            QSizeF s = b.size.isValid() && b.size.width() > 4 ? b.size : QSizeF(img.size());
            if (s.width() > out.contentW) s = QSizeF(out.contentW, s.height() * out.contentW / s.width());
            if (s.height() > out.contentH * 0.8) s = QSizeF(s.width() * out.contentH * 0.8 / s.height(), out.contentH * 0.8);
            html += QStringLiteral("<p%1><img src=\"%2\" width=\"%3\" height=\"%4\"></p>").arg(align.isEmpty() ? QStringLiteral(" align=\"center\"") : align, key)
                        .arg(int(s.width())).arg(int(s.height()));
            break;
        }
        case Block::OutsidePicture: {
            const int w = b.size.isValid() && b.size.width() > 40 ? int(std::clamp(b.size.width(), 320.0, out.contentW)) : int(out.contentW * 0.7);
            html += QStringLiteral("<table width=\"%1\" cellpadding=\"14\" style=\"background-color:#F1F5F9; border-color:#94A3B8; border-style:dashed\" border=\"1\">"
                                   "<tr><td style=\"color:#475569; font-size:9pt\">Linked picture: %2 (not fetched: Zirah's safe reader never fetches anything)</td></tr></table><p></p>")
                        .arg(w).arg(esc(hostAndPath(b.picture)));
            break;
        }
        case Block::Para:
            html += QStringLiteral("<p%1>%2</p>").arg(align, b.runs.isEmpty() ? QStringLiteral("&nbsp;") : runsHtml(b.runs));
            break;
        }
    }
    doc.setHtml(html);
}

QImage documentPage(Laid &l, int page, int width)
{
    const double scale = width / kPageW;
    QImage img(width, int(std::round(kPageH * scale)), QImage::Format_RGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    p.scale(scale, scale);
    p.translate(kMargin, kMargin - page * l.contentH);
    QAbstractTextDocumentLayout::PaintContext ctx;
    ctx.clip = QRectF(0, page * l.contentH, l.contentW, l.contentH);
    ctx.palette.setColor(QPalette::Text, QColor("#111111"));
    p.setClipRect(ctx.clip);
    l.doc.documentLayout()->draw(&p, ctx);
    return img;
}

// ---- sheets ---------------------------------------------------------------------------------

QString columnName(int c)
{
    QString s;
    for (++c; c > 0; c = (c - 1) / 26) s.prepend(QChar(u'A' + (c - 1) % 26));
    return s;
}

QList<QImage> sheetPages(const Doc &d, int width, int maxPages)
{
    QList<QImage> out;
    const double paperW = kPageH, paperH = kPageW;   // landscape, as a sheet prints
    const double scale = width / paperW;
    QFont f(QStringLiteral("Carlito"));
    f.setPixelSize(13);
    QFont bold = f;
    bold.setBold(true);
    QFont head(QStringLiteral("Carlito"));
    head.setPixelSize(11);
    const QFontMetricsF fm(f);
    const double rowH = 21, headW = 34, top = 40, left = 30;
    for (const Sheet &s : d.sheets) {
        // Column widths from what's in them
        int cols = 0;
        for (const QStringList &r : s.rows) cols = std::max(cols, int(r.size()));
        cols = std::max(cols, 6);
        QList<double> widths(cols, 64);
        const QFontMetricsF fmb(bold);
        for (int i = 0; i < s.rows.size(); ++i)
            for (int c = 0; c < s.rows[i].size(); ++c)
                widths[c] = std::clamp((i == 0 ? fmb : fm).horizontalAdvance(s.rows[i][c].section(u'\n', 0, 0)) + 16, widths[c], 230.0);
        const bool header = !s.rows.isEmpty() && std::none_of(s.numeric.value(0).cbegin(), s.numeric.value(0).cend(), [](bool n) { return n; });
        // A narrow sheet is shown larger, so its page isn't mostly empty
        double total = headW;
        for (double w : widths) total += w;
        const double zoom = total < paperW - 2 * left ? std::min(1.5, (paperW - 2 * left) / total) : 1.0;
        const double pw = paperW / zoom, ph = paperH / zoom;
        int first = 0;
        const int perPage = int((ph - top - 60) / rowH) - 1;
        do {
            QImage img(width, int(std::round(paperH * scale)), QImage::Format_RGB32);
            img.fill(Qt::white);
            QPainter p(&img);
            p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
            p.scale(scale * zoom, scale * zoom);
            // Column letters
            double x = left + headW;
            p.setFont(head);
            p.fillRect(QRectF(left, top, pw - 2 * left, rowH), QColor("#F3F4F6"));
            for (int c = 0; c < cols && x < pw - left; ++c) {
                p.setPen(QColor("#6B7280"));
                p.drawText(QRectF(x, top, widths[c], rowH), Qt::AlignCenter, columnName(c));
                x += widths[c];
            }
            const double right = std::min(x, pw - left);
            int r = first;
            double y = top + rowH;
            for (; r < s.rows.size() && r < first + perPage; ++r, y += rowH) {
                p.fillRect(QRectF(left, y, headW, rowH), QColor("#F3F4F6"));
                p.setFont(head);
                p.setPen(QColor("#6B7280"));
                p.drawText(QRectF(left, y, headW, rowH), Qt::AlignCenter, QString::number(r + 1));
                const QStringList &row = s.rows[r];
                x = left + headW;
                for (int c = 0; c < row.size() && x < pw - left; ++c) {
                    const QString text = row[c].section(u'\n', 0, 0);
                    const bool num = s.numeric.value(r).value(c);
                    if (r == 0 && header && !text.isEmpty()) p.fillRect(QRectF(x, y, widths[c], rowH), QColor("#E2F0D9"));
                    p.setFont(r == 0 && header ? bold : f);
                    p.setPen(QColor("#111111"));
                    p.drawText(QRectF(x + 5, y, std::min(widths[c], pw - left - x) - 10, rowH), (num ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter,
                               fm.elidedText(text, Qt::ElideRight, widths[c] - 10));
                    x += widths[c];
                }
            }
            // The grid
            p.setPen(QPen(QColor("#D9DCE1"), 1));
            for (double gy = top; gy <= y + 0.5; gy += rowH) p.drawLine(QPointF(left, gy), QPointF(right, gy));
            x = left;
            p.drawLine(QPointF(x, top), QPointF(x, y));
            x += headW;
            for (int c = 0; c <= cols && x <= right + 0.5; ++c) {
                p.drawLine(QPointF(x, top), QPointF(x, y));
                if (c < cols) x += widths[c];
            }
            // The sheet's tab
            p.setFont(bold);
            p.setPen(QColor("#374151"));
            const QString tab = s.name.isEmpty() ? QStringLiteral("Sheet") : s.name;
            const double tw = QFontMetricsF(bold).horizontalAdvance(tab) + 24;
            p.fillRect(QRectF(left, ph - 44, tw, 24), QColor("#F3F4F6"));
            p.drawText(QRectF(left, ph - 44, tw, 24), Qt::AlignCenter, tab);
            p.end();
            out << img;
            first = r;
        } while (first < s.rows.size() && out.size() < maxPages);
        if (out.size() >= maxPages) break;
    }
    return out;
}

// ---- slides ---------------------------------------------------------------------------------

QList<QImage> slidePages(const Doc &d, int width, int maxPages)
{
    QList<QImage> out;
    const QSizeF size = d.slideSize.isValid() ? d.slideSize : QSizeF(960, 540);
    const double W = size.width(), H = size.height();
    const double scale = width / W;
    int number = 0;
    for (const Slide &s : d.slides) {
        if (out.size() >= maxPages) break;
        ++number;
        QImage img(width, int(std::round(H * scale)), QImage::Format_RGB32);
        const QColor bg = s.background.isEmpty() ? QColor(Qt::white) : QColor(s.background);
        img.fill(bg);
        const bool darkBg = bg.lightnessF() < 0.5;
        const QColor ink = darkBg ? QColor(Qt::white) : QColor("#1F2937");
        const QColor soft = darkBg ? QColor(255, 255, 255, 210) : QColor("#374151");
        QPainter p(&img);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
        p.scale(scale, scale);
        const QImage pic = s.pictures.isEmpty() ? QImage() : decode(d.pictures.value(s.pictures.first()), 1600);
        const bool hasText = !s.body.isEmpty();
        QFont title(d.font.isEmpty() ? QStringLiteral("Carlito") : d.font);
        title.setBold(true);
        QFont body(d.font.isEmpty() ? QStringLiteral("Carlito") : d.font);
        body.setPixelSize(int(H * 0.042));
        if (s.centred) {
            title.setPixelSize(int(H * 0.095));
            p.setFont(title);
            p.setPen(ink);
            const QRectF tr(W * 0.08, H * 0.26, W * 0.84, H * 0.3);
            p.drawText(tr, Qt::AlignHCenter | Qt::AlignBottom | Qt::TextWordWrap, s.title);
            p.setFont(body);
            p.setPen(soft);
            QString sub;
            for (const Block &b : s.body) {
                QString t;
                for (const Run &r : b.runs) t += r.text;
                sub += (sub.isEmpty() ? QString() : QStringLiteral("\n")) + t.trimmed();
            }
            p.drawText(QRectF(W * 0.1, H * 0.6, W * 0.8, H * 0.3), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, sub);
            if (!pic.isNull() && !hasText) {
                const QSizeF ps = QSizeF(pic.size()).scaled(QSizeF(W * 0.3, H * 0.25), Qt::KeepAspectRatio);
                p.drawImage(QRectF(W / 2 - ps.width() / 2, H * 0.62, ps.width(), ps.height()), pic);
            }
        } else {
            title.setPixelSize(int(H * 0.075));
            p.setFont(title);
            p.setPen(ink);
            const double textW = pic.isNull() ? W * 0.86 : W * 0.5;
            p.drawText(QRectF(W * 0.07, H * 0.06, W * 0.86, H * 0.17), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, s.title);
            double y = H * 0.27;
            const QFontMetricsF fm(body);
            for (const Block &b : s.body) {
                QString t;
                for (const Run &r : b.runs) t += r.text;
                t = t.trimmed();
                const double indent = W * 0.07 + (b.kind == Block::Bullet ? (b.level - 1) * W * 0.035 : 0);
                const QString text = b.kind == Block::Bullet ? QStringLiteral("•  ") + t : t;
                const QRectF box(indent, y, textW - (indent - W * 0.07), H);
                const QRectF used = fm.boundingRect(box, Qt::TextWordWrap, text);
                if (y + used.height() > H * 0.93) break;
                p.setFont(body);
                p.setPen(soft);
                p.drawText(box, Qt::TextWordWrap, text);
                y += used.height() + H * 0.018;
            }
            if (!pic.isNull()) {
                const QRectF area = hasText ? QRectF(W * 0.6, H * 0.26, W * 0.34, H * 0.62) : QRectF(W * 0.07, H * 0.26, W * 0.86, H * 0.66);
                const QSizeF ps = QSizeF(pic.size()).scaled(area.size(), Qt::KeepAspectRatio);
                p.drawImage(QRectF(area.center().x() - ps.width() / 2, area.center().y() - ps.height() / 2, ps.width(), ps.height()), pic);
            }
        }
        QFont small(QStringLiteral("Carlito"));
        small.setPixelSize(int(H * 0.026));
        p.setFont(small);
        p.setPen(darkBg ? QColor(255, 255, 255, 140) : QColor("#9CA3AF"));
        p.drawText(QRectF(0, H * 0.93, W * 0.96, H * 0.05), Qt::AlignRight | Qt::AlignVCenter, QString::number(number));
        p.end();
        out << img;
    }
    return out;
}

// The kind's picture, for old binary files and locked ones: never a guess at the words
QImage kindPicture(const Doc &d, int width)
{
    const bool slides = d.kind == QLatin1String("slides");
    const double W = slides ? 960 : kPageW, H = slides ? 540 : kPageH;
    const double scale = width / W;
    QImage img(width, int(std::round(H * scale)), QImage::Format_RGB32);
    img.fill(QColor("#F8FAFC"));
    QPainter p(&img);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    p.scale(scale, scale);
    const QColor hue = d.kind == QLatin1String("sheet") ? QColor("#16A34A") : slides ? QColor("#EA580C") : QColor("#2563EB");
    QPainterPath sheet;
    const QRectF card(W * 0.34, H * 0.3, W * 0.32, W * 0.4);
    sheet.addRoundedRect(card, 18, 18);
    p.fillPath(sheet, QColor(hue.red(), hue.green(), hue.blue(), 36));
    p.setPen(QPen(hue, 4));
    p.drawPath(sheet);
    for (int i = 0; i < 4; ++i)
        p.drawLine(QPointF(card.left() + 30, card.top() + 50 + i * 36), QPointF(card.right() - 30 - (i == 3 ? 60 : 0), card.top() + 50 + i * 36));
    QFont f(QStringLiteral("Carlito"));
    f.setPixelSize(int(W * 0.04));
    f.setBold(true);
    p.setFont(f);
    p.setPen(QColor("#334155"));
    p.drawText(QRectF(0, card.bottom() + 20, W, W * 0.07), Qt::AlignCenter, QStringLiteral(".") + d.format);
    return img;
}
}   // namespace

QList<QImage> drawPages(const Doc &d, int width, int maxPages)
{
    width = qBound(64, width, 2400);
    maxPages = qBound(1, maxPages, 200);
    if (d.locked || d.legacy || !d.ok) return {kindPicture(d, width)};
    if (d.kind == QLatin1String("sheet")) return sheetPages(d, width, maxPages);
    if (d.kind == QLatin1String("slides")) return slidePages(d, width, maxPages);
    Laid l;
    layOut(d, l);
    QList<QImage> out;
    const int n = std::max(1, l.doc.pageCount());
    for (int i = 0; i < n && i < maxPages; ++i) out << documentPage(l, i, width);
    return out;
}

int pageCount(const Doc &d)
{
    if (d.locked || d.legacy || !d.ok) return 1;
    if (d.kind == QLatin1String("slides")) return int(d.slides.size());
    if (d.kind == QLatin1String("sheet")) {
        int n = 0;
        for (const Sheet &s : d.sheets) n += std::max(1, int((s.rows.size() + 33) / 34));
        return std::max(1, n);
    }
    Laid l;
    layOut(d, l);
    return std::max(1, l.doc.pageCount());
}

QImage thumbnail(const Doc &d, int edge)
{
    edge = qBound(32, edge, 1600);
    if (!d.ownPicture.isEmpty()) {
        QImage own = decode(d.ownPicture, 1024);
        if (!own.isNull()) return own.width() > edge || own.height() > edge ? own.scaled(edge, edge, Qt::KeepAspectRatio, Qt::SmoothTransformation) : own;
    }
    // Drawn larger, then made small: thin lines stay readable as texture
    const QList<QImage> pages = drawPages(d, std::max(edge * 2, 400), 1);
    if (pages.isEmpty()) return {};
    return pages.first().scaled(edge, edge, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}
}
