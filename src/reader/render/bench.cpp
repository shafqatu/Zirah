// zirah-pdf-render-bench FILE.pdf [scale] [rounds]: how long drawing every
// page takes in this process with Poppler (as Zirah Reader did before the safe
// reader) and through the safe reader. A developer's tool, built with
// -DZIRAH_PDF_RENDER_BENCH=ON and never installed: it parses the PDF
// in-process to have something to compare with.
#include "client.h"

#include <poppler-qt6.h>

#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QTextStream>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QTextStream out(stdout);
    const QStringList args = app.arguments();
    if (args.size() < 2) {
        out << "usage: zirah-pdf-render-bench FILE.pdf [scale] [rounds]\n";
        return 2;
    }
    if (args[1] == QLatin1String("--memory") && args.size() > 2) {
        // The reader's memory after each of the biggest things Zirah Reader asks of it
        QFile f(args[2]);
        if (!f.open(QIODevice::ReadOnly)) return 1;
        const QByteArray pdf = f.readAll();
        pdfrender::Client c;
        c.setTestOps(true);
        c.ensure(pdf.size());
        auto stats = [&](const QString &after) {
            const QCborMap s = c.call(QStringLiteral("stats")).result.toMap();
            out << after.leftJustified(58) << " peak " << s.value(QLatin1String("VmHWM")).toString() << " resident, data "
                << s.value(QLatin1String("VmData")).toString() << ", threads " << s.value(QLatin1String("Threads")).toString() << "\n";
            out.flush();
        };
        stats(QStringLiteral("started and sealed"));
        const QCborMap layout = c.call(QStringLiteral("open"), {{QLatin1String("pdf"), pdf}}).result.toMap();
        const QCborArray pages = layout.value(QLatin1String("pages")).toArray();
        stats(QStringLiteral("opened (%1 pages, %2 KB)").arg(pages.size()).arg(pdf.size() / 1024));
        const double pw = pages.at(0).toArray().at(0).toDouble(), ph = pages.at(0).toArray().at(1).toDouble();
        auto render = [&](double scale, int x, int y, int w, int h, bool gray) {
            return c.call(QStringLiteral("render"), {{QLatin1String("page"), 0}, {QLatin1String("scale"), scale}, {QLatin1String("x"), x},
                                                     {QLatin1String("y"), y}, {QLatin1String("w"), w}, {QLatin1String("h"), h},
                                                     {QLatin1String("gray"), gray}},
                          pdfrender::kOpenTimeout, qint64(w) * h * 4 + 65536).ok;
        };
        // The biggest whole page the window asks for: 2600 px on the long side
        const double whole = 2600 / qMax(pw, ph);
        render(whole, 0, 0, int(pw * whole), int(ph * whole), false);
        stats(QStringLiteral("a whole page at 2600 px"));
        // The biggest tile: 512 points at 3× scale, at 400% zoom (scale 12)
        render(12, int(pw * 6), int(ph * 6), 1536, 1536, false);
        stats(QStringLiteral("a 1536 px tile at 400% zoom on a 3× screen"));
        // Make Text Searchable's page: 300 dpi in greys
        render(300 / 72.0, 0, 0, int(pw * 300 / 72), int(ph * 300 / 72), true);
        stats(QStringLiteral("a page at 300 dpi in greys"));
        // Redaction of every page (each drawn at 300 dpi)
        for (int i = 0; i < pages.size(); ++i)
            c.call(QStringLiteral("addAnnotation"), {{QLatin1String("page"), i},
                                                     {QLatin1String("spec"), QCborMap{{QLatin1String("type"), QLatin1String("redact")},
                                                                                      {QLatin1String("id"), QStringLiteral("%1bench-%2").arg(QLatin1String(pdfrender::kRedactPrefix)).arg(i)},
                                                                                      {QLatin1String("x"), 0.1}, {QLatin1String("y"), 0.1},
                                                                                      {QLatin1String("w"), 0.3}, {QLatin1String("h"), 0.05}}}});
        const pdfrender::Reply red = c.call(QStringLiteral("redact"), {}, pdfrender::kReshapeTimeout, pdfrender::kPdfReply);
        stats(QStringLiteral("every page redacted (%1)").arg(red.ok ? "done" : red.error));
        const pdfrender::Reply bytes = c.call(QStringLiteral("bytes"), {}, pdfrender::kReshapeTimeout, pdfrender::kPdfReply);
        stats(QStringLiteral("the bytes with changes (%1)").arg(bytes.ok ? "done" : bytes.error));
        const pdfrender::Reply rot = c.call(QStringLiteral("rotate"), {{QLatin1String("pdf"), pdf}, {QLatin1String("pages"), QCborArray{0}},
                                                                       {QLatin1String("degrees"), 90}},
                                            pdfrender::kReshapeTimeout, pdfrender::kPdfReply);
        stats(QStringLiteral("a page turned by qpdf (%1)").arg(rot.ok ? "done" : rot.error));
        out << "data limit for this document: " << pdfrender::dataLimitMB(pdf.size()) << " MB\n";
        return 0;
    }
    QFile f(args[1]);
    if (!f.open(QIODevice::ReadOnly)) return 1;
    const QByteArray pdf = f.readAll();
    const double scale = args.size() > 2 ? args[2].toDouble() : 1.5;
    const int rounds = args.size() > 3 ? args[3].toInt() : 3;
    Poppler::setDebugErrorFunction([](const QString &, const QVariant &) {}, QVariant());

    for (int round = 1; round <= rounds; ++round) {
        // In this process, as pageprovider.cpp did
        QElapsedTimer t;
        t.start();
        std::unique_ptr<Poppler::Document> d = Poppler::Document::loadFromData(pdf);
        d->setRenderHint(Poppler::Document::Antialiasing);
        d->setRenderHint(Poppler::Document::TextAntialiasing);
        d->setRenderHint(Poppler::Document::ThinLineShape);
        d->setPaperColor(Qt::white);
        const qint64 openIn = t.elapsed();
        QList<QSizeF> sizes;
        for (int i = 0; i < d->numPages(); ++i) {
            std::unique_ptr<Poppler::Page> p = d->page(i);
            sizes << p->pageSizeF();
            QImage img = p->renderToImage(72 * scale, 72 * scale);
            if (img.format() != QImage::Format_ARGB32_Premultiplied && img.format() != QImage::Format_RGB32)
                img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        }
        const qint64 inProcess = t.elapsed();

        // Through the safe reader: starting it, sending the bytes, every page back
        t.restart();
        pdfrender::Client c;
        c.ensure(pdf.size());
        const qint64 startIn = t.elapsed();
        const pdfrender::Reply opened = c.call(QStringLiteral("open"), {{QLatin1String("pdf"), pdf}});
        const qint64 openSafe = t.elapsed();
        int good = 0;
        for (int i = 0; i < sizes.size(); ++i) {
            const int w = int(sizes[i].width() * scale + 0.5), h = int(sizes[i].height() * scale + 0.5);
            QImage picture;
            const pdfrender::Reply r = c.render({{QLatin1String("page"), i}, {QLatin1String("scale"), scale}, {QLatin1String("x"), 0},
                                                 {QLatin1String("y"), 0}, {QLatin1String("w"), w}, {QLatin1String("h"), h}},
                                                w, h, false, &picture);
            if (r.ok && !picture.isNull()) ++good;
        }
        const qint64 safe = t.elapsed();
        out << QStringLiteral("round %1: %2 pages at scale %3 — in-process %4 ms (open %5 ms); safe reader %6 ms "
                              "(start %7 ms, open %8 ms, %9 pages back)\n")
                   .arg(round).arg(sizes.size()).arg(scale).arg(inProcess).arg(openIn).arg(safe).arg(startIn).arg(openSafe - startIn).arg(good);
        out.flush();
        if (!opened.ok) return 1;
    }
    return 0;
}
