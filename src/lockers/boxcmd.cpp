// zirah-box-commands: a command typed in Zirah Terminal that Zirah doesn't
// have, answered by one of the person's Linux boxes (boxanswers.h says which,
// boxfolder.h how the box gets to see the project folder while it runs).
//
// It runs under three names:
//   box …                  the command people type (see usage() below)
//   gcc, cmake, …          the links in ~/.local/share/zirah/box-commands
//   zirah-box-commands    for Zirah itself:
//       cmd [--box BOX] NAME [ARG…]   answer NAME (zirah-box cmd, and Terminal's shell for a name it doesn't know)
//       missed [--tell] FILE [ARG…]   a program that didn't start: does it need a box's newer parts? (zirah.zsh)
//       index [BOX]             read what the boxes have (Lockers, after an install)
//       names ROOT              the commands in a box's files, one per line (inside podman unshare)
//       words [BOX]             the boxes, or a box's commands (Tab, after "box")
//
// Questions are asked on the terminal itself, never through what the command
// reads or writes, so pipes and scripts work. Without a terminal in front
// (Zirah Jobs, a service) nothing is asked: it stops and says why.
//
// The command's own program runs in the box through `podman exec`. This stays
// until it ends: it passes on Ctrl+C where Podman doesn't, gives back the
// command's result, and a small helper (keep()) closes the folder again once
// nothing the command started is left in the box, also if this was killed.
#include "boxanswers.h"
#include "boxfolder.h"
#include "boxindex.h"
#include "boxpm.h"
#include "boxuse.h"
#include "../common/diarytell.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QUuid>

#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <vector>

using namespace lockers;
using namespace lockers::answers;

namespace
{
struct Words { Q_DECLARE_TR_FUNCTIONS(BoxCommands) };

QString s_path;          // the person's search path, as this was started with
QStringList s_names;     // every box (for "box NAME")

// ------------------------------------------------------------ the terminal

class Term
{
  public:
    Term()
    {
        m_fd = open("/dev/tty", O_RDWR | O_CLOEXEC | O_NOCTTY);
        // In front: a command put in the background can't ask
        if (m_fd >= 0 && tcgetpgrp(m_fd) != getpgrp()) { ::close(m_fd); m_fd = -1; }
        m_colours = !qEnvironmentVariableIsSet("NO_COLOR") && qgetenv("TERM") != "dumb";
    }
    bool here() const { return m_fd >= 0; }
    void say(const QString &text) const
    {
        const QByteArray t = text.toUtf8() + '\n';
        if (m_fd >= 0) (void)!write(m_fd, t.constData(), size_t(t.size()));
        else { fputs(t.constData(), stderr); fflush(stderr); }
    }
    /** Only for a person: nothing without a terminal. */
    void note(const QString &text) const { if (m_fd >= 0) say(text); }
    QString dim(const QString &s) const { return m_colours ? QStringLiteral("\x1b[2m") + s + QStringLiteral("\x1b[22m") : s; }
    QString bold(const QString &s) const { return m_colours ? QStringLiteral("\x1b[1m") + s + QStringLiteral("\x1b[22m") : s; }
    QString tile(const QString &letter, const QString &hue) const
    {
        if (!m_colours || hue.size() != 7) return '[' + letter + ']';
        const int rgb = hue.mid(1).toInt(nullptr, 16);
        return QStringLiteral("\x1b[1;38;2;255;255;255;48;2;%1;%2;%3m %4 \x1b[0m").arg(rgb >> 16).arg((rgb >> 8) & 255).arg(rgb & 255).arg(letter);
    }
    QString name(const Box &b) const { return tile(b.letter, b.hue) + ' ' + bold(b.name); }

    /** One key, lower case: a letter or digit, '\r' for Enter, 27 for Esc,
     *  3 for Ctrl+C. What was typed before the question doesn't count. */
    int key() const
    {
        termios was {}, raw {};
        if (m_fd < 0 || tcgetattr(m_fd, &was) != 0) return 27;
        raw = was;
        raw.c_lflag &= ~tcflag_t(ICANON | ECHO | ISIG);
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        tcsetattr(m_fd, TCSAFLUSH, &raw);
        int k = 27;
        for (;;) {
            unsigned char c;
            const ssize_t n = read(m_fd, &c, 1);
            if (n < 0 && errno == EINTR) continue;
            if (n != 1) break;
            if (c == 27) {
                // An arrow or function key is Esc and more: not the Esc key
                pollfd p{m_fd, POLLIN, 0};
                if (poll(&p, 1, 40) > 0) {
                    while (poll(&p, 1, 10) > 0 && read(m_fd, &c, 1) == 1) {}
                    continue;
                }
                break;
            }
            k = c == '\n' ? '\r' : c == 4 ? 27 : tolower(c);
            break;
        }
        tcsetattr(m_fd, TCSAFLUSH, &was);
        return k;
    }
    /** Yes or no; Enter is yes. Without a terminal: no. */
    bool yes(const QString &question) const
    {
        if (m_fd < 0) return false;
        // (the letters on the keyboard are the same whatever the language)
        const QByteArray q = (question + QStringLiteral("  [Y] [N] ")).toUtf8();
        (void)!write(m_fd, q.constData(), size_t(q.size()));
        for (;;) {
            const int k = key();
            if (k == 3) { say(QString()); _exit(130); }
            const bool y = k == 'y' || k == '\r';
            if (!y && k != 'n' && k != 27) continue;
            say(y ? QStringLiteral("Y") : QStringLiteral("N"));
            return y;
        }
    }

  private:
    int m_fd = -1;
    bool m_colours = true;
};

Term &term()
{
    static Term t;
    return t;
}

int width(const QString &s)
{
    // Letters that take two places (Chinese), and marks that take none
    int w = 0;
    for (const char32_t c : s.toUcs4()) {
        if (QChar::isMark(c)) continue;
        w += (c >= 0x1100 && c <= 0x115F) || (c >= 0x2E80 && c <= 0xA4CF) || (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0xF900 && c <= 0xFAFF)
                     || (c >= 0xFE30 && c <= 0xFE6F) || (c >= 0xFF00 && c <= 0xFF60) || (c >= 0x1F300 && c <= 0x1FAFF) ? 2 : 1;
    }
    return w;
}
QString padded(const QString &s, int to) { return s + QString(qMax(0, to - width(s)), ' '); }

[[noreturn]] void becomes(const QString &program, const QStringList &arguments, bool personsPath)
{
    if (personsPath) qputenv("PATH", s_path.toUtf8());
    QList<QByteArray> a;
    a << QFile::encodeName(program);
    for (const QString &x : arguments) a << QFile::encodeName(x);
    std::vector<char *> argv;
    for (QByteArray &x : a) argv.push_back(x.data());
    argv.push_back(nullptr);
    execv(argv[0], argv.data());
    fprintf(stderr, "%s: %s\n", argv[0], strerror(errno));
    _exit(126);
}

// What zsh says itself for a word it doesn't know
int notFound(const QString &name)
{
    fprintf(stderr, "zsh: command not found: %s\n", qPrintable(name));
    return 127;
}

QString hereNow()
{
    char buf[PATH_MAX];
    return getcwd(buf, sizeof buf) ? QFile::decodeName(buf) : QString();
}

const Box *find(const QList<Box> &boxes, const QString &name)
{
    for (const Box &b : boxes)
        if (b.name == name) return &b;
    return nullptr;
}

// Reads the lists again, in the background: something may have been installed
void indexLater(const QString &box = {})
{
    QProcess p;
    p.setProgram(kProgram);
    p.setArguments(box.isEmpty() ? QStringList{QStringLiteral("index")} : QStringList{QStringLiteral("index"), box});
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    p.setWorkingDirectory(QStringLiteral("/"));
    p.startDetached();
}

// ------------------------------------------------------------ in the box

struct Job
{
    QString box;
    QStringList command;        // empty: a shell
    QString folder;             // the project folder it may see, or ""
    QStringList sees;
    QString cwd;
    bool gitToo = false;        // this box answers git here, so it may write .git
};

QString mark(const QByteArray &environ)
{
    for (const QByteArray &e : environ.split('\0'))
        if (const QByteArrayView pre("ZIRAH_BOX_CALL="); e.startsWith(pre)) return QString::fromLatin1(e.mid(pre.size()));
    return {};
}

// The programs in the box that this call started (they have its mark in their
// environment). `main`: only the command itself, which Podman's keeper started.
QList<pid_t> started(const QString &containerId, const QString &call, bool main)
{
    QList<pid_t> out;
    for (const int pid : boxPids(containerId)) {
        QFile env(QStringLiteral("/proc/%1/environ").arg(pid));
        if (!env.open(QIODevice::ReadOnly) || mark(env.readAll()) != call) continue;
        QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
        if (!stat.open(QIODevice::ReadOnly)) continue;
        const QByteArray s = stat.readAll();
        const QList<QByteArray> f = s.mid(s.lastIndexOf(')') + 2).split(' ');
        if (f.value(0) == "Z" || f.value(0) == "X") continue;
        if (main) {
            QFile comm(QStringLiteral("/proc/%1/comm").arg(f.value(1).toInt()));
            if (!comm.open(QIODevice::ReadOnly) || comm.readAll().trimmed() != "conmon") continue;
        } else if (boxHelper(QString::fromUtf8(s.mid(s.indexOf('(') + 1, s.lastIndexOf(')') - s.indexOf('(') - 1)))) {
            continue;   // D-Bus, GnuPG's agent and the like stay behind; nobody waits for them
        }
        out << pid;
    }
    return out;
}

// What was used where, for Lockers › Terminal commands › Folders
void remember(const Job &job)
{
    if (job.folder.isEmpty()) return;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const QString name = job.command.value(0).section('/', -1);
    const Folder was = Settings::read().folders.value(job.folder);
    if (now - was.lastUsed < 60 && was.lastBox == job.box && (name.isEmpty() || was.commands.value(0) == name)) return;
    Settings::change([&](Settings &s) {
        Folder &f = s.folders[job.folder];
        f.lastUsed = now;
        f.lastBox = job.box;
        if (!name.isEmpty()) {
            f.commands.removeAll(name);
            f.commands.prepend(name);
            while (f.commands.size() > 8) f.commands.removeLast();
        }
        // Not more than the last hundred, the oldest without a setting go first
        while (s.folders.size() > 100) {
            auto oldest = s.folders.end();
            for (auto it = s.folders.begin(); it != s.folders.end(); ++it)
                if (it.value().box.isEmpty() && it.value().sees.isEmpty() && (oldest == s.folders.end() || it.value().lastUsed < oldest.value().lastUsed)) oldest = it;
            if (oldest == s.folders.end()) break;
            s.folders.erase(oldest);
        }
    });
}

// The helper that closes the folder. It waits for this program to end (the
// pipe's other end closes, however it ends), then for what the command left
// running in the box, such as an editor's window.
void keep(BoxFolders &folders, int gone, const Job &job, const Live &live, const QString &call, const QString &stampBefore)
{
    if (fork() != 0) return;
    setsid();
    (void)!chdir("/");
    const int null = open("/dev/null", O_RDWR);
    for (int fd = 0; fd < 3; ++fd) dup2(null, fd);
    // Nothing else of this program's may stay open here: a pipe the command
    // writes to would never end
    const QList<int> holds = folders.holds();
    for (int fd = 3; fd < 256; ++fd)
        if (fd != gone && !holds.contains(fd)) ::close(fd);
    signal(SIGPIPE, SIG_IGN);
    char c;
    while (read(gone, &c, 1) < 0 && errno == EINTR) {}
    remember(job);
    for (;;) {
        const QList<pid_t> left = started(live.id, call, false);
        if (left.isEmpty()) break;
        // Asleep until one of them ends
        const int fd = int(syscall(SYS_pidfd_open, left.first(), 0));
        if (fd < 0) { usleep(200000); continue; }
        pollfd p{fd, POLLIN, 0};
        poll(&p, 1, -1);
        ::close(fd);
    }
    folders.close();
    // Something was installed in it: its commands again
    Box now;
    now.id = live.id;
    now.stamp = stampBefore;
    now.commands.insert(QStringLiteral("x"), {});
    if (readNames(live, &now)) {
        ::execl(kProgram.toLocal8Bit().constData(), "zirah-box-commands", "index", live.name.toLocal8Bit().constData(), nullptr);
    }
    _exit(0);
}

volatile sig_atomic_t s_signal = 0;

int runJob(const Job &job)
{
    // A putting back to an earlier day that was left in the middle is finished first, before
    // the box's lock below, which that needs for itself. When it can't be, the box stays
    // closed, and zirah-diary says why (src/diary)
    if (zirah::putBackLeft(QStringLiteral("box_") + job.box)) {
        QProcess p;
        p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        p.setStandardInputFile(QProcess::nullDevice());
        p.start(QStringLiteral("/usr/bin/zirah-diary"), {QStringLiteral("ready"), QStringLiteral("box:") + job.box});
        p.waitForFinished(-1);
        if (zirah::putBackLeft(QStringLiteral("box_") + job.box)) return 126;
    }
    // Held while it runs: a box that stops by itself (boxidle.cpp) doesn't now.
    // Touched: it's in use.
    const QByteArray lockFile = QFile::encodeName(boxLockFile(job.box));
    const int lock = open(lockFile.constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock >= 0) {
        futimens(lock, nullptr);
        QElapsedTimer t;
        t.start();
        while (flock(lock, LOCK_SH | LOCK_NB) != 0 && t.elapsed() < 60000) usleep(50000);
    }
    auto look = [&job](bool *ok) {
        for (const Live &b : liveBoxes(ok))
            if (b.name == job.box) return b;
        return Live();
    };
    bool ok = false;
    Live live = look(&ok);
    if (!ok) { term().say(Words::tr("Podman doesn’t answer, so your boxes can’t either.")); return 126; }
    if (live.name.isEmpty()) {
        refresh(answering(liveBoxes()), false);
        term().say(Words::tr("There’s no box called %1 any more.").arg(job.box));
        return 127;
    }
    // Stopped, or started before this session, whose window and sound sockets it needs
    struct stat st;
    QString sock = qEnvironmentVariable("WAYLAND_DISPLAY", QStringLiteral("wayland-1"));
    if (!sock.startsWith('/')) sock = QFileInfo(runtimeDir()).path() + '/' + sock;
    if (!live.running || (stat(QFile::encodeName(sock).constData(), &st) == 0 && live.startedAt < st.st_mtim.tv_sec)) {
        int status = 0;
        output({QStringLiteral("/usr/bin/zirah-box"), QStringLiteral("start"), job.box}, &status, 120);
        live = look(nullptr);
        if (status != 0 || !live.running) { term().say(Words::tr("%1 didn’t start. Its page in Lockers says why.").arg(job.box)); return 126; }
    }

    const QString call = QUuid::createUuid().toString(QUuid::Id128);
    BoxFolders folders(job.box, live.pid, live.home);
    bool open = !job.folder.isEmpty();
    QStringList want;
    if (open) want << job.folder << job.sees;
    for (const QString &f : std::as_const(want)) {
        if (allowed(f) != Place::Open) continue;   // it was when it was chosen; it may have become a link since
        QString why;
        const auto r = folders.open(f, job.gitToo, job.command.value(0).section('/', -1), &why);
        if (r == BoxFolders::Failed) {
            term().say(Words::tr("%1 couldn’t be opened in %2 (%3).").arg(shown(f), job.box, why));
            if (f == job.folder) { folders.close(); return 126; }
        } else if (r == BoxFolders::Already && folders.readOnly() && f == job.folder) {
            term().note(term().dim(Words::tr("%1 may only read %2: that’s how it was made, in Lockers.").arg(job.box, shown(f))));
        }
    }

    int gone[2];
    if (pipe2(gone, O_CLOEXEC) != 0) return 126;
    QString stamp;
    for (const Box &b : readBoxes())
        if (b.name == job.box) stamp = b.stamp;
    keep(folders, gone[0], job, live, call, stamp);
    ::close(gone[0]);

    // What it runs with: its own search path, the terminal's kind, and the
    // settings compilers and build tools read. Nothing else of the person's
    // session: a variable may hold a password or a key.
    QStringList args{QStringLiteral("in"), job.box, open ? job.cwd : QDir::homePath(), QStringLiteral("--env"), QStringLiteral("PATH=") + pathInBox(QDir::homePath()),
                     QStringLiteral("--env"), QStringLiteral("ZIRAH_BOX_CALL=") + call};
    static const QSet<QString> pass{"TERM", "COLORTERM", "NO_COLOR", "FORCE_COLOR", "CLICOLOR", "CLICOLOR_FORCE", "CC", "CXX", "CPP", "LD", "AR", "AS", "NM", "FC",
        "CFLAGS", "CXXFLAGS", "CPPFLAGS", "LDFLAGS", "LDLIBS", "FFLAGS", "MAKEFLAGS", "DESTDIR", "PREFIX", "ARCH", "CROSS_COMPILE", "V", "VERBOSE", "DEBUG",
        "PKG_CONFIG_PATH", "LD_LIBRARY_PATH", "NINJA_STATUS", "GCC_COLORS", "RUST_BACKTRACE", "RUST_LOG", "RUSTFLAGS", "CARGO_TARGET_DIR", "GOOS", "GOARCH", "GOFLAGS",
        "CGO_ENABLED", "NODE_ENV", "NODE_OPTIONS", "PYTHONPATH", "PYTHONUNBUFFERED", "PYTHONDONTWRITEBYTECODE", "CLASSPATH", "PORT", "HOST", "CI", "TZ"};
    for (const QString &k : QProcessEnvironment::systemEnvironment().keys())
        if (pass.contains(k) || k.startsWith(QLatin1String("CMAKE_")) || k.startsWith(QLatin1String("CTEST_")) || k.startsWith(QLatin1String("CCACHE_")))
            args << QStringLiteral("--env") << k + '=' + qEnvironmentVariable(k.toLocal8Bit().constData());
    if (job.command.isEmpty()) {
        // Its prompt says whose it is, whatever the box's own start files say:
        // bash runs this once, after them
        const Tile t = tileFor(live.system.isEmpty() ? live.name : live.system.toLower());
        const int rgb = t.hue.mid(1).toInt(nullptr, 16);
        const QString prompt = QStringLiteral("\\n\\[\\e]0;%1: \\w\\a\\]\\[\\e[1;38;2;255;255;255;48;2;%2;%3;%4m\\] %5 \\[\\e[0m\\] \\[\\e[36m\\]\\u@%1\\[\\e[0m\\] \\[\\e[1;34m\\]\\w\\[\\e[0m\\]\\n\\$ ")
                                   .arg(job.box).arg(rgb >> 16).arg((rgb >> 8) & 255).arg(rgb & 255).arg(t.letter);
        args << QStringLiteral("--env") << QStringLiteral("PROMPT_COMMAND=PS1='%1'; unset PROMPT_COMMAND").arg(prompt) << job.box << QStringLiteral("sh")
             << QStringLiteral("-c") << QStringLiteral("if command -v bash >/dev/null 2>&1; then exec bash; else exec sh; fi");
    } else {
        args << job.box << job.command;
    }

    // Its X server runs already (zirah-box would ask the box, three times over)
    for (const int pid : boxPids(live.id)) {
        QFile comm(QStringLiteral("/proc/%1/comm").arg(pid));
        if (comm.open(QIODevice::ReadOnly) && comm.readAll().startsWith("xwayland-satell")) { qputenv("ZIRAH_BOX_X11", "up"); break; }
    }

    sigset_t watch, before;
    sigemptyset(&watch);
    for (int s : {SIGCHLD, SIGINT, SIGTERM, SIGHUP, SIGQUIT}) sigaddset(&watch, s);
    sigprocmask(SIG_BLOCK, &watch, &before);
    const pid_t child = fork();
    if (child < 0) return 126;
    if (child == 0) {
        sigprocmask(SIG_SETMASK, &before, nullptr);
        becomes(QStringLiteral("/usr/bin/zirah-box"), args, false);
    }
    int status = 0;
    for (;;) {
        siginfo_t info;
        const int s = sigwaitinfo(&watch, &info);
        if (s == SIGCHLD) {
            const pid_t p = waitpid(child, &status, WNOHANG | WUNTRACED);
            if (p == child && !WIFSTOPPED(status)) break;
        } else if (s > 0) {
            // Podman doesn't pass these on to the box
            for (const pid_t p : started(live.id, call, false)) kill(p, s);
            if (s == SIGTERM || s == SIGHUP) kill(child, s);
        }
    }
    // What it wrote to has closed (gcc … | head) or its window has: the box's
    // side would go on for nobody
    for (const pid_t p : started(live.id, call, true)) kill(p, SIGHUP);
    if (WIFSIGNALED(status)) {
        signal(WTERMSIG(status), SIG_DFL);
        sigprocmask(SIG_SETMASK, &before, nullptr);
        raise(WTERMSIG(status));
        return 128 + WTERMSIG(status);
    }
    return WEXITSTATUS(status);
}

// ------------------------------------------------------------ before it runs

QString notHere(Place p, const QString &cwd, const QString &box)
{
    switch (p) {
    case Place::Home: return Words::tr("Not here. Your whole home folder would be open to the box: keys, mail, everything.");
    case Place::Hidden: return Words::tr("Not here. Hidden folders like %1 hold settings and keys, so no box sees them.").arg(shown(cwd));
    case Place::BoxHomes: return Words::tr("Not here. These are your boxes’ own home folders. To work in one: box %1").arg(box);
    case Place::Drive: return Words::tr("Not here. The whole drive would be open to the box.");
    case Place::Backup: return Words::tr("Not here. No box sees your backups.");
    case Place::Others: return Words::tr("Not here. This folder isn’t yours.");
    default: return Words::tr("Not here. A box only sees folders in your home folder and on your drives.");
    }
}

// Works out what the box sees, says or asks what has to be said, and runs it
int runIn(const QString &box, const QStringList &command, bool gitToo, const QString &saidAlready = {})
{
    const Settings settings = Settings::read();
    const QList<Box> boxes = readBoxes();
    const QString cwd = hereNow();
    Job job;
    job.box = box;
    job.command = command;
    job.cwd = cwd;
    job.gitToo = gitToo;
    Place why = Place::Missing;
    job.folder = projectFolder(cwd, settings, &why);
    const QString name = command.value(0);
    Box tile;
    if (const Box *b = find(boxes, box)) tile = *b;
    else { const Tile t = tileFor(box); tile.name = box; tile.letter = t.letter; tile.hue = t.hue; }

    if (job.folder.isEmpty()) {
        // A file of this folder's can't be seen; a command without one runs all the same
        if (const QString file = fileHere(command.mid(1), cwd); !file.isEmpty()) {
            term().say(notHere(why, cwd, box));
            if (why == Place::Home || why == Place::Drive || why == Place::System) {
                const QString f = file.section('/', 0, 0);
                QString dir = QFileInfo(f).completeBaseName();
                if (dir.isEmpty() || dir == f) dir = QStringLiteral("project");
                term().say(Words::tr("Put %1 in a folder of its own:").arg(f));
                const QString base = why == Place::System ? QStringLiteral("~/") : QString();
                auto quoted = [](QString s) { return s.contains(QRegularExpression(QStringLiteral("[^A-Za-z0-9_./~+-]"))) ? '\'' + s.replace('\'', QLatin1String("'\\''")) + '\'' : s; };
                term().say(QStringLiteral("  mkdir %1%2 && mv %3 %1%2 && cd %1%2").arg(base, quoted(dir), quoted(f)));
            }
            return 1;
        }
        if (!command.isEmpty()) term().note(term().dim(Words::tr("%1 can’t see this folder, so %2 runs in the box’s own home.").arg(box, name)));
        return runJob(job);
    }

    job.sees = settings.folders.value(job.folder).sees;
    const Outside out = outsideOf(command.mid(1), cwd, job.folder, job.sees);
    for (const QString &f : out.folders) {
        if (!term().here()) {
            term().say(Words::tr("%1 is outside this folder, so %2 can’t see it.").arg(shown(f), box));
            continue;
        }
        term().say(Words::tr("%1 is outside this folder, so %2 can’t see it.").arg(shown(f), box));
        if (!term().yes(Words::tr("Let it see that folder too?"))) continue;
        job.sees << f;
        Settings::change([&](Settings &s) {
            Folder &x = s.folders[job.folder];
            if (!x.sees.contains(f)) x.sees << f;
            x.lastUsed = QDateTime::currentSecsSinceEpoch();
            x.lastBox = box;
        });
    }
    for (const QString &f : out.never) term().note(term().dim(Words::tr("%1 can’t see %2: no box may.").arg(box, shown(f))));

    if (!settings.folders.value(job.folder).told.contains(box)) {
        if (saidAlready != box) {
            const QString what = command.isEmpty() ? Words::tr("%1 can see %2 while you work in it.").arg(term().name(tile), shown(job.folder))
                                                   : Words::tr("%1 can see %2 while %3 runs.").arg(term().name(tile), shown(job.folder), name);
            term().note(what + ' ' + term().dim(Words::tr("(Said once for each folder)")));
        }
        if (term().here())
            Settings::change([&](Settings &s) {
                Folder &x = s.folders[job.folder];
                if (!x.told.contains(box)) x.told << box;
                if (!x.lastUsed) x.lastUsed = QDateTime::currentSecsSinceEpoch();
                if (x.lastBox.isEmpty()) x.lastBox = box;
            });
    }
    return runJob(job);
}

// This box answers git in this folder too (asked for, or chosen): it may write .git
bool answersGit(const QString &box, const QString &cwd, const Settings &s, const QList<Box> &boxes)
{
    const Answer a = decide(QStringLiteral("git"), s.boxOf(cwd), s, boxes, !zirahProgram(QStringLiteral("git"), s_path).isEmpty());
    return a.who == Answer::Box && a.box == box;
}

QString ask(const QString &name, const QStringList &having, const QList<Box> &boxes, const QString &folder, int *result)
{
    const Term &t = term();
    *result = 127;
    if (!t.here()) {
        t.say(Words::tr("%1: %2 of your boxes have it, and there’s nobody here to ask which. Choose one in Lockers › Terminal commands.").arg(name).arg(having.size()));
        return {};
    }
    // One question at a time (gcc … | as …): the second may be answered by then
    const int turn = open(QFile::encodeName(runtimeDir() + QStringLiteral("/question.turn")).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (turn >= 0)
        while (flock(turn, LOCK_EX) != 0 && errno == EINTR) {}
    if (const Answer again = decide(name, Settings::read().boxOf(hereNow()), Settings::read(), boxes, false); again.who == Answer::Box) {
        if (turn >= 0) close(turn);
        return again.box;
    }
    t.say(having.size() == 2 ? Words::tr("%1 isn’t part of Zirah. Two of your boxes have it:").arg(t.bold(name))
                             : Words::tr("%1 isn’t part of Zirah. %2 of your boxes have it:").arg(t.bold(name)).arg(having.size()));
    int wide = 0, wider = 0;
    const QStringList shownBoxes = having.mid(0, 9);
    for (const QString &b : shownBoxes) {
        wide = qMax(wide, width(b));
        wider = qMax(wider, width(name + ' ' + find(boxes, b)->commands.value(name).version));
    }
    QString keys;
    bool first = find(boxes, shownBoxes.first())->used > 0;
    for (int i = 0; i < shownBoxes.size(); ++i) {
        const Box &b = *find(boxes, shownBoxes.at(i));
        const QString version = b.commands.value(name).version;
        t.say(QStringLiteral("  [%1]  %2 %3  %4").arg(i + 1).arg(t.tile(b.letter, b.hue), t.bold(padded(b.name, wide)),
                                                        padded(version.isEmpty() ? QString() : name + ' ' + version, wider))
              + (i == 0 && first ? QStringLiteral("  ") + t.dim(Words::tr("used last")) : QString()));
        keys += QStringLiteral("[%1] ").arg(i + 1);
    }
    if (!folder.isEmpty()) t.say(t.dim(Words::tr("It can see this folder, %1, while it runs. Nothing else of yours.").arg(shown(folder))));
    t.say(Words::tr("Which one from now on?") + QStringLiteral("   ") + keys + QStringLiteral("  ") + t.dim(Words::tr("Enter: the first   Esc: neither")));
    QString box;
    for (;;) {
        const int k = t.key();
        if (k == '\r') box = shownBoxes.first();
        else if (k >= '1' && k < '1' + shownBoxes.size()) box = shownBoxes.at(k - '1');
        else if (k == 3) *result = 130;
        else if (k != 27) continue;
        break;
    }
    if (!box.isEmpty()) {
        Settings::change([&](Settings &s) { s.choose(name, box); });
        t.say(Words::tr("%1 answers %2 from now on.").arg(t.name(*find(boxes, box)), name) + QStringLiteral("  ")
              + t.dim(Words::tr("Change it: type box, or look in Lockers.")));
    }
    if (turn >= 0) close(turn);
    return box;
}

// "No box has cargo yet. Get it in ubuntu-26, with apt?"
bool get(const QString &name, const QString &box, const QString &question, QList<Box> *boxes)
{
    const Box *b = find(*boxes, box);
    if (!b || !term().here()) return false;
    const QString package = packageFor(name, b->pm);
    if (package.isEmpty() || !term().yes(question)) return false;
    output({QStringLiteral("/usr/bin/zirah-box"), QStringLiteral("start"), box}, nullptr, 120);
    // Its own words while it works: this can take minutes
    QProcess p;
    p.setProcessChannelMode(QProcess::ForwardedChannels);
    p.setStandardInputFile(QProcess::nullDevice());
    p.start(QStringLiteral("podman"), {QStringLiteral("exec"), QStringLiteral("--user"), QStringLiteral("root"), box, QStringLiteral("sh"), QStringLiteral("-c"),
                                       pmScript(b->pm, QStringLiteral("install"), package)});
    p.waitForFinished(-1);
    *boxes = refresh(answering(liveBoxes()), true, box);
    const Box *now = find(*boxes, box);
    if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0 && now && now->has(name)) return true;
    term().say(Words::tr("%1 wasn’t installed in %2.").arg(name, box));
    return false;
}

QString packageManagerName(const QString &pm) { return pm == QLatin1String("apt-get") ? QStringLiteral("apt") : pm; }

// A command typed, through a link, a script or the shell that didn't know it
int answer(const QString &name, const QStringList &arguments)
{
    if (name.contains('/')) return notFound(name);
    const QString own = zirahProgram(name, s_path);
    QList<Box> boxes = readBoxes();
    const QString cwd = hereNow();
    bool looked = false;
    for (;;) {
        const Settings settings = Settings::read();
        const Answer a = decide(name, settings.boxOf(cwd), settings, boxes, !own.isEmpty());
        if (a.who == Answer::Zirah) becomes(own, arguments, true);
        if (a.who == Answer::Box)
            return runIn(a.box, QStringList{name} + arguments, name == QLatin1String("git") || answersGit(a.box, cwd, settings, boxes));
        if (a.who == Answer::Ask) {
            // Their versions, for those that run and haven't said yet
            bool missing = false;
            for (const QString &b : a.boxes) missing = missing || !find(boxes, b)->details;
            if (missing && !looked && term().here()) {
                looked = true;
                bool ok = false;
                const QList<Live> live = liveBoxes(&ok);
                if (ok) boxes = refresh(answering(live), true);
                continue;
            }
            int result = 127;
            const QString box = ask(name, a.boxes, boxes, projectFolder(cwd, settings), &result);
            if (box.isEmpty()) return result;
            return runIn(box, QStringList{name} + arguments, answersGit(box, cwd, Settings::read(), boxes), box);
        }
        // Nobody, as far as the lists know: something may be new
        if (!looked && !zirahOnly(name)) {
            looked = true;
            bool ok = false;
            // (Lockers never used: Podman isn't even asked)
            if (!QFileInfo::exists(QDir::homePath() + QStringLiteral("/.local/share/containers/storage"))) break;
            const QList<Live> live = liveBoxes(&ok);
            if (!ok || live.isEmpty()) break;
            boxes = refresh(answering(live), false);
            // Packages and versions of what's new, when there's time
            for (const Live &l : live)
                if (const Box *b = find(boxes, l.name); l.running && b && !b->details) { indexLater(l.name); break; }
            continue;
        }
        break;
    }
    if (boxes.isEmpty() || zirahOnly(name)) return notFound(name);
    // Where to get it: this folder's box, the box chosen for something it belongs with, the last used
    const Settings settings = Settings::read();
    QString where = settings.boxOf(cwd);
    if (where.isEmpty() && !familyOf(name).isEmpty())
        for (auto it = settings.commands.begin(); it != settings.commands.end(); ++it)
            if (familyOf(it.key()) == familyOf(name)) where = it.value().box;
    if (!find(boxes, where)) where = boxes.first().name;
    const Box b = *find(boxes, where);
    if (packageFor(name, b.pm).isEmpty()) return notFound(name);
    if (!term().here()) {
        term().say(Words::tr("No box has %1 yet.").arg(name));
        return 127;
    }
    if (!get(name, where, Words::tr("No box has %1 yet. Get it in %2, with %3?").arg(name, term().name(b), packageManagerName(b.pm)), &boxes)) return 127;
    return runIn(where, QStringList{name} + arguments, answersGit(where, cwd, settings, boxes));
}

// ------------------------------------------------------------ box

// Commands worth a line in the list `box` shows, beside those chosen and used here
const QStringList &wellKnown()
{
    static const QStringList l{"git", "gcc", "g++", "clang", "make", "cmake", "ninja", "meson", "gdb", "python3", "python", "pip", "node", "npm", "cargo", "rustc", "go", "java",
                               "javac", "ruby", "php", "perl", "latex", "pdflatex", "yosys", "openocd", "avr-gcc"};
    return l;
}

int listHere()
{
    const QString cwd = hereNow();
    bool ok = false;
    const QList<Live> live = liveBoxes(&ok);
    if (!ok) { term().say(Words::tr("Podman doesn’t answer, so your boxes can’t either.")); return 1; }
    const QList<Box> boxes = refresh(answering(live), false);
    const Settings settings = Settings::read();
    Term &t = term();
    auto print = [&t](const QString &s) { t.here() && isatty(1) ? t.say(s) : (void)puts(s.toUtf8().constData()); };
    if (boxes.isEmpty()) {
        print(Words::tr("You have no Linux boxes yet. Lockers makes one: New Linux box."));
        return 0;
    }
    Place why = Place::Missing;
    const QString folder = projectFolder(cwd, settings, &why);
    const QString folderBox = settings.boxOf(cwd);
    print(Words::tr("Here, in %1:").arg(t.bold(shown(folder.isEmpty() ? cwd : folder))));
    QStringList names = settings.folders.value(folder).commands;
    names << settings.commands.keys() << wellKnown();
    names.removeDuplicates();
    struct Line { QString key, who, why; QStringList names; };
    QList<Line> lines;
    for (const QString &n : std::as_const(names)) {
        const bool own = !zirahProgram(n, s_path).isEmpty();
        const Answer a = decide(n, folderBox, settings, boxes, own);
        Line l;
        if (a.who == Answer::Nobody) continue;
        if (a.who == Answer::Zirah) {
            l = {QStringLiteral("zirah"), t.tile(QStringLiteral("◆"), QStringLiteral("#475569")) + ' ' + t.bold(QStringLiteral("Zirah")), Words::tr("its own"), {}};
            if (n != QLatin1String("git") && !std::any_of(boxes.begin(), boxes.end(), [&n](const Box &b) { return b.has(n); })) continue;
        } else if (a.who == Answer::Ask) {
            l = {QStringLiteral("ask"), t.tile(QStringLiteral("?"), QStringLiteral("#B45309")), Words::tr("asks you: %1 boxes have it").arg(a.boxes.size()), {}};
        } else {
            const QString because = a.why == Answer::FolderBox ? Words::tr("this folder’s box") : a.why == Answer::Only ? Words::tr("only there") : Words::tr("you chose it");
            l = {a.box + '\n' + because, t.name(*find(boxes, a.box)), because, {}};
        }
        auto it = std::find_if(lines.begin(), lines.end(), [&l](const Line &x) { return x.key == l.key; });
        if (it == lines.end()) { lines << l; it = lines.end() - 1; }
        if (it->names.size() < 7) it->names << n;
    }
    int wide = 8;
    for (const Line &l : std::as_const(lines)) wide = qMax(wide, width(l.names.join(QStringLiteral(", "))));
    for (const Line &l : std::as_const(lines)) print(QStringLiteral("  ") + padded(l.names.join(QStringLiteral(", ")), wide) + QStringLiteral("  ") + l.who + QStringLiteral("  ") + t.dim(l.why));
    if (folder.isEmpty()) print(t.dim(Words::tr("No box can see this folder. Go to a folder of your own first.")));
    else if (!folderBox.isEmpty()) print(t.dim(Words::tr("This folder’s box: %1. As usual again: box use usual").arg(folderBox)));
    const QString some = boxes.first().name;
    print(t.dim(Words::tr("Once: %1    This folder: %2    Inside: %3").arg(QStringLiteral("box %1 gcc …").arg(some), QStringLiteral("box use %1").arg(some), QStringLiteral("box %1").arg(some))));
    return 0;
}

int usage()
{
    printf("%s\n", qPrintable(Words::tr(
        "box                      which box answers which command here\n"
        "box NAME COMMAND …       run one command in that box, once\n"
        "box NAME                 a shell in that box, in this folder\n"
        "box use NAME             this folder uses that box from now on\n"
        "box use usual            this folder is as usual again\n"
        "box see FOLDER           this folder’s commands may see that folder too\n"
        "\n"
        "Part of a name is enough. More in Lockers › Terminal commands.")));
    return 0;
}

int useHere(const QString &which)
{
    const QString cwd = hereNow();
    const Settings settings = Settings::read();
    Place why = Place::Missing;
    const QString folder = projectFolder(cwd, settings, &why);
    if (folder.isEmpty()) { term().say(notHere(why, cwd, settings.boxOf(cwd).isEmpty() ? QStringLiteral("NAME") : settings.boxOf(cwd))); return 1; }
    if (which == QLatin1String("usual") || which == QLatin1String("--usual")) {
        const QString at = settings.folderWithBox(cwd);
        if (!at.isEmpty()) Settings::change([&at](Settings &s) { s.folders[at].box.clear(); });
        term().say(Words::tr("%1 is as usual again: the box you chose for each command.").arg(shown(at.isEmpty() ? folder : at)));
        return 0;
    }
    QStringList several;
    const QString box = boxNamed(which, s_names, &several);
    const QList<Box> boxes = readBoxes();
    if (box.isEmpty()) {
        term().say(several.isEmpty() ? Words::tr("No box is called %1. Your boxes: %2").arg(which, s_names.join(QStringLiteral(", ")))
                                     : Words::tr("%1 could be %2. Type a bit more of the name.").arg(which, several.join(QStringLiteral(", "))));
        return 1;
    }
    Settings::change([&](Settings &s) {
        Folder &f = s.folders[folder];
        f.box = box;
        if (!f.told.contains(box)) f.told << box;
    });
    Box b;
    if (const Box *x = find(boxes, box)) b = *x;
    b.name = box;
    term().say(Words::tr("%1 answers in %2 and the folders in it from now on.").arg(term().name(b), shown(folder)));
    return 0;
}

int seeHere(const QString &which)
{
    const QString cwd = hereNow();
    const Settings settings = Settings::read();
    Place why = Place::Missing;
    const QString folder = projectFolder(cwd, settings, &why);
    if (folder.isEmpty()) { term().say(notHere(why, cwd, QStringLiteral("NAME"))); return 1; }
    if (which.isEmpty()) {
        const QStringList sees = settings.folders.value(folder).sees;
        term().say(sees.isEmpty() ? Words::tr("Commands here see %1 and nothing else.").arg(shown(folder)) : Words::tr("Commands here see %1.").arg(shown(folder)));
        for (const QString &s : sees) term().say(QStringLiteral("  ") + shown(s));
        return 0;
    }
    const QString path = QFileInfo(QDir(cwd), which).canonicalFilePath();
    const Place p = allowed(path);
    if (p == Place::Missing) { term().say(Words::tr("There’s no folder %1.").arg(which)); return 1; }
    if (p != Place::Open) { term().say(Words::tr("%1 stays shut: no box may see it.").arg(shown(path))); return 1; }
    Settings::change([&](Settings &s) {
        Folder &f = s.folders[folder];
        if (path != folder && !path.startsWith(folder + '/') && !f.sees.contains(path)) f.sees << path;
        if (!f.lastUsed) f.lastUsed = QDateTime::currentSecsSinceEpoch();
    });
    term().say(Words::tr("Commands in %1 can see %2 too, while they run.").arg(shown(folder), shown(path)));
    return 0;
}

int box(const QStringList &args)
{
    if (args.isEmpty()) return listHere();
    const QString first = args.first();
    if (first == QLatin1String("--help") || first == QLatin1String("-h") || first == QLatin1String("help")) return usage();
    bool ok = false;
    const QList<Live> live = liveBoxes(&ok);
    if (!ok) { term().say(Words::tr("Podman doesn’t answer, so your boxes can’t either.")); return 126; }
    for (const Live &b : live) s_names << b.name;
    if (first == QLatin1String("use")) return args.size() < 2 ? listHere() : useHere(args.at(1));
    if (first == QLatin1String("see")) return seeHere(args.value(1));
    QStringList several;
    const QString name = boxNamed(first, s_names, &several);
    if (name.isEmpty()) {
        if (s_names.isEmpty()) term().say(Words::tr("You have no Linux boxes yet. Lockers makes one: New Linux box."));
        else if (!several.isEmpty()) term().say(Words::tr("%1 could be %2. Type a bit more of the name.").arg(first, several.join(QStringLiteral(", "))));
        else term().say(Words::tr("No box is called %1. Your boxes: %2").arg(first, s_names.join(QStringLiteral(", "))));
        return 127;
    }
    const QStringList command = args.mid(1);
    QList<Box> boxes = readBoxes();
    const QString cmd = command.value(0);
    const bool gitToo = cmd == QLatin1String("git") || answersGit(name, hereNow(), Settings::read(), boxes);
    if (command.isEmpty()) {
        if (!isatty(0) || !isatty(1)) { term().say(Words::tr("A shell needs a terminal. For one command: box %1 COMMAND").arg(name)); return 1; }
        return runIn(name, {}, gitToo);
    }
    // It isn't there: get it, when it's a command known here
    const Box *b = find(boxes, name);
    if (b && !cmd.contains('/') && !b->has(cmd)) {
        bool is = std::any_of(live.begin(), live.end(), [&name](const Live &l) { return l.name == name && l.running; });
        if (is) { boxes = refresh(answering(live), false, name); b = find(boxes, name); }
        if (b && !b->has(cmd) && !packageFor(cmd, b->pm).isEmpty() && term().here()
            && !get(cmd, name, Words::tr("%1 has no %2 yet. Get it there, with %3?").arg(term().name(*b), cmd, packageManagerName(b->pm)), &boxes))
            return 127;
    }
    return runIn(name, command, gitToo);
}

// ------------------------------------------------------------ a program that didn't start

// "robot was built in ubuntu-26 and needs its newer parts. Run it there?"
// The shell calls this when a program the person named by its path ended at
// once (zirah.zsh). It only speaks when Zirah's loader can't start it.
int missed(QStringList words)
{
    // --tell: the line it was started with can't be repeated word for word
    const bool tell = words.first() == QLatin1String("--tell");
    if (tell) words.removeFirst();
    const QString file = words.value(0);
    QFile f(file);
    if (!term().here() || !f.open(QIODevice::ReadOnly) || f.read(4) != "\x7f" "ELF") return 0;
    f.close();
#if defined(__aarch64__)
    const QString loader = QStringLiteral("/lib/ld-linux-aarch64.so.1");
#else
    const QString loader = QStringLiteral("/lib64/ld-linux-x86-64.so.2");
#endif
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(loader, {QStringLiteral("--list"), QFileInfo(file).absoluteFilePath()});
    if (!p.waitForFinished(5000) || !p.readAll().contains("not found")) return 0;
    const Settings settings = Settings::read();
    const QList<Box> boxes = readBoxes();
    const QString cwd = hereNow();
    const QString folder = projectFolder(cwd, settings);
    const QString built = settings.folders.value(folder).lastBox;
    const QString name = QFileInfo(file).fileName();
    const Box *b = find(boxes, built);
    if (!b) b = find(boxes, settings.boxOf(cwd));
    if (!b && !boxes.isEmpty()) b = &boxes.first();
    if (!b || folder.isEmpty()) return 0;
    // Built where it can't be seen from, such as a folder that isn't this project's
    const QString there = QFileInfo(file).canonicalFilePath();
    if (there != folder && !there.startsWith(folder + '/')) return 0;
    const QString again = QStringLiteral("box %1 %2").arg(b->name.section('-', 0, 0), file);
    if (tell) {
        term().say((b->name == built ? Words::tr("%1 was built in %2 and needs its newer parts. To run it there: %3") : Words::tr("%1 needs newer parts than Zirah has. In %2: %3"))
                       .arg(name, term().name(*b), again));
        return 0;
    }
    const QString question = b->name == built ? Words::tr("%1 was built in %2 and needs its newer parts. Run it there?").arg(name, term().name(*b))
                                              : Words::tr("%1 needs newer parts than Zirah has. Run it in %2?").arg(name, term().name(*b));
    if (!term().yes(question)) return 0;
    term().say(term().dim(Words::tr("Next time: %1").arg(again)));
    return runIn(b->name, words, false);
}

int index(const QString &only)
{
    bool ok = false;
    const QList<Live> live = liveBoxes(&ok);
    if (!ok) return 1;
    const QList<Box> boxes = refresh(answering(live), true, only);
    if (!boxes.isEmpty()) refreshZirah();
    if (!Settings::read().adopted && !boxes.isEmpty()) adoptOldScripts(boxes);
    writeChanged(Settings::read());
    return 0;
}
}   // namespace

int main(int argc, char *argv[])
{
    s_path = qEnvironmentVariable("PATH");
    // Zirah's own helpers from here on: a changed command would come back here
    qputenv("PATH", kSystemPath);
    qunsetenv("INVOCATION_ID");
    const QString me = QString::fromLocal8Bit(argc > 0 ? argv[0] : "").section('/', -1);
    QStringList args;
    for (int i = 1; i < argc; ++i) args << QFile::decodeName(argv[i]);
    // (Qt sees only the name: an argument such as -platform is the command's)
    int one = 1;
    QCoreApplication app(one, argv);
    if (me == QLatin1String("box")) return box(args);
    if (me != QLatin1String("zirah-box-commands")) return answer(me, args);
    const QString what = args.value(0);
    // (the Installer's commands name their box: appsbox.cpp)
    if (what == QLatin1String("cmd") && args.size() > 3 && args.at(1) == QLatin1String("--box")) return runIn(args.at(2), args.mid(3), args.at(3) == QLatin1String("git"));
    if (what == QLatin1String("cmd") && args.size() > 1) return answer(args.at(1), args.mid(2));
    if (what == QLatin1String("missed") && args.size() > 1) return missed(args.mid(1));
    if (what == QLatin1String("index")) return index(args.value(1));
    if (what == QLatin1String("names") && args.size() > 1) {
        for (const QString &n : namesUnder(args.at(1), QDir::homePath())) printf("%s\n", qPrintable(n));
        return 0;
    }
    if (what == QLatin1String("words")) {
        QStringList names;
        const QList<Box> boxes = readBoxes();
        for (const Box &b : boxes) names << b.name;
        if (args.size() > 1) {
            const Box *b = find(boxes, boxNamed(args.at(1), names));
            names = b ? b->commands.keys() : QStringList();
        }
        for (const QString &n : std::as_const(names)) printf("%s\n", qPrintable(n));
        return 0;
    }
    fprintf(stderr, "usage: zirah-box-commands cmd NAME [ARGUMENTS…] | missed FILE | index [BOX] | words [BOX]   (people type: box)\n");
    return 2;
}
