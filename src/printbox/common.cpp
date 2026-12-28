#include "common.h"
#include "paths.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QSysInfo>

#include <grp.h>
#include <pwd.h>
#include <unistd.h>

namespace printbox
{
Account account()
{
    Account a;
    const passwd *pw = getpwnam(kAccount);
    if (!pw || pw->pw_uid == 0) return a;
    a.ok = true;
    a.uid = pw->pw_uid;
    a.gid = pw->pw_gid;
    return a;
}

QString runtimeDir()
{
    const Account a = account();
    return QStringLiteral("/run/user/%1").arg(a.ok ? a.uid : getuid());
}

namespace
{
QProcessEnvironment accountEnvironment()
{
    QProcessEnvironment e;
    e.insert(QStringLiteral("HOME"), QString::fromLatin1(kHome));
    e.insert(QStringLiteral("USER"), QString::fromLatin1(kAccount));
    e.insert(QStringLiteral("LOGNAME"), QString::fromLatin1(kAccount));
    e.insert(QStringLiteral("PATH"), QStringLiteral("/usr/sbin:/usr/bin:/sbin:/bin"));
    e.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtimeDir());
    // Zirah's Podman settings for a box without a session (src/printbox/containers.conf)
    e.insert(QStringLiteral("CONTAINERS_CONF_OVERRIDE"), QStringLiteral("/usr/share/zirah/printbox/containers.conf"));
    e.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    return e;
}
}   // namespace

void asAccount(QProcess &p)
{
    const Account a = account();
    p.setProcessEnvironment(accountEnvironment());
    p.setWorkingDirectory(QString::fromLatin1(kHome));
    if (getuid() != 0) return;   // already someone (tests)
    const uid_t uid = a.ok ? a.uid : uid_t(65534);
    const gid_t gid = a.ok ? a.gid : gid_t(65534);
    p.setChildProcessModifier([uid, gid] {
        // (after fork: system calls only)
        if (setgroups(1, &gid) != 0 || setgid(gid) != 0 || setuid(uid) != 0) _exit(126);
    });
}

Ran run(const QString &program, const QStringList &args, int timeoutMs, bool account,
        const std::function<void(const QByteArray &)> &onLine)
{
    Ran r;
    QProcess p;
    if (account) asAccount(p);
    p.setStandardInputFile(QProcess::nullDevice());
    p.start(program, args);
    if (!p.waitForStarted(10000)) {
        r.err = program.toUtf8() + " didn't start";
        return r;
    }
    if (onLine) {
        QByteArray buf;
        QElapsedTimer t;
        t.start();
        while (true) {
            const bool more = p.waitForReadyRead(1000);
            buf += p.readAllStandardOutput();
            qsizetype nl;
            while ((nl = buf.indexOf('\n')) >= 0) {
                onLine(buf.left(nl));
                buf.remove(0, nl + 1);
            }
            r.err += p.readAllStandardError();
            if (r.err.size() > 256 * 1024) r.err = r.err.right(128 * 1024);
            if (!more && p.state() == QProcess::NotRunning) break;
            if (timeoutMs >= 0 && t.elapsed() > timeoutMs) { p.kill(); p.waitForFinished(5000); r.err += "\n(it took too long)"; return r; }
        }
        if (!buf.isEmpty()) onLine(buf);
    } else if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(5000);
        r.err = p.readAllStandardError() + "\n(it took too long)";
        return r;
    }
    if (!onLine) r.out = p.readAllStandardOutput();
    r.err += p.readAllStandardError();
    r.code = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    return r;
}

Ran podman(const QStringList &args, int timeoutMs, const std::function<void(const QByteArray &)> &onLine)
{
    return run(QStringLiteral("/usr/bin/podman"), args, timeoutMs, true, onLine);
}

QString lastWords(const QByteArray &text, int lines)
{
    QStringList l;
    for (const QByteArray &line : text.split('\n')) {
        const QString s = QString::fromUtf8(line).trimmed();
        if (!s.isEmpty()) l << s;
    }
    return l.mid(qMax(0, int(l.size()) - lines)).join(u' ').left(400);
}

QJsonObject loadRecord()
{
    QFile f(QString::fromLatin1(kRecord));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(4 * 1024 * 1024)).object();
}

bool saveRecord(const QJsonObject &o)
{
    QDir().mkpath(QString::fromLatin1(kState));
    QFile::setPermissions(QString::fromLatin1(kState), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                                                           | QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther);
    QSaveFile f(QString::fromLatin1(kRecord));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}

bool saveDrivers(const QList<QStringList> &rows)
{
    QDir().mkpath(QString::fromLatin1(kState));
    QSaveFile f(QString::fromLatin1(kDrivers));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    for (const QStringList &r : rows) {
        QStringList cols;
        for (QString c : r) cols << c.replace(u'\t', u' ').replace(u'\n', u' ');
        f.write(cols.join(u'\t').toUtf8() + '\n');
    }
    return f.commit();
}

// As src/controlpanel/printing.cpp's normWord and keyOf (and the Printer
// drivers add-on's printers.py key_of): they must stay the same
namespace
{
QString normWord(const QString &s)
{
    QString l = s.toLower();
    l.replace(QLatin1String("hewlett-packard"), QLatin1String("hp"));
    l.replace(QLatin1String("hewlett packard"), QLatin1String("hp"));
    QString out;
    for (const QChar ch : std::as_const(l))
        if ((ch >= u'a' && ch <= u'z') || (ch >= u'0' && ch <= u'9')) out += ch;
    return out;
}
}   // namespace

QString keyOf(const QString &mfg, const QString &mdl)
{
    const QString m = normWord(mfg);
    QString d = normWord(mdl);
    if (m.isEmpty() || d.isEmpty() || !(m.at(0) >= u'a' && m.at(0) <= u'z')) return {};
    if (d.startsWith(m)) d = d.mid(m.size());
    if (d.endsWith(QLatin1String("series"))) d.chop(6);
    return d.isEmpty() ? QString() : m + u'|' + d;
}

QString keyOfName(const QString &makeAndModel)
{
    const QString s = makeAndModel.trimmed();
    const qsizetype sp = s.indexOf(u' ');
    return sp > 0 ? keyOf(s.left(sp), s.mid(sp + 1)) : QString();
}

QString hostChip()
{
    const QString cpu = QSysInfo::currentCpuArchitecture();
    if (cpu == QLatin1String("x86_64")) return QStringLiteral("amd64");
    if (cpu == QLatin1String("arm64")) return QStringLiteral("arm64");
    return cpu;
}

QString queueName(const QString &title)
{
    QString out;
    for (const QChar ch : title) {
        if (ch.isLetterOrNumber() && ch.unicode() < 128) out += ch;
        else if ((ch == u' ' || ch == u'-' || ch == u'_') && !out.isEmpty() && !out.endsWith(u'_')) out += u'_';
    }
    while (out.endsWith(u'_')) out.chop(1);
    return out.left(100).isEmpty() ? QStringLiteral("Printer") : out.left(100);
}
}
