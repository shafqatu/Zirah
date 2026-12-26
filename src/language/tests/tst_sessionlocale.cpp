// The session's LANG (sessionlocale.h): a language without its country gets
// one, English alone stays the computer's plain English, and what this
// computer doesn't have is passed over. Every language Zirah speaks maps to a
// locale Zirah makes (glibc's SUPPORTED list and Zirah's own).
#include "sessionlocale.h"

#include <QDir>
#include <QFile>
#include <QSet>
#include <QTest>

using namespace zirah::sessionlocale;

class SessionLocale : public QObject
{
    Q_OBJECT

    // The locales Zirah offers and the sealed image makes, in their full names
    static QSet<QString> supported()
    {
        QSet<QString> out;
        for (const QString &name : {QStringLiteral("/usr/share/i18n/SUPPORTED"), QStringLiteral(ZIRAH_SOURCE_DIR "/mkosi/mkosi.extra/usr/share/zirah/SUPPORTED")}) {
            QFile f(name);
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
            for (const QString &line : QString::fromUtf8(f.readAll()).split(u'\n'))
                if (line.endsWith(QLatin1String(".UTF-8 UTF-8")) || line.contains(QLatin1String(".UTF-8@"))) out << line.section(u' ', 0, 0);
        }
        return out;
    }

private slots:
    void chosen_data()
    {
        QTest::addColumn<QString>("languages");
        QTest::addColumn<QString>("formats");
        QTest::addColumn<QStringList>("here");      // what this computer has besides C.UTF-8
        QTest::addColumn<QString>("lang");
        const QStringList all{"en_US.UTF-8", "en_GB.UTF-8", "ur_PK.UTF-8", "ur_IN.UTF-8", "ps_PK.UTF-8", "pt_PT.UTF-8", "pt_BR.UTF-8",
                              "de_DE.UTF-8", "fr_FR.UTF-8", "sr_RS.UTF-8@latin"};
        QTest::newRow("nothing chosen") << "" << "" << all << "";
        // The combined check's: Urdu added, English put first again, Urdu taken out
        QTest::newRow("English alone") << "en" << "" << all << "C.UTF-8";
        QTest::newRow("English, then Urdu") << "en:ur_PK" << "" << all << "C.UTF-8";
        QTest::newRow("English with British formats") << "en" << "en_GB.UTF-8" << all << "en_GB.UTF-8";
        QTest::newRow("English with German formats") << "en" << "de_DE.UTF-8" << all << "en_US.UTF-8";
        QTest::newRow("English with German formats, no en_US") << "en" << "de_DE.UTF-8" << QStringList{"de_DE.UTF-8"} << "C.UTF-8";
        QTest::newRow("American English") << "en_US:ur_PK" << "" << all << "en_US.UTF-8";
        QTest::newRow("Urdu first") << "ur_PK:en" << "" << all << "ur_PK.UTF-8";
        QTest::newRow("Urdu, not made") << "ur_PK:en" << "" << QStringList{} << "C.UTF-8";
        QTest::newRow("Urdu alone") << "ur" << "" << all << "ur_PK.UTF-8";
        QTest::newRow("Urdu with India's formats") << "ur" << "ur_IN.UTF-8" << all << "ur_IN.UTF-8";
        QTest::newRow("Urdu with Hindi formats") << "ur" << "hi_IN.UTF-8" << all << "ur_IN.UTF-8";
        QTest::newRow("Pashto alone") << "ps" << "" << all << "ps_PK.UTF-8";
        QTest::newRow("Portuguese alone") << "pt" << "" << all << "pt_PT.UTF-8";
        QTest::newRow("Portuguese with Brazil's formats") << "pt" << "pt_BR.UTF-8" << all << "pt_BR.UTF-8";
        QTest::newRow("German alone, not made") << "de" << "" << QStringList{"fr_FR.UTF-8"} << "C.UTF-8";
        QTest::newRow("Serbian in Latin letters") << "sr_RS@latin" << "" << all << "sr_RS.UTF-8@latin";
    }
    void chosen()
    {
        QFETCH(QString, languages);
        QFETCH(QString, formats);
        QFETCH(QStringList, here);
        QFETCH(QString, lang);
        QCOMPARE(zirah::sessionlocale::lang(languages, formats, [&](const QString &c) { return here.contains(c); }), lang);
    }

    // English and each of the 34 languages Zirah is translated into, alone or
    // as Control Panel adds it
    // (with its country), names a locale Zirah makes, never plain C
    void everyLanguage()
    {
        const QSet<QString> made = supported();
        if (made.isEmpty()) QSKIP("no /usr/share/i18n/SUPPORTED here (Debian's locales package)");
        QStringList codes{QStringLiteral("en")};
        for (const QString &d : QDir(QStringLiteral(ZIRAH_SOURCE_DIR "/src/language/translations")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) codes << d;
        QCOMPARE(codes.size(), 35);
        for (const QString &code : std::as_const(codes)) {
            const QString bare = code.section(u'_', 0, 0);
            for (const QString &asked : {bare, usual(bare), code}) {
                const QString l = zirah::sessionlocale::lang(asked, QString(), [&](const QString &c) { return made.contains(c); });
                if (asked == QLatin1String("en")) {
                    QCOMPARE(l, QStringLiteral("C.UTF-8"));
                    continue;
                }
                QVERIFY2(made.contains(l), qPrintable(asked + QStringLiteral(" → ") + l));
                QVERIFY2(l.startsWith(bare + u'_'), qPrintable(asked + QStringLiteral(" → ") + l));
            }
        }
    }
};

QTEST_GUILESS_MAIN(SessionLocale)
#include "tst_sessionlocale.moc"
