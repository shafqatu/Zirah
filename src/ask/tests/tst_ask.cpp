// The chat window's pure parts: fitting files to what the model reads at once
// (fitting.h) and whole chats from the history's entries (aichats.h)
#include "aichats.h"
#include "fitting.h"

#include <QTest>

class AskTests : public QObject
{
    Q_OBJECT
private slots:
    void wordsLeaveOutSmallOnes()
    {
        const QSet<QString> w = fitting::words(QStringLiteral("When should I plant the peas and carrots?"));
        QVERIFY(w.contains(QStringLiteral("plant")));
        QVERIFY(w.contains(QStringLiteral("pea")) || w.contains(QStringLiteral("peas")));
        QVERIFY(!w.contains(QStringLiteral("the")));
        QVERIFY(!w.contains(QStringLiteral("i")));
    }
    void wholeWhenItFits()
    {
        const QList<fitting::File> files{{QStringLiteral("a.txt"), {QStringLiteral("short words")}, QString()}};
        const QList<fitting::Fit> f = fitting::fit(files, QStringLiteral("anything"), 1000);
        QCOMPARE(f.size(), 1);
        QCOMPARE(f[0].how, QStringLiteral("whole"));
        QCOMPARE(f[0].text, QStringLiteral("short words"));
    }
    void pagesAreLabelled()
    {
        const fitting::File f{QStringLiteral("b.pdf"), {QStringLiteral("one"), QStringLiteral("two")}, QStringLiteral("page")};
        const QString t = fitting::wholeText(f);
        QVERIFY(t.contains(QStringLiteral("[page 1]")));
        QVERIFY(t.contains(QStringLiteral("[page 2]")));
    }
    void longFileGivesMatchingParts()
    {
        // A long book: the part about carrots is the one that goes in
        QStringList pages;
        for (int i = 0; i < 40; ++i) pages << QString(QStringLiteral("Filler about tomatoes and greenhouses, page %1. ").arg(i)).repeated(20);
        pages[23] = QStringLiteral("Carrots like deep sandy soil; sow carrots thinly in April. ").repeated(10);
        const QList<fitting::File> files{{QStringLiteral("book.pdf"), pages, QStringLiteral("page")}};
        const QList<fitting::Fit> f = fitting::fit(files, QStringLiteral("When do I sow carrots?"), 3000);
        QCOMPARE(f[0].how, QStringLiteral("parts"));
        QVERIFY(f[0].chars <= 3000);
        QVERIFY(f[0].text.contains(QStringLiteral("Carrots like deep sandy soil")));
        QVERIFY(f[0].text.contains(QStringLiteral("[page 24]")));
    }
    void nothingMatchesTakesTheStart()
    {
        QStringList pages;
        for (int i = 0; i < 30; ++i) pages << QStringLiteral("Lorem ipsum dolor sit amet. ").repeated(30);
        const QList<fitting::File> files{{QStringLiteral("x.txt"), pages, QString()}};
        const QList<fitting::Fit> f = fitting::fit(files, QStringLiteral("quantum chromodynamics"), 2000);
        QCOMPARE(f[0].how, QStringLiteral("parts"));
        QVERIFY(!f[0].text.isEmpty());
        QVERIFY(f[0].text.startsWith(QStringLiteral("Lorem")));
    }
    void smallFilesFirst()
    {
        // The small one whole, the big one the rest of the room
        const QList<fitting::File> files{{QStringLiteral("big.txt"), {QStringLiteral("big words here. ").repeated(500)}, QString()},
                                         {QStringLiteral("small.txt"), {QStringLiteral("tiny")}, QString()}};
        const QList<fitting::Fit> f = fitting::fit(files, QStringLiteral("words"), 2000);
        QCOMPARE(f[1].how, QStringLiteral("whole"));
        QCOMPARE(f[0].how, QStringLiteral("parts"));
        QVERIFY(f[0].chars + f[1].chars <= 2000);
    }
    void noRoomLeft()
    {
        const QList<fitting::File> files{{QStringLiteral("a.txt"), {QStringLiteral("x").repeated(5000)}, QString()}};
        QCOMPARE(fitting::fit(files, QStringLiteral("x"), 100)[0].how, QStringLiteral("none"));
    }

    void keeping()
    {
        QCOMPARE(aichats::deletesAt(1000, 7, false), qint64(1000 + 7 * 86400));
        QCOMPARE(aichats::deletesAt(1000, 7, true), qint64(0));
        QCOMPARE(aichats::deletesAt(1000, aichats::kUntilDeleted, false), qint64(0));
        QVERIFY(aichats::goesNow({{"deletesAt", 500}}, 7, 600));
        QVERIFY(!aichats::goesNow({{"deletesAt", 700}}, 7, 600));
        QVERIFY(!aichats::goesNow({{"deletesAt", 0}}, -1, 600));
        QVERIFY(!aichats::goesNow({{"deletesAt", 500}, {"keep", true}}, 7, 600));
        QVERIFY(aichats::goesNow({{"deletesAt", 0}}, 0, 600));
    }
    void titles()
    {
        QCOMPARE(aichats::titleFrom(QStringLiteral("  Why does my laptop get warm? ")), QStringLiteral("Why does my laptop get warm?"));
        const QString t = aichats::titleFrom(QStringLiteral("Please write a cover letter for the library assistant job at the town library"));
        QVERIFY(t.size() <= 49);
        QVERIFY(t.endsWith(QStringLiteral("…")));
        QVERIFY(!t.contains(QStringLiteral("  ")));
    }
    void oldAnswerIsAChat()
    {
        const QVariantMap e{{"id", "abc"}, {"question", "What is a black hole?"}, {"answer", "A place where gravity is so strong…"}, {"t", 1700000000},
                            {"model", "qwen3-4b"}, {"modelName", "Qwen3 4B"}};
        const QVariantMap c = aichats::chatFromAnswer(e);
        QCOMPARE(c.value("id").toString(), QStringLiteral("abc"));
        QCOMPARE(c.value("single").toBool(), true);
        const QVariantList turns = c.value("turns").toList();
        QCOMPARE(turns.size(), 1);
        QCOMPARE(turns[0].toMap().value("q").toString(), QStringLiteral("What is a black hole?"));
        QVERIFY(aichats::wordsOf(c).contains(QStringLiteral("gravity")));
    }
    void snippets()
    {
        const QString text = QStringLiteral("Lots of words before. ").repeated(10) + QStringLiteral("Your tax letter says you owe nothing. ") + QStringLiteral("And after. ").repeated(10);
        const QString s = aichats::snippetAround(text, QStringLiteral("tax"));
        QVERIFY(s.contains(QStringLiteral("tax letter")));
        QVERIFY(s.size() <= 100);
    }
    void groups()
    {
        const QDate today(2026, 12, 21);
        const qint64 noon = QDateTime(today, QTime(12, 0)).toSecsSinceEpoch();
        QCOMPARE(aichats::groupOf(noon, today), QStringLiteral("today"));
        QCOMPARE(aichats::groupOf(noon - 86400, today), QStringLiteral("yesterday"));
        QCOMPARE(aichats::groupOf(noon - 3 * 86400, today), QStringLiteral("week"));
        QCOMPARE(aichats::groupOf(noon - 12 * 86400, today), QStringLiteral("month"));
        QCOMPARE(aichats::groupOf(noon - 60 * 86400, today), QStringLiteral("2026-10"));
    }
};

QTEST_GUILESS_MAIN(AskTests)
#include "tst_ask.moc"
