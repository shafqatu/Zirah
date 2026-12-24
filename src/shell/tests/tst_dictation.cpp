// Voice typing's plain rules (dictationrules.h) and the engine's "agree
// twice" (src/captions/dictate.h).
//
//   make tests APP=dictation
#include "dictationrules.h"
#include "../../captions/dictate.h"

#include <QTest>

using Dictation::Mode;

namespace {
// English: the rules' own words; a language without them: nothing
QString english(const char *source, const char *) { return QString::fromUtf8(source); }
QString none(const char *, const char *) { return {}; }
QString french(const char *source, const char *)
{
    if (qstrcmp(source, "new line|next line") == 0) return QStringLiteral("nouvelle ligne|à la ligne");
    if (qstrcmp(source, "full stop|period") == 0) return QStringLiteral("point final|point");
    return {};
}
}   // namespace

class DictationTest : public QObject
{
    Q_OBJECT

private slots:
    void commands_data()
    {
        QTest::addColumn<QString>("before");
        QTest::addColumn<QString>("heard");
        QTest::addColumn<QString>("typed");
        const auto row = [](const char *name, const char *before, const char *heard, const char *typed) {
            QTest::addRow("%s", name) << QString::fromUtf8(before) << QString::fromUtf8(heard) << QString::fromUtf8(typed);
        };
        row("plain", "", "Hello there.", "Hello there.");
        row("after earlier words", "Hello there.", "How are you?", "Hello there. How are you?");
        row("full stop", "", "Hello world, full stop. How are you", "Hello world. How are you");
        row("full stop capitalises", "", "hello world full stop how are you", "hello world. How are you");
        row("comma", "", "Yes comma please", "Yes, please");
        row("question mark", "", "Are you coming question mark", "Are you coming?");
        row("new line", "", "Dear Sam, new line. Thanks for the letter.", "Dear Sam\nThanks for the letter.");
        row("new paragraph", "First part.", "New paragraph. second part", "First part.\n\nSecond part");
        row("fillers", "", "Um, so we, uh, go now", "So we go now");
        row("filler mid-sentence", "", "I went, uh, to the shop", "I went to the shop");
        row("doubled word", "", "I think the the meeting is is today", "I think the meeting is today");
        row("allowed double", "", "I know that that is right", "I know that that is right");
        row("numbers twice", "", "Call 5 5 5", "Call 5 5 5");
        row("scratch that", "", "I like cats. Scratch that. I like dogs.", "I like dogs.");
        row("scratch earlier", "One. Two words here.", "scratch that", "One.");
        row("scratch everything", "Just this.", "Scratch that.", "");
        row("mark at the start", "Hello", "full stop", "Hello.");
        row("mark with nothing before", "", "comma", "");
    }
    void commands()
    {
        QFETCH(QString, before);
        QFETCH(QString, heard);
        QFETCH(QString, typed);
        QCOMPARE(Dictation::apply(before, heard, Mode::Commands, false, english).text, typed);
    }

    void terminal()
    {
        // Never a new line (Enter) in a terminal; "send" is only a word
        QCOMPARE(Dictation::apply({}, QStringLiteral("ls minus l new line"), Mode::Commands, true, english).text, QStringLiteral("ls minus l"));
        QCOMPARE(Dictation::apply({}, QStringLiteral("git status send"), Mode::Commands, true, english).text, QStringLiteral("git status send"));
        QCOMPARE(Dictation::apply({}, QStringLiteral("echo hi new paragraph"), Mode::AsHeard, true, english).text, QStringLiteral("echo hi new paragraph"));
    }

    void asHeard()
    {
        QCOMPARE(Dictation::apply(QStringLiteral("Um."), QStringLiteral("Um, the the new line"), Mode::AsHeard, false, english).text,
                 QStringLiteral("Um. Um, the the new line"));
    }

    void tidiedRequests()
    {
        const Dictation::Step s = Dictation::apply({}, QStringLiteral("We meet Thursday. Make it shorter."), Mode::Tidied, false, english);
        QCOMPARE(s.text, QStringLiteral("We meet Thursday."));
        QCOMPARE(s.request, QStringLiteral("shorter"));
        // Only in Tidied
        QCOMPARE(Dictation::apply({}, QStringLiteral("as a list"), Mode::Commands, false, english).text, QStringLiteral("as a list"));
        QCOMPARE(Dictation::apply({}, QStringLiteral("eggs, milk, as a list"), Mode::Tidied, false, english).request, QStringLiteral("list"));
    }

    void otherLanguages()
    {
        // A language without its words: Whisper's own punctuation, nothing more
        QCOMPARE(Dictation::apply({}, QStringLiteral("Hola full stop"), Mode::Commands, false, none).text, QStringLiteral("Hola full stop"));
        QCOMPARE(Dictation::apply({}, QStringLiteral("Bonjour, nouvelle ligne. Merci point final"), Mode::Commands, false, french).text,
                 QStringLiteral("Bonjour\nMerci."));
    }

    void count()
    {
        QCOMPARE(Dictation::countWords(QStringLiteral("Hello world.\n\nHow are you?")), 5);
        QCOMPARE(Dictation::countWords(QStringLiteral(" , . ")), 0);
    }

    void agreeTwice()
    {
        using namespace zirah::dictate;
        Agreement a;
        // Nothing settled after one reading
        QCOMPARE(join(a.add(words("hello wor"))), std::string("hello wor"));
        QVERIFY(a.fixed.empty());
        // Two readings agree on "hello"
        QCOMPARE(join(a.add(words("Hello world how"))), std::string("Hello world how"));
        QCOMPARE(a.fixed.size(), size_t(1));
        // "world" agreed; the settled words never change, even when a reading says otherwise at the start
        a.add(words("Hello world how are"));
        QCOMPARE(join(a.fixed), std::string("Hello world how"));
        QCOMPARE(join(a.add(words("Jello world how are you"))), std::string("Hello world how are you"));
        QCOMPARE(join(a.fixed), std::string("Hello world how"));
        // Marks and case don't stop words agreeing
        QCOMPARE(plain("World,"), std::string("world"));
        QCOMPARE(plain("\xC2\xBFQu\xC3\xA9?"), std::string("qu\xC3\xA9"));
    }

    void engineMarks()
    {
        using namespace zirah::dictate;
        QCOMPARE(withoutMarks("[Music] Hello (laughs) there \xE2\x99\xAA"), std::string("Hello there"));
        QCOMPARE(withoutMarks("We (the three of us) went"), std::string("We (the three of us) went"));
        QVERIFY(invented("Thank you."));
        QVERIFY(invented("Thanks for watching!"));
        QVERIFY(!invented("Thank you for the letter."));
    }
};

QTEST_GUILESS_MAIN(DictationTest)
#include "tst_dictation.moc"
