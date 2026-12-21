// The top bar's menus from apps' sockets (appcommands.h, commandsanitize.h):
// what's kept of a list, who may give one, and that a command goes back only
// to the app that listed it.
//
//   make tests APP=appcommands
#include "appcommands.h"
#include "commandsanitize.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>
#include <unistd.h>

namespace
{
// A hostile list: a menu called "window", markup, control and direction
// characters, an entry far too long, fields the shell alone may give
QByteArray hostileList()
{
    QJsonArray entries{
        QJsonObject{{"id", "open"}, {"menu", "file"}, {"label", "<b>Open</b>\u202E\tnow"}, {"shortcut", "Ctrl+O"}, {"own", true}},
        QJsonObject{{"id", "close"}, {"menu", "window"}, {"label", "Close Window"}},
        QJsonObject{{"id", "window.close"}, {"menu", "file"}, {"label", "Close the shell's way"}},
        QJsonObject{{"id", "bad id!"}, {"menu", "file"}, {"label", "Bad id"}},
        QJsonObject{{"id", "long"}, {"menu", "file"}, {"label", QString(500, u'x')}},
        QJsonObject{{"id", "off"}, {"menu", "file"}, {"label", "Greyed"}, {"enabled", false}, {"reason", "Because"}},
        QJsonObject{{"id", "more"}, {"menu", "file"}, {"label", "More"}, {"submenu", QJsonArray{QJsonObject{{"id", "deep"}, {"label", "Deep"}}}}},
    };
    const QJsonObject list{{"app", "Fake"},
                           {"menus", QJsonArray{QJsonObject{{"id", "file"}, {"title", "File"}}, QJsonObject{{"id", "window"}, {"title", "Window"}},
                                                QJsonObject{{"id", "x"}, {"title", "Icon"}, {"icon", "url(javascript:1)"}}}},
                           {"entries", entries}};
    return QJsonDocument(list).toJson(QJsonDocument::Compact) + '\n';
}
}

class AppCommandsTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_run;
    QLocalServer m_server;
    QList<QByteArray> m_heard;

    QString socketPath(pid_t pid) const { return m_run.path() + QStringLiteral("/zirah-commands/%1.sock").arg(pid); }
    void serve(pid_t named)
    {
        m_server.close();
        QLocalServer::removeServer(socketPath(named));
        QVERIFY(m_server.listen(socketPath(named)));
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_run.isValid());
        qputenv("XDG_RUNTIME_DIR", QFile::encodeName(m_run.path()));
        QVERIFY(QDir(m_run.path()).mkdir(QStringLiteral("zirah-commands")));
        ::chmod(QFile::encodeName(m_run.path() + QStringLiteral("/zirah-commands")).constData(), 0700);
        connect(&m_server, &QLocalServer::newConnection, this, [this] {
            while (QLocalSocket *s = m_server.nextPendingConnection()) {
                connect(s, &QLocalSocket::readyRead, s, [this, s] {
                    if (!s->canReadLine()) return;
                    const QByteArray line = s->readLine().trimmed();
                    m_heard << line;
                    s->write(line.contains("\"get\"") ? hostileList() : QByteArray("{\"ok\":true}\n"));
                    s->flush();
                    s->disconnectFromServer();
                });
                connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
            }
        });
    }

    void plainText()
    {
        QCOMPARE(zirah::commands::plain(QStringLiteral("a\u202Eb\tc\u2066d"), 80), QStringLiteral("ab cd"));
        QCOMPARE(zirah::commands::plain(QString(100, u'x'), 80).size(), 80);
        // (never half a letter: an emoji at the cut goes whole)
        QCOMPARE(zirah::commands::plain(QString(79, u'x') + QString::fromUtf8("😀"), 80).size(), 79);
        QVERIFY(zirah::commands::validId(QStringLiteral("file.open:2-a_b")));
        QVERIFY(!zirah::commands::validId(QStringLiteral("bad id")));
        QVERIFY(!zirah::commands::validId(QString(65, u'a')));
        QVERIFY(zirah::commands::iconPath(QStringLiteral("url(javascript:1)")).isEmpty());
        QVERIFY(!zirah::commands::iconPath(QStringLiteral("M5 9l7 7 7-7")).isEmpty());
    }

    void sanitizeKeepsOnlyWhatsAllowed()
    {
        QSet<QString> runnable;
        const QJsonObject list = zirah::commands::sanitize(QJsonDocument::fromJson(hostileList()).toVariant().toMap(), &runnable);
        const QJsonArray menus = list.value("menus").toArray();
        QCOMPARE(menus.size(), 2);   // file and x; never "window"
        for (const QJsonValue &m : menus) QVERIFY(m.toObject().value("id").toString() != "window");
        QVERIFY(!menus.at(1).toObject().contains("icon"));
        QStringList ids;
        for (const QJsonValue &e : list.value("entries").toArray()) {
            const QJsonObject o = e.toObject();
            ids << o.value("id").toString();
            QVERIFY(!o.contains("own"));
            QVERIFY(o.value("label").toString().size() <= zirah::commands::kLabel);
            if (o.value("id") == "open") QCOMPARE(o.value("label").toString(), QStringLiteral("<b>Open</b> now"));
        }
        QCOMPARE(ids, (QStringList{"open", "window.close", "long", "off", "more"}));
        QVERIFY(runnable.contains("open") && runnable.contains("deep"));
        QVERIFY(!runnable.contains("off") && !runnable.contains("more") && !runnable.contains("close"));
    }

    void tooMany()
    {
        QVariantList entries;
        for (int i = 0; i < 1000; ++i) entries << QVariantMap{{"id", QStringLiteral("c%1").arg(i)}, {"menu", "file"}, {"label", "C"}};
        const QJsonObject list = zirah::commands::sanitize({{"menus", QVariantList{QVariantMap{{"id", "file"}, {"title", "File"}}}}, {"entries", entries}});
        QCOMPARE(list.value("entries").toArray().size(), zirah::commands::kMaxEntries);
    }

    void whoMayGive()
    {
        QVERIFY(AppCommands::zirahApp("org.zirah.Notes"));
        QVERIFY(!AppCommands::zirahApp("org.zirah.Site.teams"));
        QVERIFY(!AppCommands::zirahApp("org.zirahx.Notes"));
        QVERIFY(!AppCommands::zirahApp("com.example.Notes"));
        QVERIFY(!AppCommands::zirahApp("zirah.windows.notepad"));
        // This test is no Zirah program under /usr
        QVERIFY(!AppCommands::zirahProgram(::getpid()));
        QVERIFY(!AppCommands::zirahProgram(1));
    }

    // Its own window's list: shown, without the window menu or the shell's ids
    void ownWindow()
    {
        AppCommands::anyProgramForTests(true);
        serve(::getpid());
        AppCommands c(nullptr);
        QSignalSpy spy(&c, &AppCommands::changed);
        c.load(::getpid(), QStringLiteral("org.zirah.Fake"));
        QTRY_COMPARE(c.state(), QStringLiteral("ready"));
        QCOMPARE(c.menus().size(), 2);
        QStringList ids;
        for (const QVariant &e : c.entries()) ids << e.toMap().value("id").toString();
        QCOMPARE(ids, (QStringList{"open", "long", "off", "more"}));   // window.close: the shell's own kind
        m_heard.clear();
        QVERIFY(c.run("open"));
        QTRY_COMPARE(m_heard.size(), 1);
        QCOMPARE(m_heard.first(), QByteArray("{\"run\":\"open\"}"));
        QVERIFY(!c.run("off"));            // greyed
        QVERIFY(!c.run("window.close"));   // not the app's to give
        QVERIFY(!c.run("rm -rf"));
        // A web app's window never asks
        c.load(::getpid(), QStringLiteral("org.zirah.Site.teams"));
        QCOMPARE(c.state(), QStringLiteral("none"));
        QVERIFY(c.menus().isEmpty());
    }

    // A socket named for another window's process, opened by this one: nothing shown
    void anotherWindow()
    {
        AppCommands::anyProgramForTests(true);
        const pid_t other = ::getppid();
        serve(other);
        AppCommands c(nullptr);
        c.load(other, QStringLiteral("org.zirah.Fake"));
        QTRY_VERIFY(c.state() != QStringLiteral("asking"));
        QCOMPARE(c.state(), QStringLiteral("none"));
        QVERIFY(c.menus().isEmpty());
        QVERIFY(!c.run("open"));
        m_server.close();
    }

    // No answer in time: the Window part only
    void silent()
    {
        AppCommands::anyProgramForTests(true);
        QLocalServer quiet;
        QLocalServer::removeServer(socketPath(::getpid()));
        QVERIFY(quiet.listen(socketPath(::getpid())));
        AppCommands c(nullptr);
        QElapsedTimer t;
        t.start();
        c.load(::getpid(), QStringLiteral("org.zirah.Fake"));
        QTRY_COMPARE_WITH_TIMEOUT(c.state(), QStringLiteral("none"), 2000);
        QVERIFY(t.elapsed() < 1000);
    }
};

QTEST_GUILESS_MAIN(AppCommandsTest)
#include "tst_appcommands.moc"
