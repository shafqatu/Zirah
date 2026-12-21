#include "warmup.h"
#include "qpdfops.h"

#include <poppler-annotation.h>
#include <poppler-converter.h>
#include <poppler-qt6.h>

#include <QBuffer>
#include <QDateTime>
#include <QFont>
#include <QList>

namespace warmup
{
QByteArray tinyPdf(const QByteArray &font, const QByteArray &text)
{
    const QByteArray content = "BT /F1 24 Tf 10 14 Td (" + text + ") Tj ET\n";
    const QList<QByteArray> objects{
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 240 48] /Resources << /Font << /F1 4 0 R >> >> /Contents 5 0 R >>",
        "<< /Type /Font /Subtype /Type1 /BaseFont /" + font + " /Encoding /WinAnsiEncoding >>",
        "<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "endstream",
    };
    QByteArray pdf = "%PDF-1.4\n";
    QList<qsizetype> offsets;
    for (int i = 0; i < objects.size(); ++i) {
        offsets << pdf.size();
        pdf += QByteArray::number(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }
    const qsizetype xref = pdf.size();
    pdf += "xref\n0 " + QByteArray::number(objects.size() + 1) + "\n0000000000 65535 f \n";
    for (qsizetype o : offsets) pdf += QByteArray::number(o).rightJustified(10, '0') + " 00000 n \n";
    pdf += "trailer\n<< /Size " + QByteArray::number(objects.size() + 1) + " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";
    return pdf;
}

void warmUp()
{
    // Poppler's complaints about damaged files go nowhere
    Poppler::setDebugErrorFunction([](const QString &, const QVariant &) {}, QVariant());
    // The time zone (fontconfig's settings and caches are read by Poppler's
    // first font lookup below; Qt's own font list isn't needed: Poppler draws
    // with its own fonts)
    QDateTime::currentDateTime().toString(Qt::ISODate);

    const QByteArray pdf = tinyPdf("Helvetica", "Zirah");
    if (std::unique_ptr<Poppler::Document> d = Poppler::Document::loadFromData(pdf)) {
        d->setRenderHint(Poppler::Document::Antialiasing);
        d->setRenderHint(Poppler::Document::TextAntialiasing);
        d->setPaperColor(Qt::white);
        if (std::unique_ptr<Poppler::Page> p = d->page(0)) {
            p->renderToImage(72, 72);
            p->textList();
            p->text(QRectF());
            // A free-text box, drawn: poppler-qt's annotations and their font
            Poppler::TextAnnotation box(Poppler::TextAnnotation::InPlace);
            QFont f(QStringLiteral("Helvetica"));
            f.setPointSizeF(12);
            box.setTextFont(f);
            box.setBoundary(QRectF(0.1, 0.1, 0.5, 0.5));
            box.setContents(QStringLiteral("Zirah"));
            p->addAnnotation(&box);
            p->renderToImage(36, 36);
        }
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        std::unique_ptr<Poppler::PDFConverter> conv = d->pdfConverter();
        conv->setOutputDevice(&buffer);
        conv->setPDFOptions(Poppler::PDFConverter::WithChanges);
        conv->convert();
    }
    // qpdf, encrypting (its random numbers)
    qpdfops::FinalizeOptions o;
    o.newPassword = QStringLiteral("zirah");
    qpdfops::finalize(pdf, {}, o);
}

bool drawsText()
{
    for (const char *font : {"Times-Roman", "Courier"}) {
        std::unique_ptr<Poppler::Document> d = Poppler::Document::loadFromData(tinyPdf(font, "Zirah"));
        if (!d) return false;
        d->setPaperColor(Qt::white);
        std::unique_ptr<Poppler::Page> p = d->page(0);
        const QImage img = p ? p->renderToImage(72, 72).convertToFormat(QImage::Format_RGB32) : QImage();
        if (img.isNull()) return false;
        int ink = 0;
        for (int y = 0; y < img.height(); ++y) {
            const auto *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            for (int x = 0; x < img.width(); ++x) ink += qGray(line[x]) < 128;
        }
        if (ink < 20) return false;
    }
    return true;
}
}
