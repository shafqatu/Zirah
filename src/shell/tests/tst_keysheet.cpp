// What the shortcut sheet puts on its keys (sheetkeys.h): every shortcut of
// Zirah has its words, every app's list is sound, and a Mac keyboard, a
// German one and changed shortcuts show where the keys really are.
//
//   make tests APP=keysheet
#include "keynames.h"
#include "sheetkeys.h"
#include "shortcuts.h"

#include <QFile>
#include <QRegularExpression>
#include <QTest>

using namespace sheet;

class KeySheetTest : public QObject
{
    Q_OBJECT

    QHash<QString, App> m_apps;

    // As Zirah comes: shortcuts.h, and wayfire.ini's for the options
    static QHash<QString, QString> bindings()
    {
        QHash<QString, QString> b;
        for (const QString &id : ids()) {
            const Shortcuts::Entry *e = Shortcuts::byId(id);
            const QString option = optionOf(id);
            QString keys = e && option.isEmpty() ? QString::fromLatin1(e->keys) : ini(option);
            if (keys.isEmpty() && e) keys = QString::fromLatin1(e->keys);
            if (!keys.isEmpty() && keys != QLatin1String("none")) b.insert(id, keys);
        }
        return b;
    }
    static QString ini(const QString &option)
    {
        QFile f(QStringLiteral(ZIRAH_WAYFIRE_INI));
        if (option.isEmpty() || !f.open(QIODevice::ReadOnly)) return {};
        QString section;
        for (const QString &line : QString::fromUtf8(f.readAll()).split(u'\n')) {
            const QString l = line.trimmed();
            if (l.startsWith(u'[')) section = l.mid(1, l.indexOf(u']') - 1);
            else if (section + u'/' + l.section(u'=', 0, 0).trimmed() == option && l.contains(u'=')) return l.section(u'=', 1).trimmed();
        }
        return {};
    }
    static Keyboard us(bool mac = false)
    {
        Keyboard kb;
        kb.mac = mac;
        for (const QString &n : KeyNames::all())
            if (const QString c = KeyNames::capFor(n); c.size() == 1 && !n.startsWith(QLatin1String("KEY_KP")) && !QStringLiteral("←→↑↓").contains(c)) kb.letters.insert(n, c.toLower());
        return kb;
    }
    static Keyboard german()
    {
        Keyboard kb = us();
        kb.iso = true;
        const QHash<QString, QString> de{{"KEY_Y", "z"}, {"KEY_Z", "y"}, {"KEY_LEFTBRACE", "ü"}, {"KEY_SEMICOLON", "ö"}, {"KEY_APOSTROPHE", "ä"},
                                         {"KEY_MINUS", "ß"}, {"KEY_SLASH", "-"}, {"KEY_BACKSLASH", "#"}, {"KEY_102ND", "<"}};
        for (auto it = de.begin(); it != de.end(); ++it) kb.letters.insert(it.key(), it.value());
        return kb;
    }
    Layers made(const Keyboard &kb, const QString &app = QString(), QHash<QString, QString> b = bindings()) const
    {
        return layersFor(kb, b, appFor(m_apps, app), isTerminal(app));
    }

private slots:
    void initTestCase()
    {
        QFile f(QStringLiteral(ZIRAH_APPKEYS));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QString error;
        m_apps = readApps(f.readAll(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(m_apps.size() > 30);
        QVERIFY(m_apps.contains(QStringLiteral("other")));
    }

    // Every shortcut of Zirah with Super is on the sheet once, with a word
    // and a picture: one added to shortcuts.h needs its words in sheetkeys.cpp
    void everyShortcut()
    {
        const Layers l = made(us());
        const auto b = bindings();
        for (const Shortcuts::Entry &e : Shortcuts::all()) {
            const QString id = QString::fromLatin1(e.id), keys = b.value(id);
            // (the start menu is Super alone; the mouse has no key)
            static const QRegularExpression super(QStringLiteral("<super>[^|]* KEY_"));
            if (!super.match(keys).hasMatch()) continue;
            bool there = false;
            for (const Layer &x : l)
                for (const Item &i : x)
                    if (i.id == id) {
                        there = true;
                        QVERIFY2(!i.pic.isEmpty(), e.id);
                        QVERIFY2(!i.full.isEmpty() && !i.word.isEmpty(), e.id);
                        // ("Ask about this text" is on a key of its own layer, three lines)
                        for (const QString &w : i.word.split(u' ')) QVERIFY2(w.size() <= 10, qPrintable(i.word));
                    }
            QVERIFY2(there, qPrintable(QStringLiteral("not on the sheet: ") + id + u' ' + keys));
        }
        // and nobody's keys are lost to another's
        QHash<QString, QString> who;
        for (const Shortcuts::Entry &e : Shortcuts::all())
            for (const QString &k : b.value(QString::fromLatin1(e.id)).split(u'|')) {
                const QString key = k.simplified();
                if (key.isEmpty() || !key.contains(QLatin1String("KEY_"))) continue;
                QVERIFY2(!who.contains(key), qPrintable(key + QStringLiteral(": ") + who.value(key) + QStringLiteral(" and ") + QString::fromLatin1(e.id)));
                who.insert(key, QString::fromLatin1(e.id));
            }
    }
    // What's drawn has every key that does something
    void everyKeyIsDrawn()
    {
        for (const Keyboard &kb : {us(), german(), us(true)}) {
            QStringList drawn;
            for (const QList<Key> &row : rowsFor(kb)) {
                double width = 0;
                for (const Key &k : row) { drawn << k.key; width += k.width; }
                QCOMPARE(width, 15.0);
            }
            const Layers l = made(kb, QStringLiteral("org.zirah.Files"));
            for (auto it = l.begin(); it != l.end(); ++it)
                for (const QString &key : it->keys()) QVERIFY2(drawn.contains(key), qPrintable(key));
        }
    }
    void pc()
    {
        const Layers l = made(us());
        QCOMPARE(l[0].value("KEY_T").id, QString("terminal"));
        QCOMPARE(l[0].value("KEY_T").does, QString("keys:<super> KEY_T"));
        QCOMPARE(l[0].value("KEY_LEFT").id, QString("half-left"));
        QCOMPARE(l[Shift].value("KEY_S").id, QString("screenshot"));
        QCOMPARE(l[0].value("KEY_SLASH").does, QString("keep"));
        QVERIFY(l[Ctrl].contains("KEY_LEFT"));
        QVERIFY(l[Alt].contains("KEY_S"));
    }
    // One this person moved shows where they put it, and one they took away is gone
    void changed()
    {
        auto b = bindings();
        b.insert(QStringLiteral("terminal"), QStringLiteral("<super> <shift> KEY_F7"));
        b.remove(QStringLiteral("files"));
        const Layers l = made(us(), QString(), b);
        QVERIFY(!l[0].contains("KEY_T"));
        QCOMPARE(l[Shift].value("KEY_F7").id, QString("terminal"));
        QCOMPARE(l[Shift].value("KEY_F7").does, QString("keys:<super> <shift> KEY_F7"));
        for (const Layer &x : l) for (const Item &i : x) QVERIFY(i.id != QLatin1String("files"));
    }
    void letters()
    {
        const Keyboard de = german();
        QVERIFY(de.german());
        QVERIFY(!us().german());
        QCOMPARE(de.cap("KEY_Y"), QString("Z"));
        QCOMPARE(de.cap("KEY_MINUS"), QStringLiteral("ß"));
        QCOMPARE(de.cap("ctrl"), QString("Strg"));
        QCOMPARE(de.cap("KEY_SYSRQ"), QString("Druck"));
        QCOMPARE(de.keyFor("z"), QString("KEY_Y"));
        QCOMPARE(us().keyFor("z"), QString("KEY_Z"));
        QCOMPARE(us().cap("super"), QString("Super"));
        QCOMPARE(us(true).cap("super"), QStringLiteral("⌘"));
        // No letters of its own (Cyrillic): the keys where a US keyboard has them
        Keyboard none;
        QCOMPARE(none.keyFor("c"), QString("KEY_C"));
        QCOMPARE(capsFor(us(), Ctrl | Shift, "KEY_T"), QStringList({"Ctrl", "⇧", "T"}));
        QCOMPARE(capsForCombo(us(), "Ctrl+Shift+N"), QStringList({"Ctrl", "⇧", "N"}));
        QCOMPARE(capsForCombo(us(true), "Ctrl+Shift+N"), QStringList({"⌘", "⇧", "N"}));
        QCOMPARE(withoutSuper(us(), "<alt> KEY_TAB | <super> KEY_TAB"), QStringList({"Alt", "Tab"}));
    }
    // ⌘ is the app's Ctrl there, and ⌃⌘ is Super (src/input-plugin)
    void mac()
    {
        const Layers l = made(us(true), QStringLiteral("org.zirah.Files"));
        QCOMPARE(l[0].value("KEY_C").does, QString("type:ctrl+c"));
        QCOMPARE(l[0].value("KEY_C").word, QString("Copy"));
        QCOMPARE(l[Shift].value("KEY_N").does, QString("type:ctrl+shift+n"));
        QCOMPARE(l[0].value("KEY_SPACE").does, QString("action:search"));
        QCOMPARE(l[0].value("KEY_LEFT").does, QString("type:Home"));
        QCOMPARE(l[Shift].value("KEY_4").does, QString("action:screenshot-area"));
        QCOMPARE(l[Alt].value("KEY_ESC").does, QString("action:taskmanager"));
        QCOMPARE(l[Ctrl].value("KEY_T").id, QString("terminal"));
        QCOMPARE(l[Ctrl].value("KEY_Q").does, QString("action:lock"));
        QCOMPARE(l[Ctrl | Shift].value("KEY_3").does, QString("action:screenshot-screen-copy"));
        QVERIFY(l[Ctrl].contains("KEY_SLASH"));
    }
    // In a terminal ⌘C is Copy (Ctrl+Shift+C there), and Ctrl+C stays Control's
    void macTerminal()
    {
        QVERIFY(isTerminal("org.zirah.Terminal"));
        QVERIFY(!isTerminal("org.zirah.Files"));
        const Layers l = made(us(true), QStringLiteral("org.zirah.Terminal"));
        QCOMPARE(l[0].value("KEY_C").does, QString("type:ctrl+shift+c"));
        QCOMPARE(l[0].value("KEY_T").does, QString("type:ctrl+shift+t"));
    }
    void apps()
    {
        static const QRegularExpression combo(QStringLiteral("^(Ctrl\\+)?(Alt\\+)?(Shift\\+)?(.|Space|Enter|Escape|Tab|Backspace|Delete|Insert|Home|End|PageUp|PageDown|Left|Right|Up|Down|F([1-9]|1[0-2]))$"));
        for (auto it = m_apps.begin(); it != m_apps.end(); ++it) {
            QVERIFY2(it->title.startsWith(QLatin1String("In ")), qPrintable(it.key()));
            QVERIFY2(!it->keys.isEmpty(), qPrintable(it.key()));
            QStringList seen;
            for (const AppKey &k : it->keys) {
                QVERIFY2(combo.match(k.combo).hasMatch(), qPrintable(it.key() + u' ' + k.combo));
                QVERIFY2(!seen.contains(k.combo), qPrintable(it.key() + u' ' + k.combo));
                seen << k.combo;
                QVERIFY2(k.word.size() <= 14, qPrintable(it.key() + u' ' + k.word));
            }
        }
        // Every Zirah app with a window has its own (one without has none to tell)
        for (const char *id : {"Files", "Notes", "Terminal", "Mail", "Calendar", "Pictures", "Reader", "Paint", "ControlPanel"})
            QVERIFY2(m_apps.contains(QStringLiteral("org.zirah.") + QLatin1String(id)), id);
        QCOMPARE(appFor(m_apps, "com.example.Nobody").title, m_apps.value("other").title);
        // The same apps by the names they have from Flathub or in a box
        QCOMPARE(appFor(m_apps, "org.libreoffice.LibreOffice.writer").title, m_apps.value("libreoffice-writer").title);
        QCOMPARE(appFor(m_apps, "org.mozilla.firefox").title, m_apps.value("firefox-esr").title);
        QCOMPARE(typed("Ctrl+PageUp"), QString("ctrl+Page_Up"));
        QCOMPARE(typed("Ctrl+Shift+N"), QString("ctrl+shift+n"));
    }
    void list()
    {
        const QList<Row> rows = listOf(made(us()));
        QStringList names;
        for (const Row &r : rows) { QVERIFY2(!names.contains(r.item.id), qPrintable(r.item.id)); names << r.item.id; }
        // The four quarters are one line
        QVERIFY(names.contains("quarter-tl") && !names.contains("quarter-tr"));
        for (const Row &r : rows) if (r.item.id == QLatin1String("quarter-tl")) QCOMPARE(r.mods, int(Shift));
    }
    void find()
    {
        const Layers l = made(us());
        auto hits = [&](const QString &q) {
            QStringList out;
            for (const Row &r : listOf(l)) if (fits(q, r.item)) out << r.item.id;
            out.sort();
            return out;
        };
        QVERIFY(hits("colour").contains("colour"));
        QVERIFY(hits("color").contains("colour"));
        QCOMPARE(hits("lock scr"), QStringList{"lock"});
        QVERIFY(hits("desk").contains("showdesktop"));
        QVERIFY(hits("smiley").contains("emoji"));
        QVERIFY(hits("qqq").isEmpty());
        QVERIFY(!fits("", l[0].value("KEY_T")));
        QVERIFY(!fits("erminal", l[0].value("KEY_T")));
    }
};

QTEST_GUILESS_MAIN(KeySheetTest)
#include "tst_keysheet.moc"
