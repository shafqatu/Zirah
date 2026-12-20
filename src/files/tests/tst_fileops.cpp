// What Files' window does around a copy or a move (fileops.cpp): asks once
// about everything that's there already, before anything is touched; does what
// was answered for each; puts more copies in a line; and Undo brings back what
// was replaced.
#include "fileops.h"
#include "tst_sides.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QMimeData>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

class TestFileOps : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_home, m_other;
    std::unique_ptr<FileOps> m_ops;
    std::unique_ptr<QSignalSpy> m_done, m_asked;
    QString src, dst, far;

    static void put(const QString &path, const QByteArray &text)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(text);
    }
    static QByteArray get(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(not there)");
    }
    static QStringList names(const QString &dir)
    {
        return QDir(dir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name);
    }
    QStringList all(const QStringList &of) const
    {
        QStringList out;
        for (const QString &n : of) out << src + "/" + n;
        return out;
    }
    QVariantMap question() const { return m_asked->last().first().toMap(); }

  private slots:
    void init()
    {
        m_home = std::make_unique<QTemporaryDir>(QDir::homePath() + "/w-XXXXXX");
        m_other = std::make_unique<QTemporaryDir>(qEnvironmentVariable("FERRIX_TEST_OTHER_DISK", "/dev/shm") + "/ferrix-files-XXXXXX");
        QVERIFY(m_home->isValid() && m_other->isValid());
        src = m_home->filePath("from");
        dst = m_home->filePath("www");
        far = m_other->path();
        QVERIFY(QDir().mkpath(src) && QDir().mkpath(dst));
        m_ops = std::make_unique<FileOps>();
        m_done = std::make_unique<QSignalSpy>(m_ops.get(), &FileOps::done);
        m_asked = std::make_unique<QSignalSpy>(m_ops.get(), &FileOps::asked);
    }
    void cleanup()
    {
        m_asked.reset();
        m_done.reset();
        m_ops.reset();
        m_other.reset();
        m_home.reset();
    }

    void manyNewFilesAreCopiedWithoutAQuestion()
    {
        QStringList n;
        for (int i = 0; i < 40; ++i) { n << QString("photo %1.jpg").arg(i); put(src + "/" + n.last(), QByteArray::number(i)); }
        QCOMPARE(m_ops->copyTo(all(n), dst), QString());
        QTRY_COMPARE(m_done->size(), 1);
        QCOMPARE(m_asked->size(), 0);
        QCOMPARE(names(dst).size(), 40);
        QCOMPARE(get(dst + "/photo 39.jpg"), QByteArray("39"));
        QCOMPARE(names(src).size(), 40);
    }

    void oneQuestionForAllThatAreThere()
    {
        for (const char *n : {"a.txt", "b.txt", "c.txt", "d.txt"}) put(src + "/" + n, QByteArray("new ") + n);
        for (const char *n : {"a.txt", "b.txt", "c.txt"}) put(dst + "/" + n, QByteArray("old ") + n);
        m_ops->copyTo(all({"a.txt", "b.txt", "c.txt", "d.txt"}), dst);
        QTRY_COMPARE(m_asked->size(), 1);
        // Nothing has been touched yet, not even the one that's new
        QCOMPARE(names(dst), QStringList({"a.txt", "b.txt", "c.txt"}));
        QCOMPARE(get(dst + "/a.txt"), QByteArray("old a.txt"));
        QCOMPARE(m_done->size(), 0);
        QCOMPARE(question().value("count").toInt(), 4);
        QCOMPARE(question().value("others").toInt(), 1);
        QCOMPARE(question().value("items").toList().size(), 3);
        QCOMPARE(question().value("trash").toBool(), true);
        QCOMPARE(question().value("moving").toBool(), false);
        QCOMPARE(question().value("to").toMap().value("name").toString(), QString("www"));
        // One kept both, one skipped, the rest replaced
        m_ops->answer("replace", {{src + "/a.txt", "both"}, {src + "/b.txt", "skip"}});
        QTRY_COMPARE(m_done->size(), 1);
        QCOMPARE(m_asked->size(), 1);
        QCOMPARE(names(dst), QStringList({"a 2.txt", "a.txt", "b.txt", "c.txt", "d.txt"}));
        QCOMPARE(get(dst + "/a.txt"), QByteArray("old a.txt"));
        QCOMPARE(get(dst + "/a 2.txt"), QByteArray("new a.txt"));
        QCOMPARE(get(dst + "/b.txt"), QByteArray("old b.txt"));
        QCOMPARE(get(dst + "/c.txt"), QByteArray("new c.txt"));
        QCOMPARE(get(dst + "/d.txt"), QByteArray("new d.txt"));
        // Undo: the copies go, and what they replaced is back
        m_ops->undo();
        QCOMPARE(names(dst), QStringList({"a.txt", "b.txt", "c.txt"}));
        QCOMPARE(get(dst + "/c.txt"), QByteArray("old c.txt"));
        QCOMPARE(names(src).size(), 4);
    }

    void cancelTouchesNothing()
    {
        put(src + "/a.txt", "new");
        put(src + "/b.txt", "new");
        put(dst + "/a.txt", "old");
        m_ops->copyTo(all({"a.txt", "b.txt"}), dst);
        QTRY_COMPARE(m_asked->size(), 1);
        m_ops->cancelAnswer();
        QTest::qWait(100);
        QCOMPARE(m_ops->busy(), false);
        QCOMPARE(names(dst), QStringList({"a.txt"}));
        QCOMPARE(get(dst + "/a.txt"), QByteArray("old"));
        QCOMPARE(m_ops->undoText(), QString());
        // (and the next copy isn't held up by it)
        m_ops->copyTo(all({"b.txt"}), dst);
        QTRY_COMPARE(m_done->size(), 1);
        QCOMPARE(names(dst), QStringList({"a.txt", "b.txt"}));
    }

    void cutAndCancelledCanStillBePasted()
    {
        put(src + "/a.txt", "new");
        put(dst + "/a.txt", "old");
        m_ops->cut(all({"a.txt"}));
        m_ops->paste(dst);
        QTRY_COMPARE(m_asked->size(), 1);
        QCOMPARE(question().value("moving").toBool(), true);
        m_ops->cancelAnswer();
        QCOMPARE(get(src + "/a.txt"), QByteArray("new"));
        QVERIFY(m_ops->canPaste());
        const QString else_ = m_home->filePath("else");
        QVERIFY(QDir().mkpath(else_));
        m_ops->paste(else_);
        QTRY_COMPARE(m_done->size(), 1);
        QCOMPARE(get(else_ + "/a.txt"), QByteArray("new"));
        QCOMPARE(names(src), QStringList());
    }

    void moreCopiesWaitInALine()
    {
        put(src + "/a.txt", "new");
        put(src + "/b.txt", "b");
        put(src + "/c.txt", "c");
        put(src + "/d.txt", "d");
        put(dst + "/a.txt", "old");
        m_ops->copyTo(all({"a.txt"}), dst);
        m_ops->copyTo(all({"b.txt", "c.txt"}), dst);   // while the first is looked at
        m_ops->copyTo(all({"d.txt"}), dst);
        QCOMPARE(m_ops->nextJobs().size(), 2);
        QTRY_COMPARE(m_asked->size(), 1);
        QTest::qWait(50);
        QCOMPARE(m_ops->nextJobs().size(), 2);           // they wait for the answer too
        QCOMPARE(names(dst), QStringList({"a.txt"}));
        m_ops->dropNext(1);                            // (not d.txt after all)
        QCOMPARE(m_ops->nextJobs().size(), 1);
        m_ops->answer("replace", {});
        QTRY_COMPARE(m_done->size(), 2);
        QCOMPARE(m_ops->nextJobs().size(), 0);
        QCOMPARE(names(dst), QStringList({"a.txt", "b.txt", "c.txt"}));
        QCOMPARE(get(dst + "/a.txt"), QByteArray("new"));
        // Each is undone on its own, the last one first
        m_ops->undo();
        QCOMPARE(names(dst), QStringList({"a.txt"}));
        m_ops->undo();
        QCOMPARE(get(dst + "/a.txt"), QByteArray("old"));
    }

    void skippingEverythingGoesOnWithTheNext()
    {
        put(src + "/a.txt", "new");
        put(src + "/b.txt", "b");
        put(dst + "/a.txt", "old");
        m_ops->copyTo(all({"a.txt"}), dst);
        m_ops->copyTo(all({"b.txt"}), dst);
        QTRY_COMPARE(m_asked->size(), 1);
        m_ops->answer("skip", {});
        QTRY_COMPARE(m_done->size(), 2);
        QCOMPARE(get(dst + "/a.txt"), QByteArray("old"));
        QCOMPARE(get(dst + "/b.txt"), QByteArray("b"));
    }

    void movedAndReplacedComesBackWithUndo()
    {
        put(src + "/a.txt", "new");
        put(dst + "/a.txt", "old");
        m_ops->moveTo(all({"a.txt"}), dst);
        QTRY_COMPARE(m_asked->size(), 1);
        m_ops->answer("replace", {});
        QTRY_COMPARE(m_done->size(), 1);
        QCOMPARE(get(dst + "/a.txt"), QByteArray("new"));
        QCOMPARE(names(src), QStringList());
        m_ops->undo();
        QCOMPARE(get(src + "/a.txt"), QByteArray("new"));
        QCOMPARE(get(dst + "/a.txt"), QByteArray("old"));
    }

    void draggedToAnotherDiskTheOriginalStays()
    {
        put(src + "/a.txt", "mine");
        put(src + "/b.txt", "mine too");
        QCOMPARE(m_ops->transfer(all({"a.txt", "b.txt"}), far), QString());
        QTRY_COMPARE(m_done->size(), 1);
        QCOMPARE(names(far), QStringList({"a.txt", "b.txt"}));
        QCOMPARE(get(src + "/a.txt"), QByteArray("mine"));
        QCOMPARE(get(src + "/b.txt"), QByteArray("mine too"));
    }

    void whereThereIsNoTrashItSaysSo()
    {
        put(src + "/a.txt", "new");
        put(far + "/a.txt", "old");
        m_ops->copyTo(all({"a.txt"}), far);
        QTRY_COMPARE(m_asked->size(), 1);
        QCOMPARE(question().value("trash").toBool(), false);
        m_ops->answer("replace", {});
        QTRY_COMPARE(m_done->size(), 1);
        QCOMPARE(get(far + "/a.txt"), QByteArray("new"));
        QCOMPARE(names(far), QStringList({"a.txt"}));
    }

    void aWindowWithoutTheQuestionKeepsBoth()
    {
        m_asked.reset();   // (as an app's Open and Save: nobody listens)
        put(src + "/a.txt", "new");
        put(dst + "/a.txt", "old");
        m_ops->copyTo(all({"a.txt"}), dst);
        QTRY_COMPARE(m_done->size(), 1);
        QCOMPARE(get(dst + "/a.txt"), QByteArray("old"));
        QCOMPARE(get(dst + "/a 2.txt"), QByteArray("new"));
    }
};

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QTEST_SET_MAIN_SOURCE_PATH
    TestFileOps ops;
    TestSides sides;
    const int failed = QTest::qExec(&ops, argc, argv);
    return failed + QTest::qExec(&sides, argc, argv);
}
#include "tst_fileops.moc"
