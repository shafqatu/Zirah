// Tests of "Open it just this once"'s rules (make tests APP=once): where a
// file came from, what's asked about, what a once-locker's files look like,
// and the diary.
#include "made.h"
#include "once.h"
#include "store.h"

#include <QDateTime>
#include <QTemporaryDir>
#include <QTest>

using namespace zirah::once;

class OnceTests : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

    QString file(const QString &name, const QByteArray &data)
    {
        const QString path = m_dir.filePath(name);
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) qFatal("can't write %s", qPrintable(path));
        f.write(data);
        return path;
    }
    // A zip's list of parts, with nothing in them
    static QByteArray zip(const QList<QByteArray> &names)
    {
        auto le = [](quint32 v, int n) { QByteArray b; for (int i = 0; i < n; ++i) b.append(char(v >> (8 * i))); return b; };
        QByteArray out, dir;
        for (const QByteArray &n : names) {
            const quint32 at = quint32(out.size());
            out += QByteArray("PK\x03\x04", 4) + le(20, 2) + le(0, 2) + le(0, 2) + le(0, 4) + le(0, 4) + le(0, 4) + le(0, 4) + le(quint32(n.size()), 2) + le(0, 2) + n;
            dir += QByteArray("PK\x01\x02", 4) + le(20, 2) + le(20, 2) + le(0, 2) + le(0, 2) + le(0, 4) + le(0, 4) + le(0, 4) + le(0, 4) + le(quint32(n.size()), 2)
                   + le(0, 2) + le(0, 2) + le(0, 2) + le(0, 2) + le(0, 4) + le(at, 4) + n;
        }
        const quint32 start = quint32(out.size());
        out += dir + QByteArray("PK\x05\x06", 4) + le(0, 4) + le(quint32(names.size()), 2) + le(quint32(names.size()), 2) + le(quint32(dir.size()), 4) + le(start, 4) + le(0, 2);
        return out;
    }

private slots:
    void kinds()
    {
        QCOMPARE(kindOf("https://share-files.example/x"), Kind::Link);
        QCOMPARE(kindOf("ftp://share-files.example/x"), Kind::None);
        QCOMPARE(kindOf(m_dir.path()), Kind::None);
        QCOMPARE(kindOf(m_dir.filePath("gone.pdf")), Kind::None);
        QCOMPARE(kindOf(file("run.bat", "echo\r\n")), Kind::Windows);
        QCOMPARE(kindOf(file("a.deb", "!<arch>\ndebian-binary   ")), Kind::Linux);
        QCOMPARE(kindOf(file("do.sh", "#!/bin/sh\necho\n")), Kind::Linux);
        QCOMPARE(kindOf(file("letter.txt", "Dear")), Kind::Document);
        qputenv("ZIRAH_ONCE", "0123abcd");   // inside one, nothing is offered again
        QVERIFY(!canOpen(m_dir.filePath("letter.txt")));
        qunsetenv("ZIRAH_ONCE");
        QVERIFY(canOpen(m_dir.filePath("letter.txt")));
    }

    void macros()
    {
        QVERIFY(hasMacros(file("a.docm", zip({"[Content_Types].xml", "word/document.xml", "word/vbaProject.bin"}))));
        QVERIFY(!hasMacros(file("a.docx", zip({"[Content_Types].xml", "word/document.xml"}))));
        QVERIFY(hasMacros(file("b.ods", zip({"mimetype", "Basic/Standard/Module1.xml"}))));
        QVERIFY(!hasMacros(file("c.ods", zip({"mimetype", "Basic/script-lc.xml"}))));
        QVERIFY(hasMacros(file("d.odt", zip({"mimetype", "Scripts/python/x.py"}))));
        QByteArray ole("\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1", 8);
        ole.append(QByteArray(3000, '\0'));
        QVERIFY(!hasMacros(file("old.doc", ole)));
        for (const char c : QByteArray("_VBA_PROJECT")) ole.append(c).append('\0');
        QVERIFY(hasMacros(file("old2.doc", ole)));
        // Broken lists are no macros, and no crash
        QByteArray bad = zip({"word/vbaProject.bin"});
        bad.chop(10);
        QVERIFY(!hasMacros(file("bad.docm", bad)));
        QVERIFY(!hasMacros(file("short.docm", QByteArray("PK\x03\x04", 4))));
    }

    void marks()
    {
        const QString a = file("m.pdf", "%PDF-1.4"), b = file("n.pdf", "%PDF-1.4");
        markDownloaded(a, "https://me:secret@www.tinytasks.example/get?key=1#x", "https://tinytasks.example/", "Firefox");
        if (readMark(a, kMarkSavedBy).isEmpty()) QSKIP("this disk keeps no marks");
        const Origin o = originOf(a);
        QCOMPARE(o.site(), QString("tinytasks.example"));
        QVERIFY(!o.url.contains("secret") && !o.url.contains("key"));
        copyMarks(a, b);
        QCOMPARE(originOf(b).savedBy, QString("Firefox"));
        markMail(b, "Accounts Team <a@example.com>", true);
        QVERIFY(originOf(b).newSender);
        setMark(b, kMarkSavedBy, "x\ny");
        QCOMPARE(originOf(b).savedBy, QString("x y"));
    }

    void opened()
    {
        const QString a = file("o.txt", "one");
        rememberOpened(a);
        if (readMark(a, kMarkOpened).isEmpty()) QSKIP("this disk keeps no marks");
        QVERIFY(openedNormally(a));
        file("o.txt", "another");
        QVERIFY(!openedNormally(a));   // another file under the same name is asked about again
    }

    void looks()
    {
        QVERIFY(!lookAt(file("plain.pdf", "%PDF-1.4\n1 0 obj << /Type /Catalog >> endobj\n%%EOF")).warn);
        QVERIFY(lookAt(file("js.pdf", "%PDF-1.4\n1 0 obj << /OpenAction << /S /JavaScript /JS (app.alert(1)) >> >> endobj")).warn);
        QVERIFY(lookAt(file("hidden.pdf", "%PDF-1.4\n1 0 obj << /S /J#61vaScript >> endobj")).warn);
        QByteArray packed = qCompress(QByteArray("<< /S /Launch /F (cmd.exe) >>"));
        packed.remove(0, 4);
        QVERIFY(lookAt(file("packed.pdf", "%PDF-1.5\n4 0 obj << /Type /ObjStm /Filter /FlateDecode >> stream\n" + packed + "\nendstream endobj")).warn);
        QVERIFY(lookAt(file("note.pdf", QByteArray("\x7f" "ELF\x02\x01\x01\0\0\0\0\0\0\0\0\0\x02\0\x3e\0", 20))).warn);
        QVERIFY(lookAt(file("photo.jpg", "#!/bin/sh\nrm\n")).warn);
        QVERIFY(lookAt(file("setup.js", "var a;")).warn);
        QVERIFY(lookAt(file("macros.docm", zip({"[Content_Types].xml", "word/vbaProject.bin"}))).warn);
        QVERIFY(lookAt(file("two.zip", zip({"a.txt", "b/run.exe"}))).warn);
        QVERIFY(!lookAt(file("one.zip", zip({"a.txt", "b/c.txt"}))).warn);
        QVERIFY(!lookAt(file("notes.txt", "hello")).warn);
        QVERIFY(!lookAt(file("table.csv", "a,b\n1,2\n")).warn);
        QVERIFY(!lookAt(file("pic.png", QByteArray("\x89PNG\r\n\x1a\n", 8) + QByteArray(64, '\0'))).warn);
    }

    void gathers()
    {
        const QString home = m_dir.filePath("home");
        file("home/Downloads/given.pdf", "%PDF-1.4 given");
        const QString given = home + "/Downloads/given.pdf", stamp = fileStamp(given);
        file("home/Documents/made here.txt", "new");
        file("home/Documents/deep/er/table.csv", "1");
        file("home/top.txt", "top");
        file("home/.config/hidden.txt", "no");
        file("home/Downloads/empty.part", "");
        QFile::link("/etc/passwd", home + "/Documents/link.txt");
        const QList<Made> made = gather(home, {"Downloads", "Documents"}, m_dir.filePath("made"), given, stamp);
        QStringList names;
        for (const Made &m : made) {
            names << m.name;
            QCOMPARE(m.bytes, m.name == "table.csv" ? 1 : 3);
        }
        names.sort();
        QCOMPARE(names, QStringList({"made here.txt", "table.csv", "top.txt"}));
        QVERIFY(QFile::exists(given));
        QVERIFY(QFile::exists(m_dir.filePath("made/table.csv")));
        // Saved over, the file that was opened is one it made
        QFile f(given);
        QVERIFY(f.open(QIODevice::Append));
        f.write("changed");
        f.close();
        QCOMPARE(gather(home, {"Downloads"}, m_dir.filePath("made"), given, stamp).size(), 1);
        // From an archive: only what has changed since is something it made
        file("home/Documents/from zip.txt", "old");
        QFile old(home + "/Documents/from zip.txt");
        QVERIFY(old.open(QIODevice::ReadWrite) && old.setFileTime(QDateTime::currentDateTime().addDays(-3), QFileDevice::FileModificationTime));
        old.close();
        file("home/Documents/changed.txt", "new");
        const QList<Made> since = gather(home, {"Documents"}, m_dir.filePath("made"), given, stamp, QDateTime::currentSecsSinceEpoch() - 60);
        QCOMPARE(since.size(), 1);
        QCOMPARE(since.first().name, QString("changed.txt"));
    }

    void diary()
    {
        qputenv("HOME", m_dir.path().toUtf8());
        const double now = double(QDateTime::currentSecsSinceEpoch());
        QVERIFY(addToDiary({{"id", "00000001"}, {"ended", now - 31 * 86400.0}, {"kept", QJsonArray()}}));
        QVERIFY(addToDiary({{"id", "00000002"}, {"ended", now}, {"kept", QJsonArray()}}));
        QJsonArray list = readJson(diaryPath()).array();
        QCOMPARE(list.size(), 1);   // older than 30 days goes
        QVERIFY(noteKept("00000002", "licence.pdf"));
        QCOMPARE(readJson(diaryPath()).array().at(0).toObject().value("kept").toArray().at(0).toString(), QString("licence.pdf"));
        QVERIFY(validId("0123abcd") && !validId("../../x") && !validId("0123ABCD") && !validId("0123abcd9"));
    }
};
QTEST_GUILESS_MAIN(OnceTests)
#include "tst_once.moc"
