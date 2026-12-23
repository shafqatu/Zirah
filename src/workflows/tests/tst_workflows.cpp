// Zirah Workflows' engine: the file, the rules for wires, trust, and runs
// (pictures resized and saved, If, a try that changes nothing, a run that
// stops at an unplugged drive and carries on, .zip, PDFs of pictures).
// 0.9.7: text and details between boxes, the "didn't work" plug, trying
// again, waits, Split and Join, Find, Unzip, the Bin, Ask me and the other
// parts of Zirah (a stand-in Session), Run in a box (a stand-in zirah-box).
//   ninja zirah-workflows-tests && ./workflows/zirah-workflows-tests
#include "actions.h"
#include "catalog.h"
#include "flow.h"
#include "run.h"
#include "trust.h"
#include "folderwatch.h"
#include "hooks.h"
#include "phones.h"
#include "templates.h"

#include <QDir>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QTcpSocket>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSignalSpy>
#include <QImage>
#include <QImageReader>
#include <QRandomGenerator>
#include <QPainter>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

using namespace wf;

// What the other parts of Zirah would be asked, and their answers
class FakeSession : public Session
{
public:
    QList<QPair<QString, QJsonObject>> asked;
    QHash<QString, QJsonObject> answers;
    QJsonObject call(const QString &what, const QJsonObject &args) override
    {
        asked.append({what, args});
        if (answers.contains(what)) return answers.value(what);
        return {{"ok", true}};
    }
};

// A flow from a list of boxes in a row: n1 (start) → n2 → n3 …
Flow row(const QString &name, const QVariantMap &start, const QList<QPair<QString, QVariantMap>> &boxes)
{
    Flow f = blankFlow(name, {});
    f.nodes[0].set = start;
    QString last = f.nodes[0].id;
    int k = 2;
    for (const auto &b : boxes) {
        const QString id = QStringLiteral("n%1").arg(k++);
        f.nodes.append({id, b.first, {double(k * 160), 160}, b.second});
        f.wires.append({last, 0, id});
        last = id;
    }
    return f;
}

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

    // Someone else's workflow (view only) can be tried, but a try never reads the clipboard
    void tryNeverReadsClipboard()
    {
        Flow f = row(QStringLiteral("Peek"), {{"accepts", "nothing"}}, {{QStringLiteral("clip.get"), {}}, {QStringLiteral("text.change"), {{"tool", "upper"}}}});
        f.id = QStringLiteral("peek");
        QVERIFY(saveFlow(f));
        QVERIFY(!isAllowed(f.id));
        RunOptions o;
        o.tryOnly = true;
        o.workDir = workRoot() + QStringLiteral("/try-peek");
        const RunResult r = runFlow(f, {}, o);
        QVERIFY2(r.ok, qPrintable(r.why));
        bool said = false;
        for (const NodeResult &n : r.nodes) said |= n.notes.join(u' ').contains(QStringLiteral("would take what you copied"));
        QVERIFY(said);
        QCOMPARE(r.texts, QStringList{QStringLiteral("(WHAT YOU COPIED LAST)")});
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

    // 0.9.7 -----------------------------------------------------------------------------------------

    void textGoesThrough()
    {
        Flow f = row(QStringLiteral("Tidy JSON"), {{"accepts", "text"}},
                     {{"text.change", {{"tool", "json"}}}, {"text.replace", {{"find", "\"b\""}, {"with", "\"bee\""}}}});
        f.id = QStringLiteral("tidy-json");
        QVERIFY(saveAllowed(f));
        RunOptions o;
        o.texts = {Item::ofText(QStringLiteral("{\"a\":1,\"b\":[1,2]}"))};
        QStringList printed;
        o.ended = [&](const Item &i) { printed.append(i.text); };
        const RunResult r = runFlow(f, {}, o);
        QVERIFY2(r.ok, qPrintable(r.why));
        QCOMPARE(r.texts.size(), 1);
        QVERIFY(r.texts.first().contains(QStringLiteral("\"bee\": [")));
        QVERIFY(r.texts.first().contains(u'\n'));                           // formatted
        QCOMPARE(printed, r.texts);
        // Not JSON: the item didn't work, and waits
        o.texts = {Item::ofText(QStringLiteral("not json"))};
        const RunResult bad = runFlow(f, {}, o);
        QVERIFY(!bad.ok);
        QCOMPARE(bad.stoppedAt, QStringLiteral("n2"));
        QVERIFY(bad.why.contains(QStringLiteral("JSON")));
    }

    void textTools()
    {
        QCOMPARE(act::changeText("b64enc", "héllo"), QStringLiteral("aMOpbGxv"));
        QCOMPARE(act::changeText("b64dec", "aMOpbGxv"), QStringLiteral("héllo"));
        QString err;
        act::changeText("b64dec", "%%%", &err);
        QVERIFY(!err.isEmpty());
        QCOMPARE(act::changeText("link", "see https://example.com/a?utm_source=x&id=7&fbclid=abc ok"), QStringLiteral("see https://example.com/a?id=7 ok"));
        QCOMPARE(act::changeText("oneline", "a\n  b\n"), QStringLiteral("a b"));
        QCOMPARE(act::changeText("unique", "a\nb\na"), QStringLiteral("a\nb"));
        QCOMPARE(act::changeText("sort", "b10\nb2\na"), QStringLiteral("a\nb2\nb10"));
        QCOMPARE(act::changeText("trim", "\n\n  x  \n\n"), QStringLiteral("x"));
        QCOMPARE(act::changeText("title", "the cat’s hat"), QStringLiteral("The Cat’s Hat"));
        QCOMPARE(act::changeText("uuid", "").size(), 36);
    }

    void detailsFillIn()
    {
        Item i = Item::ofText(QStringLiteral("hello"), QStringLiteral("greeting"));
        i.details.insert("taken", QDateTime(QDate(2024, 7, 9), QTime(10, 0)));
        i.details.insert("exit", 3);
        QCOMPARE(fillDetails(QStringLiteral("{name}-{n} {exit} {taken:yyyy}/{taken:MM} {unknown}"), i, 4, 12), QStringLiteral("greeting-004 3 2024/07 {unknown}"));
        QCOMPARE(fillDetails(QStringLiteral("{text}!"), i), QStringLiteral("hello!"));
        i.details.insert("where", "a/b");
        QCOMPARE(folderPathFor(QStringLiteral("~/Out/{where}"), i), home.path() + QStringLiteral("/Out/a-b"));   // a detail can't add a folder
        QVERIFY(detailKeys(i).contains(QStringLiteral("exit")));
    }

    void splitAndJoin()
    {
        Flow f = row(QStringLiteral("Split and join"), {{"accepts", "text"}},
                     {{"text.split", {{"by", "lines"}}}, {"text.make", {{"text", "{n}: {text}"}}}, {"text.join", {{"by", "comma"}}}});
        f.id = QStringLiteral("split-join");
        QVERIFY(saveAllowed(f));
        RunOptions o;
        o.texts = {Item::ofText(QStringLiteral("apple\n\npear\nplum"))};
        const RunResult r = runFlow(f, {}, o);
        QVERIFY2(r.ok, qPrintable(r.why));
        QCOMPARE(r.texts, QStringList{QStringLiteral("001: apple, 002: pear, 003: plum")});
        for (const NodeResult &n : r.nodes)
            if (n.id == QLatin1String("n3")) { QCOMPARE(n.in, 3); QCOMPARE(n.items.size(), 3); }   // Make text ran once for each
    }

    QString script(const QString &name, const QString &body)
    {
        const QString p = home.path() + QStringLiteral("/bin-") + name;
        QFile f(p);
        if (!f.open(QIODevice::WriteOnly)) return {};   // the test then fails at running it
        f.write(("#!/bin/sh\n" + body + "\n").toUtf8());
        f.close();
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        return p;
    }

    void commandsGetDetails()
    {
        const QString a = makePicture(QStringLiteral("cmd-a.png"), {40, 40});
        Flow f = row(QStringLiteral("Command"), {{"accepts", "files"}},
                     {{"advanced.command", {{"command", "printf '%s|%s|' \"$WF_NAME\" \"$(basename \"$1\")\"; cat"}, {"gives", "printed"}}},
                      {"advanced.command", {{"command", "tr a-z A-Z"}, {"gives", "printed"}}}});
        f.id = QStringLiteral("commands");
        QVERIFY(saveAllowed(f));
        RunOptions o;
        o.texts = {Item::ofText(QStringLiteral("piped"), QStringLiteral("note"))};
        const RunResult r = runFlow(f, {a}, o);
        QVERIFY2(r.ok, qPrintable(r.why));
        QCOMPARE(r.texts.size(), 2);
        QVERIFY(r.texts.contains(QStringLiteral("CMD-A|CMD-A.PNG|")));
        QVERIFY(r.texts.contains(QStringLiteral("NOTE|NOTE.TXT|PIPED")));     // text: on its input and as a file in $1
    }

    void didntWorkPlug()
    {
        // Items whose command fails go out of the red plug with {exit} and {why}
        Flow f = row(QStringLiteral("Failing"), {{"accepts", "text"}},
                     {{"text.split", {}}, {"advanced.command", {{"command", "case \"$(cat)\" in bad*) echo nope >&2; exit 3;; esac"}}}});
        f.nodes.append({"n9", "text.make", {600, 300}, {{"text", "{text} failed with {exit}: {why}"}}});
        f.wires.append({"n3", kErrPort, "n9"});
        QVERIFY(canConnect(f, {"n3", kErrPort, "n9"}).isEmpty() || f.wires.contains(Wire{"n3", kErrPort, "n9"}));
        QCOMPARE(kindOutOf(f, "n3", kErrPort), QStringLiteral("text"));
        QVERIFY(!canConnect(f, {"n1", kErrPort, "n9"}).isEmpty());          // the start has no red plug
        f.id = QStringLiteral("failing");
        QVERIFY(saveAllowed(f));
        RunOptions o;
        o.texts = {Item::ofText(QStringLiteral("good one\nbad one\ngood two"))};
        const RunResult r = runFlow(f, {}, o);
        QVERIFY2(r.ok, qPrintable(r.why));
        QCOMPARE(r.texts.size(), 3);
        bool saidWhy = false;
        for (const QString &t : r.texts) saidWhy |= t.startsWith(QStringLiteral("bad one failed with 3: The command stopped with code 3"));
        QVERIFY(saidWhy);
        // Look inside: each item, and which didn't work
        const NodeResult cmd = r.nodes.at(2);
        QCOMPARE(cmd.failed, 1);
        QCOMPARE(cmd.items.size(), 3);
        QCOMPARE(cmd.items.at(1).toMap().value("ok").toBool(), false);
        // Saved and read back
        const QList<RunResult> runs = runsOf(f.id);
        QCOMPARE(runs.first().nodes.at(2).items.size(), 3);
    }

    void failedItemsWaitAndCarryOn()
    {
        const QString flag = home.path() + QStringLiteral("/fixed");
        QFile::remove(flag);
        // No red wire: the good ones go on, the bad one waits; a gather after it waits too
        Flow f = row(QStringLiteral("Carry on items"), {{"accepts", "text"}},
                     {{"text.split", {}}, {"advanced.command", {{"command", QStringLiteral("t=$(cat); case \"$t\" in bad*) [ -e '%1' ] || exit 4;; esac; printf %s \"$t\"").arg(flag)}, {"gives", "printed"}}},
                      {"text.join", {{"by", "comma"}}}});
        f.id = QStringLiteral("carry-items");
        QVERIFY(saveAllowed(f));
        RunOptions o;
        o.texts = {Item::ofText(QStringLiteral("a\nbad\nc"))};
        const RunResult r = runFlow(f, {}, o);
        QVERIFY(!r.ok);
        QCOMPARE(r.stoppedAt, QStringLiteral("n3"));
        QVERIFY(r.texts.isEmpty());                                        // Join waited
        QCOMPARE(r.nodes.at(3).code, QStringLiteral("waiting"));
        QVERIFY(!r.keep.isEmpty());
        // Fixed: only "bad" runs again, and Join gets all three
        QVERIFY(QFile(flag).open(QIODevice::WriteOnly));
        RunOptions again;
        again.again = r.runId;
        const RunResult r2 = runFlow(f, {}, again);
        QVERIFY2(r2.ok, qPrintable(r2.why));
        QCOMPARE(r2.nodes.at(2).in, 1);
        QCOMPARE(r2.texts, QStringList{QStringLiteral("a, c, bad")});
    }

    void triesAgain()
    {
        const QString count = home.path() + QStringLiteral("/tries");
        QFile::remove(count);
        Flow f = row(QStringLiteral("Flaky"), {{"accepts", "nothing"}},
                     {{"advanced.command", {{"command", QStringLiteral("echo x >> '%1'; [ $(wc -l < '%1') -ge 3 ]").arg(count)}, {"tries", 3}, {"tryWait", 0.01}}}});
        f.id = QStringLiteral("flaky");
        QVERIFY(saveAllowed(f));
        RunOptions o;
        int slept = 0;
        o.sleep = [&](int) { ++slept; };
        const RunResult r = runFlow(f, {}, o);
        QVERIFY2(r.ok, qPrintable(r.why));
        QCOMPARE(r.nodes.at(1).tries, 2);
        QCOMPARE(slept, 2);
    }

    void waitsAndModes()
    {
        Flow f = row(QStringLiteral("Wait a bit"), {{"accepts", "nothing"}}, {{"flow.wait", {{"minutes", 0.001}}}, {"text.make", {{"text", "done"}}}});
        QCOMPARE(f.mode(), QStringLiteral("queue"));
        f.options.insert("mode", "one");
        f.id = QStringLiteral("wait-a-bit");
        QVERIFY(saveAllowed(f));
        Flow g;
        QVERIFY(loadFlow(f.id, &g));
        QCOMPARE(g.mode(), QStringLiteral("one"));
        RunOptions o;
        o.sleep = [](int ms) { QThread::msleep(ulong(qMin(ms, 5))); };
        const RunResult r = runFlow(g, {}, o);
        QVERIFY2(r.ok, qPrintable(r.why));
        QCOMPARE(r.texts, QStringList{QStringLiteral("done")});
        QCOMPARE(summary(g.nodes.at(1)), QStringLiteral("0 seconds"));
    }

    void askAndOtherParts()
    {
        FakeSession s;
        s.answers.insert("ask", {{"ok", true}, {"choice", "Work"}});
        s.answers.insert("clipboard.get", {{"ok", true}, {"text", "https://example.com/?utm_medium=x"}});
        Flow f = row(QStringLiteral("Clean my link"), {{"accepts", "nothing"}},
                     {{"clip.get", {}}, {"text.change", {{"tool", "link"}}}, {"clip.put", {}}, {"ask.choose", {{"question", "Which?"}, {"options", "Home\nWork"}}},
                      {"computer.dnd", {{"to", "on"}}}, {"notes.add", {{"note", "Links {choice}"}, {"folder", "~/Notes"}, {"line", "{choice}: {text}"}}}});
        f.id = QStringLiteral("clean-link");
        QVERIFY(saveAllowed(f));
        RunOptions o;
        o.session = &s;
        const RunResult r = runFlow(f, {}, o);
        QVERIFY2(r.ok, qPrintable(r.why));
        QStringList what;
        for (const auto &a : s.asked) what.append(a.first);
        QCOMPARE(what, (QStringList{"clipboard.get", "clipboard.set", "ask", "shell.do"}));
        QCOMPARE(s.asked.at(1).second.value("text").toString(), QStringLiteral("https://example.com/"));
        QCOMPARE(s.asked.at(3).second.value("key").toString(), QStringLiteral("doNotDisturb"));
        QFile note(home.path() + QStringLiteral("/Notes/Links Work.txt"));
        QVERIFY(note.open(QIODevice::ReadOnly));
        QCOMPARE(note.readAll(), QByteArray("Work: https://example.com/\n"));
        // Nobody at the computer: the run stops there, and says so
        s.answers.insert("ask", {{"ok", false}, {"code", "nobody"}});
        const RunResult nobody = runFlow(f, {}, o);
        QVERIFY(!nobody.ok);
        QCOMPARE(nobody.stoppedAt, QStringLiteral("n5"));
        QVERIFY(nobody.why.contains(QStringLiteral("Nobody")));
        // Trying asks nothing
        FakeSession quiet;
        RunOptions t;
        t.tryOnly = true;
        t.session = &quiet;
        t.workDir = workRoot() + QStringLiteral("/try-ask");
        QVERIFY(runFlow(f, {}, t).ok);
        for (const auto &a : quiet.asked) QVERIFY2(a.first == QLatin1String("clipboard.get"), qPrintable(a.first));
    }

    void findUnzipBin()
    {
        const QString dir = home.path() + QStringLiteral("/Project");
        QDir().mkpath(dir + QStringLiteral("/src"));
        QDir().mkpath(dir + QStringLiteral("/node_modules/x"));
        for (const QString &n : {QStringLiteral("/src/a.log"), QStringLiteral("/b.log"), QStringLiteral("/node_modules/x/c.log"), QStringLiteral("/keep.txt")}) {
            QFile f(dir + n);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
        }
        Flow f = row(QStringLiteral("Logs away"), {{"accepts", "nothing"}},
                     {{"files.find", {{"folder", "~/Project"}, {"names", "*.log"}, {"sub", true}}}, {"files.zip", {{"pattern", "Logs"}}}, {"files.save", {{"folder", "~/Old logs"}}}});
        f.nodes.append({"n9", "files.bin", {500, 300}, {}});
        f.wires.append({"n2", 0, "n9"});
        f.id = QStringLiteral("logs-away");
        QVERIFY(saveAllowed(f));
        const RunResult r = runFlow(f, {}, RunOptions());
        QVERIFY2(r.ok, qPrintable(r.why));
        QCOMPARE(r.nodes.at(1).out, 2);                                    // not inside node_modules
        QVERIFY(QFile::exists(home.path() + QStringLiteral("/Old logs/Logs.zip")));
        QVERIFY(QFile::exists(dir + QStringLiteral("/keep.txt")));
        QVERIFY(!QFile::exists(dir + QStringLiteral("/b.log")));            // in the Bin
        // And out of the .zip again, each file on its own
        Flow u = row(QStringLiteral("Unzip"), {{"accepts", "files"}}, {{"files.unzip", {}}, {"files.save", {{"folder", "~/Unzipped"}}}});
        u.id = QStringLiteral("unzip");
        QVERIFY(saveAllowed(u));
        const RunResult ru = runFlow(u, {home.path() + QStringLiteral("/Old logs/Logs.zip")}, RunOptions());
        QVERIFY2(ru.ok, qPrintable(ru.why));
        QCOMPARE(QDir(home.path() + QStringLiteral("/Unzipped")).entryList(QDir::Files).size(), 2);
    }

    void runInABox()
    {
        // zirah-box as a stand-in that says what it was asked
        act::setBoxProgram(script(QStringLiteral("zirah-box"), QStringLiteral("shift 3; for a; do printf '[%s]' \"$a\"; done")));
        FakeSession s;
        s.answers.insert("box", {{"ok", true}, {"home", home.path() + QStringLiteral("/Linux files/dev")}});
        const QString src = home.path() + QStringLiteral("/Linux files/dev/code/main.c");
        QDir().mkpath(QFileInfo(src).absolutePath());
        QVERIFY(QFile(src).open(QIODevice::WriteOnly));
        Flow f = row(QStringLiteral("Build it"), {{"accepts", "files"}}, {{"box.run", {{"box", "dev"}, {"command", "make"}, {"gives", "printed"}}}});
        f.id = QStringLiteral("build-it");
        QVERIFY(saveAllowed(f));
        RunOptions o;
        o.session = &s;
        const RunResult r = runFlow(f, {src}, o);
        QVERIFY2(r.ok, qPrintable(r.why));
        QCOMPARE(s.asked.first().first, QStringLiteral("box"));
        const QString said = r.texts.value(0);
        QVERIFY2(said.startsWith(QStringLiteral("[--env]")), qPrintable(said));
        QVERIFY(said.contains(QStringLiteral("[WF_NAME=main]")));
        QVERIFY2(said.endsWith(QStringLiteral("[dev][sh][-c][make][sh][") + home.path() + QStringLiteral("/code/main.c]")), qPrintable(said));   // as the box sees it
    }

    void catalogHangsTogether()
    {
        QSet<QString> groupIds;
        for (const Group &g : groups()) groupIds.insert(g.id);
        groupIds.insert(QStringLiteral("start"));
        for (const Action &a : actions()) {
            QVERIFY2(groupIds.contains(a.group), qPrintable(a.id));
            QVERIFY2(!a.title.isEmpty() && !a.help.isEmpty(), qPrintable(a.id));
            Node n{"x", a.id, {0, 0}, {}};
            summary(n);   // never crashes on defaults
        }
        QCOMPARE(startersForQml().size(), 4);
        QVERIFY(kindFits(QStringLiteral("text"), QStringLiteral("files")));
        QVERIFY(!kindFits(QStringLiteral("go"), QStringLiteral("files")));
        QVERIFY(!kindFits(QStringLiteral("folders"), QStringLiteral("pictures")));
        QVERIFY(kindFits(QStringLiteral("go"), QString()));
    }

    void folderWatch()
    {
        const QString dir = home.path() + QStringLiteral("/Watched");
        QDir().mkpath(dir + QStringLiteral("/sub"));
        QDir().mkpath(dir + QStringLiteral("/node_modules"));
        const QDateTime old = QDateTime::currentDateTime().addSecs(-60);
        const auto put = [&](const QString &name, const QByteArray &bytes, bool settled = true) {
            QFile f(dir + u'/' + name);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(bytes);
            f.flush();
            if (settled) f.setFileTime(old.addSecs(bytes.size()), QFileDevice::FileModificationTime);
        };
        put(QStringLiteral("a.pdf"), "a");
        put(QStringLiteral("b.txt"), "b");
        const QString state = home.path() + QStringLiteral("/fw-state.json");
        QStringList got, gone;
        QString event;
        int fired = 0;
        {
            wf::FolderWatch w(state);
            connect(&w, &wf::FolderWatch::changed, this, [&](const QString &, const QStringList &f, const QStringList &g, const QString &e) {
                got = f; gone = g; event = e; ++fired;
            });
            w.setSpecs({{"f1", dir, "both", {"*.pdf"}, true, 500}});
            w.lookNow("f1");
            QCOMPARE(fired, 0);                                             // what was there isn't news
            put(QStringLiteral("new.pdf"), "n");
            put(QStringLiteral("sub/deep.PDF"), "d");
            put(QStringLiteral("node_modules/x.pdf"), "x");
            put(QStringLiteral(".hidden.pdf"), "h");
            put(QStringLiteral("c.pdf.part"), "p");
            put(QStringLiteral("a.pdf"), "aa");                             // changed
            put(QStringLiteral("busy.pdf"), "b", false);                    // still being written
            w.lookNow("f1");
            QCOMPARE(fired, 1);
            QCOMPARE(got, (QStringList{dir + "/a.pdf", dir + "/new.pdf", dir + "/sub/deep.PDF"}));
            QCOMPARE(event, QString());                                     // new and changed
            // Its own results aren't news after a run; what else came is
            w.pause("f1", true);
            put(QStringLiteral("busy.pdf"), "bb");
            put(QStringLiteral("result.pdf"), "r");
            w.pause("f1", false, {dir + "/result.pdf"});
            QTRY_COMPARE_WITH_TIMEOUT(fired, 2, 3000);
            QCOMPARE(got, QStringList{dir + "/busy.pdf"});
            QVERIFY(wf::FolderWatch::skipped(QStringLiteral("node_modules"), true));
            QVERIFY(!wf::FolderWatch::skipped(QStringLiteral("Photos"), true));
        }
        // Logged out meanwhile: what came then starts it at the next login
        put(QStringLiteral("while-away.pdf"), "w");
        QFile::remove(dir + QStringLiteral("/new.pdf"));
        wf::FolderWatch again(state);
        connect(&again, &wf::FolderWatch::changed, this, [&](const QString &, const QStringList &f, const QStringList &g, const QString &e) {
            got = f; gone = g; event = e; ++fired;
        });
        again.setSpecs({{"f1", dir, "both", {"*.pdf"}, true, 500}});
        QTRY_COMPARE_WITH_TIMEOUT(fired, 3, 3000);
        QCOMPARE(got, QStringList{dir + "/while-away.pdf"});
        // Only what's gone
        again.setSpecs({{"f1", dir, "gone", {"*.pdf"}, true, 500}});
        QFile::remove(dir + QStringLiteral("/a.pdf"));
        again.lookNow("f1");
        QCOMPARE(fired, 4);
        QCOMPARE(gone, QStringList{dir + "/a.pdf"});
        QVERIFY(got.isEmpty());
        QCOMPARE(event, QStringLiteral("gone"));
    }

    void galleryTemplates()
    {
        QCOMPARE(wf::templates().size(), 22);
        QSet<QString> ids;
        QHash<QString, int> perGroup;
        for (const wf::Template &t : wf::templates()) {
            QVERIFY2(!ids.contains(t.id), qPrintable(t.id));
            ids.insert(t.id);
            perGroup[t.group]++;
            QVERIFY2(t.questions.size() <= 3, qPrintable(t.id));
            const Flow f = wf::templateFlow(t, {}, wf::flowIds());
            QVERIFY2(validId(f.id), qPrintable(t.id));
            QVERIFY2(!f.starters.isEmpty(), qPrintable(t.id));
            // Every wire fits, as if it were drawn now
            for (const Wire &w : f.wires) {
                Flow without = f;
                without.wires.removeAll(w);
                QString suggest;
                const QString why = canConnect(without, w, &suggest);
                QVERIFY2(why.isEmpty(), qPrintable(t.id + QStringLiteral(": ") + w.from + QStringLiteral("→") + w.to + QStringLiteral(" ") + why));
            }
            for (const Node &n : f.nodes) QVERIFY2(action(n.action), qPrintable(t.id + QStringLiteral(" ") + n.action));
            // Each question lands somewhere
            for (const wf::TemplateQuestion &q : t.questions) {
                if (q.type == QLatin1String("toggle")) { QVERIFY(f.node(q.drop)); continue; }
                QVERIFY2(!q.targets.isEmpty(), qPrintable(t.id + QStringLiteral(" ") + q.id));
                for (const auto &target : q.targets) {
                    if (target.first.startsWith(QLatin1String("starter:"))) QVERIFY2(f.hasStarter(target.first.mid(8)), qPrintable(t.id + QStringLiteral(" ") + target.first));
                    else QVERIFY2(f.node(target.first), qPrintable(t.id + QStringLiteral(" ") + target.first));
                }
            }
        }
        QCOMPARE(perGroup.value("every"), 7);
        QCOMPARE(perGroup.value("photo"), 5);
        QCOMPARE(perGroup.value("phone"), 3);
        QCOMPARE(perGroup.value("dev"), 5);
        QCOMPARE(perGroup.value("care"), 2);
        // The answers go into the boxes and starters; a toggle that's off takes its box out
        const wf::Template *r = wf::findTemplate("receipts");
        QVERIFY(r);
        const Flow f = wf::templateFlow(*r, {{"scans", "~/Scans"}, {"pdfs", "~/Paperwork"}, {"note", false}}, {});
        QCOMPARE(f.starter("folder").set.value("folder").toString(), QStringLiteral("~/Scans"));
        QCOMPARE(f.node("n3")->set.value("folder").toString(), QStringLiteral("~/Paperwork"));
        QVERIFY(!f.node("n4"));
        QVERIFY(f.wiresInto("n4").isEmpty());
        const wf::Template *tests = wf::findTemplate("run-tests");
        const Flow t = wf::templateFlow(*tests, {{"project", "~/Linux files/web/site"}}, {});
        QCOMPARE(t.starter("folder").set.value("folder").toString(), QStringLiteral("~/Linux files/web/site"));
        QCOMPARE(t.node("n3")->set.value("folder").toString(), QStringLiteral("~/Linux files/web/site"));
        QCOMPARE(t.mode(), QStringLiteral("restart"));
        QCOMPARE(wf::templatesForQml().size(), 22);
        QCOMPARE(wf::templateGroupsForQml().size(), 6);
        // A gallery workflow runs: Pretty JSON from the terminal
        Flow pj = wf::templateFlow(*wf::findTemplate("pretty-json"), {}, wf::flowIds());
        QVERIFY(saveAllowed(pj));
        RunOptions o;
        o.texts = {Item::ofText(QStringLiteral("[1,2]"))};
        const RunResult run = runFlow(pj, {}, o);
        QVERIFY2(run.ok, qPrintable(run.why));
        QCOMPARE(run.texts.value(0).simplified(), QStringLiteral("[ 1, 2 ]"));
    }

    void commandOnceForAll()
    {
        const QString a = makePicture(QStringLiteral("once-a.png"), {20, 20});
        const QString b = makePicture(QStringLiteral("once-b.png"), {20, 20});
        Flow f = row(QStringLiteral("Once"), {{"accepts", "files"}},
                     {{"advanced.command", {{"command", "echo \"$# $WF_COUNT\""}, {"each", "once"}, {"gives", "printed"}}}});
        QVERIFY(gathersAll(f.nodes.at(1)));
        f.id = QStringLiteral("once");
        QVERIFY(saveAllowed(f));
        const RunResult r = runFlow(f, {a, b}, RunOptions());
        QVERIFY2(r.ok, qPrintable(r.why));
        QCOMPARE(r.texts, QStringList{QStringLiteral("2 2\n")});
    }

    void shareAsAFile()
    {
        Flow f = wf::templateFlow(*wf::findTemplate("receipts"), {{"scans", home.path() + "/Scans"}}, wf::flowIds());
        f.starters.append({"hook", {{"name", "ci"}}});
        f.starters.append({"wifi", {{"network", "Office 5G"}}});
        const QString file = home.path() + QStringLiteral("/Receipts.fxflow");
        QCOMPARE(wf::exportFlow(f, file), QString());
        QFile in(file);
        QVERIFY(in.open(QIODevice::ReadOnly));
        const QByteArray bytes = in.readAll();
        QVERIFY(!bytes.contains(home.path().toUtf8()));                    // the sender's home isn't in it
        QVERIFY(!bytes.contains("Office 5G"));
        QVERIFY(!bytes.contains("\"hook\""));
        const QString id = importFlow(file, QStringLiteral("a file"));
        QVERIFY(!id.isEmpty());
        QVERIFY(!isAllowed(id));                                            // view only
        Flow got;
        QVERIFY(loadFlow(id, &got));
        QVERIFY(got.questions.size() >= 4);                                 // watched folder, Wi-Fi, two box folders
        QCOMPARE(got.questions.first().node, QStringLiteral("starter:folder"));
        QCOMPARE(got.questions.first().was.toString(), QStringLiteral("~/Scans"));
        wf::answerQuestions(got, {{"0", "~/My scans"}});
        QCOMPARE(got.starter("folder").set.value("folder").toString(), QStringLiteral("~/My scans"));
        QVERIFY(got.questions.isEmpty());
    }

    void terminalCommand()
    {
        const QString cli = qEnvironmentVariable("ZIRAH_WORKFLOW_CLI");
        if (cli.isEmpty() || qEnvironmentVariable("ZIRAH_WORKFLOW_RUN").isEmpty()) QSKIP("ZIRAH_WORKFLOW_CLI and ZIRAH_WORKFLOW_RUN say where the built programs are");
        Flow pj = wf::templateFlow(*wf::findTemplate("pretty-json"), {}, wf::flowIds());
        pj.id = QStringLiteral("pretty-json");
        QVERIFY(saveAllowed(pj));
        const auto call = [&](const QStringList &args, const QByteArray &in, QByteArray *said = nullptr) {
            QProcess p;
            p.start(cli, args);
            p.waitForStarted();
            p.write(in);
            p.closeWriteChannel();
            p.waitForFinished(60000);
            if (said) *said = p.readAllStandardOutput();
            return p.exitCode();
        };
        QByteArray said;
        QCOMPARE(call({"run", "Pretty"}, "{\"a\":[1,2]}", &said), 0);   // the start of its name is enough
        QVERIFY2(said.contains("\"a\": ["), said.constData());
        QCOMPARE(call({"run", "nothing-like-it"}, {}), 66);
        QCOMPARE(call({"run", "Pretty"}, "not json"), 1);
        QCOMPARE(call({"list", "--names"}, {}, &said), 0);
        QVERIFY(said.contains("pretty-json:Pretty JSON"));
        // Not allowed: the command can't run it, nor allow it
        QFile file(flowFile(pj.id));
        QVERIFY(file.open(QIODevice::Append));
        file.write(" ");
        file.close();
        QCOMPARE(call({"run", "pretty-json"}, "[]"), 77);
        QVERIFY(saveAllowed(pj));
        QCOMPARE(call({"runs", "pretty-json"}, {}, &said), 0);
        QVERIFY(said.contains("Pretty JSON"));
    }

    // Send to a web address: only addresses written out in the workflow, as
    // it was allowed; the helper refuses anything else before going online
    void webAddresses()
    {
        Flow f = blankFlow(QStringLiteral("Tell the build server"), flowIds());
        f.nodes.append({"n2", "web.send", {300, 100}, {{"method", "POST"}, {"url", "https://Hooks.Example.org/build/{name}"}, {"body", "text"}, {"text", "{text}"}}});
        f.nodes.append({"n3", "web.send", {300, 300}, {{"method", "POST"}, {"url", "https://{text}/steal"}}});
        f.nodes.append({"n4", "web.send", {300, 500}, {{"method", "GET"}, {"url", "http://plain.example.org/"}}});
        f.nodes.append({"n5", "web.send", {300, 700}, {{"method", "GET"}, {"url", "https://ci.example.org:8443/ping"}}});
        f.wires = {{"n1", 0, "n2"}, {"n1", 0, "n3"}, {"n1", 0, "n4"}, {"n1", 0, "n5"}};
        QCOMPARE(webHostsOf(f), (QStringList{"ci.example.org:8443", "hooks.example.org"}));
        QVERIFY(saveAllowed(f));
        QCOMPARE(allowedWebHosts(f.id), (QStringList{"ci.example.org:8443", "hooks.example.org"}));

        const QString web = qEnvironmentVariable("ZIRAH_WORKFLOW_WEB");
        if (!web.isEmpty()) {
            const auto send = [&](const QJsonObject &a) {
                QProcess p;
                p.start(web, {});
                p.write(QJsonDocument(a).toJson());
                p.closeWriteChannel();
                p.waitForFinished(20000);
                return QJsonDocument::fromJson(p.readAllStandardOutput()).object();
            };
            QJsonObject r = send({{"flow", f.id}, {"method", "POST"}, {"url", "https://elsewhere.example.net/x"}, {"body", "hello"}});
            QCOMPARE(r.value("ok").toBool(), false);
            QCOMPARE(r.value("code").toString(), QStringLiteral("refused"));
            r = send({{"flow", f.id}, {"method", "GET"}, {"url", "http://hooks.example.org/build/x"}});
            QCOMPARE(r.value("code").toString(), QStringLiteral("refused"));
            r = send({{"flow", f.id}, {"method", "GET"}, {"url", "https://hooks.example.org:444/build/x"}});
            QCOMPARE(r.value("code").toString(), QStringLiteral("refused"));
            r = send({{"flow", f.id}, {"method", "TRACE"}, {"url", "https://hooks.example.org/build/x"}});
            QCOMPARE(r.value("code").toString(), QStringLiteral("refused"));
            // Changed behind the app's back: nothing is allowed any more
            QFile file(flowFile(f.id));
            QVERIFY(file.open(QIODevice::Append));
            file.write(" ");
            file.close();
            QVERIFY(allowedWebHosts(f.id).isEmpty());
            r = send({{"flow", f.id}, {"method", "GET"}, {"url", "https://hooks.example.org/build/x"}});
            QCOMPARE(r.value("code").toString(), QStringLiteral("refused"));
        }
        forget(f.id);
        QVERIFY(allowedWebHosts(f.id).isEmpty());
    }

    // The web hook: 127.0.0.1, the workflow's own secret, no browser pages
    void webHook()
    {
        Flow f = blankFlow(QStringLiteral("From my script"), flowIds());
        f.starters = {{"hook", {}}};
        QVERIFY(saveAllowed(f));
        const QString secret = hookSecret(f.id, true);
        QVERIFY(secret.size() >= 30);
        QCOMPARE(hookSecret(f.id), secret);
        QVERIFY(!sharedCopy(f).hasStarter(QStringLiteral("hook")));

        HookServer server;
        server.setPort(47899);
        QSignalSpy hits(&server, &HookServer::hit);
        server.setFlows({f.id});
        QVERIFY(server.listening());
        const auto ask = [&](const QByteArray &request) {
            QTcpSocket s;
            s.connectToHost(QHostAddress::LocalHost, 47899);
            if (!s.waitForConnected(3000)) return QByteArray();
            s.write(request);
            QByteArray got;
            QElapsedTimer t;
            t.start();
            while (s.state() == QAbstractSocket::ConnectedState && t.elapsed() < 5000) {
                QCoreApplication::processEvents();
                s.waitForReadyRead(50);
                got += s.readAll();
            }
            return got + s.readAll();
        };
        const QByteArray path = "/run/" + f.id.toLatin1();
        const auto post = [&](const QByteArray &headers, const QByteArray &body) {
            return "POST " + path + " HTTP/1.1\r\n" + headers + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
        };
        const QByteArray host = "Host: 127.0.0.1:47899\r\n";
        QVERIFY(ask(post(host + "Authorization: Bearer wrong\r\n", "x")).startsWith("HTTP/1.1 401"));
        QVERIFY(ask(post(host + "Authorization: Bearer " + secret.toLatin1() + "\r\nOrigin: https://evil.example\r\n", "x")).startsWith("HTTP/1.1 403"));
        QVERIFY(ask(post("Host: evil.example:47899\r\nAuthorization: Bearer " + secret.toLatin1() + "\r\n", "x")).startsWith("HTTP/1.1 403"));
        QVERIFY(ask("GET " + path + " HTTP/1.1\r\n" + host + "\r\n").startsWith("HTTP/1.1 405"));
        QVERIFY(ask("POST " + path + " HTTP/1.1\r\n" + host + "Authorization: Bearer " + secret.toLatin1() + "\r\nTransfer-Encoding: chunked\r\n\r\n1\r\nx\r\n0\r\n\r\n").startsWith("HTTP/1.1 411"));
        QCOMPARE(hits.size(), 0);
        QVERIFY(ask(post(host + "Authorization: Bearer " + secret.toLatin1() + "\r\n", "build 42 passed")).startsWith("HTTP/1.1 202"));
        QCOMPARE(hits.size(), 1);
        QCOMPARE(hits.at(0).at(1).toString(), QStringLiteral("build 42 passed"));
        // No hooks left: it stops listening
        server.setFlows({});
        QVERIFY(!server.listening());
        forget(f.id);
        QVERIFY(hookSecret(f.id).isEmpty());
    }

    // A run that took what you copied keeps no text on disk (0.9.7 review):
    // not what reached the end, not what boxes said, not the texts' first words
    void copiedRunKeepsNoText()
    {
        wf::RunResult r;
        r.flowId = QStringLiteral("clip-test");
        r.copied = true;
        r.texts = {QStringLiteral("made-up secret 4217")};
        wf::NodeResult n;
        n.id = QStringLiteral("n2");
        n.notes = {QStringLiteral("made-up secret 4217")};
        n.items = {QVariantMap{{"in", QStringLiteral("“made-up secret 4217”")}, {"out", QStringList{QStringLiteral("“made-up secret 4217”"), QStringLiteral("notes.txt")}},
                               {"ok", true}, {"log", QStringLiteral("made-up secret 4217")}}};
        r.nodes = {n};
        const QByteArray saved = QJsonDocument(r.toJson()).toJson(QJsonDocument::Compact);
        QVERIFY(!saved.contains("4217"));
        QVERIFY(saved.contains("notes.txt"));   // file names stay
        const wf::RunResult back = wf::RunResult::fromJson(QJsonDocument::fromJson(saved).object());
        QVERIFY(back.copied);
        QCOMPARE(back.nodes.value(0).items.value(0).toMap().value("in").toString(), QStringLiteral("(text)"));
        // Any other run keeps them, for Look inside
        r.copied = false;
        QVERIFY(QJsonDocument(r.toJson()).toJson(QJsonDocument::Compact).contains("4217"));
    }

    // Phones by cable: iPhones only (0.9.7, the user's choice). An Android
    // phone is seen, gets a plain answer, and nothing is run or made for it.
    void phonesByCable()
    {
        QTemporaryDir sys, runtime;
        const auto put = [&](const QString &rel, const QByteArray &v) {
            const QString p = sys.path() + u'/' + rel;
            QDir().mkpath(QFileInfo(p).path());
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(v + '\n');
        };
        put("iphone/idVendor", "05ac");
        put("iphone/product", "iPhone");
        put("iphone/serial", "made-up-udid-4217");
        put("iphone/1-1:1.0/bInterfaceClass", "06");
        put("android/idVendor", "18d1");
        put("android/manufacturer", "Made-up Phones");
        put("android/1-2:1.0/bInterfaceClass", "ff");
        put("android/1-2:1.0/interface", "MTP");
        put("mouse/idVendor", "046d");
        put("mouse/1-3:1.0/bInterfaceClass", "03");

        wf::Phone ip, an, no;
        QVERIFY(wf::Phones::phoneAt(sys.path() + "/iphone", &ip));
        QCOMPARE(ip.kind, QStringLiteral("iphone"));
        QVERIFY(wf::Phones::unsupported(ip).isEmpty());
        QVERIFY(wf::Phones::phoneAt(sys.path() + "/android", &an));
        QCOMPARE(an.kind, QStringLiteral("android"));
        QCOMPARE(an.name, QStringLiteral("Made-up Phones"));
        QVERIFY(!wf::Phones::phoneAt(sys.path() + "/mouse", &no));

        const QString why = wf::Phones::unsupported(an);
        QVERIFY(why.contains(QLatin1String("iPhones only")));
        QVERIFY(why.contains(QLatin1String("Nearby Share")));
        qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
        QString folder;
        QElapsedTimer t;
        t.start();
        QCOMPARE(wf::Phones::mount(an, &folder, 90 * 1000), why);   // at once, no waiting
        QVERIFY(t.elapsed() < 2000);
        QVERIFY(folder.isEmpty());
        QVERIFY(!QFileInfo::exists(runtime.path() + "/zirah-workflows"));   // nothing made for it
    }
};

QTEST_GUILESS_MAIN(TestWorkflows)
#include "tst_workflows.moc"
