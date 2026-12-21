// zirah-vm: starts one of Lockers' virtual machines, as the person, inside
// the user unit zirah-vm@NAME.service (so stopping the unit stops all of
// it, and the firewall knows its traffic by the unit's name).
//
//   zirah-vm run NAME       start the helpers, then become QEMU
//   zirah-vm cleanup NAME   after it stopped (ExecStopPost): keep its last
//                            screen and why it stopped, empty its run folder
//
// The helpers run beside QEMU in the same unit: swtpm (its virtual security
// chip), one virtiofsd per shared folder, and passt (its network, through
// the app firewall). Each quits once QEMU lets go of it; systemd stops what's
// left when QEMU ends. QEMU itself is confined by AppArmor (zirah-qemu) and
// its own seccomp sandbox; the disc image is opened here and handed over as
// an open file, so QEMU needs nothing outside the VM's folder.
#include "vmconfig.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QThread>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace
{
QTextStream &err()
{
    static QFile f;
    static QTextStream s;
    if (!f.isOpen()) {
        f.open(stderr, QIODevice::WriteOnly);
        s.setDevice(&f);
    }
    return s;
}

// Remembered in vm.json, for Lockers to show ("Couldn't start: …")
void fail(const QString &name, const QString &why)
{
    err() << "zirah-vm: " << name << ": " << why << Qt::endl;
    QJsonObject cfg = vm::load(name);
    if (!cfg.isEmpty()) {
        cfg[QStringLiteral("lastError")] = why;
        vm::save(name, cfg);
    }
    ::exit(1);
}

pid_t spawn(const QStringList &argv, const QString &log)
{
    QList<QByteArray> bytes;
    for (const QString &s : argv) bytes << s.toLocal8Bit();
    QList<char *> raw;
    for (QByteArray &b : bytes) raw << b.data();
    raw << nullptr;
    const QByteArray logPath = log.toLocal8Bit();
    const pid_t pid = fork();
    if (pid == 0) {
        const int nul = ::open("/dev/null", O_RDONLY);
        if (nul >= 0) dup2(nul, 0);
        const int out = ::open(logPath.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (out >= 0) {
            dup2(out, 1);
            dup2(out, 2);
        }
        execv(raw[0], raw.data());
        _exit(127);
    }
    return pid;
}

// Waits until a helper's socket is there (or the helper died)
bool waitForSocket(const QString &path, pid_t pid, int ms = 8000)
{
    for (int t = 0; t < ms; t += 50) {
        struct stat st {};
        if (::stat(path.toLocal8Bit().constData(), &st) == 0 && S_ISSOCK(st.st_mode)) return true;
        int status = 0;
        if (pid > 0 && waitpid(pid, &status, WNOHANG) == pid) return false;
        QThread::msleep(50);
    }
    return false;
}

QString lastLines(const QString &path, int n)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    if (f.size() > 16384) f.seek(f.size() - 16384);
    QStringList lines = QString::fromUtf8(f.readAll()).split(u'\n', Qt::SkipEmptyParts);
    while (lines.size() > n) lines.removeFirst();
    // QEMU's lines start with a time stamp (-msg timestamp=on)
    for (QString &l : lines) l = l.section(QStringLiteral("Z "), 1).isEmpty() ? l : l.section(QStringLiteral("Z "), 1);
    return lines.join(u'\n').trimmed();
}

int run(const QString &name)
{
    QJsonObject cfg = vm::load(name);
    if (cfg.isEmpty()) fail(name, QStringLiteral("There's no virtual machine called %1.").arg(name));
    const QString dir = vm::dirOf(name), rt = vm::runDir(name);
    const QString arch = cfg.value(QLatin1String("arch")).toString(vm::hostArch());
    if (!vm::qemuPresent(arch)) fail(name, QStringLiteral("QEMU isn't on this computer: Lockers gets it as an add-on the first time you make a virtual machine."));

    QDir().mkpath(rt);
    ::chmod(rt.toLocal8Bit().constData(), 0700);
    for (const QString &f : QDir(rt).entryList(QDir::Files | QDir::System)) QFile::remove(rt + u'/' + f);
    QFile::remove(vm::passtSocket(name));

    const bool kvm = vm::kvmUsable();
    const auto fw = vm::firmware(arch, cfg.value(QLatin1String("secureBoot")).toBool());
    if (!fw) fail(name, QStringLiteral("The UEFI firmware for %1 isn't on this computer.").arg(vm::archWords(arch)));
    if (!QFileInfo::exists(dir + QStringLiteral("/vars.qcow2"))) fail(name, QStringLiteral("Its firmware settings (vars.qcow2) are missing."));
    if (!QFileInfo::exists(dir + QStringLiteral("/disk.qcow2"))) fail(name, QStringLiteral("Its disk (disk.qcow2) is missing."));

    // The security chip
    if (cfg.value(QLatin1String("tpm")).toBool()) {
        QDir().mkpath(dir + QStringLiteral("/tpm"));
        ::chmod((dir + QStringLiteral("/tpm")).toLocal8Bit().constData(), 0700);
        const QString sock = rt + QStringLiteral("/swtpm.sock");
        const pid_t p = spawn({QStringLiteral("/usr/bin/swtpm"), QStringLiteral("socket"), QStringLiteral("--tpm2"),
                               QStringLiteral("--tpmstate"), QStringLiteral("dir=%1/tpm,mode=0600").arg(dir),
                               QStringLiteral("--ctrl"), QStringLiteral("type=unixio,path=%1").arg(sock),
                               QStringLiteral("--terminate"), QStringLiteral("--log"), QStringLiteral("fd=2,level=1")},
                              rt + QStringLiteral("/swtpm.log"));
        if (!waitForSocket(sock, p)) fail(name, QStringLiteral("Its security chip (swtpm) didn't start: %1").arg(lastLines(rt + QStringLiteral("/swtpm.log"), 3)));
    }

    // Shared folders: one virtiofsd each, walled into that folder (its own
    // user namespace); a folder that's gone is left out
    QJsonArray shares = cfg.value(QLatin1String("shares")).toArray();
    QJsonArray present;
    for (const QJsonValue &v : shares) {
        const QJsonObject s = v.toObject();
        const QString path = s.value(QLatin1String("path")).toString(), tag = s.value(QLatin1String("tag")).toString();
        if (!QFileInfo(path).isDir() || tag.isEmpty()) {
            err() << "zirah-vm: " << name << ": the shared folder " << path << " isn't there; left out" << Qt::endl;
            continue;
        }
        const QString sock = rt + QStringLiteral("/fs-%1.sock").arg(tag);
        QStringList args{QStringLiteral("/usr/libexec/virtiofsd"), QStringLiteral("--socket-path=") + sock, QStringLiteral("--shared-dir=") + path,
                         QStringLiteral("--sandbox=namespace"), QStringLiteral("--cache=auto"), QStringLiteral("--log-level=warn")};
        if (s.value(QLatin1String("readOnly")).toBool()) args << QStringLiteral("--readonly");
        const pid_t p = spawn(args, rt + QStringLiteral("/fs-%1.log").arg(tag));
        if (!waitForSocket(sock, p)) fail(name, QStringLiteral("The shared folder %1 couldn't be shared: %2").arg(path, lastLines(rt + QStringLiteral("/fs-%1.log").arg(tag), 3)));
        present.append(s);
    }
    cfg[QStringLiteral("shares")] = present;

    // Network: passt, which quits when QEMU lets go of it; nothing comes in
    if (cfg.value(QLatin1String("network")).toString(QStringLiteral("online")) == QLatin1String("online")) {
        const QString sock = vm::passtSocket(name);
        const pid_t p = spawn({QStringLiteral("/usr/bin/passt"), QStringLiteral("--foreground"), QStringLiteral("--quiet"), QStringLiteral("--one-off"),
                               QStringLiteral("--tcp-ports"), QStringLiteral("none"), QStringLiteral("--udp-ports"), QStringLiteral("none"),
                               QStringLiteral("--socket"), sock},
                              rt + QStringLiteral("/passt.log"));
        if (!waitForSocket(sock, p)) fail(name, QStringLiteral("Its network (passt) didn't start: %1").arg(lastLines(rt + QStringLiteral("/passt.log"), 3)));
    }

    // The disc, opened here and handed to QEMU as an open file
    int isoFd = -1;
    const QString disc = cfg.value(QLatin1String("disc")).toString();
    if (!disc.isEmpty()) {
        isoFd = ::open(disc.toLocal8Bit().constData(), O_RDONLY);   // inherited by QEMU
        if (isoFd < 0) err() << "zirah-vm: " << name << ": the disc " << disc << " isn't there; starting without it" << Qt::endl;
    }

    QString why;
    const QStringList args = vm::qemuArgs(name, cfg, *fw, kvm, isoFd, &why);
    if (args.isEmpty()) fail(name, why);

    // Starting from a snapshot is asked once
    QJsonObject saved = vm::load(name);
    saved.remove(QStringLiteral("loadOnStart"));
    saved.remove(QStringLiteral("lastError"));
    saved[QStringLiteral("lastStart")] = double(QDateTime::currentSecsSinceEpoch());
    saved[QStringLiteral("lastAccel")] = kvm ? QStringLiteral("kvm") : QStringLiteral("tcg");
    vm::save(name, saved);

    // This process becomes QEMU: the unit's main process, its pid for Lockers
    {
        QFile pidf(rt + QStringLiteral("/pid"));
        if (pidf.open(QIODevice::WriteOnly)) pidf.write(QByteArray::number(getpid()) + '\n');
    }
    const int log = ::open((dir + QStringLiteral("/qemu.log")).toLocal8Bit().constData(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (log >= 0) {
        dup2(log, 2);
        dup2(log, 1);
        ::close(log);
    }
    const int nul = ::open("/dev/null", O_RDONLY);
    if (nul >= 0) dup2(nul, 0);

    const QString qemu = vm::qemuBinary(arch);
    QList<QByteArray> bytes{qemu.toLocal8Bit()};
    for (const QString &s : args) bytes << s.toLocal8Bit();
    QList<char *> raw;
    for (QByteArray &b : bytes) raw << b.data();
    raw << nullptr;
    execv(raw[0], raw.data());
    const int e = errno;
    fail(name, QStringLiteral("QEMU couldn't be started: %1").arg(QString::fromLocal8Bit(strerror(e))));
    return 1;
}

int cleanup(const QString &name)
{
    const QString dir = vm::dirOf(name), rt = vm::runDir(name);
    // Its last screen stays with it, for Lockers' card
    if (QFileInfo(rt + QStringLiteral("/screen.png")).size() > 0) {
        QFile::remove(dir + QStringLiteral("/screen.png"));
        QFile::copy(rt + QStringLiteral("/screen.png"), dir + QStringLiteral("/screen.png"));
    }
    // Why it stopped, when it didn't stop well (systemd's EXIT_STATUS)
    const QString result = qEnvironmentVariable("SERVICE_RESULT");
    if (!result.isEmpty() && result != QLatin1String("success")) {
        QJsonObject cfg = vm::load(name);
        if (!cfg.isEmpty() && !cfg.contains(QLatin1String("lastError"))) {
            QString why = lastLines(dir + QStringLiteral("/qemu.log"), 4);
            if (why.isEmpty()) why = QStringLiteral("QEMU stopped (%1).").arg(result);
            cfg[QStringLiteral("lastError")] = why;
            vm::save(name, cfg);
        }
    }
    QDir(rt).removeRecursively();
    QFile::remove(vm::passtSocket(name));
    // A copy made while it ran that didn't finish (zirah-lockers backup)
    QFile::remove(dir + QStringLiteral("/.copy-fleece.qcow2"));
    return 0;
}
}   // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const QStringList a = app.arguments();
    if (a.size() != 3 || !vm::validName(a.at(2)) || (a.at(1) != QLatin1String("run") && a.at(1) != QLatin1String("cleanup"))) {
        err() << "usage: zirah-vm run|cleanup NAME" << Qt::endl;
        return 2;
    }
    return a.at(1) == QLatin1String("run") ? run(a.at(2)) : cleanup(a.at(2));
}
