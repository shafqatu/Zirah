// Tests of Zirah's spelling service: the checker with tiny lists of our own
// (tests/lists), Debian's English when the computer has it, "Words I added"
// kept in step with Office's and Firefox's lists, and the socket's answers.
//   ninja zirah-spell-tests && src/spell/zirah-spell-tests
#include "engine.h"
#include "server.h"
#include "words.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace zirah::spell;

namespace
{
void write(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(text);
}
QByteArray read(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
}   // namespace

class SpellTest : public QObject
{
    Q_OBJECT

private slots:
    void worth()
    {
        QVERIFY(Engine::worthChecking(QStringLiteral("hello")));
        QVERIFY(Engine::worthChecking(QStringLiteral("Grüße")));
        QVERIFY(Engine::worthChecking(QStringLiteral("don’t")));
        QVERIFY(!Engine::worthChecking(QStringLiteral("a")));
        QVERIFY(!Engine::worthChecking(QStringLiteral("NATO")));
        QVERIFY(!Engine::worthChecking(QStringLiteral("iPhone")));
        QVERIFY(!Engine::worthChecking(QStringLiteral("abc123")));
        QVERIFY(!Engine::worthChecking(QStringLiteral("helloسلام")));
    }

    void oneLanguage()
    {
        Engine e(QStringLiteral(ZIRAH_SPELL_TEST_LISTS));
        e.setLanguages({QStringLiteral("en_US")}, QString());
        QVERIFY(e.right(QStringLiteral("hello")));
        QVERIFY(e.right(QStringLiteral("Hello")));   // a capital at the start of a sentence
        QVERIFY(!e.right(QStringLiteral("recieve")));
        QVERIFY(e.suggest(QStringLiteral("recieve")).contains(QStringLiteral("receive")));
        QCOMPARE(e.checkedIn(QStringLiteral("recieve")), QStringList{QStringLiteral("English (US)")});
        // Letters no list of theirs is written in: never marked
        QVERIFY(e.right(QStringLiteral("привет")));
        QVERIFY(e.right(QStringLiteral("سلامم")));
        const QJsonArray d = e.describe();
        QCOMPARE(d.size(), 1);
        QCOMPARE(d.at(0).toObject().value("state").toString(), QStringLiteral("ready"));
    }

    void twoLanguages()
    {
        Engine e(QStringLiteral(ZIRAH_SPELL_TEST_LISTS));
        e.setLanguages({QStringLiteral("en_US"), QStringLiteral("de_DE"), QStringLiteral("ur_PK")}, QString());
        QVERIFY(e.right(QStringLiteral("Grüße")));     // German's
        QVERIFY(e.right(QStringLiteral("receive")));   // English's
        QVERIFY(!e.right(QStringLiteral("Grüsse")));
        QVERIFY(e.right(QStringLiteral("انشاءاللہ")));  // Urdu: no list, never marked
        QCOMPARE(e.checkedIn(QStringLiteral("x")).size(), 0);   // (one letter: not a word to check)
        QCOMPARE(e.checkedIn(QStringLiteral("Grüsse")), (QStringList{QStringLiteral("English (US)"), QStringLiteral("Deutsch")}));
        const QJsonArray d = e.describe();
        QCOMPARE(d.size(), 3);
        QCOMPARE(d.at(2).toObject().value("state").toString(), QStringLiteral("none"));
    }

    void arabicOnlyAlone()
    {
        Engine e(QStringLiteral(ZIRAH_SPELL_TEST_LISTS));
        e.setLanguages({QStringLiteral("ar_EG")}, QString());
        QVERIFY(e.right(QStringLiteral("سلام")));
        QVERIFY(!e.right(QStringLiteral("سلامم")));
        // With Urdu too, Arabic's list would mark Urdu's words: it isn't used
        e.setLanguages({QStringLiteral("ar_EG"), QStringLiteral("ur_PK")}, QString());
        QVERIFY(e.right(QStringLiteral("سلامم")));
    }

    void spellingOnlyLanguages()
    {
        // 0.9.7's spelling-only packs: each list checks only words in its own
        // letters, beside English and the others
        Engine e(QStringLiteral(ZIRAH_SPELL_TEST_LISTS));
        e.setLanguages({QStringLiteral("en_US"), QStringLiteral("ru_RU"), QStringLiteral("el_GR"), QStringLiteral("he_IL")}, QString());
        QVERIFY(e.right(QStringLiteral("Завтра")));
        QVERIFY(!e.right(QStringLiteral("дошдь")));
        QVERIFY(e.suggest(QStringLiteral("дошдь")).contains(QStringLiteral("дождь")));
        QCOMPARE(e.checkedIn(QStringLiteral("дошдь")), QStringList{QStringLiteral("Русский")});
        QVERIFY(e.right(QStringLiteral("Καλημέρα")));
        QVERIFY(!e.right(QStringLiteral("βρεχει")));
        QVERIFY(e.suggest(QStringLiteral("βρεχει")).contains(QStringLiteral("βρέχει")));
        QVERIFY(e.right(QStringLiteral("גשם")));
        QVERIFY(!e.right(QStringLiteral("גשמ")));
        QVERIFY(e.suggest(QStringLiteral("גשמ")).contains(QStringLiteral("גשם")));
        QCOMPARE(e.checkedIn(QStringLiteral("גשמ")), QStringList{QStringLiteral("עברית")});
        QVERIFY(!e.right(QStringLiteral("recieve")));   // English's words still English's
        // Ukrainian's pack not here yet: it says which pack brings it, and
        // Cyrillic words are still Russian's to check
        e.setLanguages({QStringLiteral("en_US"), QStringLiteral("uk_UA")}, QString());
        const QJsonArray d = e.describe();
        QCOMPARE(d.at(1).toObject().value("state").toString(), QStringLiteral("pack"));
        QCOMPARE(d.at(1).toObject().value("pack").toString(), QStringLiteral("lang-uk"));
        QVERIFY(e.right(QStringLiteral("дошдь")));      // (no Cyrillic list: never marked)
        QCOMPARE(languageFor(QStringLiteral("eu_ES"))->pack, "lang-eu");
        QCOMPARE(languageFor(QStringLiteral("gl_ES"))->pack, "lang-gl");
    }

    void looksLike()
    {
        // The letter hint (board SpellingPacks, "In apps"): words no list of the
        // person's judges, and the language they look like
        QCOMPARE(guessLanguage(QStringLiteral("Завтра")), QStringLiteral("ru"));
        QCOMPARE(guessLanguage(QStringLiteral("Привіт")), QStringLiteral("uk"));
        QCOMPARE(guessLanguage(QStringLiteral("ҐАНОК")), QStringLiteral("uk"));
        QCOMPARE(guessLanguage(QStringLiteral("Здраво")), QStringLiteral("ru"));   // (Serbian without its own letters reads as Russian)
        QCOMPARE(guessLanguage(QStringLiteral("љубав")), QString());               // Serbian's љ
        QCOMPARE(guessLanguage(QStringLiteral("қала")), QString());                // Kazakh's қ
        QCOMPARE(guessLanguage(QStringLiteral("αύριο")), QStringLiteral("el"));
        QCOMPARE(guessLanguage(QStringLiteral("שלום")), QStringLiteral("he"));
        QCOMPARE(guessLanguage(QStringLiteral("etxea")), QString());               // Latin: no guess (Basque here)
        QCOMPARE(guessLanguage(QStringLiteral("مرحبا")), QString());
        Engine e(QStringLiteral(ZIRAH_SPELL_TEST_LISTS));
        e.setLanguages({QStringLiteral("en_US"), QStringLiteral("de_DE")}, QString());
        // No catalog (a development image): nothing to offer
        QCOMPARE(e.looksLike(QStringLiteral("дошдь")), QString());
        // Hebrew's pack held back (0.9.7: a legal check), the others there to have
        QTemporaryDir catalog;
        for (const char *pack : {"lang-ru", "lang-uk", "lang-el", "lang-de"})
            write(catalog.path() + QStringLiteral("/%1.conf").arg(QLatin1String(pack)), "[Addon]\n");
        write(catalog.path() + QStringLiteral("/nvidia.conf"), "[Addon]\n");
        QCOMPARE(Engine::catalogPacks(catalog.path()), (QSet<QString>{"lang-ru", "lang-uk", "lang-el", "lang-de"}));
        e.setPacks(Engine::catalogPacks(catalog.path()));
        QCOMPARE(e.looksLike(QStringLiteral("дошдь")), QStringLiteral("ru"));
        QCOMPARE(e.looksLike(QStringLiteral("καλημέρα")), QStringLiteral("el"));
        QCOMPARE(e.looksLike(QStringLiteral("שלום")), QString());
        QCOMPARE(e.looksLike(QStringLiteral("recieve")), QString());   // checked (and wrong)
        QCOMPARE(e.looksLike(QStringLiteral("hello")), QString());
        QCOMPARE(e.looksLike(QStringLiteral("ЮНЕСКО")), QString());    // all capitals: not worth checking
        QCOMPARE(e.looksLike(QStringLiteral("我们")), QString());       // Chinese: no list needed
        // Russian's list here: checked, so no hint
        e.setLanguages({QStringLiteral("en_US"), QStringLiteral("ru_RU")}, QString());
        QCOMPARE(e.looksLike(QStringLiteral("дошдь")), QString());
        QCOMPARE(e.looksLike(QStringLiteral("αύριο")), QStringLiteral("el"));
        // ... but it can't judge Ukrainian's і, ї, є, ґ or Serbian's љ: never
        // marked by it, the Ukrainian word hinted as Ukrainian
        QVERIFY(!e.right(QStringLiteral("дошдь")));
        QVERIFY(e.right(QStringLiteral("Привіт")));
        QCOMPARE(e.looksLike(QStringLiteral("Привіт")), QStringLiteral("uk"));
        QVERIFY(e.right(QStringLiteral("љубав")));
        QCOMPARE(e.looksLike(QStringLiteral("љубав")), QString());
        QVERIFY(e.checkedIn(QStringLiteral("Привіт")).isEmpty());
        QVERIFY(alphabetHas(QStringLiteral("ru_RU"), QStringLiteral("Ёлка")));
        QVERIFY(!alphabetHas(QStringLiteral("uk_UA"), QStringLiteral("объём")));
        QVERIFY(alphabetHas(QStringLiteral("uk_UA"), QStringLiteral("ҐАНОК")));
        QVERIFY(alphabetHas(QStringLiteral("uk_UA"), QStringLiteral("мʼясо")));
        QVERIFY(alphabetHas(QStringLiteral("de_DE"), QStringLiteral("Straße")));
        // Their own Ukrainian, its pack not here yet: Ukrainian, whatever the letters
        e.setLanguages({QStringLiteral("en_US"), QStringLiteral("uk_UA")}, QString());
        QCOMPARE(e.looksLike(QStringLiteral("дошдь")), QStringLiteral("uk"));
        // Their own Urdu (no free list): Arabic letters are theirs, never hinted
        e.setLanguages({QStringLiteral("en_US"), QStringLiteral("ur_PK")}, QString());
        QCOMPARE(e.looksLike(QStringLiteral("مرحبا")), QString());
    }

    void englishAndPacks()
    {
        Engine e(QStringLiteral(ZIRAH_SPELL_TEST_LISTS));
        // British isn't in the test folder (as a pack that hasn't come)
        e.setLanguages({QStringLiteral("en_GB"), QStringLiteral("fr_FR"), QStringLiteral("zh_CN"), QStringLiteral("fi_FI")}, QString());
        const QJsonArray d = e.describe();
        QCOMPARE(d.at(0).toObject().value("name").toString(), QStringLiteral("English (UK)"));
        QCOMPARE(d.at(1).toObject().value("state").toString(), QStringLiteral("pack"));
        QCOMPARE(d.at(1).toObject().value("pack").toString(), QStringLiteral("lang-fr"));
        QCOMPARE(d.at(2).toObject().value("state").toString(), QStringLiteral("unneeded"));
        // British English, whose list the test lists don't have: nothing marked
        e.setLanguages({QStringLiteral("en_GB")}, QString());
        QVERIFY(e.right(QStringLiteral("recieve")));
        // American chosen in Control Panel
        e.setLanguages({QStringLiteral("en_GB")}, QStringLiteral("en_US"));
        QVERIFY(!e.right(QStringLiteral("recieve")));
        QCOMPARE(englishList(QStringLiteral("en_PK"), QString()), QStringLiteral("en_GB"));
        QCOMPARE(englishList(QStringLiteral("en_US"), QString()), QStringLiteral("en_US"));
        QCOMPARE(nativeName(QStringLiteral("de_DE")), QStringLiteral("Deutsch"));
        QCOMPARE(nativeName(QStringLiteral("es_ES")), QStringLiteral("Español"));
    }

    void ownWords()
    {
        Engine e(QStringLiteral(ZIRAH_SPELL_TEST_LISTS));
        e.setLanguages({QStringLiteral("en_US")}, QString());
        QVERIFY(!e.right(QStringLiteral("Hunza")));
        e.setOwnWords({QStringLiteral("Hunza"), QStringLiteral("biryani")});
        QVERIFY(e.right(QStringLiteral("Hunza")));
        QVERIFY(!e.right(QStringLiteral("hunza")));      // a name stays a name
        QVERIFY(e.right(QStringLiteral("Biryani")));     // a word at the start of a sentence
    }

    void debianEnglish()
    {
        if (!QFile::exists(QStringLiteral("/usr/share/hunspell/en_US.dic"))) QSKIP("Debian's English isn't on this computer");
        Engine e;
        e.setLanguages({QStringLiteral("en_US")}, QString());
        QVERIFY(e.right(QStringLiteral("receive")));
        QVERIFY(e.right(QStringLiteral("don’t")));
        QVERIFY(!e.right(QStringLiteral("recieve")));
        QCOMPARE(e.suggest(QStringLiteral("recieve")).value(0), QStringLiteral("receive"));
    }

    void officeAndFirefox()
    {
        QTemporaryDir home;
        const QString config = home.path() + QStringLiteral("/.config/zirah/spelling");
        const QString office = home.path() + QStringLiteral("/.local/share/zirah/office/profile/user/wordbook/standard.dic");
        const QString ff = home.path() + QStringLiteral("/.mozilla/firefox-esr");
        write(office, "OOoUserDict1\nlang: <none>\ntype: positive\n---\nZi=rah\n");
        write(ff + QStringLiteral("/profiles.ini"), "[Profile0]\nName=default-esr\nIsRelative=1\nPath=abc.default-esr\nDefault=1\n");
        write(ff + QStringLiteral("/abc.default-esr/persdict.dat"), "Hunzakut\n");

        OwnWords w(config, home.path());
        w.load();
        QVERIFY(w.sync());
        QVERIFY(w.has(QStringLiteral("Zirah")));
        QVERIFY(w.has(QStringLiteral("Hunzakut")));
        QVERIFY(w.add(QStringLiteral("biryani"), QStringLiteral("Notes")));
        QVERIFY(!w.add(QStringLiteral("biryani"), QStringLiteral("Notes")));
        QVERIFY(!w.add(QStringLiteral("two words"), QStringLiteral("Notes")));
        QVERIFY(read(office).contains("\nbiryani\n"));
        QVERIFY(read(office).startsWith("OOoUserDict1\n"));
        QVERIFY(read(office).contains("Zi=rah"));   // Office's own line kept as it was
        QVERIFY(read(ff + QStringLiteral("/abc.default-esr/persdict.dat")).contains("biryani"));
        // Newer Firefox keeps its profiles under ~/.config (Firefox 153 ESR in Zirah)
        const QString xdg = home.path() + QStringLiteral("/.config/mozilla/firefox");
        write(xdg + QStringLiteral("/profiles.ini"), "[Profile0]\nName=default-esr\nIsRelative=1\nPath=xyz.default-esr\n");
        QDir().mkpath(xdg + QStringLiteral("/xyz.default-esr"));
        w.sync();
        QVERIFY(read(xdg + QStringLiteral("/xyz.default-esr/persdict.dat")).contains("biryani"));

        // Taken out in Control Panel: out of theirs, and not back from a copy that had it
        QVERIFY(w.remove(QStringLiteral("Hunzakut")));
        QVERIFY(!read(ff + QStringLiteral("/abc.default-esr/persdict.dat")).contains("Hunzakut"));
        write(ff + QStringLiteral("/abc.default-esr/persdict.dat"), "Hunzakut\nbiryani\n");
        w.sync();
        QVERIFY(!w.has(QStringLiteral("Hunzakut")));

        // It all comes back from the files
        OwnWords again(config, home.path());
        again.load();
        QVERIFY(again.has(QStringLiteral("biryani")));
        QCOMPARE(again.entries().value(again.words().indexOf(QStringLiteral("biryani"))).app, QStringLiteral("Notes"));
    }

    void socket()
    {
        QTemporaryDir home;
        const QString config = home.path() + QStringLiteral("/.config/zirah");
        write(config + QStringLiteral("/shell.json"), R"({"prefs": {"region.languages": "en_US:de_DE"}})");
        const QString catalog = home.path() + QStringLiteral("/catalog");
        write(catalog + QStringLiteral("/lang-ru.conf"), "[Addon]\n");
        write(catalog + QStringLiteral("/lang-el.conf"), "[Addon]\n");
        Server server(config, home.path(), QStringLiteral(ZIRAH_SPELL_TEST_LISTS), catalog);
        server.setIdle(0);
        const QString path = home.path() + QStringLiteral("/run/socket");
        QVERIFY(server.listen(path));

        QLocalSocket a, b;
        a.connectToServer(path);
        b.connectToServer(path);
        QVERIFY(a.waitForConnected(2000));
        QVERIFY(b.waitForConnected(2000));
        const auto ask = [](QLocalSocket &s, const QJsonObject &q) {
            s.write(QJsonDocument(q).toJson(QJsonDocument::Compact) + '\n');
            s.flush();
            // The answer (it has the question's id); a "changed" notice may come first
            for (int i = 0; i < 100; ++i) {
                while (s.canReadLine()) {
                    const QJsonObject o = QJsonDocument::fromJson(s.readLine()).object();
                    if (o.contains(QLatin1String("id"))) return o;
                }
                QTest::qWait(20);
            }
            return QJsonObject();
        };
        QJsonObject r = ask(a, {{"id", 1}, {"op", "hello"}});
        QCOMPARE(r.value("id").toInt(), 1);
        QVERIFY(r.value("on").toBool());
        QCOMPARE(r.value("langs").toArray().size(), 2);
        r = ask(a, {{"id", 2}, {"op", "check"}, {"words", QJsonArray{"hello", "recieve", "Grüße", "Grüsse"}}});
        QCOMPARE(r.value("bad").toArray(), (QJsonArray{1, 3}));
        QCOMPARE(r.value("unchecked").toArray().size(), 0);
        // Words in letters none of the person's lists is for, and what they look like
        r = ask(a, {{"id", 21}, {"op", "check"}, {"words", QJsonArray{"hello", "завтра", "αύριο"}}});
        QCOMPARE(r.value("bad").toArray().size(), 0);
        QCOMPARE(r.value("unchecked").toArray(), (QJsonArray{QJsonArray{1, "ru"}, QJsonArray{2, "el"}}));
        r = ask(a, {{"id", 3}, {"op", "suggest"}, {"word", "recieve"}});
        QVERIFY(r.value("words").toArray().contains(QJsonValue("receive")));
        r = ask(a, {{"id", 4}, {"op", "add"}, {"word", "recieve"}, {"app", "Notes"}});
        QVERIFY(r.value("ok").toBool());
        // The other connection hears of it
        for (int i = 0; i < 50 && !b.canReadLine(); ++i) QTest::qWait(20);
        QCOMPARE(QJsonDocument::fromJson(b.readLine()).object().value("op").toString(), QStringLiteral("changed"));
        r = ask(a, {{"id", 5}, {"op", "check"}, {"words", QJsonArray{"recieve"}}});
        QCOMPARE(r.value("bad").toArray().size(), 0);
        a.readAll();   // (its own "changed")
        // Listing and removing (only Control Panel may, but a service run from
        // a build folder lets anyone: Server::isControlPanel)
        r = ask(a, {{"id", 6}, {"op", "words"}});
        QCOMPARE(r.value("words").toArray().at(0).toObject().value("word").toString(), QStringLiteral("recieve"));
        QCOMPARE(r.value("words").toArray().at(0).toObject().value("app").toString(), QStringLiteral("Notes"));
        r = ask(a, {{"id", 61}, {"op", "remove"}, {"word", "recieve"}});
        QVERIFY(r.value("ok").toBool());
        r = ask(a, {{"id", 62}, {"op", "check"}, {"words", QJsonArray{"recieve"}}});
        QCOMPARE(r.value("bad").toArray().size(), 1);
        r = ask(a, {{"id", 7}, {"op", "off"}, {"field", "mail/body"}, {"place", "Mail’s message text"}, {"off", true}});
        QVERIFY(r.value("ok").toBool());
        a.readAll();
        r = ask(a, {{"id", 8}, {"op", "hello"}});
        QCOMPARE(r.value("off").toArray().at(0).toObject().value("field").toString(), QStringLiteral("mail/body"));
        // Check spelling as I write, off: nothing is wrong
        write(config + QStringLiteral("/shell.json"), R"({"prefs": {"region.languages": "en_US", "spelling.on": false}})");
        QTest::qWait(700);
        a.readAll();
        r = ask(a, {{"id", 9}, {"op", "check"}, {"words", QJsonArray{"wrongg"}}});
        QCOMPARE(r.value("bad").toArray().size(), 0);
    }

    // Started by systemd (the socket handed over as fd 3): when we go, its
    // socket's file stays for the next app (0.9.6 removed it, and spelling
    // stopped two quiet minutes after the last app let go)
    void activatedKeepsSocket()
    {
        QTemporaryDir home;
        const QString config = home.path() + QStringLiteral("/.config/zirah");
        write(config + QStringLiteral("/shell.json"), R"({"prefs": {"region.languages": "en_US"}})");
        const QString path = home.path() + QStringLiteral("/socket");
        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        QVERIFY(fd >= 0);
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        const QByteArray p = QFile::encodeName(path);
        QVERIFY(p.size() < int(sizeof addr.sun_path));
        memcpy(addr.sun_path, p.constData(), p.size());
        QCOMPARE(::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr), 0);
        QCOMPARE(::listen(fd, 8), 0);
        {
            Server server(config, home.path(), QStringLiteral(ZIRAH_SPELL_TEST_LISTS), home.path() + QStringLiteral("/catalog"));
            QVERIFY(server.listenHandedOver(fd));
            QLocalSocket a;
            a.connectToServer(path);
            QVERIFY(a.waitForConnected(2000));
            QTest::qWait(100);
        }
        QVERIFY(QFileInfo::exists(path));
        // ... while a socket of its own goes with it
        {
            Server server(config, home.path(), QStringLiteral(ZIRAH_SPELL_TEST_LISTS), home.path() + QStringLiteral("/catalog"));
            QVERIFY(server.listen(home.path() + QStringLiteral("/own")));
            QVERIFY(QFileInfo::exists(home.path() + QStringLiteral("/own")));
        }
        QVERIFY(!QFileInfo::exists(home.path() + QStringLiteral("/own")));
    }
};

QTEST_GUILESS_MAIN(SpellTest)
#include "tst_spell.moc"
