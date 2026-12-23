// The top bar's menus from apps' sockets (appcommands.h, commandsanitize.h):
// what's kept of a list, who may give one, and that a command goes back only
// to the app that listed it; and sealed apps' way in (commandsocket.h): who's
// turned away, one connection a process, only answers to what was asked.
//
//   make tests APP=appcommands
#include "appcommands.h"
#include "commandsanitize.h"
#include "commandsocket.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <csignal>
#include <cstring>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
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

// A sealed app's side, here in the test: connects to the shell's socket and
// answers what it's asked (a list for a get, ok for a run), or stays quiet
struct SealedApp
{
    QLocalSocket socket;
    QList<QByteArray> heard;
    bool answers = true;
    QByteArray list = hostileList();
    explicit SealedApp(const QString &path)
    {
        QObject::connect(&socket, &QLocalSocket::readyRead, &socket, [this] {
            while (socket.canReadLine()) {
                const QByteArray line = socket.readLine().trimmed();
                heard << line;
                if (answers) socket.write(line.contains("\"get\"") ? list : QByteArray("{\"ok\":true}\n"));
            }
        });
        socket.connectToServer(path);
    }
};

int pidfdOf(pid_t pid) { return int(::syscall(SYS_pidfd_open, pid, 0)); }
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

    // ---- sealed apps (appcommands.h, commandsocket.h) ----

    // The app's checks before it trusts the shell's socket
    void sealedAppsChecks()
    {
        QVERIFY(!zirah::commands::shellFolderOk("/tmp"));   // anyone may make things there
        QVERIFY(!zirah::commands::shellFolderOk(QFile::encodeName(m_run.path()).constData()));   // this user's own
        QVERIFY(!zirah::commands::shellFolderOk("/run/no-such-folder"));
        QCOMPARE(zirah::commands::shellSocket(1000), std::string("/run/zirah-shell/commands-1000.sock"));
        QLocalServer mine;
        const QString path = m_run.path() + QStringLiteral("/mine.sock");
        QVERIFY(mine.listen(path));
        QVERIFY(zirah::commands::shellSocketOk(QFile::encodeName(path).constData()));
        QFile file(m_run.path() + QStringLiteral("/plain"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(!zirah::commands::shellSocketOk(QFile::encodeName(file.fileName()).constData()));
    }

    // A pidfd stands for its process, not its number
    void stillTheSameProcess()
    {
        const int self = pidfdOf(::getpid());
        QVERIFY(self >= 0);
        QVERIFY(AppCommands::stillSame(self));
        ::close(self);
        const pid_t child = ::fork();
        if (child == 0) ::_exit(0);
        const int held = pidfdOf(child);
        QVERIFY(held >= 0);
        int status = 0;
        QCOMPARE(::waitpid(child, &status, 0), child);
        QVERIFY(!AppCommands::stillSame(held));   // ended: whoever gets its number later isn't it
        ::close(held);
        QVERIFY(!AppCommands::stillSame(-1));
    }

    // Asked for its list, it gives it; a command goes back to it; anything unasked and it's closed
    void sealedApp()
    {
        AppCommands::anyProgramForTests(true);
        AppCommands c(nullptr);
        const QString path = m_run.path() + QStringLiteral("/commands-test.sock");
        QVERIFY(c.listenForSealedAt(path));
        QCOMPARE(QFileInfo(path).permissions() & (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther), QFile::Permissions());
        SealedApp app(path);
        QTRY_COMPARE(c.sealedCount(), 1);
        c.load(::getpid(), QStringLiteral("org.zirah.Fake"));
        QTRY_COMPARE(c.state(), QStringLiteral("ready"));
        QCOMPARE(app.heard, (QList<QByteArray>{"{\"get\":true}"}));
        QCOMPARE(c.menus().size(), 2);   // its own and "x"; never "window"
        QVERIFY(c.run("open"));
        QTRY_COMPARE(app.heard.size(), 2);
        QCOMPARE(app.heard.last(), QByteArray("{\"run\":\"open\"}"));
        QVERIFY(!c.run("window.close"));
        // Something nobody asked for: closed, and the card has only the Window part
        app.socket.write("{\"menus\":[]}\n");
        QTRY_COMPARE(c.sealedCount(), 0);
        QTRY_COMPARE(app.socket.state(), QLocalSocket::UnconnectedState);
        QCOMPARE(c.state(), QStringLiteral("none"));
        QVERIFY(!c.run("open"));
        QFile::remove(path);
    }

    // A second connection of one process takes the first one's place
    void sealedOnePerProcess()
    {
        AppCommands::anyProgramForTests(true);
        AppCommands c(nullptr);
        const QString path = m_run.path() + QStringLiteral("/commands-one.sock");
        QVERIFY(c.listenForSealedAt(path));
        SealedApp first(path);
        QTRY_COMPARE(c.sealedCount(), 1);
        SealedApp second(path);
        QTRY_COMPARE(first.socket.state(), QLocalSocket::UnconnectedState);
        QCOMPARE(c.sealedCount(), 1);
        c.load(::getpid(), QStringLiteral("org.zirah.Fake"));
        QTRY_COMPARE(c.state(), QStringLiteral("ready"));
        QVERIFY(first.heard.isEmpty());
        QCOMPARE(second.heard.size(), 1);
        QFile::remove(path);
    }

    // A program that isn't one of Zirah's: turned away at once, and its window gets nothing
    void sealedNotZirah()
    {
        AppCommands::anyProgramForTests(false);   // (this test isn't /usr/bin/zirah-*)
        AppCommands c(nullptr);
        const QString path = m_run.path() + QStringLiteral("/commands-spoof.sock");
        QVERIFY(c.listenForSealedAt(path));
        SealedApp fake(path);
        QTRY_COMPARE(fake.socket.state(), QLocalSocket::UnconnectedState);
        QCOMPARE(c.sealedCount(), 0);
        c.load(::getpid(), QStringLiteral("org.zirah.Reader"));
        QCOMPARE(c.state(), QStringLiteral("none"));
        QVERIFY(fake.heard.isEmpty());
        QFile::remove(path);
    }

    // A process that has ended by the time it's looked at: turned away
    void sealedGone()
    {
        AppCommands::anyProgramForTests(true);
        AppCommands c(nullptr);
        const QString path = m_run.path() + QStringLiteral("/commands-gone.sock");
        QVERIFY(c.listenForSealedAt(path));
        const QByteArray name = QFile::encodeName(path);
        const pid_t child = ::fork();
        if (child == 0) {
            const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
            struct sockaddr_un addr{};
            addr.sun_family = AF_UNIX;
            std::memcpy(addr.sun_path, name.constData(), size_t(name.size()));
            ::_exit(::connect(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof addr) == 0 ? 0 : 1);
        }
        int status = 0;
        QCOMPARE(::waitpid(child, &status, 0), child);
        QCOMPARE(WEXITSTATUS(status), 0);
        QTest::qWait(200);
        QCOMPARE(c.sealedCount(), 0);
        QFile::remove(path);
    }

    // No answer in time: the Window part only, and a late answer changes nothing
    void sealedSilent()
    {
        AppCommands::anyProgramForTests(true);
        AppCommands c(nullptr);
        const QString path = m_run.path() + QStringLiteral("/commands-late.sock");
        QVERIFY(c.listenForSealedAt(path));
        SealedApp app(path);
        app.answers = false;
        QTRY_COMPARE(c.sealedCount(), 1);
        QElapsedTimer t;
        t.start();
        c.load(::getpid(), QStringLiteral("org.zirah.Fake"));
        QTRY_COMPARE_WITH_TIMEOUT(c.state(), QStringLiteral("none"), 2000);
        QVERIFY(t.elapsed() < 1000);
        app.socket.write(hostileList());
        QTest::qWait(200);
        QCOMPARE(c.state(), QStringLiteral("none"));
        QVERIFY(c.menus().isEmpty());
        QCOMPARE(c.sealedCount(), 1);   // (an answer that was asked for, if late)
        QFile::remove(path);
    }

    // A list bigger than any may be: closed
    void sealedTooBig()
    {
        AppCommands::anyProgramForTests(true);
        AppCommands c(nullptr);
        const QString path = m_run.path() + QStringLiteral("/commands-big.sock");
        QVERIFY(c.listenForSealedAt(path));
        SealedApp app(path);
        app.list = QByteArray(zirah::commands::kMaxMessage + 10, 'x') + '\n';
        QTRY_COMPARE(c.sealedCount(), 1);
        c.load(::getpid(), QStringLiteral("org.zirah.Fake"));
        QTRY_COMPARE(c.sealedCount(), 0);
        QCOMPARE(c.state(), QStringLiteral("none"));
        QFile::remove(path);
    }
};

QTEST_GUILESS_MAIN(AppCommandsTest)
#include "tst_appcommands.moc"
