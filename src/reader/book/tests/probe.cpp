// zirah-reader-book-probe: tries the safe book reader from outside, the way
// Zirah Reader uses it (not installed; built with -DZIRAH_READER_BOOK_TESTS=ON).
//
//   zirah-reader-book-probe BOOK.epub [OUTDIR]
//
// Opens the book, lays it out at two sizes and two fonts, checks that a place
// (chapter + character) lands on the same words after the new layout, draws
// pages and the cover into OUTDIR, searches, and prints what it found.
// Exit code 0 when everything a reader must do worked.
#include "client.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QTextStream>

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    const QStringList args = app.arguments();
    QTextStream out(stdout);
    if (args.size() < 2) {
        out << "usage: zirah-reader-book-probe BOOK.epub [OUTDIR]\n";
        return 2;
    }
    const QString dir = args.value(2, QStringLiteral("."));
    QDir().mkpath(dir);
    QFile f(args[1]);
    if (!f.open(QIODevice::ReadOnly)) return 2;
    const QByteArray bytes = f.readAll();

    pdfrender::Client c;
    const QByteArray env = qgetenv("ZIRAH_READER_BOOK");
    c.setProgram(env.isEmpty() ? QStringLiteral("/usr/libexec/zirah-reader-book") : QString::fromLocal8Bit(env));
    if (!c.ensure(bytes.size())) { out << "the reader didn't start\n"; return 1; }
    int bad = 0;
    auto check = [&](bool ok, const QString &what) { out << (ok ? "  ok    " : "  FAIL  ") << what << "\n"; out.flush(); if (!ok) ++bad; };

    QElapsedTimer t;
    t.start();
    pdfrender::Reply r = c.call(QStringLiteral("open"), {{QLatin1String("epub"), bytes}}, 30000);
    const QCborMap opened = r.result.toMap();
    const QString status = opened.value(QLatin1String("status")).toString();
    const QCborMap meta = opened.value(QLatin1String("meta")).toMap();
    out << "open: " << status << " in " << t.elapsed() << " ms; title \"" << meta.value(QLatin1String("title")).toString() << "\", by "
        << meta.value(QLatin1String("authors")).toArray().toVariantList().value(0).toString() << ", id " << meta.value(QLatin1String("identifier")).toString()
        << ", chapters " << opened.value(QLatin1String("chapters")).toArray().size() << "\n";
    if (status != QLatin1String("ok")) {
        out << "  locked by: " << meta.value(QLatin1String("lockedBy")).toString() << "\n";
        return status == QLatin1String("drm") ? 10 : 11;
    }

    // Cover
    r = c.call(QStringLiteral("cover"), {{QLatin1String("w"), 240}, {QLatin1String("h"), 360}});
    const QImage cover = pdfrender::imageFrom(r.result.toMap().value(QLatin1String("image")), 240, 360, false);
    check(!cover.isNull() || !meta.value(QLatin1String("cover")).toBool(), QStringLiteral("cover %1×%2").arg(cover.width()).arg(cover.height()));
    if (!cover.isNull()) cover.save(dir + "/cover.png");

    auto layout = [&](double w, double h, double em, const QString &css) {
        QElapsedTimer lt;
        lt.start();
        const pdfrender::Reply l = c.call(QStringLiteral("layout"), {{QLatin1String("w"), w}, {QLatin1String("h"), h}, {QLatin1String("em"), em},
                                                                     {QLatin1String("css"), css}, {QLatin1String("bookCss"), true}}, 60000);
        const QCborMap m = l.result.toMap();
        out << "layout " << w << "×" << h << " at " << em << " pt: " << m.value(QLatin1String("total")).toInteger() << " pages, "
            << m.value(QLatin1String("toc")).toArray().size() << " contents entries, " << lt.elapsed() << " ms\n";
        if (m.contains(QLatin1String("missing"))) {
            const QCborMap x = m.value(QLatin1String("missing")).toMap();
            out << "  boxes (no font here): " << qRound(x.value(QLatin1String("share")).toDouble() * 100) << "% of the letters"
                << (x.value(QLatin1String("cjk")).toBool() ? ", Chinese, Japanese or Korean" : "")
                << (x.value(QLatin1String("other")).toBool() ? ", other scripts" : "") << "\n";
        }
        return m;
    };
    const QString serif = QStringLiteral("body { font-family: 'P052', serif !important; } p { line-height: 1.55 !important; }");
    const QCborMap l1 = layout(400, 600, 16, serif);
    check(l1.value(QLatin1String("total")).toInteger() > 0, QStringLiteral("laid out"));

    // A place: the 3rd page of chapter 7 (or the last chapter), its 10th word
    const int ch = qMin(6, int(l1.value(QLatin1String("chapters")).toArray().size()) - 1);
    r = c.call(QStringLiteral("words"), {{QLatin1String("chapter"), ch}, {QLatin1String("page"), 1}});
    const QCborArray words = r.result.toMap().value(QLatin1String("words")).toArray();
    check(words.size() > 10, QStringLiteral("words on a page: %1").arg(words.size()));
    const QCborArray w10 = words.at(10).toArray();
    const qint64 place = w10.at(4).toInteger();
    const QString word = w10.at(6).toString();
    out << "  the place: chapter " << ch << ", character " << place << " (\"" << word << "\")\n";

    auto draw = [&](int chapter, int page, const QString &name, double pw, double ph, quint32 bg) {
        const int w = int(pw * 2), h = int(ph * 2);
        QImage img;
        const pdfrender::Reply d = c.render({{QLatin1String("chapter"), chapter}, {QLatin1String("page"), page}, {QLatin1String("scale"), 2.0},
                                             {QLatin1String("x"), 0}, {QLatin1String("y"), 0}, {QLatin1String("w"), w}, {QLatin1String("h"), h},
                                             {QLatin1String("bg"), qint64(bg)}}, w, h, false, &img);
        check(d.ok && !img.isNull(), QStringLiteral("drew chapter %1 page %2 (%3)").arg(chapter).arg(page).arg(name));
        if (!img.isNull()) img.save(dir + "/" + name + ".png");
    };
    draw(ch, 1, QStringLiteral("page-paper"), 400, 600, 0xffffff);

    // A new layout: bigger type, another font, another shape. The place must land on the same word.
    const QCborMap l2 = layout(560, 700, 21, QStringLiteral("body { font-family: 'C059', serif !important; color: #d4d4d8 !important; }"));
    r = c.call(QStringLiteral("locate"), {{QLatin1String("chapter"), ch}, {QLatin1String("char"), place}});
    const int page2 = int(r.result.toMap().value(QLatin1String("page")).toInteger(-1));
    r = c.call(QStringLiteral("words"), {{QLatin1String("chapter"), ch}, {QLatin1String("page"), page2}});
    QString found;
    for (const QCborValue &v : r.result.toMap().value(QLatin1String("words")).toArray())
        if (v.toArray().at(4).toInteger() == place) found = v.toArray().at(6).toString();
    // (Chinese and Japanese have no spaces: a "word" there is the run of
    // text to the line's end, so the same place may start a shorter one)
    const bool same = found == word || (!found.isEmpty() && (word.startsWith(found) || found.startsWith(word)));
    check(same, QStringLiteral("the place after a new layout: page %1, \"%2\"").arg(page2).arg(found));
    draw(ch, page2, QStringLiteral("page-night"), 560, 700, 0x1c1c1e);

    // Search
    t.restart();
    r = c.call(QStringLiteral("search"), {{QLatin1String("text"), QStringLiteral("lighthouse")}, {QLatin1String("max"), 500}}, 60000);
    const QCborArray hits = r.result.toMap().value(QLatin1String("hits")).toArray();
    out << "search \"lighthouse\": " << hits.size() << " hits in " << t.elapsed() << " ms\n";
    if (!hits.isEmpty()) {
        const QCborMap h = hits.at(0).toMap();
        out << "  first: chapter " << h.value(QLatin1String("chapter")).toInteger() << " page " << h.value(QLatin1String("page")).toInteger() << ": …"
            << h.value(QLatin1String("before")).toString().right(30) << "[" << h.value(QLatin1String("match")).toString() << "]"
            << h.value(QLatin1String("after")).toString().left(30) << "…\n";
    }
    check(r.ok, QStringLiteral("searched"));

    // Links on the contents page, if any
    r = c.call(QStringLiteral("links"), {{QLatin1String("chapter"), 0}, {QLatin1String("page"), 0}});
    check(r.ok, QStringLiteral("links: %1").arg(r.result.toArray().size()));

    // Scrolling layout
    r = c.call(QStringLiteral("layout"), {{QLatin1String("w"), 600}, {QLatin1String("h"), 800}, {QLatin1String("em"), 17}, {QLatin1String("css"), serif},
                                          {QLatin1String("scroll"), true}}, 60000);
    const QCborArray heights = r.result.toMap().value(QLatin1String("heights")).toArray();
    check(r.ok && heights.size() > ch, QStringLiteral("scrolling: chapter %1 is %2 pt tall").arg(ch).arg(heights.at(ch).toDouble()));

    if (c.pid() > 0) {
        c.setTestOps(false);
        out << "reader pid " << c.pid() << "\n";
    }
    out << (bad ? QStringLiteral("%1 checks failed\n").arg(bad) : QStringLiteral("all good\n"));
    return bad ? 1 : 0;
}
