// zirah-job-run: runs one Zirah job, for its systemd service.
//
//   zirah-job-run ID              a person's job (~/.config/zirah/jobs/ID.json)
//   zirah-job-run --system ID     a system job (/etc/zirah/jobs/ID.json and ID.sh, root's only)
//
// It waits for what the job waits for (the network, a network that isn't
// metered), runs the command where the job says (Zirah itself, a Linux box,
// a container), passes everything it prints on to the journal and keeps the
// last lines, stops it at its time limit, and writes the run to the job's
// history, which Zirah Jobs and its agent read. A stop (systemctl stop, the
// app's Stop) ends the whole command, child processes too.
#include "job.h"

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using namespace jobs;

namespace
{
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

void say(const QString &s) { std::fprintf(stderr, "%s\n", s.toUtf8().constData()); std::fflush(stderr); }

// A "Back up lockers" job, as Zirah Jobs writes it
bool lockersBackup(const QString &command)
{
    static const QRegularExpression re(QStringLiteral("^\\s*(?:/usr/bin/)?zirah-lockers\\s+backup(?:\\s|$)"));
    return re.match(command).hasMatch();
}

bool metered()
{
    QFile f(qEnvironmentVariable("ZIRAH_NET_FILE", QStringLiteral("/run/zirah-net/network.json")));
    if (!f.open(QIODevice::ReadOnly)) return false;
    return QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("metered")).toBool();
}

bool waitOnline()
{
    const QString tool = QStringLiteral("/usr/lib/systemd/systemd-networkd-wait-online");
    if (!QFileInfo(tool).isExecutable()) return true;
    QProcess p;
    p.start(tool, {QStringLiteral("--any"), QStringLiteral("--timeout=120")});
    if (!p.waitForFinished(130000)) { p.kill(); return false; }
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

// A system job's files must be root's alone: anyone else able to change them
// could run anything as root
bool rootsOnly(const QString &path)
{
    struct stat st{};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0) return false;
    return S_ISREG(st.st_mode) && st.st_uid == 0 && !(st.st_mode & (S_IWGRP | S_IWOTH));
}

bool containerRunning(const QString &name)
{
    QProcess p;
    p.start(QStringLiteral("podman"), {QStringLiteral("container"), QStringLiteral("inspect"), QStringLiteral("--format"), QStringLiteral("{{.State.Running}}"), name});
    if (!p.waitForFinished(30000)) { p.kill(); return false; }
    return p.exitCode() == 0 && p.readAllStandardOutput().trimmed() == "true";
}

int finish(const QString &id, bool system, Run &run, int code)
{
    run.end = nowMs();
    appendRun(id, system, run);
    return code;
}
}

int main(int argc, char **argv)
{
    bool system = false;
    QString id;
    for (int i = 1; i < argc; ++i) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        if (a == QLatin1String("--system")) system = true;
        else id = a;
    }
    if (!validId(id)) { say(QStringLiteral("usage: zirah-job-run [--system] ID")); return 2; }
    if (system && ::geteuid() != 0) { say(QStringLiteral("zirah-job-run: system jobs run as root")); return 2; }

    Job job;
    if (!loadJob(id, system, &job)) { say(QStringLiteral("zirah-job-run: there is no job called %1").arg(id)); return 2; }
    Run run;
    run.start = nowMs();
    run.by = qEnvironmentVariableIsSet("TRIGGER_UNIT") ? QStringLiteral("timer") : QStringLiteral("you");

    if (system && (!rootsOnly(jobFile(id, true)) || !rootsOnly(scriptFile(id)))) {
        say(QStringLiteral("Not run: the job's files must belong to root and be changeable by root only."));
        run.result = QStringLiteral("failed");
        run.code = 1;
        run.tail = {QStringLiteral("Not run: the job's files must belong to root and be changeable by root only.")};
        return finish(id, system, run, 1);
    }

    // What it waits for
    if (job.avoidMetered && metered()) {
        say(QStringLiteral("Skipped: the network is metered."));
        run.result = QStringLiteral("skipped");
        run.why = QStringLiteral("metered");
        return finish(id, system, run, 0);
    }
    if (job.waitNetwork && !waitOnline()) {
        say(QStringLiteral("Skipped: there was no network after two minutes."));
        run.result = QStringLiteral("skipped");
        run.why = QStringLiteral("network");
        return finish(id, system, run, 0);
    }

    // Where it runs
    QStringList args;
    if (system) args = {QStringLiteral("/bin/sh"), scriptFile(id)};
    else if (job.where == QLatin1String("box")) args = {QStringLiteral("/usr/bin/zirah-box"), QStringLiteral("run"), job.target, QStringLiteral("/bin/sh"), QStringLiteral("-c"), job.command};
    else if (job.where == QLatin1String("container")) {
        if (!containerRunning(job.target)) {
            const QString msg = QStringLiteral("The container %1 isn't running.").arg(job.target);
            say(msg);
            run.result = QStringLiteral("failed");
            run.code = 125;
            run.why = QStringLiteral("container");
            run.tail = {msg};
            return finish(id, system, run, 1);
        }
        args = {QStringLiteral("podman"), QStringLiteral("exec"), job.target, QStringLiteral("/bin/sh"), QStringLiteral("-c"), job.command};
    } else args = {QStringLiteral("/bin/sh"), QStringLiteral("-c"), job.command};

    // The job's id, for programs that note which job ran them (zirah-lockers backup)
    qputenv("ZIRAH_JOB_ID", id.toUtf8());

    // A person's own programs first, as in Zirah Terminal
    if (!system) {
        const QString home = QDir::homePath();
        QByteArray path = qgetenv("PATH");
        if (path.isEmpty()) path = "/usr/local/bin:/usr/bin:/bin";
        qputenv("PATH", QFile::encodeName(home + QStringLiteral("/.local/bin:") + home + QStringLiteral("/bin:")) + path);
    }

    std::vector<std::string> store;
    for (const QString &a : args) store.push_back(a.toStdString());
    std::vector<char *> cargs;
    for (auto &s : store) cargs.push_back(s.data());
    cargs.push_back(nullptr);

    // A stop, and the command's end (SIGCHLD), come through the signalfd, so
    // the loop below sleeps until something happens
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGTERM);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGHUP);
    sigaddset(&mask, SIGCHLD);
    sigprocmask(SIG_BLOCK, &mask, nullptr);
    const int sfd = signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK);

    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0) { say(QStringLiteral("zirah-job-run: no pipe")); return 1; }
    const pid_t pid = fork();
    if (pid < 0) { say(QStringLiteral("zirah-job-run: couldn't start")); return 1; }
    if (pid == 0) {
        sigprocmask(SIG_UNBLOCK, &mask, nullptr);
        setsid();
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        const int null = open("/dev/null", O_RDONLY);
        if (null >= 0) dup2(null, 0);
        execvp(cargs[0], cargs.data());
        std::fprintf(stderr, "%s: %s\n", cargs[0], std::strerror(errno));
        _exit(errno == ENOENT ? 127 : 126);
    }
    close(fds[1]);
    fcntl(fds[0], F_SETFL, O_NONBLOCK);

    const qint64 deadline = job.limitMinutes > 0 ? run.start + qint64(job.limitMinutes) * 60000 : 0;
    qint64 killAt = 0;
    bool limited = false, stopped = false, pipeOpen = true, exited = false;
    int status = 0;
    std::deque<QString> tail;
    QByteArray partial;
    auto keepLine = [&tail](const QByteArray &line) {
        QString s = QString::fromUtf8(line).trimmed();
        if (s.isEmpty()) return;
        if (s.size() > 300) s = s.left(300) + QStringLiteral("…");
        tail.push_back(s);
        while (tail.size() > 8) tail.pop_front();
    };
    auto readPipe = [&]() {
        char buf[8192];
        for (;;) {
            const ssize_t n = read(fds[0], buf, sizeof buf);
            if (n > 0) {
                (void)!write(1, buf, size_t(n));   // on to the journal
                partial.append(buf, n);
                qsizetype nl;
                while ((nl = partial.indexOf('\n')) >= 0) { keepLine(partial.left(nl)); partial.remove(0, nl + 1); }
                if (partial.size() > 4096) { keepLine(partial); partial.clear(); }
                continue;
            }
            if (n == 0) pipeOpen = false;
            return;
        }
    };
    auto stopAll = [&](int sig) { if (::kill(-pid, sig) != 0) ::kill(pid, sig); };

    while (!exited || pipeOpen) {
        struct pollfd pf[2];
        int n = 0, pipeIx = -1;
        if (pipeOpen) { pf[n] = {fds[0], POLLIN, 0}; pipeIx = n++; }
        pf[n] = {sfd, POLLIN, 0};
        const int sigIx = n++;
        // Woken by its output, its end or a stop; by the clock only at the time
        // limit, or when a command that was asked to stop is to be killed.
        // (Until 9 Dec 2026 it woke every half second for the whole run.)
        qint64 next = 0;
        if (deadline && !limited && !stopped && !exited) next = deadline;
        if (killAt && (!next || killAt < next)) next = killAt;
        const int wait = next ? int(std::clamp<qint64>(next - nowMs(), 0, INT_MAX)) : -1;
        poll(pf, nfds_t(n), wait);
        if (pipeIx >= 0 && (pf[pipeIx].revents & (POLLIN | POLLHUP | POLLERR))) readPipe();
        if (pf[sigIx].revents & POLLIN) {
            signalfd_siginfo si{};
            bool stop = false;
            while (read(sfd, &si, sizeof si) == sizeof si) stop |= si.ssi_signo != SIGCHLD;
            if (stop && !stopped && !exited) { stopped = true; stopAll(SIGTERM); killAt = nowMs() + 10000; }
        }
        if (deadline && !limited && !stopped && !exited && nowMs() >= deadline) {
            limited = true;
            say(QStringLiteral("Zirah: it ran longer than its limit of %1; stopping it.").arg(durationText(qint64(job.limitMinutes) * 60000)));
            stopAll(SIGTERM);
            killAt = nowMs() + 10000;
        }
        if (killAt && nowMs() >= killAt) { stopAll(SIGKILL); killAt = 0; }
        if (!exited) {
            const pid_t r = waitpid(pid, &status, WNOHANG);
            if (r == pid) {
                exited = true;
                // What's left in the pipe; anything the job left running in the background keeps it open, so don't wait for that
                readPipe();
                pipeOpen = false;
            }
        }
    }
    if (!partial.isEmpty()) keepLine(partial);
    for (const QString &s : tail) run.tail << s;
    while (run.tail.size() > 6) run.tail.removeFirst();

    run.end = nowMs();
    const QString took = durationText(run.end - run.start);
    int code = 0;
    if (stopped) { run.result = QStringLiteral("stopped"); say(QStringLiteral("Zirah: stopped after %1.").arg(took)); }
    else if (limited) { run.result = QStringLiteral("limit"); run.code = 124; code = 1; }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 0) { run.result = QStringLiteral("ok"); say(QStringLiteral("Zirah: finished after %1.").arg(took)); }
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 75 && !system && lockersBackup(job.command)) {
        // zirah-lockers backup: the backup drive wasn't plugged in. It backs
        // them up itself once the drive is back (zirah-lockers-wait.timer).
        run.result = QStringLiteral("skipped");
        run.why = QStringLiteral("drive");
        say(QStringLiteral("Zirah: skipped: the backup drive isn't plugged in."));
    } else {
        run.result = QStringLiteral("failed");
        run.code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        code = std::clamp(run.code, 1, 255);
        say(QStringLiteral("Zirah: didn't finish: code %1 after %2.").arg(run.code).arg(took));
    }
    appendRun(id, system, run);
    return code;
}
