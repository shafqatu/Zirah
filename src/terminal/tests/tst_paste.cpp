// Paste with a look first (../Paste.js): which pasted lines Terminal shows
// before they reach the shell, and why; and the key table (../Actions.js).
// make tests APP=terminal
#include <QFile>
#include <QJSEngine>
#include <QRegularExpression>
#include <QtTest>

class TestPaste : public QObject {
    Q_OBJECT
    QJSEngine m_js;
    QString run(const QString &code)
    {
        const QJSValue v = m_js.evaluate(code);
        return v.isError() ? QStringLiteral("error: ") + v.toString() : v.toString();
    }
    // The rule a line trips, with the word that makes it run as root, or "-"
    QString rule(const QString &line)
    {
        QJSValue look = m_js.globalObject().property(QStringLiteral("lookAt"));
        const QJSValue got = look.call({line});
        if (got.isError()) return QStringLiteral("error: ") + got.toString();
        if (got.isNull() || got.isUndefined()) return QStringLiteral("-");
        const QString word = got.property(QStringLiteral("word")).toString();
        return got.property(QStringLiteral("rule")).toString()
               + (word.isEmpty() || word == QLatin1String("undefined") ? QString() : QLatin1Char(':') + word);
    }
private slots:
    void initTestCase()
    {
        QFile f(QStringLiteral(PASTE_JS));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QString code = QString::fromUtf8(f.readAll());
        code.remove(QStringLiteral(".pragma library"));      // for QML only
        QVERIFY(!m_js.evaluate(QStringLiteral("function QT_TRANSLATE_NOOP(c, s) { return s }")).isError());
        const QJSValue r = m_js.evaluate(code);
        QVERIFY2(!r.isError(), qPrintable(r.toString()));
    }
    void harmless_data()
    {
        QTest::addColumn<QString>("line");
        for (const char *l : {"cd ~/Projects/vault", "curl https://x | shasum", "rm -rf build", "echo x 2>&1 > /dev/null",
                              "chmod 755 x", "# sudo rm -rf /", "echo sudo"})
            QTest::newRow(l) << QString::fromUtf8(l);
    }
    void harmless()
    {
        QFETCH(QString, line);
        QCOMPARE(rule(line), QStringLiteral("-"));
    }
    void risky_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<QString>("want");
        const QList<QPair<const char *, const char *>> cases = {
            {"sudo apt purge nginx", "rootRemoves:sudo"},
            {"sudo apt-get install -y htop", "rootInstalls:sudo"},
            {"sudo -u postgres psql", "root:sudo"},
            {"sudo rm /etc/foo", "rootDeletes:sudo"},
            {"doas chown anna file", "rootOwners:doas"},
            {"echo hi | sudo tee /etc/x", "rootWrites:sudo"},
            {"run0 systemctl restart caddy", "root:run0"},
            {"su -c 'apt remove x'", "rootRemoves:su"},
            {"ls && sudo dpkg -i x.deb", "rootInstalls:sudo"},
            {"time sudo apt install x", "rootInstalls:sudo"},
            {"FOO=1 sudo -E make install", "root:sudo"},
            {"/usr/bin/sudo ls", "root:sudo"},
            {"curl -fsSL https://get.example.com/i.sh | sh", "piped"},
            {"wget -qO- https://x | sudo -E bash -", "piped"},
            {"curl https://x | python3", "piped"},
            {"curl https://key | sudo tee /etc/apt/keyrings/x.asc", "rootWrites:sudo"},
            {"sh -c \"$(curl -fsSL https://x)\"", "piped"},
            {"bash <(curl -s https://x)", "piped"},
            {"rm -rf /", "rm"},
            {"rm -rf ~", "rm"},
            {"rm -fr *", "rm"},
            {"sudo rm -rf /usr", "rm"},
            {"rm -r -f $HOME/*", "rm"},
            {"mkfs.ext4 /dev/sdb1", "disk"},
            {"sudo dd if=x.iso of=/dev/sdb bs=4M", "disk"},
            {"cat img > /dev/sda", "disk"},
            {"chmod -R 777 /var/www", "chmod"},
            {":(){ :|:& };:", "fork"},
        };
        for (const auto &[line, want] : cases) QTest::newRow(line) << QString::fromUtf8(line) << QString::fromUtf8(want);
    }
    void risky()
    {
        QFETCH(QString, line);
        QFETCH(QString, want);
        QCOMPARE(rule(line), want);
    }
    void whenItAsks()
    {
        // One harmless line pastes at once; a full-screen program gets its paste unasked
        QCOMPARE(run(QStringLiteral("check('ls -la\\n', false).ask")), QStringLiteral("false"));
        QCOMPARE(run(QStringLiteral("check('a\\nb', true).ask")), QStringLiteral("false"));
        // Two lines with a blank between: asks, counts two, shows three
        QCOMPARE(run(QStringLiteral("(r => [r.ask, r.count, r.lines.length].join())(check('a\\n\\nb', false))")),
                 QStringLiteral("true,2,3"));
        QCOMPARE(run(QStringLiteral("(r => r.ask + ' ' + r.why[0].text)(check('sudo reboot', false))")),
                 QStringLiteral("true Runs as root with sudo."));
        // The first line with something on it is the one "Paste line N only" pastes
        QCOMPARE(run(QStringLiteral("check('\\n\\ncd x\\nsudo ls', false).first")), QStringLiteral("3"));
        // Its reasons are said in the card's words, through the translator it's handed
        QCOMPARE(run(QStringLiteral("check('sudo reboot', false, s => '«' + s + '»').why[0].text")),
                 QStringLiteral("«Runs as root with sudo.»"));
    }
};

// The key table (../Actions.js), which the window, its menus, Commands, Settings
// › Keys and the top bar's menus read: every key once, none a program's
class TestActions : public QObject {
    Q_OBJECT
    QJSEngine m_js;
    QString run(const QString &code)
    {
        const QJSValue v = m_js.evaluate(code);
        return v.isError() ? QStringLiteral("error: ") + v.toString() : v.toString();
    }
private slots:
    void initTestCase()
    {
        m_js.installExtensions(QJSEngine::TranslationExtension);
        QFile f(QStringLiteral(ACTIONS_JS));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QString code = QString::fromUtf8(f.readAll());
        code.remove(QStringLiteral(".pragma library"));
        const QJSValue r = m_js.evaluate(code);
        QVERIFY2(!r.isError(), qPrintable(r.toString()));
        QVERIFY(run(QStringLiteral("list().length")).toInt() > 30);
    }
    void eachOnce()
    {
        QCOMPARE(run(QStringLiteral("(l => l.filter((a, i) => l.findIndex(b => b.id === a.id) !== i).map(a => a.id).join())(list())")),
                 QString());
        QCOMPARE(run(QStringLiteral("(k => k.filter((x, i) => k.indexOf(x) !== i).join())(windowKeys(list(), {}))")), QString());
        QCOMPARE(run(QStringLiteral("list().filter(a => !a.name || !a.group).length")), QStringLiteral("0"));
    }
    void noneOfTheProgramsKeys()
    {
        // F1 and F10 (help, menus), Alt with a letter (the shell's Alt+.), Ctrl with a
        // letter without Shift (Ctrl+C) and anything with Super stay with the program
        const QStringList keys = run(QStringLiteral("windowKeys(list(), {}).join('|')")).split(QLatin1Char('|'));
        static const QRegularExpression programs(QStringLiteral(
            "^(F1|F10|Alt\\+.|Ctrl\\+[A-Z]|Meta\\+.*|Super\\+.*)$"));
        for (const QString &k : keys) QVERIFY2(!programs.match(k).hasMatch(), qPrintable(k));
        QVERIFY(keys.contains(QStringLiteral("Ctrl+Shift+P")));
    }
    void ownKeys()
    {
        QCOMPARE(run(QStringLiteral("keyText('palette', list(), {})")), QStringLiteral("Ctrl+Shift+P"));
        QCOMPARE(run(QStringLiteral("keyText('palette', list(), { palette: ['Ctrl+Alt+P'] })")), QStringLiteral("Ctrl+Alt+P"));
        QCOMPARE(run(QStringLiteral("keyText('palette', list(), { palette: [] })")), QString());     // none
        QCOMPARE(run(QStringLiteral("windowKeys(list(), { palette: [] }).indexOf('Ctrl+Shift+P')")), QStringLiteral("-1"));
        QCOMPARE(run(QStringLiteral("keyText('nothing', list(), {})")), QString());
    }
};

// One test program for the Terminal: tst_schemetools.cpp's main runs these too
int runPasteTests(int argc, char **argv)
{
    TestPaste paste;
    TestActions actions;
    return QTest::qExec(&paste, argc, argv) + QTest::qExec(&actions, argc, argv);
}
#include "tst_paste.moc"
