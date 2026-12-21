#include "printing.h"

#include "loader.h"

#include <QDir>
#include <QFile>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>

namespace Pictures
{
namespace
{
QPageSize pageSizeFor(const QString &paper)
{
    if (paper == QLatin1String("Letter")) return QPageSize(QPageSize::Letter);
    if (paper == QLatin1String("A5")) return QPageSize(QPageSize::A5);
    if (paper == QLatin1String("Photo10x15")) return QPageSize(QSizeF(100, 150), QPageSize::Millimeter, QStringLiteral("10 × 15 cm"));
    if (paper == QLatin1String("Photo13x18")) return QPageSize(QSizeF(130, 180), QPageSize::Millimeter, QStringLiteral("13 × 18 cm"));
    return QPageSize(QPageSize::A4);
}

int perPage(const QString &layout)
{
    if (layout == QLatin1String("two")) return 2;
    if (layout == QLatin1String("four")) return 4;
    if (layout == QLatin1String("contact")) return 20;
    return 1;
}

// The boxes on a page (in the page's units) for `n` pictures of the layout
QList<QRectF> boxes(const QRectF &page, const QString &layout, bool edge, qreal mm)
{
    const qreal margin = edge && (layout == QLatin1String("fill")) ? 0 : 10 * mm;
    const QRectF area = page.adjusted(margin, margin, -margin, -margin);
    const qreal gap = 5 * mm;
    QList<QRectF> out;
    if (layout == QLatin1String("two")) {
        const qreal h = (area.height() - gap) / 2;
        out << QRectF(area.x(), area.y(), area.width(), h) << QRectF(area.x(), area.y() + h + gap, area.width(), h);
    } else if (layout == QLatin1String("four")) {
        const qreal w = (area.width() - gap) / 2, h = (area.height() - gap) / 2;
        for (int r = 0; r < 2; ++r)
            for (int c = 0; c < 2; ++c) out << QRectF(area.x() + c * (w + gap), area.y() + r * (h + gap), w, h);
    } else if (layout == QLatin1String("contact")) {
        const int cols = 4, rows = 5;
        const qreal w = (area.width() - gap * (cols - 1)) / cols, h = (area.height() - gap * (rows - 1)) / rows;
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < cols; ++c) out << QRectF(area.x() + c * (w + gap), area.y() + r * (h + gap), w, h);
    } else {
        out << area;
    }
    return out;
}

void drawPicture(QPainter &p, const QImage &img, const QRectF &box, const QString &layout, qreal mm, bool colour)
{
    if (img.isNull()) return;
    QImage pic = colour ? img : img.convertToFormat(QImage::Format_Grayscale8);
    QRectF target;
    if (layout == QLatin1String("fill")) {
        // Cover the box, cut what overflows
        const QSizeF s = QSizeF(pic.size()).scaled(box.size(), Qt::KeepAspectRatioByExpanding);
        target = QRectF(box.center().x() - s.width() / 2, box.center().y() - s.height() / 2, s.width(), s.height());
        p.save();
        p.setClipRect(box);
        p.drawImage(target, pic);
        p.restore();
        return;
    }
    if (layout == QLatin1String("real")) {
        // 15 cm along the longer side, or smaller if the page is smaller
        QSizeF s = QSizeF(pic.size()).scaled(QSizeF(150 * mm, 150 * mm), Qt::KeepAspectRatio);
        if (s.width() > box.width() || s.height() > box.height()) s = s.scaled(box.size(), Qt::KeepAspectRatio);
        target = QRectF(box.center().x() - s.width() / 2, box.y(), s.width(), s.height());
    } else {
        const QSizeF s = QSizeF(pic.size()).scaled(box.size(), Qt::KeepAspectRatio);
        target = QRectF(box.center().x() - s.width() / 2, box.center().y() - s.height() / 2, s.width(), s.height());
    }
    p.drawImage(target, pic);
}

// Lay the pictures on pages; `page` is one page's rect in the painter's units
template <typename NewPage>
void layOut(QPainter &p, const QRectF &page, const QStringList &paths, const QVariantMap &o, qreal mm, int maxSide, NewPage newPage, int onlyPages = -1)
{
    const QString layout = o.value("layout", "fit").toString();
    const bool edge = o.value("edge", false).toBool();
    const bool colour = true;   // grey is the print sheet's Ink (CUPS prints it in grey)
    const QList<QRectF> cells = boxes(page, layout, edge, mm);
    int slot = 0, pages = 1;
    for (const QString &path : paths) {
        if (slot == cells.size()) {
            if (onlyPages > 0 && pages >= onlyPages) return;
            newPage();
            slot = 0;
            ++pages;
        }
        const Loaded l = load(path, 0, maxSide);
        const QImage img = l.frames.isEmpty() ? QImage() : l.frames.first().image;
        drawPicture(p, img, cells[slot], layout, mm, colour);
        ++slot;
    }
}
}

int pagesFor(int pictures, const QString &layout)
{
    const int n = perPage(layout);
    return qMax(1, (pictures + n - 1) / n);
}

QString writePrintPdf(const QStringList &paths, const QVariantMap &o, bool full, const QString &out)
{
    if (out.isEmpty()) return QObject::tr("Couldn't make the page to print.");
    QPdfWriter w(out);
    w.setResolution(full ? 300 : 96);
    w.setCreator(QStringLiteral("Zirah Pictures"));
    w.setPageSize(pageSizeFor(o.value("paper", "A4").toString()));
    w.setPageOrientation(o.value("landscape").toBool() ? QPageLayout::Landscape : QPageLayout::Portrait);
    w.setPageMargins(QMarginsF(0, 0, 0, 0));
    QPainter p(&w);
    if (!p.isActive()) return QObject::tr("Couldn't make the page to print.");
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const qreal mm = w.resolution() / 25.4;
    const QRectF page(0, 0, w.width(), w.height());
    // The preview's pictures at most 1600 pixels across; the printed ones whole
    layOut(p, page, paths, o, mm, full ? 0 : 1600, [&w] { w.newPage(); });
    p.end();
    return QFile(out).size() > 0 ? QString() : QObject::tr("Couldn't make the page to print.");
}
}
