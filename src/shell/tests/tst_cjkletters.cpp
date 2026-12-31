// Which letters need the fonts for Chinese, Japanese and Korean (cjkletters.h):
// Zirah Remote offers the fonts once when such letters come (remotefonts.h).
//
//   make tests APP=cjkletters
#include "cjkletters.h"

#include <QTest>

using zirah::cjk::hasLetters;
using zirah::cjk::needsFonts;

class CjkLettersTest : public QObject
{
    Q_OBJECT

private slots:
    void texts_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("needs");
        const auto row = [](const char *name, const QString &text, bool needs) { QTest::newRow(name) << text << needs; };
        // Chinese, Japanese and Korean as people type them
        row("Chinese", QStringLiteral("你好，世界。"), true);
        row("Traditional Chinese", QStringLiteral("繁體中文"), true);
        row("Japanese kana and kanji", QStringLiteral("ありがとう、日本語"), true);
        row("katakana", QStringLiteral("カタカナ"), true);
        row("Korean", QStringLiteral("안녕하세요"), true);
        row("Hangul jamo", QStringLiteral("가"), true);
        row("Hangul compatibility jamo", QStringLiteral("ㄱㄴㄷ"), true);
        row("Bopomofo", QStringLiteral("ㄅㄆㄇㄈ"), true);
        row("CJK punctuation alone", QStringLiteral("「」"), true);
        row("an ideographic full stop", QStringLiteral("Done。"), true);
        row("fullwidth Latin", QStringLiteral("ＡＢＣ１２３"), true);
        row("fullwidth comma", QStringLiteral("a，b"), true);
        row("halfwidth katakana", QStringLiteral("ｶﾀｶﾅ"), true);
        row("halfwidth Hangul", QStringLiteral("ﾡﾢ"), true);
        row("vertical forms", QStringLiteral("︐︑"), true);
        row("CJK compatibility forms", QStringLiteral("︵︶"), true);
        row("enclosed CJK", QStringLiteral("㈠㉑"), true);
        row("CJK compatibility signs", QStringLiteral("㎏㎡"), true);
        row("Kangxi radicals", QStringLiteral("⼀⼆"), true);
        row("extension A", QStringLiteral("㐀"), true);
        row("extension B (two UTF-16 units)", QString::fromUcs4(U"\U00020000"), true);
        row("extension G", QString::fromUcs4(U"\U00030000"), true);
        row("a file name", QStringLiteral("報告書 2026.pdf"), true);
        row("at the end of a long copy", QString(100000, u'a') + QStringLiteral("字"), true);
        // Letters Zirah's own fonts have
        row("empty", QString(), false);
        row("English", QStringLiteral("Hello, world."), false);
        row("accents", QStringLiteral("Grüße, café, Ångström, Łódź"), false);
        row("Cyrillic", QStringLiteral("Привет"), false);
        row("Greek", QStringLiteral("Καλημέρα"), false);
        row("Arabic and Urdu", QStringLiteral("سلام، اردو"), false);
        row("Hindi", QStringLiteral("नमस्ते"), false);
        row("emoji", QStringLiteral("😀👍🎉"), false);
        row("emoji among the CJK signs", QStringLiteral("〰〽㊗㊙"), false);
        row("the ideographic space", QStringLiteral("a\u3000b"), false);
        row("Yijing hexagrams (DejaVu has them)", QStringLiteral("䷀䷁"), false);
        row("signs and arrows", QStringLiteral("→ ★ ✓ € ™ … “ ”"), false);
        row("a lone high surrogate", QString(QChar(0xD840)), false);
        row("a lone low surrogate", QString(QChar(0xDC00)), false);
        row("enclosed ideographic emoji (the emoji font has them)", QString::fromUcs4(U"\U0001F201\U0001F21A"), false);
    }
    void texts()
    {
        QFETCH(QString, text);
        QFETCH(bool, needs);
        QCOMPARE(hasLetters(text), needs);
    }

    void edges()
    {
        // Each block's first and last letter, and its neighbours outside
        const struct { char32_t first, last; } blocks[] = {
            {0x1100, 0x11FF}, {0x2E80, 0x2FDF}, {0x2FF0, 0x2FFF}, {0x3001, 0x302F}, {0x3031, 0x303C}, {0x303E, 0x3296},
            {0x3298, 0x3298}, {0x329A, 0x4DBF}, {0x4E00, 0x9FFF}, {0xA960, 0xA97F}, {0xAC00, 0xD7FF}, {0xF900, 0xFAFF},
            {0xFE10, 0xFE1F}, {0xFE30, 0xFE4F}, {0xFF01, 0xFFEE}, {0x20000, 0x3FFFD},
        };
        for (const auto &b : blocks) {
            QVERIFY2(needsFonts(b.first), qPrintable(QString::number(b.first, 16)));
            QVERIFY2(needsFonts(b.last), qPrintable(QString::number(b.last, 16)));
        }
        for (char32_t c : {0x10FFu, 0x1200u, 0x2E7Fu, 0x2FE0u, 0x2FEFu, 0x3000u, 0x3030u, 0x303Du, 0x3297u, 0x3299u, 0x4DC0u, 0x4DFFu,
                           0xA000u, 0xA95Fu, 0xA980u, 0xABFFu, 0xD800u, 0xE000u, 0xF8FFu, 0xFB00u, 0xFE0Fu, 0xFE20u, 0xFE2Fu,
                           0xFE50u, 0xFF00u, 0xFFEFu, 0xFFFDu, 0x1F600u, 0x1FFFFu, 0x3FFFEu, 0x40000u, 0xE0001u})
            QVERIFY2(!needsFonts(c), qPrintable(QString::number(c, 16)));
        // Every letter under U+1100 (Latin, Greek, Cyrillic, Arabic, Hebrew, Devanagari…)
        for (char32_t c = 0; c < 0x1100; ++c) QVERIFY(!needsFonts(c));
    }
};

QTEST_GUILESS_MAIN(CjkLettersTest)
#include "tst_cjkletters.moc"
