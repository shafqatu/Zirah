#include "pdfops.h"
#include "client.h"

#include <QBuffer>
#include <QCborArray>
#include <QCborMap>
#include <QCoreApplication>
#include <QFileInfo>
#include <QImageReader>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QTextDocument>
#include <QtMath>
#include <cmath>
#include <memory>

namespace
{
QString tr(const char *text) { return QCoreApplication::translate("pdfops", text); }

QCborArray ints(const QList<int> &list)
{
    QCborArray a;
    for (int i : list) a << i;
    return a;
}

// The reader's words, in Zirah Reader's
QString describe(const pdfrender::Reply &r)
{
    if (r.died) return pdfrender::Client::diedMessage();
    if (r.error == QLatin1String("password")) return tr("The password isn't right.");
    if (r.error == QLatin1String("qpdf")) return tr("The PDF couldn't be changed: %1").arg(r.detail);
    if (r.error == QLatin1String("memory")) return tr("The PDF is too big to change.");
    return tr("The PDF couldn't be changed.");
}

// One request to a reader started for it; its answer is a PDF's bytes
pdfops::Result run(const QString &op, QCborMap args, qint64 bytesIn)
{
    pdfops::Result out;
    auto reader = std::make_unique<pdfrender::Client>();
    if (!reader->ensure(bytesIn)) {
        out.error = tr("Zirah Reader's safe reader couldn't start.");
        return out;
    }
    const pdfrender::Reply r = reader->call(op, args, pdfrender::kReshapeTimeout, pdfrender::kPdfReply);
    if (!r.ok) {
        out.error = describe(r);
        return out;
    }
    pdfrender::Reader answer(r.result);
    out.bytes = answer.bytes("pdf", pdfrender::kMaxPdfBytes);
    if (!answer.ok() || out.bytes.isEmpty()) {
        reader->kill(QStringLiteral("%1: an answer without a PDF").arg(op));
        out.bytes.clear();
        out.error = pdfrender::Client::diedMessage();
    }
    return out;
}

QCborMap withPdf(const QByteArray &pdf, const QByteArray &password)
{
    return QCborMap{{QLatin1String("pdf"), pdf}, {QLatin1String("password"), password}};
}
}

namespace pdfops
{
Result rotate(const QByteArray &pdf, const QByteArray &password, const QList<int> &pages, int degrees)
{
    QCborMap a = withPdf(pdf, password);
    a.insert(QLatin1String("pages"), ints(pages));
    a.insert(QLatin1String("degrees"), degrees);
    return run(QStringLiteral("rotate"), a, pdf.size());
}

Result reorder(const QByteArray &pdf, const QByteArray &password, const QList<int> &order)
{
    QCborMap a = withPdf(pdf, password);
    a.insert(QLatin1String("order"), ints(order));
    return run(QStringLiteral("reorder"), a, pdf.size());
}

Result insert(const QByteArray &pdf, const QByteArray &password, const QByteArray &other, int at)
{
    QCborMap a = withPdf(pdf, password);
    a.insert(QLatin1String("other"), other);
    a.insert(QLatin1String("at"), at);
    return run(QStringLiteral("insert"), a, pdf.size() + other.size());
}

Result straighten(const QByteArray &pdf, const QByteArray &password, int page, double degrees, bool fillCorners)
{
    QCborMap a = withPdf(pdf, password);
    a.insert(QLatin1String("page"), page);
    a.insert(QLatin1String("degrees"), degrees);
    a.insert(QLatin1String("fill"), fillCorners);
    return run(QStringLiteral("straighten"), a, pdf.size());
}

double coverScale(const QSizeF &size, double degrees)
{
    if (size.width() <= 0 || size.height() <= 0) return 1;
    const double r = qDegreesToRadians(qAbs(degrees)), c = std::cos(r), si = std::sin(r);
    return qMax((size.width() * c + size.height() * si) / size.width(), (size.width() * si + size.height() * c) / size.height());
}

Result extract(const QByteArray &pdf, const QByteArray &password, const QList<int> &pages)
{
    QCborMap a = withPdf(pdf, password);
    a.insert(QLatin1String("pages"), ints(pages));
    return run(QStringLiteral("extract"), a, pdf.size());
}

Result combine(const QList<QByteArray> &pdfs)
{
    QCborArray list;
    qint64 total = 0;
    for (const QByteArray &pdf : pdfs) {
        list << pdf;
        total += pdf.size();
    }
    return run(QStringLiteral("combine"), QCborMap{{QLatin1String("pdfs"), list}}, total);
}

Result assemble(const QList<Part> &parts)
{
    QCborArray list;
    qint64 total = 0;
    for (const Part &part : parts) {
        QCborArray headings;
        for (const auto &h : part.headings) headings << QCborArray{h.first, h.second};
        list << QCborMap{{QLatin1String("pdf"), part.pdf}, {QLatin1String("title"), part.title},
                         {QLatin1String("fileName"), part.fileName}, {QLatin1String("headings"), headings}};
        total += part.pdf.size();
    }
    return run(QStringLiteral("assemble"), QCborMap{{QLatin1String("parts"), list}}, total);
}

Result addAppearances(const QByteArray &pdf, const QByteArray &password)
{
    return run(QStringLiteral("addAppearances"), withPdf(pdf, password), pdf.size());
}

Result finalize(const QByteArray &pdf, const QByteArray &password, const FinalizeOptions &options)
{
    QCborMap a = withPdf(pdf, password);
    a.insert(QLatin1String("flatten"), options.flatten);
    a.insert(QLatin1String("strip"), options.removeHiddenData);
    a.insert(QLatin1String("append"), options.appendPdf);
    a.insert(QLatin1String("newPassword"), options.newPassword);
    return run(QStringLiteral("finalize"), a, pdf.size() + options.appendPdf.size());
}

Result withTextLayer(const QByteArray &pdf, const QByteArray &textPdf)
{
    return run(QStringLiteral("withTextLayer"), QCborMap{{QLatin1String("pdf"), pdf}, {QLatin1String("text"), textPdf}},
               pdf.size() + textPdf.size());
}

int pageCount(const QByteArray &pdf, const QByteArray &password, QString *error, pdfrender::Client *reader)
{
    std::unique_ptr<pdfrender::Client> own;
    if (!reader) {
        own = std::make_unique<pdfrender::Client>();
        reader = own.get();
    }
    if (!reader->ensure(pdf.size())) {
        if (error) *error = tr("Zirah Reader's safe reader couldn't start.");
        return -1;
    }
    const pdfrender::Reply r = reader->call(QStringLiteral("pageCount"), withPdf(pdf, password), pdfrender::kOpenTimeout);
    if (!r.ok) {
        if (error) *error = describe(r);
        return -1;
    }
    pdfrender::Reader answer(r.result);
    const qint64 n = answer.integer("pages", 0, 10'000'000);
    if (!answer.ok()) {
        reader->kill(QStringLiteral("pageCount: an answer without a count"));
        if (error) *error = pdfrender::Client::diedMessage();
        return -1;
    }
    return int(n);
}

// ---- PDFs made here: nothing parsed -----------------------------------------------

QByteArray commentSummary(const QString &title, const QVariantList &rows)
{
    QString html = QStringLiteral("<h2>%1</h2><p style='color:#555'>%2</p>")
                       .arg(tr("Comments").toHtmlEscaped(), title.toHtmlEscaped());
    if (rows.isEmpty()) html += "<p>" + tr("This document has no comments.").toHtmlEscaped() + "</p>";
    html += QStringLiteral("<table width='100%' cellspacing='0' cellpadding='5' border='0'>");
    for (const QVariant &v : rows) {
        const QVariantMap r = v.toMap();
        QString who = r.value("author").toString();
        const QString when = r.value("date").toString();
        if (!when.isEmpty()) who += (who.isEmpty() ? "" : " · ") + when;
        html += QStringLiteral("<tr><td width='18%' valign='top'><b>%1</b><br/><span style='color:#555'>%2</span></td>"
                               "<td valign='top'>%3<br/><span style='color:#555'>%4</span></td></tr>")
                    .arg(tr("Page %1").arg(r.value("page").toInt() + 1).toHtmlEscaped(), r.value("kind").toString().toHtmlEscaped(),
                         r.value("text").toString().toHtmlEscaped().replace('\n', "<br/>"), who.toHtmlEscaped());
    }
    html += QStringLiteral("</table>");
    QTextDocument doc;
    QFont font(QStringLiteral("DejaVu Sans"));
    font.setPointSizeF(10);
    doc.setDefaultFont(font);
    doc.setHtml(html);
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    {
        QPdfWriter writer(&buffer);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageMargins(QMarginsF(18, 18, 18, 18), QPageLayout::Millimeter);
        writer.setTitle(tr("Comments"));
        writer.setCreator(QStringLiteral("Zirah Reader"));
        doc.print(&writer);
    }
    return buffer.data();
}

QByteArray fromImages(const QStringList &paths, QString *error)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    int pages = 0;
    {
        QPdfWriter writer(&buffer);
        writer.setCreator(QStringLiteral("Zirah Reader"));
        writer.setResolution(300);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageMargins(QMarginsF(0, 0, 0, 0));
        QPainter painter;
        for (const QString &path : paths) {
            QImageReader reader(path);
            reader.setAutoTransform(true);
            const QImage image = reader.read();
            if (image.isNull()) {
                if (error) *error = tr("Zirah Reader can't read “%1” as a picture.").arg(QFileInfo(path).fileName());
                continue;
            }
            writer.setPageOrientation(image.width() > image.height() ? QPageLayout::Landscape : QPageLayout::Portrait);
            if (pages == 0) painter.begin(&writer);
            else writer.newPage();
            const QRectF area(0, 0, writer.width(), writer.height());
            QSizeF s = image.size().toSizeF();
            s.scale(area.size(), Qt::KeepAspectRatio);
            const QRectF target(area.center().x() - s.width() / 2, area.center().y() - s.height() / 2, s.width(), s.height());
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(target, image);
            ++pages;
        }
        if (painter.isActive()) painter.end();
    }
    if (pages == 0) return {};
    return buffer.data();
}

QByteArray fromScans(const QList<ScanPicture> &pictures, QString *error)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    {
        QPdfWriter pdf(&buffer);
        pdf.setCreator(QStringLiteral("Zirah Reader"));
        QPainter painter;
        for (int i = 0; i < pictures.size(); ++i) {
            const QImage img(pictures[i].path);
            if (img.isNull()) {
                if (painter.isActive()) painter.end();
                if (error) *error = tr("A scanned page couldn't be read.");
                return {};
            }
            const int res = pictures[i].dpi > 0 ? pictures[i].dpi : 300;
            pdf.setResolution(res);
            const double w = img.width() * 25.4 / res, h = img.height() * 25.4 / res;
            const bool wide = w > h;
            pdf.setPageLayout(QPageLayout(QPageSize(QSizeF(wide ? h : w, wide ? w : h), QPageSize::Millimeter, QString(), QPageSize::ExactMatch),
                                          wide ? QPageLayout::Landscape : QPageLayout::Portrait, QMarginsF()));
            if (i == 0) {
                if (!painter.begin(&pdf)) {
                    if (error) *error = tr("The PDF couldn't be made.");
                    return {};
                }
            } else {
                pdf.newPage();
            }
            painter.setRenderHint(QPainter::LosslessImageRendering, img.depth() == 1 || img.format() == QImage::Format_Grayscale8 && img.colorCount() == 2);
            painter.drawImage(QRectF(0, 0, pdf.width(), pdf.height()), img);
        }
        if (painter.isActive() && !painter.end()) {
            if (error) *error = tr("The PDF couldn't be made.");
            return {};
        }
    }
    return bytes;
}
}
