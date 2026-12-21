#include "selftest.h"

#include "client.h"
#include "doccore.h"
#include "folderdoc.h"
#include "pageprovider.h"
#include "pdfdocument.h"
#include "pdfops.h"
#include "scanimaging.h"
#include "scanner.h"
#include "scansession.h"

#include <QBuffer>
#include <QCborArray>
#include <QCborMap>
#include <QCoreApplication>
#include <QImageWriter>
#include <QProcess>
#include <QRandomGenerator>
#include <QtConcurrent>
#include <csignal>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QPdfWriter>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>

// `zirah-reader --selftest DIR`: headless checks of what Zirah Reader does to
// files (straightening, a folder as one document, and scanning's pages), with
// pictures of the results in DIR for a person to look at. Exit code 0 = all passed.
namespace
{
int g_failed = 0, g_passed = 0;
QTextStream out(stdout);

void check(bool ok, const QString &what)
{
    out << (ok ? "  ok    " : "  FAIL  ") << what << "\n";
    out.flush();
    (ok ? g_passed : g_failed)++;
}

// A page of real text: a heading and lines, optionally tilted by `degrees`
QByteArray textPdf(const QStringList &lines, double degrees = 0)
{
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    QPdfWriter w(&buf);
    w.setPageSize(QPageSize(QPageSize::A4));
    w.setResolution(72);
    QPainter p(&w);
    p.translate(297, 421);
    p.rotate(degrees);
    p.translate(-297, -421);
    QFont f("DejaVu Sans");
    f.setPixelSize(12);
    p.setFont(f);
    int y = 80;
    for (const QString &line : lines) { p.drawText(60, y, line); y += 18; }
    p.end();
    return bytes;
}

void writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    f.open(QIODevice::WriteOnly);
    f.write(bytes);
}

QCborValue at(const QCborValue &v, const char *key) { return v.toMap().value(QLatin1String(key)); }

// What a PDF holds, asked of a safe reader (Zirah Reader parses no PDF itself;
// the checks trust their own reader)
struct Inspect
{
    pdfrender::Client reader;
    QCborMap layout;
    explicit Inspect(const QByteArray &pdf)
    {
        if (!reader.ensure(pdf.size())) return;
        const pdfrender::Reply r = reader.call(QStringLiteral("open"), {{"pdf", pdf}});
        if (r.ok) layout = r.result.toMap();
    }
    bool ok() const { return at(layout, "status").toString() == "ok"; }
    int pages() const { return int(at(layout, "pages").toArray().size()); }
    QSizeF size(int page) const
    {
        const QCborArray p = at(layout, "pages").toArray().at(page).toArray();
        return QSizeF(p.at(0).toDouble(), p.at(1).toDouble());
    }
    QString text(int page) { return at(reader.call(QStringLiteral("text"), {{"page", page}}).result, "text").toString(); }
    QImage render(int page, double scale = 1)
    {
        const QSizeF s = size(page);
        const int w = qMax(1, int(s.width() * scale + 0.5)), h = qMax(1, int(s.height() * scale + 0.5));
        const pdfrender::Reply r = reader.call(QStringLiteral("render"), {{"page", page}, {"scale", scale}, {"x", 0}, {"y", 0}, {"w", w}, {"h", h}},
                                               pdfrender::kOpenTimeout, qint64(w) * h * 4 + 65536);
        return r.ok ? pdfrender::imageFrom(r.result, w, h, true) : QImage();
    }
    // The contents: [level, title]
    QList<QPair<int, QString>> outline() const
    {
        QList<QPair<int, QString>> out;
        for (const QCborValue &v : at(layout, "outline").toArray()) out << qMakePair(int(at(v, "level").toInteger()), at(v, "title").toString());
        return out;
    }
    // Where a page's links inside the document go
    QList<int> jumps(int page)
    {
        QList<int> out;
        for (const QCborValue &l : at(reader.call(QStringLiteral("links"), {{"page", page}}).result, "links").toArray())
            if (at(l, "kind").toString() == "page") out << int(at(l, "page").toInteger());
        return out;
    }
};

QString pageText(const QByteArray &pdf, int page) { return Inspect(pdf).text(page); }

void render(const QByteArray &pdf, int page, const QString &path) { Inspect(pdf).render(page).save(path); }

void testStraighten(const QString &dir)
{
    out << "Straighten\n";
    const QStringList lines{"Tenancy agreement", "Sam Lee pays a deposit of two months' rent before moving in.",
                            "The deposit is kept in a protected scheme and paid back", "within ten days of the tenancy ending."};
    const QByteArray tilted = textPdf(lines, -4);
    writeFile(dir + "/straighten-before.pdf", tilted);
    render(tilted, 0, dir + "/straighten-before.png");

    const pdfops::Result r = pdfops::straighten(tilted, {}, 0, -4, false);   // it leans 4° anticlockwise
    check(r.ok(), "straighten a page: " + (r.ok() ? QString("done") : r.error));
    if (!r.ok()) return;
    render(r.bytes, 0, dir + "/straighten-after.png");
    check(pdfops::pageCount(r.bytes, {}, nullptr) == 1, "still one page");
    check(pageText(r.bytes, 0).contains("deposit"), "text stays text (it can still be found and copied)");

    const pdfops::Result filled = pdfops::straighten(tilted, {}, 0, -4, true);
    check(filled.ok(), "straighten with the corners hidden");
    render(filled.bytes, 0, dir + "/straighten-filled.png");
    check(qAbs(pdfops::coverScale(QSizeF(595, 842), 4) - 1.0864) < 0.01, "cover scale for A4 at 4° is about 1.086");
    check(qAbs(pdfops::coverScale(QSizeF(595, 842), 0) - 1.0) < 1e-9, "no enlarging at 0°");

    // Through the document: a note moves with the content, and one undo brings the page back
    const QString path = dir + "/straighten-doc.pdf";
    writeFile(path, tilted);
    PdfDocument doc;
    check(doc.load(path), "the document opens");
    const QString textBefore = doc.pageText(0);
    const QString id = doc.addAnnotation(0, {{"type", "note"}, {"x", 0.7}, {"y", 0.2}, {"w", 0.04}, {"h", 0.03}, {"color", "#F59E0B"}});
    const QVariantMap before = doc.annotation(id);
    const QVariantMap res = doc.straightenPage(0, -4, false);
    check(res.value("ok").toBool(), "straightenPage through the document");
    bool moved = false;
    for (const QVariant &v : doc.annotations(0)) {
        const QVariantMap a = v.toMap();
        if (a.value("type").toString() != "note") continue;
        moved = qAbs(a.value("x").toDouble() - before.value("x").toDouble()) > 0.001 || qAbs(a.value("y").toDouble() - before.value("y").toDouble()) > 0.001;
    }
    check(moved, "the note moved with the content");
    check(doc.canUndo() && doc.undoLabel() == "Straighten Page", "one undo step, called Straighten Page");
    doc.undo();
    check(doc.pageCount() == 1 && doc.pageText(0) == textBefore && doc.undoLabel() != "Straighten Page", "undo brings the page back as it was");
}

void testFolder(const QString &dir)
{
    out << "A folder as one document\n";
    const QString f = dir + "/Project notes";
    QDir(f).removeRecursively();
    writeFile(f + "/01-intro.md", "# Introduction\n\nWhy a garden room. The plan is in [the plan](03-plan.pdf), the design in [Design](02-design.md).\n");
    writeFile(f + "/02-design.md", "# Design\n\nThe garden room keeps the old brick wall.\n\n## Light and heat\n\nLow winter sun.\n\n## Materials\n\nBrick and glass.\n");
    writeFile(f + "/03-plan.pdf", textPdf({"Ground plan", "Scale 1:50"}));
    writeFile(f + "/10-later.md", "# Later\n\nWhat comes after.\n");
    writeFile(f + "/9-budget.md", "# Budget\n\n## Builders' quotes\n\nThree quotes.\n");
    writeFile(f + "/.hidden.md", "# Hidden\n");
    writeFile(f + "/photo.png", QByteArray());
    writeFile(f + "/sub/inside.md", "# Inside a subfolder\n");

    const QStringList names = folderdoc::files(f);
    check(names == QStringList({"01-intro.md", "02-design.md", "03-plan.pdf", "9-budget.md", "10-later.md"}),
          "its Markdown and PDF files, numbers in order, no hidden files, pictures or subfolders: " + names.join(", "));
    check(folderdoc::isFolderDocument(f) && !folderdoc::isFolderDocument(f + "/sub/../sub/nothing"), "a folder of them opens as a document");

    const folderdoc::Built b = folderdoc::build(f);
    check(b.error.isEmpty() && !b.pdf.isEmpty(), "built: " + (b.error.isEmpty() ? QString("%1 files").arg(b.used.size()) : b.error));
    if (b.pdf.isEmpty()) return;
    writeFile(dir + "/folder.pdf", b.pdf);
    render(b.pdf, 0, dir + "/folder-page1.png");

    Inspect d(b.pdf);
    check(d.ok() && d.pages() >= 5, QString("one document of %1 pages").arg(d.pages()));
    if (!d.ok()) return;
    QStringList titles, kids;
    int top = -1;
    for (const auto &[level, title] : d.outline()) {
        if (level == 0) { titles << title; ++top; }
        else if (level == 1 && top == 1) kids << title;
    }
    check(titles == QStringList({"Introduction", "Design", "03-plan.pdf", "Budget", "Later"}), "a contents entry per file, in order: " + titles.join(", "));
    check(kids == QStringList({"Light and heat", "Materials"}), "the Markdown's headings under its entry: " + kids.join(", "));
    check(pageText(b.pdf, 0).contains("01-intro.md"), "the file's name is shown at the top of its first page");

    // The link to 03-plan.pdf jumps to its first page inside the document
    QList<int> jumps = d.jumps(0);
    int planPage = -1, designPage = -1;
    for (int i = 0; i < d.pages(); ++i) {
        const QString text = d.text(i);
        if (planPage < 0 && text.contains("Ground plan")) planPage = i;
        if (designPage < 0 && text.contains("old brick wall")) designPage = i;
    }
    std::sort(jumps.begin(), jumps.end());
    check(planPage >= 0 && designPage >= 0 && jumps == QList<int>({designPage, planPage}),
          QString("links from one file to others jump inside: to pages %1; Design is on %2, the plan on %3")
              .arg([&] { QStringList s; for (int j : jumps) s << QString::number(j + 1); return s.join(", "); }()).arg(designPage + 1).arg(planPage + 1));

    // Noticing changes
    const QList<folderdoc::Entry> snap = folderdoc::snapshot(f);
    QThread::msleep(1100);
    writeFile(f + "/9-budget.md", "# Budget\n\nFour quotes now.\n");
    writeFile(f + "/11-risks.md", "# Risks\n");
    const QString news = folderdoc::describeChanges(snap, folderdoc::snapshot(f), "Project notes");
    check(news == "“9-budget.md” was saved and “11-risks.md” was added in Project notes.", "it says what changed: " + news);
    check(folderdoc::describeChanges(snap, snap, "Project notes").isEmpty(), "nothing changed, nothing said");

    // Through the document
    PdfDocument doc;
    check(doc.loadFolder(f) && doc.untitled() && doc.name().startsWith("Project notes"), "opens as an untitled document named after the folder: " + doc.name());
    check(doc.folderFiles().size() == 6, QString("%1 files in it").arg(doc.folderFiles().size()));
}
}

// A page as a scanner would give it: white paper with printed text, at `dpi`
QImage scannedPage(const QStringList &lines, int dpi, double degrees = 0)
{
    const QSize a5(qRound(148 / 25.4 * dpi), qRound(210 / 25.4 * dpi));
    QImage img(a5, QImage::Format_RGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.translate(img.width() / 2.0, img.height() / 2.0);
    p.rotate(degrees);
    p.translate(-img.width() / 2.0, -img.height() / 2.0);
    QFont f("DejaVu Serif");
    f.setPixelSize(qRound(dpi * 12 / 72.0));   // 12 point
    p.setFont(f);
    p.setPen(QColor("#1E293B"));
    int y = dpi;
    for (const QString &line : lines) { p.drawText(QPointF(dpi * 0.6, y), line); y += qRound(dpi * 18 / 72.0); }
    p.end();
    img.setDotsPerMeterX(qRound(dpi / 0.0254));
    img.setDotsPerMeterY(qRound(dpi / 0.0254));
    return img;
}

void testScanPages(const QString &dir)
{
    out << "Scanned pages into a PDF\n";
    ScanSession *session = ScanSession::create(nullptr, nullptr);
    session->clear();
    session->addPicture(scannedPage({"Tenancy agreement", "Sam Lee pays a deposit before moving in.", "Rent is paid on the first day of each month."}, 300), 300, "glass");
    session->addPicture(scannedPage({"Repairs", "Alex keeps the roof and the heating in good repair."}, 300), 300, "feeder");
    session->addPicture(scannedPage({"Page three", "This page is moved to the front."}, 200), 200, "glass");
    check(session->count() == 3, "three pages in the scan");
    session->move(2, 0);
    check(session->data(session->index(0), ScanSession::SourceRole).toString() == "glass" && session->pictureDpis().first() == 200, "a page moved to the front");
    session->turn(1, 90);
    check(session->data(session->index(1), ScanSession::WidthRole).toInt() > session->data(session->index(1), ScanSession::HeightRole).toInt(), "a page turned a quarter");
    session->turn(1, -90);
    session->addPicture(scannedPage({"Delete me"}, 150), 150, "feeder");
    session->remove(3);
    check(session->count() == 3, "a page deleted");

    session->setSearchable(true);
    QEventLoop loop;
    QString madePath, madeError;
    QObject::connect(session, &ScanSession::made, &loop, [&](const QString &path, const QString &error) { madePath = path; madeError = error; loop.quit(); });
    QElapsedTimer clock;
    clock.start();
    session->make();
    QTimer::singleShot(240000, &loop, &QEventLoop::quit);
    loop.exec();
    check(!madePath.isEmpty(), "the PDF is made" + (madeError.isEmpty() ? QString() : ": " + madeError) + QString(" (%1 s, with the text read)").arg(clock.elapsed() / 1000.0, 0, 'f', 1));
    if (madePath.isEmpty()) return;
    QFile f(madePath);
    f.open(QIODevice::ReadOnly);
    const QByteArray pdf = f.readAll();
    writeFile(dir + "/scan.pdf", pdf);
    render(pdf, 1, dir + "/scan-page2.png");
    Inspect d(pdf);
    check(d.ok() && d.pages() == 3, QString("%1 pages").arg(d.pages()));
    if (!d.ok()) return;
    const QSizeF size = d.size(1);
    check(qAbs(size.width() - 419.5) < 2 && qAbs(size.height() - 595.3) < 2, QString("each page its real size: A5 is 420 × 595 pt, this is %1 × %2").arg(size.width(), 0, 'f', 1).arg(size.height(), 0, 'f', 1));
    if (session->canRead()) {
        const QString text = pageText(pdf, 1);
        check(text.contains("deposit") && text.contains("Tenancy"), "the scanned words can be found and copied: " + text.simplified().left(60));
    } else {
        out << "  --    Tesseract's English isn't here: searchable text not checked\n";
    }
    // A PDF scanned elsewhere (pictures, no text) made searchable
    {
        const QString pic = dir + "/elsewhere.png";
        scannedPage({"Meter readings", "Electricity and water on moving day."}, 300).save(pic);
        QString err;
        const QByteArray plain = pdfops::fromScans({pdfops::ScanPicture{pic, 300}}, &err);
        const QString path = dir + "/elsewhere.pdf";
        writeFile(path, plain);
        PdfDocument doc;
        doc.load(path);
        check(doc.pagesWithoutText() == 1, "a scanned PDF from elsewhere has a page without text");
        if (session->canRead()) {
            QEventLoop wait;
            QString readError = "(not done)";
            QObject::connect(&doc, &PdfDocument::readDone, &wait, [&](const QString &e) { readError = e; wait.quit(); });
            doc.makeSearchable();
            QTimer::singleShot(120000, &wait, &QEventLoop::quit);
            wait.exec();
            check(readError.isEmpty() && doc.pageText(0).contains("Electricity"), "Make Text Searchable: its words can be found now: " + (readError.isEmpty() ? doc.pageText(0).simplified().left(50) : readError));
            check(doc.undoLabel() == "Make Text Searchable", "one undo step");
        }
    }
    const QString saved = dir + "/Scan saved.pdf";
    check(session->saveCopy(madePath, saved).isEmpty() && QFileInfo(saved).size() == pdf.size(), "saved as a new PDF");
}

void testFinding(const QString &dir)
{
    out << "Finding and straightening pages\n";
    // The Straighten sheet's Auto: the angle measured from the page's lines
    {
        const QString path = dir + "/measure.pdf";
        writeFile(path, textPdf({"Tenancy agreement", "Sam Lee pays a deposit of two months' rent before moving in.",
                                 "The deposit is kept in a protected scheme and paid back", "within ten days of the tenancy ending.",
                                 "Rent is paid on the first day of each month by bank transfer.", "Alex sends a receipt for each payment."}, -4));
        PdfDocument doc;
        doc.load(path);
        const QVariant m = doc.measuredAngle(0);
        check(m.isValid() && qAbs(m.toDouble() + 4) < 0.3, QString("Auto measures the lines: %1° to straighten a page leaning 4°").arg(m.isValid() ? QString::number(m.toDouble(), 'f', 1) : QString("none")));
    }
    // A page from the feeder, a few degrees off: straightened as it comes in
    {
        const QImage tilted = scannedPage({"Inventory", "Two chairs, one table, a lamp.", "Kitchen: oven, fridge, kettle.", "Bedroom: bed, wardrobe."}, 200, 3);
        int blanks = 0;
        const QList<QImage> pages = Scanner::finish(tilted, {{"colours", "colour"}, {"skipBlank", true}}, QImage(), 75, 200, &blanks);
        const std::optional<double> left = pages.isEmpty() ? std::nullopt : ScanImaging::deskewDegrees(pages.first());
        check(pages.size() == 1 && left && qAbs(*left) < 0.35, QString("a page from the feeder is straightened: %1° left").arg(left ? QString::number(*left, 'f', 2) : QString("?")));
        QImage blank(tilted.size(), QImage::Format_RGB32);
        blank.fill(QColor(250, 250, 248));
        const QList<QImage> none = Scanner::finish(blank, {{"colours", "colour"}, {"skipBlank", true}}, QImage(), 75, 200, &blanks);
        check(none.isEmpty() && blanks == 1, "a blank back is left out");
    }
    // Two photos on the glass become two pages
    {
        const int pw = 425, ph = 585, scale = 3;
        QImage preview(pw, ph, QImage::Format_RGB32), full(pw * scale, ph * scale, QImage::Format_RGB32);
        for (QImage *img : {&preview, &full}) {
            const double k = double(img->width()) / pw;
            img->fill(QColor(236, 236, 232));   // the lid's white
            QPainter p(img);
            p.setRenderHint(QPainter::Antialiasing);
            auto photo = [&](QPointF c, QSizeF sz, double deg, QColor sky) {
                p.save();
                p.translate(c * k);
                p.rotate(deg);
                const QRectF r(-sz.width() * k / 2, -sz.height() * k / 2, sz.width() * k, sz.height() * k);
                p.fillRect(r, sky);
                p.fillRect(QRectF(r.left(), r.center().y(), r.width(), r.height() / 2), QColor("#15803D"));
                p.restore();
            };
            photo(QPointF(120, 110), QSizeF(150, 100), -5, QColor("#38BDF8"));
            photo(QPointF(300, 330), QSizeF(140, 95), 4, QColor("#F97316"));
            p.end();
        }
        const QList<QImage> items = Scanner::finish(full, {{"colours", "colour"}, {"whole", true}, {"separate", true}}, preview, 75, 225, nullptr);
        bool sized = items.size() == 2;
        for (const QImage &i : items) sized = sized && qAbs(i.width() - 150 * scale) < 30 + 150 * scale * 0.1 && i.height() > 80 * scale;
        check(items.size() == 2, QString("two photos on the glass become %1 pages").arg(items.size()));
        if (!items.isEmpty()) items.first().save(dir + "/item-1.png");
        check(sized, "each one cut out about its own size");
    }
    // A page in a phone photo, on a desk, in perspective
    {
        QImage photo(1600, 1200, QImage::Format_RGB32);
        photo.fill(QColor("#8A6239"));
        QPainter p(&photo);
        p.setRenderHint(QPainter::Antialiasing);
        const QPolygonF page({QPointF(420, 160), QPointF(1180, 120), QPointF(1260, 1080), QPointF(330, 1110)});
        p.setBrush(QColor("#F3EFE7"));
        p.setPen(Qt::NoPen);
        p.drawPolygon(page);
        p.end();
        QPolygonF corners;
        int dpi = 0;
        bool found = false;
        const QImage flat = ScanSession::pageFromPhoto(photo, &corners, "colour", &dpi, &found);
        const double ratio = flat.isNull() ? 0 : double(flat.height()) / flat.width();
        check(found && corners.size() == 4, "the page's corners are found in a phone photo");
        check(qAbs(ratio - 1.4142) < 0.06, QString("lifted out square-on, in A4's proportions (%1)").arg(ratio, 0, 'f', 3));
        if (!flat.isNull()) flat.save(dir + "/phone-flat.png");
    }
}


// ---- the safe reader -------------------------------------------------------------------

// A PDF from its objects (object 1 the catalog), with a correct cross-reference table
QByteArray pdfOf(const QList<QByteArray> &objects)
{
    QByteArray pdf = "%PDF-1.7\n";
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

QByteArray streamOf(const QByteArray &dict, const QByteArray &data)
{
    return "<< " + dict + " /Length " + QByteArray::number(data.size()) + " >>\nstream\n" + data + "\nendstream";
}

// Zlib's format (qCompress puts the length in front)
QByteArray flate(const QByteArray &data) { return qCompress(data, 9).mid(4); }

// n zero bytes in zlib's format without holding them: one fixed-Huffman block,
// a literal 0 then copies of 258 bytes from one back (13 bits each)
QByteArray zeros(qint64 n)
{
    QByteArray out("\x78\x01", 2);
    quint32 acc = 0;
    int bits = 0;
    auto put = [&](quint32 value, int count) {   // LSB first
        acc |= value << bits;
        bits += count;
        while (bits >= 8) { out += char(acc & 0xff); acc >>= 8; bits -= 8; }
    };
    auto code = [&](quint32 c, int count) {   // Huffman codes go most significant bit first
        quint32 r = 0;
        for (int i = 0; i < count; ++i) r |= ((c >> i) & 1) << (count - 1 - i);
        put(r, count);
    };
    put(1, 1);                 // the last block
    put(1, 2);                 // fixed Huffman codes
    code(0x30, 8);             // literal 0
    qint64 left = n - 1;
    for (; left >= 258; left -= 258) {
        code(0xC5, 8);         // length 258 (code 285)
        code(0, 5);            // distance 1
    }
    for (; left > 0; --left) code(0x30, 8);
    code(0, 7);                // end of block
    if (bits) out += char(acc & 0xff);
    const quint32 adler = (quint32(n % 65521) << 16) | 1u;
    for (int s = 24; s >= 0; s -= 8) out += char((adler >> s) & 0xff);
    return out;
}

// One page: its box, resources, content (compressed) and any more objects (numbered from 5)
QByteArray onePage(const QByteArray &mediaBox, const QByteArray &resources, const QByteArray &content, const QList<QByteArray> &more = {},
                   const QByteArray &pageExtra = {})
{
    QList<QByteArray> objects{"<< /Type /Catalog /Pages 2 0 R >>", "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
                              "<< /Type /Page /Parent 2 0 R /MediaBox " + mediaBox + " /Resources " + resources + " /Contents 4 0 R" + pageExtra + " >>",
                              streamOf("/Filter /FlateDecode", flate(content))};
    return pdfOf(objects + more);
}

qint64 selfKB(const char *key)
{
    QFile f("/proc/self/status");
    f.open(QIODevice::ReadOnly);
    for (const QByteArray &line : f.readAll().split('\n'))
        if (line.startsWith(QByteArray(key) + ':')) return line.mid(qstrlen(key) + 1).trimmed().split(' ').first().toLongLong();
    return -1;
}

bool settle(PdfDocument &doc, const QString &status, int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms && doc.status() != status) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return doc.status() == status;
}

// What happens to a hostile PDF: in a document (the window's way), and in a reader with the test requests (its memory)
void bomb(const QString &dir, const QString &what, const QString &file, const QByteArray &pdf)
{
    writeFile(dir + "/" + file, pdf);
    const qint64 before = selfKB("VmHWM");
    QElapsedTimer t;
    t.start();
    PdfDocument doc;
    const bool opened = doc.load(dir + "/" + file);
    QString drawn = "not drawn";
    if (opened) {
        std::shared_ptr<DocCore> core = cores::get(doc.docId());
        const QSizeF pt = doc.pageSize(0);
        // A thumbnail's scale, as the window asks, and refused here when the page is absurdly big
        const double scale = 0.2;
        const int w = qMax(1, int(pt.width() * scale + 0.5)), h = qMax(1, int(pt.height() * scale + 0.5));
        if (qint64(w) * h > pdfrender::kMaxPixels || w > pdfrender::kMaxSide || h > pdfrender::kMaxSide) {
            drawn = QString("whole page (%1 × %2 px) not asked for").arg(w).arg(h);
        } else {
            const pdfrender::Reply r = core->reader.call("render", {{"page", 0}, {"scale", scale}, {"x", 0}, {"y", 0}, {"w", w}, {"h", h}},
                                                         pdfrender::kOpenTimeout, qint64(w) * h * 4 + 65536);
            drawn = r.ok ? (pdfrender::imageFrom(r.result, w, h, true).isNull() ? "a bad picture" : "drawn") : (r.died ? "reader stopped (" + r.error + ")" : r.error);
        }
        // And a tile at 100%, as zooming in asks
        const pdfrender::Reply tile = core->reader.call("render", {{"page", 0}, {"scale", 1.0}, {"x", 0}, {"y", 0}, {"w", 512}, {"h", 512}},
                                                        pdfrender::kOpenTimeout, 512 * 512 * 4 + 65536);
        drawn += QString(", a tile %1").arg(tile.ok ? "drawn" : (tile.died ? "stopped the reader (" + tile.error + ")" : tile.error));
        settle(doc, "error", 300);
    }
    const qint64 ms = t.elapsed();
    // The reader's own memory, with the same requests
    pdfrender::Client reader;
    reader.setTestOps(true);
    reader.ensure(pdf.size());
    const qint64 limit = pdfrender::dataLimitMB(pdf.size());
    QString memory;
    const pdfrender::Reply o = reader.call("open", {{"pdf", pdf}});
    if (o.ok && at(o.result, "status").toString() == "ok") {
        const QCborArray p = at(o.result, "pages").toArray().at(0).toArray();
        const double sw = p.at(0).toDouble() * 0.2, sh = p.at(1).toDouble() * 0.2;
        const int w = int(qBound(1.0, sw + 0.5, double(pdfrender::kMaxSide))), h = int(qBound(1.0, sh + 0.5, double(pdfrender::kMaxSide)));
        if (qint64(w) * h <= pdfrender::kMaxPixels)
            reader.call("render", {{"page", 0}, {"scale", 0.2}, {"x", 0}, {"y", 0}, {"w", w}, {"h", h}}, pdfrender::kOpenTimeout, qint64(w) * h * 4 + 65536);
    }
    const pdfrender::Reply st = reader.call("stats");
    memory = st.ok ? QString("reader peak %1 resident, %2 data (limit %3 MB)").arg(at(st.result, "VmHWM").toString(), at(st.result, "VmData").toString()).arg(limit)
                   : QString("reader stopped (%1), limit %2 MB").arg(st.error).arg(limit);
    const qint64 grew = (selfKB("VmHWM") - before) / 1024;
    const bool fine = ms < pdfrender::kOpenTimeout * 2 + 5000 && grew < 400 && (doc.status() == "ok" || doc.status() == "error");
    check(fine, QString("%1: %2 in %3 ms; document %4%5; %6; Zirah Reader grew %7 MB")
                    .arg(what, opened ? "opened" : "not opened").arg(ms).arg(doc.status(), opened ? ", " + drawn : QString(), memory).arg(grew));
}

void testSafeReader(const QString &dir)
{
    out << "The safe reader\n";
    // Zirah Reader itself: no Poppler, no qpdf
    {
        QFile maps("/proc/self/maps");
        maps.open(QIODevice::ReadOnly);
        const QByteArray m = maps.readAll();
        check(!m.contains("libpoppler") && !m.contains("libqpdf"), "Zirah Reader has neither Poppler nor qpdf loaded");
    }
    // Its seal, tried from inside
    {
        QProcess p;
        p.start(pdfrender::Client::program(), {"--check-sandbox"});
        p.waitForFinished(60000);
        const QString said = QString::fromUtf8(p.readAllStandardOutput());
        for (const QString &line : said.split('\n', Qt::SkipEmptyParts)) out << "        " << line << "\n";
        check(p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0 && said.contains("all refused"),
              "zirah-pdf-render --check-sandbox: everything refused, and it still draws text" + QString::fromUtf8(p.readAllStandardError()).trimmed().prepend(' '));
    }
    // Not PDFs
    {
        QByteArray garbage(64 * 1024, 0);
        for (char &c : garbage) c = char(QRandomGenerator::global()->bounded(256));
        writeFile(dir + "/garbage.pdf", garbage);
        PdfDocument doc;
        const bool opened = doc.load(dir + "/garbage.pdf");
        check(!opened && doc.status() == "error" && doc.error().contains("isn't a PDF") && cores::get(doc.docId())->reader.alive(),
              "64 KB of random bytes: a clean error (" + doc.error() + "), and the reader still answers");
        const QByteArray whole = textPdf({"Tenancy agreement", "Sam Lee pays a deposit."});
        writeFile(dir + "/truncated.pdf", whole.left(whole.size() / 2));
        PdfDocument cut;
        cut.load(dir + "/truncated.pdf");
        settle(cut, "error", 200);
        check(cut.status() == "ok" || (cut.status() == "error" && !cut.error().isEmpty()),
              "half a PDF: " + (cut.status() == "ok" ? QString("Poppler mended it (%1 pages)").arg(cut.pageCount()) : "a clean error (" + cut.error() + ")"));
        writeFile(dir + "/empty.pdf", QByteArray());
        PdfDocument empty;
        check(!empty.load(dir + "/empty.pdf") && empty.status() == "error", "an empty file: a clean error (" + empty.error() + ")");
    }
    // A reader killed while it draws: the document says so; Zirah Reader goes on, and can open again
    {
        QByteArray strokes = "0.2 w\n";
        QRandomGenerator rng(7);
        for (int i = 0; i < 400000; ++i)
            strokes += QByteArray::number(rng.bounded(612)) + " " + QByteArray::number(rng.bounded(792)) + " m " + QByteArray::number(rng.bounded(612))
                     + " " + QByteArray::number(rng.bounded(792)) + " l S\n";
        writeFile(dir + "/heavy.pdf", onePage("[0 0 612 792]", "<< >>", strokes));
        PdfDocument doc;
        check(doc.load(dir + "/heavy.pdf"), "a heavy page (400 000 strokes) opens");
        std::shared_ptr<DocCore> core = cores::get(doc.docId());
        QElapsedTimer t;
        t.start();
        QFuture<pdfrender::Reply> drawing = QtConcurrent::run([core] {
            return core->reader.call("render", {{"page", 0}, {"scale", 4.0}, {"x", 0}, {"y", 0}, {"w", 2448}, {"h", 2600}},
                                     pdfrender::kOpenTimeout, 2448 * 2600 * 4 + 65536);
        });
        QThread::msleep(250);
        const bool stillDrawing = !drawing.isFinished();
        ::kill(pid_t(core->reader.pid()), SIGKILL);
        const pdfrender::Reply r = drawing.result();
        const qint64 ms = t.elapsed();
        const bool said = settle(doc, "error", 2000);
        check(stillDrawing && r.died && said && doc.error() == pdfrender::Client::diedMessage() && ms < 2000,
              QString("killed while drawing: the render ends at once (%1 ms), the document shows “%2”").arg(ms).arg(doc.error()));
        check(doc.load(dir + "/straighten-doc.pdf") && doc.status() == "ok" && doc.pageText(0).contains("deposit"),
              "the same document opens a PDF again (a new reader)");
    }
    // Time limits: the client's, and the reader's own alarm (for when it can't be killed)
    {
        pdfrender::Client reader;
        reader.setTestOps(true);
        reader.ensure();
        const qint64 pid = reader.pid();
        QElapsedTimer t;
        t.start();
        const pdfrender::Reply r = reader.call("sleep", {{"ms", 10000}}, 700);
        const qint64 ms = t.elapsed();
        QThread::msleep(300);
        check(r.died && r.error == "timeout" && ms >= 650 && ms < 1500 && ::kill(pid_t(pid), 0) != 0,
              QString("a request past its time (0.7 s): the reader is killed after %1 ms and gone").arg(ms));
        reader.ensure();
        t.restart();
        const pdfrender::Reply alarm = reader.call("sleep", {{"ms", 20000}, {"limit", 1}}, 10000);
        check(alarm.died && alarm.error == "died" && t.elapsed() < 3000,
              QString("its own alarm ends a reader that runs past its limit (1 s): after %1 ms").arg(t.elapsed()));
    }
    // Its memory limit
    {
        pdfrender::Client reader;
        reader.setTestOps(true);
        reader.ensure();
        const qint64 limit = pdfrender::dataLimitMB(0) * 5 / 4;
        const pdfrender::Reply big = reader.call("alloc", {{"mb", limit + 256}});
        const pdfrender::Reply small = reader.call("alloc", {{"mb", 64}});
        check((big.error == "memory" || big.died) && (big.died || small.ok),
              QString("%1 MB, past its limit of %2 MB: %3; 64 MB still works: %4").arg(limit + 256).arg(limit)
                  .arg(big.died ? "the reader stopped" : "refused (" + big.error + ")").arg(small.ok ? "yes" : "—"));
    }
    // The rest of what a document asks its reader: a form, combining, extracting, a password
    {
        const QByteArray form = pdfOf({"<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [4 0 R 5 0 R] /DA (/Helv 12 Tf 0 g) "
                                       "/DR << /Font << /Helv << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> >> >> >> >>",
                                       "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
                                       "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Annots [4 0 R 5 0 R] >>",
                                       "<< /Type /Annot /Subtype /Widget /FT /Tx /T (tenant) /Rect [72 700 300 720] /P 3 0 R /DA (/Helv 12 Tf 0 g) /F 4 >>",
                                       "<< /Type /Annot /Subtype /Widget /FT /Btn /T (pets) /Rect [72 660 88 676] /P 3 0 R /F 4 "
                                       "/AS /Off /AP << /N << /Yes << >> /Off << >> >> >> >>"});
        writeFile(dir + "/form.pdf", form);
        PdfDocument doc;
        check(doc.load(dir + "/form.pdf") && doc.hasForms(), "a form opens, and has fields");
        const QVariantList fields = doc.formFields(0);
        int text = -1, box = -1;
        for (const QVariant &v : fields) {
            const QVariantMap f = v.toMap();
            if (f.value("kind") == "text") text = f.value("id").toInt();
            if (f.value("kind") == "check") box = f.value("id").toInt();
        }
        check(text >= 0 && box >= 0, QString("its fields: %1").arg(fields.size()));
        doc.setFieldText(0, text, "Sam Lee");
        doc.setFieldChecked(0, box, true);
        bool filled = false, ticked = false;
        for (const QVariant &v : doc.formFields(0)) {
            const QVariantMap f = v.toMap();
            if (f.value("id").toInt() == text) filled = f.value("value") == "Sam Lee";
            if (f.value("id").toInt() == box) ticked = f.value("checked").toBool();
        }
        check(filled && ticked && doc.undoLabel() == "Fill In Field", "filled in through the reader, one undo step each");
        doc.undo();
        bool unticked = false;
        for (const QVariant &v : doc.formFields(0))
            if (v.toMap().value("id").toInt() == box) unticked = !v.toMap().value("checked").toBool();
        check(unticked, "undo unticks the box");
        const QVariantMap saved = doc.save(dir + "/form-filled.pdf");
        check(saved.value("ok").toBool() && PdfDocument::describeFile(dir + "/form-filled.pdf").contains("tenant=Sam Lee"),
              "saved: " + PdfDocument::describeFile(dir + "/form-filled.pdf").section('\n', 4, 4).simplified());

        PdfDocument both;
        check(both.loadCombination({dir + "/form-filled.pdf", dir + "/straighten-doc.pdf"}, dir + "/both.pdf") && both.pageCount() == 2,
              QString("two PDFs combined into one of %1 pages").arg(both.pageCount()) + (both.error().isEmpty() ? QString() : ": " + both.error()));
        check(both.extractPages({1}, dir + "/one.pdf").value("ok").toBool() && PdfDocument::describeFile(dir + "/one.pdf").startsWith("pages: 1"),
              "a page extracted to a new PDF");
        const QVariantMap shared = both.saveShareable(dir + "/locked.pdf", {{"flatten", true}, {"strip", true}, {"password", "zirah"}});
        check(shared.value("ok").toBool() && PdfDocument::describeFile(dir + "/locked.pdf").startsWith("encrypted: yes (locked"),
              "Finalize for sharing with a password: " + PdfDocument::describeFile(dir + "/locked.pdf").trimmed());
        PdfDocument locked;
        locked.load(dir + "/locked.pdf");
        check(locked.status() == "password" && !locked.unlock("wrong") && locked.unlock("zirah") && locked.status() == "ok" && locked.pageCount() == 2
                  && locked.rotatePages({0}, 90).value("ok").toBool(),
              "it asks for the password, refuses a wrong one, opens with the right one, and its pages can be turned");
    }
    // Bombs
    bomb(dir, "an enormous page (14 400 000 pt square)", "bomb-page.pdf",
         onePage("[0 0 14400000 14400000]", "<< >>", "0 0 1 rg 0 0 14400000 14400000 re f\n"));
    {
        // A JPEG that says it's 65 000 × 65 000 (progressive: decoding wants it all in memory)
        QImage small(64, 64, QImage::Format_RGB32);
        small.fill(QColor("#2563EB"));
        QByteArray jpeg;
        QBuffer b(&jpeg);
        b.open(QIODevice::WriteOnly);
        QImageWriter w(&b, "jpeg");
        w.setProgressiveScanWrite(true);
        w.write(small);
        const qsizetype sof = jpeg.indexOf("\xFF\xC2");
        if (sof >= 0) {
            jpeg[sof + 5] = char(0xFD); jpeg[sof + 6] = char(0xE8);   // height 65000
            jpeg[sof + 7] = char(0xFD); jpeg[sof + 8] = char(0xE8);   // width 65000
        }
        bomb(dir, "a huge picture (a 65 000 × 65 000 progressive JPEG)", "bomb-image.pdf",
             onePage("[0 0 612 792]", "<< /XObject << /Im0 5 0 R >> >>", "q 600 0 0 780 6 6 cm /Im0 Do Q\n",
                     {"<< /Type /XObject /Subtype /Image /Width 65000 /Height 65000 /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /DCTDecode /Length "
                      + QByteArray::number(jpeg.size()) + " >>\nstream\n" + jpeg + "\nendstream"}));
    }
    {
        // 30 000 × 30 000 of grey, Flate over Flate: 900 MB unpacked from a few KB
        bomb(dir, "a picture that unpacks to 900 MB (30 000 × 30 000, Flate twice)", "bomb-flate.pdf",
             onePage("[0 0 612 792]", "<< /XObject << /Im0 5 0 R >> >>", "q 600 0 0 780 6 6 cm /Im0 Do Q\n",
                     {streamOf("/Type /XObject /Subtype /Image /Width 30000 /Height 30000 /ColorSpace /DeviceGray /BitsPerComponent 8 "
                               "/Filter [/FlateDecode /FlateDecode]", flate(zeros(qint64(30000) * 30000)))}));
    }
    {
        const int depth = 200000;
        const QByteArray nest = QByteArray(depth, '[') + QByteArray(depth, ']');
        bomb(dir, "objects nested 200 000 deep", "bomb-nested.pdf",
             onePage("[0 0 612 792]", "<< >>", "BT /F1 12 Tf 72 700 Td (Nested) Tj ET\n", {nest}, " /Nest 5 0 R /Deep " + nest));
        QString why;
        const int pages = pdfops::pageCount(onePage("[0 0 612 792]", "<< >>", "", {nest}, " /Deep " + nest), {}, &why);
        check(pages >= 0 || !why.isEmpty(), "qpdf on the same: a clean answer (" + (pages >= 0 ? QString("%1 pages: it gave up on the page").arg(pages) : why) + ")");
    }
    // Drawing a 20-page document through the reader, as the window does (whole pages at 150%)
    {
        QByteArray bytes;
        QBuffer buf(&bytes);
        buf.open(QIODevice::WriteOnly);
        {
            QPdfWriter w(&buf);
            w.setPageSize(QPageSize(QPageSize::A4));
            w.setResolution(72);
            QPainter p(&w);
            QFont f("DejaVu Serif");
            f.setPixelSize(11);
            p.setFont(f);
            for (int page = 0; page < 20; ++page) {
                if (page) w.newPage();
                p.setPen(QColor("#1E293B"));
                for (int line = 0; line < 52; ++line)
                    p.drawText(56, 60 + line * 14, QString("Page %1, line %2: Alex and Sam Lee read the tenancy agreement before moving in.").arg(page + 1).arg(line + 1));
                p.setPen(QPen(QColor("#2563EB"), 1.5));
                for (int k = 0; k < 40; ++k) p.drawEllipse(QPointF(300 + k * 3, 500 + k * 2), 40 + k, 30 + k);
            }
        }
        writeFile(dir + "/twenty.pdf", bytes);
        PdfDocument doc;
        doc.load(dir + "/twenty.pdf");
        std::shared_ptr<DocCore> core = cores::get(doc.docId());
        QElapsedTimer t;
        t.start();
        int good = 0;
        for (int i = 0; i < doc.pageCount(); ++i) {
            const QSizeF pt = doc.pageSize(i);
            const int w = int(pt.width() * 1.5 + 0.5), h = int(pt.height() * 1.5 + 0.5);
            QImage picture;
            const pdfrender::Reply r = core->reader.render({{"page", i}, {"scale", 1.5}, {"x", 0}, {"y", 0}, {"w", w}, {"h", h}}, w, h, false, &picture);
            if (r.ok && !picture.isNull()) ++good;
        }
        check(good == 20, QString("20 pages drawn through the reader at 150% in %1 ms (twenty.pdf; zirah-pdf-render-bench compares)").arg(t.elapsed()));
        // And once through the window's page provider: drawn, then from its cache
        PageProvider provider;
        const QString id = QString("%1/0/%2/1500").arg(doc.docId()).arg(doc.pageRevision(0));
        provider.requestImageResponse(id, QSize());   // left to finish on its own (the window deletes these once done)
        QThread::msleep(1500);
        std::unique_ptr<QQuickImageResponse> again(provider.requestImageResponse(id, QSize()));
        QEventLoop wait;
        QObject::connect(again.get(), &QQuickImageResponse::finished, &wait, &QEventLoop::quit);
        QTimer::singleShot(3000, &wait, &QEventLoop::quit);
        wait.exec();
        std::unique_ptr<QQuickTextureFactory> factory(again->textureFactory());
        const QImage shown = factory ? factory->image() : QImage();
        check(shown.width() == 893 && shown.height() == 1263, QString("the window's page provider: page 1 at 150% is %1 × %2 px").arg(shown.width()).arg(shown.height()));
    }
}

int runSelftest(const QString &dir)
{
    QDir().mkpath(dir);
    testStraighten(dir);
    testFolder(dir);
    testScanPages(dir);
    testFinding(dir);
    testSafeReader(dir);
    out << "\n" << g_passed << " passed, " << g_failed << " failed\n";
    return g_failed == 0 ? 0 : 1;
}
