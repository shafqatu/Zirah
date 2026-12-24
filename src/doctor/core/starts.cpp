// SPDX-License-Identifier: GPL-3.0-or-later
#include "starts.h"
#include "autostart.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>
#include <ctime>
#include <unistd.h>

namespace doctor::starts
{
namespace
{
QString T(const char *s) { return QCoreApplication::translate("StartupCheck", s); }

QByteArray readSmall(const QString &path, qint64 max = 65536)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.read(max);
}

qint64 ms(quint64 us) { return qint64(us / 1000); }

quint64 monotonicNowUs()
{
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return quint64(ts.tv_sec) * 1000000ULL + quint64(ts.tv_nsec) / 1000ULL;
}

// One property of systemd's over D-Bus (Properties.Get), or an invalid QVariant
QVariant property(const QDBusConnection &bus, const QString &path, const QString &iface, const QString &name)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), path,
                                                    QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    m << iface << name;
    const QDBusMessage r = bus.call(m, QDBus::Block, 2000);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return {};
    return r.arguments().first().value<QDBusVariant>().variant();
}
quint64 managerTime(const QDBusConnection &bus, const char *name)
{
    return property(bus, QStringLiteral("/org/freedesktop/systemd1"), QStringLiteral("org.freedesktop.systemd1.Manager"), QLatin1String(name)).toULongLong();
}
// A loaded unit's object path, or ""
QString unitPath(const QDBusConnection &bus, const QString &unit)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                    QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("GetUnit"));
    m << unit;
    const QDBusMessage r = bus.call(m, QDBus::Block, 2000);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return {};
    return r.arguments().first().value<QDBusObjectPath>().path();
}

QJsonArray tookJson(const QList<Took> &list)
{
    QJsonArray a;
    for (const Took &t : list) a.append(QJsonObject{{"unit", t.unit}, {"ms", double(t.ms)}});
    return a;
}

qint64 median(QList<qint64> v)
{
    if (v.isEmpty()) return 0;
    std::sort(v.begin(), v.end());
    const qsizetype n = v.size();
    return n % 2 ? v.at(n / 2) : (v.at(n / 2 - 1) + v.at(n / 2)) / 2;
}

// systemd's way of writing a path into a unit name, read back ("mnt-old\x20nas" → "/mnt/old nas")
QString pathOfUnit(QString name)
{
    name.replace(u'-', u'/');
    static const QRegularExpression esc(QStringLiteral("\\\\x([0-9a-fA-F]{2})"));
    QString out;
    qsizetype from = 0;
    for (auto it = esc.globalMatch(name); it.hasNext();) {
        const auto m = it.next();
        out += name.mid(from, m.capturedStart() - from) + QChar(m.captured(1).toInt(nullptr, 16));
        from = m.capturedEnd();
    }
    return u'/' + out + name.mid(from);
}
}

// ---- the steps ----

Steps stepsOf(const Facts &f)
{
    Steps s;
    // After a restart without switching off, some firmware (QEMU's among them) counts from
    // when the machine was first switched on: minutes that aren't this start's. Left out.
    if (f.firmware > f.loader && f.firmware - f.loader < 300ULL * 1000000ULL) s.firmware = ms(f.firmware - f.loader);
    s.loader = ms(f.loader);
    s.kernel = ms(f.initrd > 0 ? f.initrd : f.userspace);
    s.initrd = f.initrd > 0 && f.userspace > f.initrd ? ms(f.userspace - f.initrd) : 0;
    s.system = f.finish > f.userspace ? ms(f.finish - f.userspace) : 0;
    // To the login screen (or to the sign-in, should that come before the start had
    // quite finished), without the disk's wait for its password
    const quint64 toLogin = f.userStart > 0 && f.finish > 0 ? qMin(f.finish, f.userStart) : f.finish;
    const quint64 unlock = qMin(f.unlock, toLogin);
    s.unlock = ms(unlock);
    s.zirah = ms(toLogin - unlock);
    s.atLogin = f.userStart > f.finish && f.finish > 0 ? ms(f.userStart - f.finish) : 0;
    // From the password going through to the desktop drawn (a mark older than the
    // sign-in, or minutes after it, is a desktop started again: not this sign-in's)
    if (f.userStart > 0 && f.desktopReady > f.userStart && f.desktopReady - f.userStart < 300ULL * 1000000ULL) {
        s.signin = ms(f.desktopReady - f.userStart);
        s.signinKnown = true;
    }
    s.total = s.firmware + s.loader + s.zirah + s.signin;
    return s;
}

QJsonObject entryOf(const Facts &f, const QString &bootId)
{
    const Steps s = stepsOf(f);
    QJsonArray apps, waits;
    for (const AppCost &a : f.apps) apps.append(QJsonObject{{"file", a.file}, {"name", a.name}, {"cpu", double(a.cpu)}});
    for (const Wait &w : f.waits) waits.append(QJsonObject{{"mount", w.mount}, {"unit", w.unit}, {"ms", double(w.ms)}, {"ok", w.ok}});
    // The few that took longest, and the disk's unlocking (left out of the total, kept to say so)
    QList<Took> top = f.blame.mid(0, 6);
    return {{"boot", bootId}, {"when", double(f.kernelRealtime / 1000000)}, {"version", f.version},
            {"total", double(s.total)}, {"firmware", double(s.firmware)}, {"loader", double(s.loader)},
            {"zirah", double(s.zirah)}, {"signin", s.signinKnown ? double(s.signin) : -1.0},
            {"unlock", double(s.unlock)}, {"atLogin", double(s.atLogin)},
            {"kernel", double(s.kernel)}, {"initrd", double(s.initrd)}, {"system", double(s.system)},
            {"apps", apps}, {"waits", waits}, {"blame", tookJson(top)}};
}

// ---- the file ----

QString startsFile()
{
    // $XDG_STATE_HOME as Qt reads it on Linux (said here too, so tests on any system can point it elsewhere)
    const QString state = qEnvironmentVariable("XDG_STATE_HOME");
    const QString dir = state.startsWith(u'/') ? state : QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    return dir + QStringLiteral("/zirah/doctor/starts.json");
}

QJsonArray load(const QString &file)
{
    QFile f(file.isEmpty() ? startsFile() : file);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) return {};
    return QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("starts")).toArray();
}

bool save(const QJsonArray &starts, const QString &file)
{
    const QString path = file.isEmpty() ? startsFile() : file;
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(QJsonObject{{"starts", starts}}).toJson(QJsonDocument::Compact));
    return f.commit();
}

QJsonArray added(QJsonArray starts, const QJsonObject &entry, int keep)
{
    const QString boot = entry.value(QLatin1String("boot")).toString();
    for (const QJsonValue &v : starts)
        if (!boot.isEmpty() && v.toObject().value(QLatin1String("boot")).toString() == boot) return starts;
    starts.prepend(entry);
    while (starts.size() > keep) starts.removeLast();
    return starts;
}

// ---- reading this start ----

QHash<QString, qint64> signInCosts(const QString &appSlice)
{
    static const QRegularExpression unit(QStringLiteral("^app-zirah-autostart-(.+)-\\d+\\.(service|scope)$"));
    QHash<QString, qint64> out;
    for (const QString &d : QDir(appSlice).entryList({QStringLiteral("app-zirah-autostart-*")}, QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const auto m = unit.match(d);
        if (!m.hasMatch()) continue;
        for (const QByteArray &l : readSmall(appSlice + u'/' + d + QStringLiteral("/cpu.stat"), 4096).split('\n'))
            if (l.startsWith("usage_usec ")) out[m.captured(1)] += l.mid(11).trimmed().toLongLong() / 1000;
    }
    return out;
}

Facts readFacts(const QString &root)
{
    Facts f;
    // The system's service manager: its own times of this start
    QDBusConnection system = QDBusConnection::systemBus();
    if (system.isConnected()) {
        f.firmware = managerTime(system, "FirmwareTimestampMonotonic");
        f.loader = managerTime(system, "LoaderTimestampMonotonic");
        f.kernelRealtime = qint64(managerTime(system, "KernelTimestamp"));
        f.initrd = managerTime(system, "InitRDTimestampMonotonic");
        f.userspace = managerTime(system, "UserspaceTimestampMonotonic");
        f.finish = managerTime(system, "FinishTimestampMonotonic");
    }
    if (f.userspace == 0) {
        // No answer on the bus: systemd-analyze says the same in words
        QProcess p;
        p.start(QStringLiteral("systemd-analyze"), {QStringLiteral("time"), QStringLiteral("--no-pager")});
        if (p.waitForFinished(10000)) parseAnalyze(QString::fromUtf8(p.readAllStandardOutput()), &f);
    }
    if (f.kernelRealtime == 0) {
        const double up = QString::fromLatin1(readSmall(root + QStringLiteral("/proc/uptime"), 64)).section(u' ', 0, 0).toDouble();
        f.kernelRealtime = (QDateTime::currentMSecsSinceEpoch() - qint64(up * 1000)) * 1000;
    }
    // The sign-in went through when the person's own service manager started
    QDBusConnection session = QDBusConnection::sessionBus();
    if (session.isConnected()) f.userStart = managerTime(session, "UserspaceTimestampMonotonic");
    // The desktop drawn: the shell's mark, on the wall clock, put on the monotonic one
    const QString run = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (run.startsWith(u'/')) {
        const QFileInfo mark(root + run + QStringLiteral("/zirah-desktop-ready"));
        if (mark.exists()) {
            const qint64 wallUs = mark.lastModified().toMSecsSinceEpoch() * 1000;
            const qint64 offset = QDateTime::currentMSecsSinceEpoch() * 1000 - qint64(monotonicNowUs());
            if (wallUs > offset) f.desktopReady = quint64(wallUs - offset);
        }
    }
    // What took long; the disk's unlocking is the wait for its password
    {
        QProcess p;
        p.start(QStringLiteral("systemd-analyze"), {QStringLiteral("blame"), QStringLiteral("--no-pager")});
        if (p.waitForFinished(10000)) {
            for (const Took &t : parseBlame(QString::fromUtf8(p.readAllStandardOutput()))) {
                if (t.unit.startsWith(QLatin1String("systemd-cryptsetup@"))) f.unlock += quint64(t.ms) * 1000;
                // A device's time is the kernel finding it, side by side with the rest: nothing to act on
                else if (t.unit.endsWith(QLatin1String(".device"))) continue;
                else if (f.blame.size() < 8) f.blame << t;
            }
        }
    }
    // The network drives a start waits for, and how long each took
    for (const Mount &m : parseFstab(QString::fromUtf8(readSmall(root + QStringLiteral("/etc/fstab"), 256 * 1024)))) {
        if (!m.network || !m.waits) continue;
        Wait w;
        w.mount = m.mount;
        w.unit = unitForMount(m.mount);
        const QString path = system.isConnected() ? unitPath(system, w.unit) : QString();
        if (path.isEmpty()) continue;
        const QString unit = QStringLiteral("org.freedesktop.systemd1.Unit");
        const quint64 began = property(system, path, unit, QStringLiteral("InactiveExitTimestampMonotonic")).toULongLong();
        const quint64 up = property(system, path, unit, QStringLiteral("ActiveEnterTimestampMonotonic")).toULongLong();
        const quint64 gave = property(system, path, unit, QStringLiteral("InactiveEnterTimestampMonotonic")).toULongLong();
        w.ok = property(system, path, unit, QStringLiteral("ActiveState")).toString() == QLatin1String("active");
        const quint64 end = up > 0 ? up : gave;
        w.ms = began > 0 && end > began ? ms(end - began) : 0;
        f.waits << w;
    }
    // The sign-in apps that are on, and the processor time each took so far
    const uint uid = getuid();
    const QHash<QString, qint64> costs = signInCosts(root + QStringLiteral("/sys/fs/cgroup/user.slice/user-%1.slice/user@%1.service/app.slice").arg(uid));
    static const QRegularExpression unsafe(QStringLiteral("[^A-Za-z0-9_.-]"));
    for (const zirah::autostart::Entry &e : zirah::autostart::list()) {
        if (!e.on) continue;
        QString key = QFileInfo(e.file).completeBaseName();
        key.replace(unsafe, QStringLiteral("-"));   // as the shell names its unit (src/shell/apps.cpp)
        f.apps << AppCost{e.file, e.name, costs.value(key, -1)};
    }
    // Which Zirah it was
    for (const QString &l : QString::fromUtf8(readSmall(root + QStringLiteral("/usr/lib/os-release"), 8192)).split(u'\n')) {
        if (l.startsWith(QLatin1String("IMAGE_VERSION="))) f.version = l.mid(14).remove(u'"');
        else if (l.startsWith(QLatin1String("VERSION_ID=")) && f.version.isEmpty()) f.version = l.mid(11).remove(u'"');
    }
    return f;
}

bool record(const QString &root, const Facts *given)
{
    const QString boot = QString::fromLatin1(readSmall(root + QStringLiteral("/proc/sys/kernel/random/boot_id"), 64)).trimmed();
    if (boot.isEmpty()) return false;
    QJsonArray all = load();
    for (const QJsonValue &v : all)
        if (v.toObject().value(QLatin1String("boot")).toString() == boot) return true;   // this start is kept already
    const Facts f = given ? *given : readFacts(root);
    if (f.finish == 0) return true;   // not finished yet: nothing to keep now
    return save(added(all, entryOf(f, boot)));
}

// ---- texts ----

qint64 parseSpan(const QString &text)
{
    static const QRegularExpression part(QStringLiteral("^([0-9]+(?:\\.[0-9]+)?)(d|h|min|s|ms|us|µs)$"));
    const QStringList words = text.simplified().split(u' ', Qt::SkipEmptyParts);
    if (words.isEmpty()) return -1;
    double total = 0;
    for (const QString &w : words) {
        const auto m = part.match(w);
        if (!m.hasMatch()) return -1;
        const double v = m.captured(1).toDouble();
        const QString u = m.captured(2);
        total += u == QLatin1String("d") ? v * 86400000 : u == QLatin1String("h") ? v * 3600000 : u == QLatin1String("min") ? v * 60000
               : u == QLatin1String("s") ? v * 1000 : u == QLatin1String("ms") ? v : v / 1000;
    }
    return qint64(total + 0.5);
}

bool parseAnalyze(const QString &text, Facts *f)
{
    const qsizetype in = text.indexOf(QLatin1String("Startup finished in "));
    if (in < 0) return false;
    QString first = text.mid(in + 20);
    first = first.left(first.indexOf(u'\n'));
    first = first.left(first.indexOf(u'='));
    QHash<QString, qint64> spans;
    static const QRegularExpression piece(QStringLiteral("([^+()]+)\\(([a-z]+)\\)"));
    for (auto it = piece.globalMatch(first); it.hasNext();) {
        const auto m = it.next();
        const qint64 v = parseSpan(m.captured(1));
        if (v >= 0) spans.insert(m.captured(2), v);
    }
    if (!spans.contains(QStringLiteral("userspace"))) return false;
    const quint64 us = 1000;
    f->loader = quint64(spans.value(QStringLiteral("loader"))) * us;
    f->firmware = spans.contains(QStringLiteral("firmware")) ? quint64(spans.value(QStringLiteral("firmware"))) * us + f->loader : 0;
    const quint64 kernel = quint64(spans.value(QStringLiteral("kernel"))) * us;
    if (spans.contains(QStringLiteral("initrd"))) {
        f->initrd = kernel;
        f->userspace = kernel + quint64(spans.value(QStringLiteral("initrd"))) * us;
    } else {
        f->initrd = 0;
        f->userspace = kernel;
    }
    f->finish = f->userspace + quint64(spans.value(QStringLiteral("userspace"))) * us;
    return true;
}

QList<Took> parseBlame(const QString &text)
{
    QList<Took> out;
    for (const QString &raw : text.split(u'\n')) {
        const QString l = raw.simplified();
        const qsizetype last = l.lastIndexOf(u' ');
        if (last <= 0) continue;
        const qint64 v = parseSpan(l.left(last));
        if (v < 0) continue;
        out << Took{l.mid(last + 1), v};
    }
    std::stable_sort(out.begin(), out.end(), [](const Took &a, const Took &b) { return a.ms > b.ms; });
    return out;
}

// fstab writes a space in a path as \040 (and a tab, a newline, a backslash the same way)
static QString unoctal(const QString &s)
{
    QString out;
    for (qsizetype i = 0; i < s.size(); ++i) {
        if (s.at(i) == u'\\' && i + 3 < s.size()) {
            bool ok = false;
            const int c = s.mid(i + 1, 3).toInt(&ok, 8);
            if (ok && c > 0 && c < 256) { out += QChar(c); i += 3; continue; }
        }
        out += s.at(i);
    }
    return out;
}

QList<Mount> parseFstab(const QString &text)
{
    static const QSet<QString> netTypes{QStringLiteral("nfs"), QStringLiteral("nfs4"), QStringLiteral("cifs"), QStringLiteral("smb3"),
                                        QStringLiteral("smbfs"), QStringLiteral("sshfs"), QStringLiteral("fuse.sshfs"), QStringLiteral("davfs")};
    QList<Mount> out;
    for (const QString &raw : text.split(u'\n')) {
        const QString l = raw.trimmed();
        if (l.isEmpty() || l.startsWith(u'#')) continue;
        const QStringList f = l.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        if (f.size() < 3) continue;
        Mount m;
        m.source = unoctal(f.at(0));
        m.mount = unoctal(f.at(1));
        m.type = f.at(2);
        m.options = f.value(3, QStringLiteral("defaults"));
        m.opts = m.options.split(u',', Qt::SkipEmptyParts);
        m.nofail = m.opts.contains(QStringLiteral("nofail"));
        m.network = netTypes.contains(m.type) || m.opts.contains(QStringLiteral("_netdev")) || m.source.startsWith(QLatin1String("sshfs#"));
        m.waits = !m.nofail && !m.opts.contains(QStringLiteral("noauto")) && !m.opts.contains(QStringLiteral("x-systemd.automount"));
        out << m;
    }
    return out;
}

QString unitForMount(const QString &mountPoint)
{
    // As systemd-escape --path --suffix=mount
    QString p = QDir::cleanPath(mountPoint);
    while (p.startsWith(u'/')) p.remove(0, 1);
    if (p.isEmpty()) return QStringLiteral("-.mount");
    QString out;
    const QByteArray bytes = p.toUtf8();
    for (qsizetype i = 0; i < bytes.size(); ++i) {
        const char c = bytes.at(i);
        if (c == '/') out += u'-';
        else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ':' || c == '_' || (c == '.' && i > 0))
            out += QLatin1Char(c);
        else out += QStringLiteral("\\x%1").arg(uchar(c), 2, 16, QLatin1Char('0'));
    }
    return out + QStringLiteral(".mount");
}

QString hostOf(const Mount &m)
{
    QString s = m.source;
    if (s.startsWith(QLatin1String("sshfs#"))) s = s.mid(6);
    if (s.startsWith(QLatin1String("//"))) return s.mid(2).section(u'/', 0, 0);   // //host/share (cifs)
    const qsizetype colon = s.indexOf(u':');
    if (colon > 0) {                                                                // host:/path, user@host:/path
        s = s.left(colon);
        return s.section(u'@', -1);
    }
    return {};
}

QList<LogEvent> parseStartsLog(const QString &text)
{
    QList<LogEvent> out;
    for (const QString &raw : text.split(u'\n')) {
        const QStringList f = raw.trimmed().split(u' ', Qt::SkipEmptyParts);
        if (f.size() < 5) continue;
        LogEvent e;
        bool ok = false;
        e.when = f.at(0).toLongLong(&ok);
        if (!ok) continue;
        e.version = f.at(1);
        e.tryNo = f.at(2).toInt();
        e.of = f.at(3).toInt();
        e.result = f.at(4);
        e.reason = f.mid(5).join(u' ');
        out << e;
    }
    return out;
}

Slower whySlower(const QJsonArray &starts, const QList<LogEvent> &log)
{
    Slower out;
    QList<QJsonObject> s;
    for (const QJsonValue &v : starts) {
        if (s.size() == 10) break;
        if (v.toObject().value(QLatin1String("total")).toDouble() > 0) s << v.toObject();
    }
    const auto total = [](const QJsonObject &o) { return qint64(o.value(QLatin1String("total")).toDouble()); };
    // The longest run of newest starts that are all clearly slower than the ones before
    // them (a quarter more and four seconds or more), with at least three before
    const qsizetype n = s.size();
    for (qsizetype k = 1; k + 3 <= n; ++k) {
        QList<qint64> before, after;
        for (qsizetype i = 0; i < n; ++i) (i < k ? after : before) << total(s.at(i));
        const qint64 usual = median(before);
        if (usual <= 0) continue;
        const qint64 least = *std::min_element(after.begin(), after.end());
        if (least >= usual * 5 / 4 && least - usual >= 4000) {
            out.count = int(k);
            out.before = usual;
            out.after = median(after);
        }
    }
    if (out.count == 0) return out;
    const QJsonObject slow = s.at(out.count - 1), fast = s.at(out.count);
    out.since = qint64(slow.value(QLatin1String("when")).toDouble());
    const auto step = [](const QJsonObject &o, const char *k) { return qint64(o.value(QLatin1String(k)).toDouble()); };
    const qint64 grewSignin = step(slow, "signin") - step(fast, "signin");
    const qint64 grewZirah = step(slow, "zirah") - step(fast, "zirah");

    // A drive that stopped answering
    QHash<QString, bool> wasOk;
    for (const QJsonValue &w : fast.value(QLatin1String("waits")).toArray()) wasOk.insert(w.toObject().value(QLatin1String("mount")).toString(), w.toObject().value(QLatin1String("ok")).toBool());
    QString drive;
    for (const QJsonValue &w : slow.value(QLatin1String("waits")).toArray()) {
        const QJsonObject o = w.toObject();
        if (!o.value(QLatin1String("ok")).toBool() && wasOk.value(o.value(QLatin1String("mount")).toString(), true)) { drive = o.value(QLatin1String("mount")).toString(); break; }
    }
    // A unit that takes three seconds or more longer
    QHash<QString, qint64> wasMs;
    for (const QJsonValue &b : fast.value(QLatin1String("blame")).toArray()) wasMs.insert(b.toObject().value(QLatin1String("unit")).toString(), qint64(b.toObject().value(QLatin1String("ms")).toDouble()));
    QString unit;
    qint64 grew = 2999;
    for (const QJsonValue &b : slow.value(QLatin1String("blame")).toArray()) {
        const QString u = b.toObject().value(QLatin1String("unit")).toString();
        const qint64 d = qint64(b.toObject().value(QLatin1String("ms")).toDouble()) - wasMs.value(u, 0);
        if (d > grew) { grew = d; unit = u; }
    }
    // An update: the version changed between the two, or the update service's log saw a new one come
    QString version;
    const QString vSlow = slow.value(QLatin1String("version")).toString(), vFast = fast.value(QLatin1String("version")).toString();
    if (!vSlow.isEmpty() && !vFast.isEmpty() && vSlow != vFast) version = vSlow;
    if (version.isEmpty()) {
        const qint64 from = qint64(fast.value(QLatin1String("when")).toDouble()), to = out.since + 600;
        QSet<QString> seenBefore;
        for (const LogEvent &e : log) if (e.when <= from) seenBefore << e.version;
        for (const LogEvent &e : log)
            if (e.when > from && e.when <= to && !seenBefore.contains(e.version)) { version = e.version; break; }
    }
    // A new sign-in app
    QSet<QString> hadApps;
    for (const QJsonValue &a : fast.value(QLatin1String("apps")).toArray()) hadApps << a.toObject().value(QLatin1String("file")).toString();
    QString app;
    for (const QJsonValue &a : slow.value(QLatin1String("apps")).toArray())
        if (!hadApps.contains(a.toObject().value(QLatin1String("file")).toString())) { app = a.toObject().value(QLatin1String("name")).toString(); break; }

    // The likeliest first: what changed in the step that grew most
    const bool signinGrew = grewSignin > grewZirah;
    if (signinGrew && !app.isEmpty()) { out.kind = QStringLiteral("app"); out.name = app; }
    else if (!drive.isEmpty()) { out.kind = QStringLiteral("drive"); out.name = drive; }
    else if (!unit.isEmpty()) { out.kind = unit.endsWith(QLatin1String(".mount")) ? QStringLiteral("drive") : QStringLiteral("unit");
                                out.name = unit.endsWith(QLatin1String(".mount")) ? pathOfUnit(unit.chopped(6)) : unit; }
    else if (!version.isEmpty()) { out.kind = QStringLiteral("update"); out.name = version; }
    else if (!app.isEmpty()) { out.kind = QStringLiteral("app"); out.name = app; }
    return out;
}

QString plainUnit(const QString &unit, const QString &description)
{
    if (unit == QLatin1String("NetworkManager-wait-online.service") || unit == QLatin1String("systemd-networkd-wait-online.service")
        || unit.startsWith(QLatin1String("systemd-networkd-wait-online@")))
        return T(QT_TRANSLATE_NOOP("StartupCheck", "Waiting for the network"));
    if (unit.endsWith(QLatin1String(".mount"))) {
        const QString path = pathOfUnit(unit.chopped(6));
        return T(QT_TRANSLATE_NOOP("StartupCheck", "Waiting for the drive at %1")).arg(path);
    }
    if (unit.startsWith(QLatin1String("systemd-cryptsetup@"))) return T(QT_TRANSLATE_NOOP("StartupCheck", "Unlocking the disk"));
    if (unit.startsWith(QLatin1String("apt-daily"))) return T(QT_TRANSLATE_NOOP("StartupCheck", "Looking for Debian’s updates"));
    if (unit.startsWith(QLatin1String("fwupd"))) return T(QT_TRANSLATE_NOOP("StartupCheck", "Checking for firmware updates"));
    if (unit == QLatin1String("man-db.service")) return T(QT_TRANSLATE_NOOP("StartupCheck", "Updating the manuals’ index"));
    if (unit.startsWith(QLatin1String("systemd-fsck"))) return T(QT_TRANSLATE_NOOP("StartupCheck", "Checking the disk"));
    if (unit == QLatin1String("plymouth-quit-wait.service")) return T(QT_TRANSLATE_NOOP("StartupCheck", "The start-up picture"));
    if (unit == QLatin1String("systemd-udev-settle.service")) return T(QT_TRANSLATE_NOOP("StartupCheck", "Waiting for every device to be found"));
    if (unit == QLatin1String("systemd-journal-flush.service")) return T(QT_TRANSLATE_NOOP("StartupCheck", "Saving the start’s log"));
    if (unit == QLatin1String("ldconfig.service")) return T(QT_TRANSLATE_NOOP("StartupCheck", "Finding the system’s libraries"));
    if (unit.endsWith(QLatin1String(".swap"))) return T(QT_TRANSLATE_NOOP("StartupCheck", "Turning swap on"));
    if (!description.isEmpty()) return description;
    return unit.section(u'.', 0, -2);
}
}
