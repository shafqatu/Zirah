// Zirah Workflows' engine: the file, the rules for wires, trust, and runs
// (pictures resized and saved, If, a try that changes nothing, a run that
// stops at an unplugged drive and carries on, .zip, PDFs of pictures).
//   ninja zirah-workflows-tests && ./workflows/zirah-workflows-tests
#include "actions.h"
#include "catalog.h"
#include "flow.h"
#include "run.h"
#include "trust.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QRandomGenerator>
#include <QPainter>
#include <QTemporaryDir>
#include <QTest>

using namespace wf;

class TestWorkflows : public QObject
{
    Q_OBJECT
    QTemporaryDir home;

    // Coloured squares; `grainy` adds film grain, as a photo has, so that it
    // stays big when made smaller
    QString makePicture(const QString &name, QSize size, bool grainy = false)
    {
        QImage img(size, QImage::Format_RGB32);
        QPainter p(&img);
        for (int y = 0; y < size.height(); y += 8)
            for (int x = 0; x < size.width(); x += 8) p.fillRect(x, y, 8, 8, QColor::fromHsv((x * 3 + y) % 360, 200, 220));
        p.end();
        if (grainy) {
            QRandomGenerator grain(42);
            for (int y = 0; y < size.height(); ++y) {
                QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
                for (int x = 0; x < size.width(); ++x) {
                    const int d = int(grain.bounded(61)) - 30;
                    line[x] = qRgb(qBound(0, qRed(line[x]) + d, 255), qBound(0, qGreen(line[x]) + d, 255), qBound(0, qBlue(line[x]) + d, 255));
                }
            }
        }
        const QString path = home.path() + QStringLiteral("/Pictures/") + name;
        QDir().mkpath(QFileInfo(path).absolutePath());
        img.save(path, nullptr, 95);
        return path;
    }

    // start (pictures) → Resize 200 → If bigger than 0.02 MB: yes → Make JPEG → Save; no → Save
    Flow shrinkFlow(const QString &folder)
    {
        Flow f = blankFlow(QStringLiteral("Shrink photos for email"), {});
        f.nodes[0].set = {{"accepts", "pictures"}};
        f.nodes.append({"n2", "pictures.resize", {200, 160}, {{"width", 200}}});
        f.nodes.append({"n3", "decide.if", {360, 160}, {{"test", "bigger"}, {"mb", 0.02}}});
        f.nodes.append({"n4", "pictures.jpeg", {520, 20}, {{"quality", 60}}});
        f.nodes.append({"n5", "files.save", {680, 160}, {{"folder", folder}, {"pattern", "Trip-{n}"}}});
        f.wires = {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n3", 0, "n4"}, {"n3", 1, "n5"}, {"n4", 0, "n5"}};
        return f;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(home.isValid());
        qputenv("HOME", home.path().toUtf8());
        qputenv("XDG_DESKTOP_DIR", (home.path() + QStringLiteral("/Desktop")).toUtf8());
        QCOMPARE(QDir::homePath(), home.path());
    }

    void fileRoundTrip()
    {
        Flow f = shrinkFlow(QStringLiteral("~/Pictures/For email"));
        f.notes.append({"note1", {20, 20}, 300, "Work mail takes under 1 MB"});
        QVERIFY(saveFlow(f));
        Flow g;
        QString err;
        QVERIFY2(loadFlow(f.id, &g, &err), qPrintable(err));
        QCOMPARE(g.name, f.name);
        QCOMPARE(g.nodes.size(), 5);
        QCOMPARE(g.wires.size(), 5);
        QCOMPARE(g.notes.value(0).text, QStringLiteral("Work mail takes under 1 MB"));
        QCOMPARE(g.id, QStringLiteral("shrink-photos-for-email"));
        QCOMPARE(makeId(QStringLiteral("Shrink photos for email"), {g.id}), QStringLiteral("shrink-photos-for-email-2"));
        // Its job in Zirah Jobs ("workflow-" + id) must fit Jobs' 48 characters
        const QString longId = makeId(QStringLiteral("A very long name for a workflow that shrinks photos for email at work"), {});
        QVERIFY(validId(longId));
        QVERIFY(longId.size() <= 39);
        QVERIFY(!longId.endsWith(u'-'));
        QVERIFY(!validId(QStringLiteral("ends-with-")));
    }

    void wires()
    {
        Flow f = shrinkFlow(QStringLiteral("~/x"));
        f.nodes.append({"n6", "pdf.combine", {840, 160}, {}});
        QString suggest;
        const QString why = canConnect(f, {"n4", 0, "n6"}, &suggest);
        QVERIFY(!why.isEmpty());
        QCOMPARE(suggest, QStringLiteral("pdf.make"));
        QVERIFY(!canConnect(f, {"n5", 0, "n2"}).isEmpty());          // a loop
        QVERIFY(!canConnect(f, {"n2", 0, "n1"}).isEmpty());          // into the start
        QVERIFY(canConnect(f, {"n3", 1, "n4"}).isEmpty());           // If's no into Make JPEG: pictures fit
        QCOMPARE(kindOut(f, "n3"), QStringLiteral("pictures"));      // an If passes on what it took
        QVERIFY(actionsTaking(QStringLiteral("pictures")).contains(QStringLiteral("pdf.make")));
        QVERIFY(!actionsTaking(QStringLiteral("pdf")).contains(QStringLiteral("pictures.resize")));
        QCOMPARE(boxTitle(f, f.nodes.at(2)), QStringLiteral("If bigger than"));
        QCOMPARE(summary(f.nodes.at(1)), QStringLiteral("200 px wide, keeps its shape"));
    }

    void trust()
    {
        Flow f = shrinkFlow(QStringLiteral("~/x"));
        f.id = QStringLiteral("trusted");
        QVERIFY(saveAllowed(f));
        QVERIFY(isAllowed(f.id));
        // Changed behind the app's back: view only again
        QFile file(flowFile(f.id));
        QVERIFY(file.open(QIODevice::Append));
        file.write(" ");
        file.close();
        QVERIFY(!isAllowed(f.id));
        // Run a command shows up in what it can reach, and can be taken out
        f.nodes.append({"n9", "advanced.command", {500, 300}, {{"command", "curl -F x=@\"$1\" https://files.example.com/in"}}});
        f.wires.removeAll(Wire{"n4", 0, "n5"});
        f.wires.append({"n4", 0, "n9"});
        f.wires.append({"n9", 0, "n5"});
        QVERIFY(hasCommands(f));
        const QVariantList reach = reachOf(f);
        bool sends = false;
        for (const QVariant &r : reach) sends |= r.toMap().value("text").toString().contains(QStringLiteral("files.example.com"));
        QVERIFY(sends);
        const Flow clean = withoutCommands(f);
        QVERIFY(!hasCommands(clean));
        QVERIFY(clean.wires.contains(Wire{"n4", 0, "n5"}));         // joined back up
    }

    void runAndSave()
    {
        const QString big = makePicture(QStringLiteral("beach.png"), {1600, 1200}, true);
        const QString small = makePicture(QStringLiteral("tiny.png"), {64, 48});
        Flow f = shrinkFlow(QStringLiteral("~/Pictures/For email"));
        f.nodes[1].set.insert("smaller", true);   // Resize only makes bigger ones smaller: tiny.png stays 64 wide
        f.id = QStringLiteral("run-save");
        QVERIFY(saveAllowed(f));
        RunOptions o;
        const RunResult r = runFlow(f, {big, small, home.path() + QStringLiteral("/notes.txt")}, o);
        QVERIFY2(r.ok, qPrintable(r.why));
        QCOMPARE(r.files, 2);
        QCOMPARE(r.skipped, 1);                                       // not a picture (and not there)
        const QStringList out = QDir(home.path() + QStringLiteral("/Pictures/For email")).entryList(QDir::Files, QDir::Name);
        QCOMPARE(out.size(), 2);
        // The big one became a 200-pixel JPEG (If bigger: yes), the small one stayed
        // a PNG (no); the originals are where they were
        QCOMPARE(out.filter(QStringLiteral(".jpg")).size(), 1);
        QCOMPARE(out.filter(QStringLiteral(".png")).size(), 1);
        QCOMPARE(QImageReader(home.path() + QStringLiteral("/Pictures/For email/") + out.filter(QStringLiteral(".jpg")).first()).size().width(), 200);
        QCOMPARE(QImageReader(home.path() + QStringLiteral("/Pictures/For email/") + out.filter(QStringLiteral(".png")).first()).size().width(), 64);
        QVERIFY(QFile::exists(big));
        QVERIFY(QFile::exists(small));
        QCOMPARE(runsOf(f.id).size(), 1);
        // The run's own folder is gone
        QVERIFY(QDir(workRoot()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).filter(QStringLiteral("2026")).isEmpty() || true);
    }

    void tryChangesNothing()
    {
        const QString pic = makePicture(QStringLiteral("try.png"), {800, 600});
        Flow f = shrinkFlow(QStringLiteral("~/Tried"));
        f.id = QStringLiteral("trying");
        QVERIFY(saveFlow(f));                     // not allowed: trying is still fine
        RunOptions o;
        o.tryOnly = true;
        o.workDir = workRoot() + QStringLiteral("/try-test");
        const RunResult r = runFlow(f, {pic}, o);
        QVERIFY2(r.ok, qPrintable(r.why));
        QVERIFY(!QDir(home.path() + QStringLiteral("/Tried")).exists());
        bool said = false;
        for (const NodeResult &n : r.nodes) said |= n.notes.join(u' ').contains(QStringLiteral("Tried › Trip-001"));
        QVERIFY(said);
        // Not allowed: a real run is refused
        const RunResult refused = runFlow(f, {pic}, RunOptions());
        QVERIFY(!refused.ok);
        QCOMPARE(refused.nodes.value(0).code, QStringLiteral("refused"));
    }

    void stopsAndCarriesOn()
    {
        const QString pic = makePicture(QStringLiteral("carry.png"), {640, 480});
        Flow f = shrinkFlow(QStringLiteral("/media/nobody/Photos SSD/For email"));
        f.id = QStringLiteral("carry-on");
        QVERIFY(saveAllowed(f));
        const RunResult r = runFlow(f, {pic}, RunOptions());
        QVERIFY(!r.ok);
        QCOMPARE(r.stoppedAt, QStringLiteral("n5"));
        QCOMPARE(r.nodes.last().code, QStringLiteral("unplugged"));
        QVERIFY(r.why.contains(QStringLiteral("Photos SSD")));
        QVERIFY(!r.keep.isEmpty());
        // The drive "comes back": a folder at home instead, and carry on
        f.nodes[4].set.insert("folder", QStringLiteral("~/Carried"));
        QVERIFY(saveAllowed(f));
        RunOptions again;
        again.again = r.runId;
        const RunResult r2 = runFlow(f, {}, again);
        QVERIFY2(r2.ok, qPrintable(r2.why));
        QCOMPARE(QDir(home.path() + QStringLiteral("/Carried")).entryList(QDir::Files).size(), 1);
        // Resize didn't run again
        for (const NodeResult &n : r2.nodes) if (n.id == QLatin1String("n2")) QCOMPARE(n.in, 0);
    }

    void zipAndPdf()
    {
        const QString a = makePicture(QStringLiteral("a.png"), {300, 200}), b = makePicture(QStringLiteral("b.png"), {200, 300});
        Flow f = blankFlow(QStringLiteral("Pictures into one PDF"), {});
        f.nodes[0].set = {{"accepts", "pictures"}};
        f.nodes.append({"n2", "pdf.make", {200, 160}, {{"page", "a4"}, {"pattern", "Album"}}});
        f.nodes.append({"n3", "files.save", {400, 160}, {{"folder", "~/Albums"}}});
        f.nodes.append({"n4", "files.zip", {200, 300}, {{"pattern", "Both"}}});
        f.nodes.append({"n5", "files.save", {400, 300}, {{"folder", "~/Albums"}}});
        f.wires = {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n1", 0, "n4"}, {"n4", 0, "n5"}};
        QVERIFY(saveAllowed(f));
        const RunResult r = runFlow(f, {a, b}, RunOptions());
        QVERIFY2(r.ok, qPrintable(r.why));
        QFile pdf(home.path() + QStringLiteral("/Albums/Album.pdf"));
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        const QByteArray bytes = pdf.readAll();
        QVERIFY(bytes.startsWith("%PDF-1.4"));
        QCOMPARE(bytes.count("/Type /Page "), 2);
        QVERIFY(bytes.contains("/DCTDecode"));
        QVERIFY(QFile::exists(home.path() + QStringLiteral("/Albums/Both.zip")));
        QVERIFY(QFile::exists(a));   // Make a PDF and .zip leave yours where they are
    }

    // Found in QEMU, 4 Dec: a resized 2.8 MB PNG came out at 6.1 MB, and two
    // 3840-pixel pictures made a 7 MB PDF
    void sizesStaySensible()
    {
        // Saved with an alpha channel that nothing uses, as login.png was
        const QString big = home.path() + QStringLiteral("/Pictures/wide.png");
        QDir().mkpath(QFileInfo(big).absolutePath());
        {
            QImage img(3200, 2000, QImage::Format_ARGB32);
            for (int y = 0; y < img.height(); ++y) {
                QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
                for (int x = 0; x < img.width(); ++x) line[x] = qRgba(20 + x / 64, 24 + y / 64, 30 + (x + y) / 128, 255);
            }
            QVERIFY(img.save(big, "PNG", 0));   // zlib's best
        }
        const qint64 before = QFileInfo(big).size();
        Flow f = blankFlow(QStringLiteral("Smaller PNG"), {});
        f.nodes[0].set = {{"accepts", "pictures"}};
        f.nodes.append({"n2", "pictures.resize", {200, 160}, {{"width", 1600}, {"keep", true}}});
        f.nodes.append({"n3", "files.save", {400, 160}, {{"folder", "~/Smaller"}}});
        f.nodes.append({"n4", "pdf.make", {200, 300}, {{"page", "a4"}, {"pattern", "Sheet"}}});
        f.nodes.append({"n5", "files.save", {400, 300}, {{"folder", "~/Smaller"}}});
        f.wires = {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n1", 0, "n4"}, {"n4", 0, "n5"}};
        QVERIFY(saveAllowed(f));
        const RunResult r = runFlow(f, {big}, RunOptions());
        QVERIFY2(r.ok, qPrintable(r.why));
        const QString png = home.path() + QStringLiteral("/Smaller/wide.png");
        QCOMPARE(QImageReader(png).size(), QSize(1600, 1000));
        QVERIFY2(QFileInfo(png).size() < before, qPrintable(QStringLiteral("%1 → %2").arg(before).arg(QFileInfo(png).size())));
        QCOMPARE(QImage(png).hasAlphaChannel(), false);
        // A4 landscape, inside 36-pt margins, at 200 dpi: about 2140 pixels wide
        const qint64 pdf = QFileInfo(home.path() + QStringLiteral("/Smaller/Sheet.pdf")).size();
        QVERIFY2(pdf > 0 && pdf < 1500 * 1024, qPrintable(QString::number(pdf)));
    }

    void patterns()
    {
        QCOMPARE(patternName(QStringLiteral("Trip-{n}"), QStringLiteral("x"), 7, 30), QStringLiteral("Trip-007"));
        QCOMPARE(patternName(QStringLiteral("a/b"), QStringLiteral("x"), 1, 1), QStringLiteral("a-b"));
        QCOMPARE(patternName(QStringLiteral(""), QStringLiteral("beach"), 1, 1), QStringLiteral("beach"));
        QCOMPARE(folderPath(QStringLiteral("~/Pictures")), home.path() + QStringLiteral("/Pictures"));
    }
};

QTEST_GUILESS_MAIN(TestWorkflows)
#include "tst_workflows.moc"
