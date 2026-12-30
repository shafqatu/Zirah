// SPDX-License-Identifier: GPL-3.0-or-later
#include "shopbox.h"
#include "lendinfo.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

#include <cstdio>
#include <unistd.h>
#include <vector>

namespace
{
void say(const QString &text) { std::fputs((text + u'\n').toLocal8Bit().constData(), stdout); std::fflush(stdout); }
// Dim, as a comment in the terminal
void note(const QString &text) { say(QStringLiteral("\x1b[2m%1\x1b[0m").arg(text)); }
void problem(const QString &text) { say(QStringLiteral("\x1b[1m%1\x1b[0m").arg(text)); }

// The side stays until it's read
int waitThenEnd(int code)
{
    note(ShopBox::tr("Press Enter to close."));
    char line[64];
    if (!std::fgets(line, sizeof line, stdin)) return code;
    return code;
}

// podman, quietly: its exit code and what it said. A start goes through Lockers'
// zirah-locker-start, in a unit of its own: the box's network (pasta) would otherwise
// live in this terminal's unit and end with it
int podman(const QStringList &args, QByteArray *out = nullptr, QByteArray *err = nullptr, int ms = 60000)
{
    QProcess p;
    if (args.size() == 2 && args.first() == QLatin1String("start"))
        p.start(QStringLiteral("/usr/libexec/zirah/zirah-locker-start"), QStringList{args.at(1)} + args);
    else
        p.start(QStringLiteral("podman"), args);
    if (!p.waitForStarted(5000)) return -1;
    p.closeWriteChannel();
    if (!p.waitForFinished(ms)) {
        p.kill();
        p.waitForFinished(2000);
        return -1;
    }
    if (out) *out = p.readAllStandardOutput();
    if (err) *err = p.readAllStandardError();
    return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
}

// podman with its own output in the terminal (the image's download shows as it goes)
int podmanShown(const QStringList &args)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::ForwardedChannels);
    p.setInputChannelMode(QProcess::ForwardedInputChannel);
    p.start(QStringLiteral("podman"), args);
    if (!p.waitForStarted(5000)) return -1;
    p.waitForFinished(-1);
    return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
}

QString lastLine(const QByteArray &err) { return QString::fromUtf8(err).trimmed().section(u'\n', -1); }
}

bool ShopBox::wanted()
{
    LendInfo *lend = LendInfo::create(nullptr, nullptr);
    return lend->borrower() && lend->status().value(QStringLiteral("preset")).toString() == QLatin1String("repair");
}

QStringList ShopBox::command()
{
    return {QCoreApplication::applicationFilePath(), QStringLiteral("--shop-box")};
}

int ShopBox::run(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-terminal"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    LendInfo *lend = LendInfo::create(nullptr, nullptr);
    if (!wanted()) {
        problem(tr("The shop’s box is only for a repair shop, while this computer is lent to one."));
        return waitThenEnd(1);
    }
    if (QStandardPaths::findExecutable(QStringLiteral("podman")).isEmpty()) {
        problem(tr("Podman isn’t on this computer, so the shop’s box can’t be made."));
        return waitThenEnd(1);
    }
    const QString name = QString::fromLatin1(kName);
    const QString image = QString::fromLatin1(kImage);
    if (podman({QStringLiteral("container"), QStringLiteral("exists"), name}) != 0) {
        // With Lockers' labels (src/lockers/boxes.cpp), without windows, sound or devices
        note(QStringLiteral("# ") + tr("Making the shop’s box: Debian 13, root inside it only. Nothing of %1’s is in it.").arg(lend->ownerFirst()));
        if (podman({QStringLiteral("image"), QStringLiteral("exists"), image}) != 0) {
            note(QStringLiteral("# ") + tr("Getting Debian 13…"));
            if (podmanShown({QStringLiteral("pull"), image}) != 0) {
                problem(tr("Debian 13 didn’t download. Is the internet on?"));
                return waitThenEnd(1);
            }
        }
        // Its own folder in the shop's home (~/Linux files/shop-box) is root's home inside, so
        // what the shop leaves there shows in Files too
        const QString boxHome = QDir::homePath() + QStringLiteral("/Linux files/") + name;
        QDir().mkpath(boxHome);
        const QString system = QStringLiteral("Debian 13");
        // A lent account has no subordinate ids (/etc/subuid): Podman maps one id only, so root
        // inside is the lent account outside, and nothing in the box runs as any other id. Not
        // --userns keep-id: root inside stays root. (zirah-lendd's storage.conf in the account's
        // home sets ignore_chown_errors, so the image unpacks with every file the account's.)
        const QStringList args{QStringLiteral("create"), QStringLiteral("--name"), name, QStringLiteral("--hostname"), name,
                               QStringLiteral("--label"), QStringLiteral("org.zirah.box=1"), QStringLiteral("--label"), QStringLiteral("org.zirah.box.system=") + system,
                               QStringLiteral("--label"), QStringLiteral("org.zirah.box.home=") + boxHome, QStringLiteral("--label"), QStringLiteral("org.zirah.lockers=1"),
                               // The shop's own (Lend it safely): it goes with the lent account
                               QStringLiteral("--label"), QStringLiteral("org.zirah.box.shop=1"),
                               QStringLiteral("--annotation"), QStringLiteral("org.zirah.box=1"), QStringLiteral("--annotation"), QStringLiteral("org.zirah.box.system=") + system,
                               QStringLiteral("--init"),
                               QStringLiteral("--volume"), boxHome + QStringLiteral(":/root"),
                               QStringLiteral("--env"), QStringLiteral("HOME=/root"),
                               QStringLiteral("--env"), QStringLiteral("LANG=") + qEnvironmentVariable("LANG", QStringLiteral("C.UTF-8")),
                               QStringLiteral("--workdir"), QStringLiteral("/root"),
                               QStringLiteral("--label"), QStringLiteral("org.zirah.box.uses=network"),
                               image, QStringLiteral("sleep"), QStringLiteral("infinity")};
        QByteArray err;
        if (podman(args, nullptr, &err) != 0) {
            problem(tr("The shop’s box couldn’t be made: %1").arg(lastLine(err)));
            return waitThenEnd(1);
        }
    }
    QByteArray running, err;
    podman({QStringLiteral("inspect"), QStringLiteral("--format"), QStringLiteral("{{.State.Running}}"), name}, &running);
    if (running.trimmed() != "true" && podman({QStringLiteral("start"), name}, nullptr, &err) != 0) {
        problem(tr("The shop’s box didn’t start: %1").arg(lastLine(err)));
        return waitThenEnd(1);
    }
    // Set up inside, as root there (each time: it's quick, and a box made before is set up too).
    // apt can't drop to its own _apt user, whose id isn't mapped, so it stays root; root's
    // home is the box's own folder, which starts empty: Debian's usual shell files go in it
    static const char kSetUp[] =
        "set -e\n"
        "mkdir -p /etc/apt/apt.conf.d\n"
        "f=/etc/apt/apt.conf.d/00zirah-shop-box\n"
        "[ -f \"$f\" ] || printf 'APT::Sandbox::User \"root\";\\n' > \"$f\"\n"
        "[ -e /root/.bashrc ] || cp -a /etc/skel/. /root/ 2>/dev/null || true\n";
    if (podman({QStringLiteral("exec"), QStringLiteral("--user"), QStringLiteral("root"), name, QStringLiteral("sh"), QStringLiteral("-c"),
                QString::fromLatin1(kSetUp)}, nullptr, &err) != 0) {
        problem(tr("The shop’s box couldn’t be set up: %1").arg(lastLine(err)));
        return waitThenEnd(1);
    }
    note(QStringLiteral("# ") + tr("root in this box only"));
    note(QStringLiteral("# ") + tr("Some packages that make their own users can’t go in here."));

    // This program becomes the box's shell (so the terminal's side ends with it)
    const QStringList exec{QStringLiteral("podman"), QStringLiteral("exec"), QStringLiteral("-it"), QStringLiteral("--detach-keys="),
                           QStringLiteral("--user"), QStringLiteral("root"), QStringLiteral("--workdir"), QStringLiteral("/root"),
                           QStringLiteral("--env"), QStringLiteral("HOME=/root"), QStringLiteral("--env"), QStringLiteral("TERM=xterm-256color"),
                           QStringLiteral("--env"), QStringLiteral("COLORTERM=truecolor"), name,
                           QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral("if command -v bash >/dev/null 2>&1; then exec bash -l; else exec sh -l; fi")};
    QList<QByteArray> bytes;
    for (const QString &a : exec) bytes << a.toLocal8Bit();
    std::vector<char *> argp;
    for (QByteArray &b : bytes) argp.push_back(b.data());
    argp.push_back(nullptr);
    execvp(argp[0], argp.data());
    problem(tr("The shop’s box didn’t open."));
    return waitThenEnd(127);
}
