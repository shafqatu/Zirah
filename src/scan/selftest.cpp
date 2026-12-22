#include "selftest.h"

#include "client.h"
#include "pdfops.h"
#include "scanapp.h"
#include "scanimaging.h"
#include "scanner.h"
#include "scansession.h"

#include <QCborArray>
#include <QCborMap>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QTextStream>
#include <QTimer>

// `zirah-scan --selftest DIR`: headless checks of what Zirah Scan does to
// pages (straightening, finding the page, cutting out items and the part of
// the glass inside dragged corners, a PDF with its text, pictures), with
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

void writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    f.open(QIODevice::WriteOnly);
    f.write(bytes);
}

QCborValue at(const QCborValue &v, const char *key) { return v.toMap().value(QLatin1String(key)); }

// What a PDF holds, asked of a safe reader (Zirah Scan parses no PDF itself)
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
};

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

template <typename Signal, typename Fn>
bool waitFor(ScanSession *session, Signal signal, Fn take, int ms)
{
    QEventLoop loop;
    bool got = false;
    QObject::connect(session, signal, &loop, [&](auto... args) { take(args...); got = true; loop.quit(); });
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
    return got;
}

void testScanPages(const QString &dir)
{
    out << "Scanned pages into a PDF, and as pictures\n";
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
    QString madePath, madeError;
    QElapsedTimer clock;
    clock.start();
    session->make();
    waitFor(session, &ScanSession::made, [&](const QString &path, const QString &error) { madePath = path; madeError = error; }, 240000);
    check(!madePath.isEmpty(), "the PDF is made" + (madeError.isEmpty() ? QString() : ": " + madeError) + QString(" (%1 s, with the text read)").arg(clock.elapsed() / 1000.0, 0, 'f', 1));
    if (madePath.isEmpty()) return;
    QFile f(madePath);
    f.open(QIODevice::ReadOnly);
    const QByteArray pdf = f.readAll();
    writeFile(dir + "/scan.pdf", pdf);
    Inspect d(pdf);
    check(d.ok() && d.pages() == 3, QString("%1 pages").arg(d.pages()));
    if (d.ok()) {
        d.render(1).save(dir + "/scan-page2.png");
        const QSizeF size = d.size(1);
        check(qAbs(size.width() - 419.5) < 2 && qAbs(size.height() - 595.3) < 2, QString("each page its real size: A5 is 420 × 595 pt, this is %1 × %2").arg(size.width(), 0, 'f', 1).arg(size.height(), 0, 'f', 1));
        if (session->canRead()) {
            const QString text = d.text(1);
            check(text.contains("deposit") && text.contains("Tenancy"), "the scanned words can be found and copied: " + text.simplified().left(60));
        } else {
            out << "  --    Tesseract's English isn't here: searchable text not checked\n";
        }
    }
    const QString saved = dir + "/Scan saved.pdf";
    check(session->saveCopy(madePath, saved).isEmpty() && QFileInfo(saved).size() == pdf.size(), "saved as a new PDF");

    // Pictures: a folder of its own, one a page, in order, at the page's own detail
    for (const QString type : {QStringLiteral("png"), QStringLiteral("jpeg")}) {
        QDir(dir + "/pictures").removeRecursively();
        QDir().mkpath(dir + "/pictures");
        QString folder, error;
        QStringList files;
        session->savePictures(dir + "/pictures", "Scan 21 Dec", type);
        waitFor(session, &ScanSession::picturesSaved, [&](const QString &fo, const QStringList &fi, const QString &e) { folder = fo; files = fi; error = e; }, 60000);
        const QString ext = type == "png" ? ".png" : ".jpg";
        bool named = files.size() == 3;
        for (int i = 0; named && i < files.size(); ++i) named = QFileInfo(files[i]).fileName() == QString("Page %1%2").arg(i + 1).arg(ext);
        check(error.isEmpty() && QFileInfo(folder).fileName() == "Scan 21 Dec" && named, QString("Pictures (%1): a folder with Page 1–3%2").arg(type.toUpper(), ext) + (error.isEmpty() ? QString() : ": " + error));
        if (files.size() == 3) {
            QImageReader first(files[0]);
            const QImage img = first.read();
            check(qAbs(img.dotsPerMeterX() * 0.0254 - 200) < 2 && img.width() > img.height() * 0.6, QString("each picture keeps its page's detail (%1 dpi)").arg(qRound(img.dotsPerMeterX() * 0.0254)));
        }
        // Saved again with the same name: a second folder, not the first one filled up
        session->savePictures(dir + "/pictures", "Scan 21 Dec", type);
        waitFor(session, &ScanSession::picturesSaved, [&](const QString &fo, const QStringList &, const QString &) { folder = fo; }, 60000);
        check(QFileInfo(folder).fileName() == "Scan 21 Dec (2)", "saved again: “Scan 21 Dec (2)” beside it");
    }
}

void testFinding(const QString &dir)
{
    out << "Finding and straightening pages\n";
    // A page from the feeder, a few degrees off: straightened as it comes in
    {
        const QImage tilted = scannedPage({"Inventory", "Two chairs, one table, a lamp.", "Kitchen: oven, fridge, kettle.", "Bedroom: bed, wardrobe."}, 200, 3);
        int blanks = 0;
        const QList<QImage> pages = Scanner::finish(tilted, {{"colours", "colour"}, {"feeder", true}, {"skipBlank", true}}, QImage(), 75, 200, &blanks);
        const std::optional<double> left = pages.isEmpty() ? std::nullopt : ScanImaging::deskewDegrees(pages.first());
        check(pages.size() == 1 && left && qAbs(*left) < 0.35, QString("a page from the feeder is straightened: %1° left").arg(left ? QString::number(*left, 'f', 2) : QString("?")));
        QImage blank(tilted.size(), QImage::Format_RGB32);
        blank.fill(QColor(250, 250, 248));
        const QList<QImage> none = Scanner::finish(blank, {{"colours", "colour"}, {"feeder", true}, {"skipBlank", true}}, QImage(), 75, 200, &blanks);
        check(none.isEmpty() && blanks == 1, "a blank back is left out");
        // A plain page on the glass is kept: it was put there to be scanned
        const QList<QImage> kept = Scanner::finish(blank, {{"colours", "colour"}, {"skipBlank", true}}, QImage(), 75, 200, &blanks);
        check(kept.size() == 1 && blanks == 1, "a plain page on the glass is kept");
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

        // Corners dragged around the orange one only: just that part of the glass, square-on
        const QVariantList corners{QVariantMap{{"x", 215.0 / pw}, {"y", 270.0 / ph}}, QVariantMap{{"x", 385.0 / pw}, {"y", 270.0 / ph}},
                                   QVariantMap{{"x", 385.0 / pw}, {"y", 390.0 / ph}}, QVariantMap{{"x", 215.0 / pw}, {"y", 390.0 / ph}}};
        const QList<QImage> part = Scanner::finish(full, {{"colours", "colour"}, {"whole", true}, {"corners", corners}}, preview, 75, 225, nullptr);
        const bool right = part.size() == 1 && qAbs(part.first().width() - 170 * scale) <= 3 && qAbs(part.first().height() - 120 * scale) <= 3;
        int orange = 0;
        if (part.size() == 1) {
            const QImage &img = part.first();
            for (int y = 0; y < img.height(); y += 7)
                for (int x = 0; x < img.width(); x += 7)
                    if (QColor(img.pixel(x, y)).red() > 200 && QColor(img.pixel(x, y)).blue() < 80) ++orange;
            img.save(dir + "/corners.png");
        }
        check(right, QString("dragged corners: only that part of the glass (%1 × %2 px)").arg(part.isEmpty() ? 0 : part.first().width()).arg(part.isEmpty() ? 0 : part.first().height()));
        check(orange > 100, "and the photo inside them is in it");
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

// What a start asks for: Zirah Reader's document, checked again here
void testRequests()
{
    out << "What a start asks for\n";
    ScanApp *app = ScanApp::instance();
    app->forgetReader();
    app->request({"--for=AbCdEf0123456789xyz", "--pages=6", "--page=3", "--signed=1", "--title=Lease agreement.pdf"});
    const QVariantMap r = app->forReader();
    check(r.value("token") == "AbCdEf0123456789xyz" && r.value("pages") == 6 && r.value("page") == 3 && r.value("signed") == true
              && r.value("title") == "Lease agreement.pdf",
          "from Zirah Reader: the document, its pages, where it's at, signed");
    app->forgetReader();
    app->request({"--for=short", "--pages=6", "--page=3", "--title=x"});
    check(app->forReader().isEmpty(), "a token that isn't one is left out");
    app->request({"--for=AbCdEf0123456789xyz", "--pages=2", "--page=5", "--title=x"});
    check(app->forReader().isEmpty(), "a page past the end is left out");
    app->request({"--device", "HP ENVY"});
    check(app->deviceHint() == "HP ENVY", "Control Panel's scanner");
    check(app->suggestedName(QDir::tempPath()).startsWith("Scan "), "a name for the scan: " + app->suggestedName(QDir::tempPath()));
}
}

int runSelftest(const QString &dir)
{
    QDir().mkpath(dir);
    testScanPages(dir);
    testFinding(dir);
    testRequests();
    out << "\n" << g_passed << " passed, " << g_failed << " failed\n";
    return g_failed == 0 ? 0 : 1;
}
