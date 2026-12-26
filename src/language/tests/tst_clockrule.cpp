// 12 or 24 hours (clockrule.h): which languages' clocks are 12-hour, how the
// choice is read (0.9.8's "clock.24h" included) and the formats written.
#include "clockrule.h"
#include <QTest>

using namespace zirah::clockrule;

class ClockRule : public QObject
{
    Q_OBJECT
private slots:
    void languages_data()
    {
        QTest::addColumn<QString>("locale");
        QTest::addColumn<bool>("twelve");
        QTest::newRow("American English") << "en_US" << true;
        QTest::newRow("British English") << "en_GB" << false;
        QTest::newRow("German") << "de_DE" << false;
        QTest::newRow("Urdu") << "ur_PK" << true;
        QTest::newRow("Chinese") << "zh_CN" << false;
        QTest::newRow("French") << "fr_FR" << false;
        QTest::newRow("C") << "C" << false;
    }
    void languages()
    {
        QFETCH(QString, locale);
        QFETCH(bool, twelve);
        QCOMPARE(twelveHourLanguage(QLocale(locale)), twelve);
        QCOMPARE(twentyFour(QStringLiteral("auto"), QLocale(locale)), !twelve);
        // The person's own choice always wins
        QVERIFY(twentyFour(QStringLiteral("24"), QLocale(locale)));
        QVERIFY(!twentyFour(QStringLiteral("12"), QLocale(locale)));
    }
    void sessionLanguage()
    {
        // Formats chosen in Control Panel come first
        QVERIFY(twelveHourLanguage(timeLocale(QStringLiteral("en_US.UTF-8"))));
        QVERIFY(!twelveHourLanguage(timeLocale(QStringLiteral("de_DE.UTF-8"))));
        // Else the session's LANG: English put back after Urdu is C.UTF-8
        // (sessionlocale.h), the 24-hour clock of a computer nobody changed,
        // even in a program that started in Urdu (the combined check of 0.9.10 Beta)
        qunsetenv("LC_ALL");
        qunsetenv("LC_TIME");
        qputenv("LANG", "C.UTF-8");
        QVERIFY(!twelveHourLanguage(timeLocale(QString())));
        qputenv("LANG", "ur_PK.UTF-8");
        QVERIFY(twelveHourLanguage(timeLocale(QString())));
    }
    void choice()
    {
        // 0.9.9's own
        QCOMPARE(zirah::clockrule::choice(QStringLiteral("24")), QStringLiteral("24"));
        QCOMPARE(zirah::clockrule::choice(QStringLiteral("12"), true), QStringLiteral("12"));
        QCOMPARE(zirah::clockrule::choice(QStringLiteral("auto"), false), QStringLiteral("auto"));
        // 0.9.8's "clock.24h": true was everyone's default, so only false is a choice
        QCOMPARE(zirah::clockrule::choice({}, false), QStringLiteral("12"));
        QCOMPARE(zirah::clockrule::choice({}, true), QStringLiteral("auto"));
        QCOMPARE(zirah::clockrule::choice({}, {}), QStringLiteral("auto"));
        // Nonsense counts as no choice
        QCOMPARE(zirah::clockrule::choice(QStringLiteral("13"), QStringLiteral("no")), QStringLiteral("auto"));
    }
    void formats()
    {
        const QLocale us(QStringLiteral("en_US")), de(QStringLiteral("de_DE")), ur(QStringLiteral("ur_PK"));
        const QTime t(3, 16, 5);
        // (CLDR puts a narrow no-break space before AM)
        QCOMPARE(us.toString(t, format(false, us)), QStringLiteral("3:16\u202FAM"));
        QCOMPARE(de.toString(t, format(true, de)), QStringLiteral("03:16"));
        QCOMPARE(de.toString(t, format(true, de, false)), QStringLiteral("3:16"));
        QCOMPARE(us.toString(t, format(true, us)), QStringLiteral("03:16"));
        QCOMPARE(us.toString(t, format(false, us, true, true)), QStringLiteral("3:16:05\u202FAM"));
        QCOMPARE(de.toString(t, format(true, de, true, true)), QStringLiteral("03:16:05"));
        // A 24-hour language's person who chose 12 hours
        QVERIFY(de.toString(QTime(15, 16), format(false, de)).startsWith(QStringLiteral("3:16 ")));
        // 12 hours never carries seconds the language's short time might have
        QVERIFY(!format(false, ur).contains(QLatin1Char('s')));
        // What other languages get, for the record
        for (const char *name : {"ur_PK", "hi_IN", "ar_SA", "ar_EG", "ko_KR", "ja_JP", "zh_TW", "en_AU", "en_CA", "en_IN", "es_MX", "ps_AF", "fa_IR", "bn_BD"}) {
            const QLocale l{QLatin1String(name)};
            qInfo("%-6s %-14s auto: %s", name, qPrintable(l.timeFormat(QLocale::ShortFormat)), qPrintable(l.toString(QTime(15, 16), format(twentyFour(QStringLiteral("auto"), l), l))));
        }
    }
    void timeLocaleReadsTheSession()
    {
        qputenv("LC_ALL", "");
        qputenv("LC_TIME", "en_US.UTF-8");
        qputenv("LANG", "de_DE.UTF-8");
        QCOMPARE(timeLocale({}).name(), QStringLiteral("en_US"));
        QCOMPARE(timeLocale(QStringLiteral("de_DE.UTF-8")).name(), QStringLiteral("de_DE"));
        qputenv("LC_TIME", "");
        QCOMPARE(timeLocale({}).name(), QStringLiteral("de_DE"));
    }
};

QTEST_GUILESS_MAIN(ClockRule)
#include "tst_clockrule.moc"
