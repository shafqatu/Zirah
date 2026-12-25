// Leaving cleanly when the desktop goes (src/common/desktopgone.h): Qt's
// "The Wayland connection broke" before its _exit(-1) ends the program with 3
// when nobody listens on the compositor's socket any more, and changes
// nothing while the compositor is still there.
#include "../../common/desktopgone.h"

#include <QTemporaryDir>
#include <QTest>

#include <sys/wait.h>

class DesktopGone : public QObject
{
    Q_OBJECT
    QTemporaryDir m_run;

    // How a child that says `words` as Qt would, then ends as Qt does, ends
    int endOf(const char *words)
    {
        const pid_t pid = ::fork();
        if (pid == 0) {
            zirah::endCleanlyWhenTheDesktopGoes();
            qWarning("%s", words);
            ::_exit(255);   // (Qt's _exit(-1))
        }
        int status = 0;
        ::waitpid(pid, &status, 0);
        return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    }
    int listening(bool keep)
    {
        const QByteArray path = QFile::encodeName(m_run.filePath(QStringLiteral("wayland-1")));
        ::unlink(path.constData());
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::memcpy(addr.sun_path, path.constData(), size_t(path.size()) + 1);
        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 || ::listen(fd, 2) != 0) return -1;
        if (!keep) { ::close(fd); return 0; }   // (the file stays, nobody listens: refused)
        return fd;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_run.isValid());
        qputenv("XDG_RUNTIME_DIR", QFile::encodeName(m_run.path()));
        qputenv("WAYLAND_DISPLAY", "wayland-1");
        qunsetenv("WAYLAND_SOCKET");
        qunsetenv("QT_QPA_PLATFORM");
    }
    void goneAtLogOut()
    {
        ::unlink(QFile::encodeName(m_run.filePath(QStringLiteral("wayland-1"))).constData());
        QCOMPARE(endOf("The Wayland connection broke. Did the Wayland compositor die?"), zirah::kDesktopGoneExit);
        QCOMPARE(endOf("The Wayland connection broke during blocking read event. Did the Wayland compositor die?"), zirah::kDesktopGoneExit);
    }
    void refusedSocket()
    {
        QCOMPARE(listening(false), 0);
        QCOMPARE(endOf("The Wayland connection experienced a fatal error: Broken pipe"), zirah::kDesktopGoneExit);
    }
    void compositorStillThere()
    {
        const int fd = listening(true);
        QVERIFY(fd >= 0);
        QElapsedTimer t;
        t.start();
        QCOMPARE(endOf("The Wayland connection broke. Did the Wayland compositor die?"), 255);
        // (it looks for 1.5 s, then lets Qt end it; a full queue doesn't hold it up)
        QVERIFY(t.elapsed() < 5000);
        // Other words change nothing, at once
        t.restart();
        QCOMPARE(endOf("QQmlApplicationEngine failed to load component"), 255);
        QVERIFY(t.elapsed() < 1000);
        ::close(fd);
    }
};

QTEST_GUILESS_MAIN(DesktopGone)
#include "tst_desktopgone.moc"
