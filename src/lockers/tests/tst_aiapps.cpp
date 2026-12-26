// "Set up in the box's AI apps" (aiapps.h): only Zirah's own entry goes in
// and comes out, the rest of each file stays byte for byte, and nothing the
// box planted (links, odd files) makes Zirah write anywhere else.
#include "aiapps.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>
#include <unistd.h>

using namespace lockers::aiapps;

namespace
{
const QJsonObject kValue{{"command", "/usr/local/bin/zirah-calculator-mcp"}, {"args", QJsonArray{}}, {"env", QJsonObject{}}};

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
mode_t currentUmask()
{
    const mode_t m = ::umask(0);
    ::umask(m);
    return m;
}
void writeAll(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(data);
}
}

class TestAiApps : public QObject
{
    Q_OBJECT
  private slots:
    void jsonNewFile()
    {
        QString why;
        const QByteArray out = spliceJson({}, "mcpServers", "zirah-calculator", kValue, true, &why);
        QVERIFY(hasJsonEntry(out, "mcpServers", "zirah-calculator"));
        QCOMPARE(QJsonDocument::fromJson(out).object().value("mcpServers").toObject().value("zirah-calculator").toObject(), kValue);
    }

    void jsonKeepsTheRest_data()
    {
        QTest::addColumn<QByteArray>("before");
        QTest::newRow("no servers") << QByteArray("{\n  \"theme\": \"dark\",\n  \"numStartups\": 12\n}\n");
        QTest::newRow("others") << QByteArray("{\n    \"mcpServers\": {\n        \"files\": {\"command\": \"npx\", \"args\": [\"-y\", \"x\"]}\n    },\n    \"z\": [1, 2]\n}");
        QTest::newRow("empty servers") << QByteArray("{\"mcpServers\": {}, \"a\": null}");
        QTest::newRow("compact") << QByteArray("{\"a\":1,\"mcpServers\":{\"b\":{\"command\":\"b\"}}}");
        QTest::newRow("tabs") << QByteArray("{\n\t\"a\": \"x \\\" } {\",\n\t\"mcpServers\": {\n\t\t\"b\": {}\n\t}\n}\n");
        QTest::newRow("empty object") << QByteArray("{}");
    }
    void jsonKeepsTheRest()
    {
        QFETCH(QByteArray, before);
        QString why;
        const QByteArray in = spliceJson(before, "mcpServers", "zirah-calculator", kValue, true, &why);
        QVERIFY2(!in.isNull(), qPrintable(why));
        QVERIFY(hasJsonEntry(in, "mcpServers", "zirah-calculator"));
        // Everything else the same
        QJsonObject a = QJsonDocument::fromJson(before).object(), b = QJsonDocument::fromJson(in).object();
        QJsonObject s = b.value("mcpServers").toObject();
        s.remove("zirah-calculator");
        if (!a.contains("mcpServers")) b.remove("mcpServers");
        else b.insert("mcpServers", s);
        QCOMPARE(b, a);
        // Again: no change
        QCOMPARE(spliceJson(in, "mcpServers", "zirah-calculator", kValue, true, &why), in);
        // Out again: byte for byte as it was (where it had servers)
        const QByteArray out = spliceJson(in, "mcpServers", "zirah-calculator", kValue, false, &why);
        QVERIFY(!hasJsonEntry(out, "mcpServers", "zirah-calculator"));
        if (QJsonDocument::fromJson(before).object().contains("mcpServers")) QCOMPARE(out, before);
        qInfo().noquote() << in;
    }

    void jsonRemoveWhereItIs()
    {
        QString why;
        const QByteArray first = "{\"mcpServers\": {\"zirah-calculator\": {\"command\": \"x\"}, \"b\": 1}}";
        QCOMPARE(spliceJson(first, "mcpServers", "zirah-calculator", kValue, false, &why), QByteArray("{\"mcpServers\": {\"b\": 1}}"));
        const QByteArray last = "{\"mcpServers\": {\"b\": 1, \"zirah-calculator\": {\"command\": \"x\"}}}";
        QCOMPARE(spliceJson(last, "mcpServers", "zirah-calculator", kValue, false, &why), QByteArray("{\"mcpServers\": {\"b\": 1}}"));
        const QByteArray only = "{\"mcpServers\": {\"zirah-calculator\": {\"command\": \"x\"}}, \"c\": 2}";
        QCOMPARE(spliceJson(only, "mcpServers", "zirah-calculator", kValue, false, &why), QByteArray("{\"mcpServers\": {}, \"c\": 2}"));
        // Not there: untouched
        const QByteArray none = "{ \"x\" : 1 }";
        QCOMPARE(spliceJson(none, "mcpServers", "zirah-calculator", kValue, false, &why), none);
    }

    void jsonRefused_data()
    {
        QTest::addColumn<QByteArray>("before");
        QTest::newRow("not json") << QByteArray("{ \"a\": 1, }");
        QTest::newRow("comments") << QByteArray("// mine\n{\"a\": 1}");
        QTest::newRow("array") << QByteArray("[1, 2]");
        QTest::newRow("servers a list") << QByteArray("{\"mcpServers\": []}");
        QTest::newRow("twice") << QByteArray("{\"mcpServers\": {}, \"mcpServers\": {\"a\": {}}}");
    }
    void jsonRefused()
    {
        QFETCH(QByteArray, before);
        QString why;
        QVERIFY(spliceJson(before, "mcpServers", "zirah-calculator", kValue, true, &why).isNull());
        QVERIFY(!why.isEmpty());
    }

    void toml()
    {
        QString why;
        const QByteArray before = "model = \"o4\"\n\n[mcp_servers.files]\ncommand = \"npx\"\nargs = [\n  \"-y\",\n  [\"x\"]\n]\n\n[profiles.a]\nnote = \"\"\"\n[mcp_servers.zirah-calculator]\n\"\"\"\n";
        const QByteArray in = spliceToml(before, true, &why);
        QVERIFY2(!in.isNull(), qPrintable(why));
        QVERIFY(in.startsWith(before));
        QVERIFY(in.contains("[mcp_servers.zirah-calculator]\ncommand = \"/usr/local/bin/zirah-calculator-mcp\"\nargs = []\n"));
        QVERIFY(hasTomlEntry(in));
        QVERIFY(!hasTomlEntry(before));   // (the one inside a string isn't a table)
        QCOMPARE(spliceToml(in, true, &why), in);
        QCOMPARE(spliceToml(in, false, &why), before);
        // Its own tables under it go too; a quoted name is the same name
        const QByteArray quotedForm = "a = 1\n[mcp_servers.\"zirah-calculator\"]\ncommand = \"old\"\n[mcp_servers.zirah-calculator.env]\nX = \"1\"\n[other]\nb = 2\n";
        QCOMPARE(spliceToml(quotedForm, false, &why), QByteArray("a = 1\n[other]\nb = 2\n"));
        // Set up some other way: left alone
        QVERIFY(spliceToml("mcp_servers = { a = { command = \"x\" } }\n", true, &why).isNull());
        QVERIFY(spliceToml("[mcp_servers]\nzirah-calculator = { command = \"mine\" }\n", true, &why).isNull());
        QVERIFY(spliceToml("[mcp_servers]\nzirah-calculator.command = \"mine\"\n", false, &why).isNull());
        // An empty file, and one without its last new line
        QVERIFY(hasTomlEntry(spliceToml({}, true, &why)));
        QVERIFY(spliceToml("a = 1", true, &why).startsWith("a = 1\n\n"));
    }

    // In a box home made here: what the box could plant
    void inAHome()
    {
        QTemporaryDir dir;
        const QString home = dir.filePath("box"), outside = dir.filePath("outside");
        QDir().mkpath(home);
        writeAll(outside + "/secret.json", "{\"mine\": true}");
        // .claude.json: a link to a file outside the box
        QVERIFY(::symlink(QFile::encodeName(outside + "/secret.json").constData(), QFile::encodeName(home + "/.claude.json").constData()) == 0);
        // .codex: a link to a folder outside
        QVERIFY(::symlink(QFile::encodeName(outside).constData(), QFile::encodeName(home + "/.codex").constData()) == 0);
        // Kiro's settings: a real file of its own
        writeAll(home + "/.kiro/settings/mcp.json", "{\n  \"mcpServers\": {\n    \"web\": {\"url\": \"https://example.org\"}\n  }\n}\n");
        // A hard link of the person's own isn't followed either
        writeAll(outside + "/two.json", "{}");
        QDir().mkpath(home + "/.config/Claude");
        QVERIFY(::link(QFile::encodeName(outside + "/two.json").constData(), QFile::encodeName(home + "/.config/Claude/claude_desktop_config.json").constData()) == 0);

        const QStringList problems = apply(home, {{"claude", true}, {"codex", true}, {"kiro", true}});
        qInfo().noquote() << problems.join('\n');
        // .claude.json (a link), the desktop app's (two names), .codex (a link): left alone
        QCOMPARE(problems.size(), 3);
        QCOMPARE(readAll(outside + "/secret.json"), QByteArray("{\"mine\": true}"));
        QCOMPARE(readAll(outside + "/two.json"), QByteArray("{}"));
        QVERIFY(!QFileInfo::exists(outside + "/config.toml"));
        QVERIFY(QFileInfo(home + "/.claude.json").isSymLink());
        // Kiro: done, the rest kept
        const QByteArray kiro = readAll(home + "/.kiro/settings/mcp.json");
        QVERIFY(hasJsonEntry(kiro, "mcpServers", "zirah-calculator"));
        QVERIFY(kiro.contains("\"web\": {\"url\": \"https://example.org\"}"));
        QCOMPARE(QFileInfo(home + "/.kiro/skills/zirah-calculator/SKILL.md").symLinkTarget(), QString::fromLatin1(kSkillTarget));
        // (its own mode kept)
        struct stat km{};
        QVERIFY(::lstat(QFile::encodeName(home + "/.kiro/settings/mcp.json").constData(), &km) == 0);
        QCOMPARE(km.st_mode & 0777, mode_t(0666 & ~currentUmask()));   // (as QFile made it)
        // Claude Code's skill (its folder is a plain one)
        QCOMPARE(QFileInfo(home + "/.claude/skills/zirah-calculator/SKILL.md").symLinkTarget(), QString::fromLatin1(kSkillTarget));
        QCOMPARE(look(home).value("kiro").toBool(), true);

        // Unticked: out again, the person's own entries kept, the skill folder gone
        QVERIFY(apply(home, {{"kiro", false}}).isEmpty());
        const QByteArray kiroAfter = readAll(home + "/.kiro/settings/mcp.json");
        QVERIFY(!hasJsonEntry(kiroAfter, "mcpServers", "zirah-calculator"));
        QCOMPARE(kiroAfter, QByteArray("{\n  \"mcpServers\": {\n    \"web\": {\"url\": \"https://example.org\"}\n  }\n}\n"));
        QVERIFY(!QFileInfo::exists(home + "/.kiro/skills/zirah-calculator"));
        QCOMPARE(look(home).value("kiro").toBool(), false);
    }

    void freshHome()
    {
        QTemporaryDir dir;
        const QString home = dir.path();
        QVERIFY(apply(home, {{"claude", true}, {"codex", true}, {"kiro", false}}).isEmpty());
        QVERIFY(hasJsonEntry(readAll(home + "/.claude.json"), "mcpServers", "zirah-calculator"));
        QCOMPARE(QJsonDocument::fromJson(readAll(home + "/.claude.json")).object().value("mcpServers").toObject().value("zirah-calculator").toObject().value("type").toString(),
                 QStringLiteral("stdio"));
        QVERIFY(hasJsonEntry(readAll(home + "/.config/Claude/claude_desktop_config.json"), "mcpServers", "zirah-calculator"));
        QVERIFY(hasTomlEntry(readAll(home + "/.codex/config.toml")));
        QCOMPARE(QFileInfo(home + "/.agents/skills/zirah-calculator/SKILL.md").symLinkTarget(), QString::fromLatin1(kSkillTarget));
        QVERIFY(!QFileInfo::exists(home + "/.kiro"));
        struct stat st{};
        QVERIFY(::stat(QFile::encodeName(home + "/.codex").constData(), &st) == 0);
        QCOMPARE(st.st_mode & 0777, mode_t(0700));
        QVERIFY(::stat(QFile::encodeName(home + "/.claude.json").constData(), &st) == 0);
        QCOMPARE(st.st_mode & 0777, mode_t(0600));
        const QVariantMap l = look(home);
        QVERIFY(l.value("claude").toBool() && l.value("codex").toBool() && !l.value("kiro").toBool());
        // A skill of the person's own with the same name is theirs: kept
        writeAll(home + "/.kiro/skills/zirah-calculator/SKILL.md", "mine");
        QVERIFY(apply(home, {{"kiro", true}}).isEmpty());
        QCOMPARE(readAll(home + "/.kiro/skills/zirah-calculator/SKILL.md"), QByteArray("mine"));
        QVERIFY(apply(home, {{"kiro", false}, {"claude", false}, {"codex", false}}).isEmpty());
        QCOMPARE(readAll(home + "/.kiro/skills/zirah-calculator/SKILL.md"), QByteArray("mine"));
        QVERIFY(!hasJsonEntry(readAll(home + "/.claude.json"), "mcpServers", "zirah-calculator"));
        QVERIFY(!hasTomlEntry(readAll(home + "/.codex/config.toml")));
        QVERIFY(!QFileInfo::exists(home + "/.agents/skills/zirah-calculator"));
    }

    // Which AI apps have been in the box: their own folders, never links the box planted
    void foundInAHome()
    {
        QTemporaryDir dir;
        const QString home = dir.path();
        QVariantMap f = found(home);
        QVERIFY(!f.value("claude").toBool() && !f.value("codex").toBool() && !f.value("kiro").toBool());
        writeAll(home + "/.claude.json", "{}");
        QVERIFY(QDir().mkpath(home + "/.kiro"));
        f = found(home);
        QVERIFY(f.value("claude").toBool() && !f.value("codex").toBool() && f.value("kiro").toBool());
        QVERIFY(QFile::link(dir.path() + "/.kiro", home + "/.codex"));
        QVERIFY(!found(home).value("codex").toBool());
        QVERIFY(QDir().mkpath(home + "/.config/Claude"));
        QVERIFY(QFile::remove(home + "/.claude.json"));
        QVERIFY(found(home).value("claude").toBool());
        QVERIFY(found(home + "/not-there").isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestAiApps)
#include "tst_aiapps.moc"
