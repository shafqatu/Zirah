// SPDX-License-Identifier: GPL-3.0-or-later
#include "restic.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QProcess>
#include <QProcessEnvironment>

#include <string.h>
#include <sys/prctl.h>
#include <signal.h>

namespace travel
{
namespace
{
QString tr(const char *text) { return QCoreApplication::translate("Travel", text); }
}

Restic::~Restic() { ::explicit_bzero(m_password.data(), size_t(m_password.size())); }

QString Restic::program()
{
    const QString env = qEnvironmentVariable("ZIRAH_RESTIC");
    return env.isEmpty() ? QStringLiteral("/usr/bin/restic") : env;
}

Run Restic::run(const QStringList &args, const std::function<bool(const char *, qint64)> &onBytes)
{
    Run out;
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const QString &k : env.keys())
        if (k.startsWith(QLatin1String("RESTIC_")) || k.startsWith(QLatin1String("RCLONE_")) || k.startsWith(QLatin1String("AWS_"))) env.remove(k);
    env.insert(QStringLiteral("RESTIC_REPOSITORY"), m_store.repository);
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    for (auto it = m_store.env.cbegin(); it != m_store.env.cend(); ++it) env.insert(it.key(), it.value());
    p.setProcessEnvironment(env);
    QStringList all{QStringLiteral("--no-cache")};
    for (const QString &o : m_store.options) all << QStringLiteral("-o") << o;
    all << args;
    p.setProgram(program());
    p.setArguments(all);
    p.setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGTERM); });   // none left behind if this is killed
    p.start();
    if (!p.waitForStarted(15000)) { out.errors = p.errorString(); return out; }
    QByteArray line = m_password + '\n';
    p.write(line);
    p.waitForBytesWritten(5000);
    p.closeWriteChannel();
    ::explicit_bzero(line.data(), size_t(line.size()));
    bool no = false;
    QByteArray errors;
    auto take = [&] {
        for (;;) {
            const QByteArray got = p.read(1 << 20);
            if (got.isEmpty()) break;
            if (!no && onBytes && !onBytes(got.constData(), got.size())) no = true;
        }
        errors += p.readAllStandardError();
        if (errors.size() > 256 * 1024) errors = errors.right(128 * 1024);
    };
    while (p.state() != QProcess::NotRunning) {
        p.waitForReadyRead(200);
        take();
        if (no || (stop && stop())) {
            p.terminate();
            if (!p.waitForFinished(5000)) { p.kill(); p.waitForFinished(5000); }
            take();
            out.code = -2;
            out.errors = QString::fromUtf8(errors);
            return out;
        }
    }
    take();
    out.code = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    out.errors = QString::fromUtf8(errors);
    return out;
}

Run Restic::lines(const QStringList &args, const std::function<void(const QJsonObject &)> &onLine)
{
    QByteArray rest;
    return run(args, [&](const char *data, qint64 size) {
        rest.append(data, size);
        for (qsizetype nl; (nl = rest.indexOf('\n')) >= 0;) {
            const QByteArray one = rest.left(nl);
            rest.remove(0, nl + 1);
            if (onLine && one.startsWith('{')) onLine(QJsonDocument::fromJson(one).object());
        }
        return rest.size() < 64 * 1024 * 1024;
    });
}

QString Restic::explain(const Run &r, QString *kind)
{
    const QString e = r.errors.toLower();
    auto say = [&](const char *k, const QString &words) { if (kind) *kind = QLatin1String(k); return words; };
    if (r.code == -2) return say("stopped", tr("It was stopped."));
    if (r.code == 12 || e.contains(QLatin1String("wrong password"))) return say("password", tr("That isn’t this trip’s password."));
    if (r.code == 10 || e.contains(QLatin1String("repository does not exist"))) return say("missing", tr("The sealed copy isn’t there."));
    if (e.contains(QLatin1String("no space left"))) return say("full", tr("It’s full."));
    if (e.contains(QLatin1String("connection refused")) || e.contains(QLatin1String("timed out")) || e.contains(QLatin1String("no route to host"))
        || e.contains(QLatin1String("could not resolve")) || e.contains(QLatin1String("broken pipe")) || e.contains(QLatin1String("permission denied (")))
        return say("unreachable", tr("It can’t be reached now."));
    if (e.contains(QLatin1String("input/output error")) || e.contains(QLatin1String("ciphertext verification failed")) || e.contains(QLatin1String("invalid data"))
        || e.contains(QLatin1String("does not match")) || e.contains(QLatin1String("load(")) || e.contains(QLatin1String("no such file or directory")) || e.contains(QLatin1String("not found in")))
        return say("damaged", tr("Some of what it holds can’t be read."));
    if (e.contains(QLatin1String("read-only file system"))) return say("other", tr("It can only be read, not written to."));
    const QString last = r.errors.trimmed().section(QLatin1Char('\n'), -1);
    return say("other", r.code == -1 && last.isEmpty() ? tr("The part that seals it (restic) couldn’t start.") : last);
}
}
