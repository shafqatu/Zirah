// SPDX-License-Identifier: GPL-3.0-or-later
#include "make.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cxxabi.h>
#include <unistd.h>

namespace problems
{
namespace
{
QString run(const QString &program, const QStringList &args, int ms = 10000)
{
    QProcess p;
    p.start(program, args);
    if (!p.waitForFinished(ms)) { p.kill(); p.waitForFinished(1000); return {}; }
    return QString::fromUtf8(p.readAllStandardOutput());
}

QString osRelease(const char *key)
{
    QFile f(QStringLiteral("/usr/lib/os-release"));
    if (!f.open(QIODevice::ReadOnly)) f.setFileName(QStringLiteral("/etc/os-release"));
    if (!f.isOpen() && !f.open(QIODevice::ReadOnly)) return {};
    const QByteArray want = QByteArray(key) + '=';
    for (const QByteArray &line : f.readAll().split('\n'))
        if (line.startsWith(want)) return QString::fromUtf8(line.mid(want.size())).remove(u'"').trimmed();
    return {};
}

// One journal entry → "14:31:40  message" ("" when its message isn't text)
QString logLine(const QJsonObject &o)
{
    const QJsonValue msg = o.value(QLatin1String("MESSAGE"));
    if (!msg.isString()) return {};       // not text (journald keeps bytes as numbers)
    const qint64 us = o.value(QLatin1String("__REALTIME_TIMESTAMP")).toString().toLongLong();
    const QString time = QDateTime::fromMSecsSinceEpoch(us / 1000).toString(QStringLiteral("HH:mm:ss"));
    QString m = msg.toString().simplified();
    if (m.size() > 300) m = m.left(299) + u'…';
    return m.isEmpty() ? QString() : time + QStringLiteral("  ") + m;
}

// journalctl's JSON lines → "14:31:40  message"; kernelToo for a line of the kernel's own
QStringList logLines(const QString &json, int maxLines, bool kernelToo = false)
{
    QStringList out;
    for (const QString &line : json.split(u'\n', Qt::SkipEmptyParts)) {
        const QJsonObject o = QJsonDocument::fromJson(line.toUtf8()).object();
        // The app's own words only: the kernel's and the audit's lines about it
        // (ANOM_ABEND, with its user and session numbers) aren't what it wrote
        const QString transport = o.value(QLatin1String("_TRANSPORT")).toString();
        if ((transport == QLatin1String("kernel") && !kernelToo) || transport == QLatin1String("audit")) continue;
        const QString l = logLine(o);
        if (!l.isEmpty()) out << l;
    }
    while (out.size() > maxLines) out.removeFirst();
    return out;
}

// "3.5 GB", "812 MB" from kB, in the report's English
QString sizeOf(qint64 kb)
{
    if (kb >= 1024 * 1024) return QString::number(kb / 1024.0 / 1024.0, 'f', 1) + QStringLiteral(" GB");
    return QString::number(qMax<qint64>(1, kb / 1024)) + QStringLiteral(" MB");
}

// "  label   value" in the report's columns
QString row(const QString &label, const QString &value) { return label.leftJustified(10, u' ') + value + u'\n'; }

// Several lines of the person's words, each set in a little
QString indented(const QString &words)
{
    QStringList lines;
    for (const QString &l : words.trimmed().split(u'\n')) lines << QStringLiteral("  ") + l.trimmed();
    return lines.join(u'\n') + u'\n';
}
}   // namespace

QString Facts::line() const
{
    QStringList parts{zirah, arch, memory};
    if (!graphics.isEmpty()) parts << graphics;
    parts << language;
    parts.removeAll(QString());
    return parts.join(QStringLiteral(" · "));
}

Facts facts()
{
    Facts f;
    f.zirah = osRelease("VERSION_ID");
    const QString cpu = QSysInfo::currentCpuArchitecture();
    f.arch = cpu == QLatin1String("arm64") || cpu == QLatin1String("aarch64") ? QStringLiteral("arm64") : QStringLiteral("x86-64");
    QFile mem(QStringLiteral("/proc/meminfo"));
    if (mem.open(QIODevice::ReadOnly)) {
        const QString first = QString::fromLatin1(mem.readLine());
        const double kb = first.section(u':', 1).simplified().section(u' ', 0, 0).toDouble();
        if (kb > 0) f.memory = QStringLiteral("%1 GB").arg(qMax<qint64>(1, std::llround(kb / 1024 / 1024)));
    }
    // The graphics card's driver: panthor, i915, amdgpu, nvidia, virtio_gpu
    for (const QString &card : QDir(QStringLiteral("/sys/class/drm")).entryList({QStringLiteral("card?")}, QDir::Dirs | QDir::System)) {
        const QString driver = QFileInfo(QStringLiteral("/sys/class/drm/%1/device/driver").arg(card)).symLinkTarget();
        if (!driver.isEmpty()) { f.graphics = QFileInfo(driver).fileName(); break; }
    }
    f.language = QLocale::system().name();
    return f;
}

QString shortName(const QString &symbol)
{
    QString name = symbol;
    if (symbol.startsWith(QLatin1String("_Z"))) {
        int status = 0;
        char *out = abi::__cxa_demangle(symbol.toLatin1().constData(), nullptr, nullptr, &status);
        if (status == 0 && out) name = QString::fromLatin1(out);
        std::free(out);
    }
    // Its arguments' types say little and take a line: up to the first "(" outside <…>
    int depth = 0;
    for (int i = 0; i < name.size(); ++i) {
        const QChar c = name.at(i);
        if (c == u'<') ++depth;
        else if (c == u'>') --depth;
        else if (c == u'(' && depth == 0 && i > 0) { name = name.left(i) + QStringLiteral("()"); break; }
    }
    if (name.size() > 120) name = name.left(119) + u'…';
    return name;
}

QList<Frame> parseFrames(const QString &info, int most)
{
    QList<Frame> out;
    const int at = info.indexOf(QLatin1String("Stack trace of thread"));
    if (at < 0) return out;
    // "#0  0x0000ffff8a1b2c3d _ZNK6QImage11transformed… (libQt6Gui.so.6 + 0x2c2f10)": the name may
    // have spaces and brackets of its own (demangled), the module in the last brackets has none
    static const QRegularExpression rx(QStringLiteral("^#\\d+\\s+0x[0-9a-fA-F]+\\s+(.+)\\s+\\(([^()]+?)(?:\\s+\\+\\s+(0x[0-9a-fA-F]+))?\\)\\s*$"));
    const QStringList lines = info.mid(at).split(u'\n').mid(1);
    for (const QString &l : lines) {
        const QString line = l.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1String("Stack trace of thread"))) break;
        const auto m = rx.match(line);
        if (!m.hasMatch()) continue;
        Frame f;
        f.module = m.captured(2).section(u'/', -1);
        f.name = m.captured(1) == QLatin1String("n/a") ? QStringLiteral("n/a +") + m.captured(3) : shortName(m.captured(1));
        out << f;
        if (out.size() >= most) break;
    }
    return out;
}

Crash readCrash(qint64 pid)
{
    Crash c;
    c.pid = pid;
    const QJsonArray list = QJsonDocument::fromJson(run(QStringLiteral("coredumpctl"),
                                                        {QStringLiteral("--json=short"), QStringLiteral("--no-pager"), QStringLiteral("-q"), QStringLiteral("list"), QString::number(pid)}).toUtf8()).array();
    QJsonObject newest;
    for (const QJsonValue &v : list) {
        const QJsonObject o = v.toObject();
        if (o.value(QLatin1String("pid")).toInteger() != pid || o.value(QLatin1String("uid")).toInteger() != qint64(::getuid())) continue;
        if (newest.isEmpty() || o.value(QLatin1String("time")).toInteger() > newest.value(QLatin1String("time")).toInteger()) newest = o;
    }
    if (newest.isEmpty()) return c;
    c.found = true;
    c.when = QDateTime::fromMSecsSinceEpoch(newest.value(QLatin1String("time")).toInteger() / 1000);
    c.signal = newest.value(QLatin1String("sig")).toInt();
    c.exe = newest.value(QLatin1String("exe")).toString();
    // That crash's entry only, not an older one of another start whose process had the same
    // number: it's written down once systemd-coredump is done with it, minutes at most after
    const qint64 t = c.when.toSecsSinceEpoch();
    const QString info = run(QStringLiteral("coredumpctl"), {QStringLiteral("info"), QStringLiteral("--no-pager"), QStringLiteral("-q"),
                                                             QStringLiteral("--since"), QStringLiteral("@%1").arg(t - 1), QStringLiteral("--until"), QStringLiteral("@%1").arg(t + 600),
                                                             QString::number(pid)}, 20000);
    c.frames = parseFrames(info);
    c.bootId = parseBootId(info);
    if (c.frames.isEmpty() && c.bootId.isEmpty())   // written down later than that: without the times
        c.frames = parseFrames(run(QStringLiteral("coredumpctl"), {QStringLiteral("info"), QStringLiteral("--no-pager"), QStringLiteral("-q"), QString::number(pid)}, 20000));
    c.log = logLines(run(QStringLiteral("journalctl"), {QStringLiteral("--no-pager"), QStringLiteral("-q"), QStringLiteral("-o"), QStringLiteral("json"),
                                                         QStringLiteral("_PID=") + QString::number(pid), QStringLiteral("-n"), QStringLiteral("20"),
                                                         QStringLiteral("--until"), QStringLiteral("@") + QString::number(c.when.toSecsSinceEpoch() + 1)}), 10);
    return c;
}

Crash readDesktopCrash()
{
    const QJsonArray list = QJsonDocument::fromJson(run(QStringLiteral("coredumpctl"),
                                                        {QStringLiteral("--json=short"), QStringLiteral("--no-pager"), QStringLiteral("-q"), QStringLiteral("--since"), QStringLiteral("-5min"), QStringLiteral("list")}).toUtf8()).array();
    qint64 pid = 0, time = 0;
    for (const QJsonValue &v : list) {
        const QJsonObject o = v.toObject();
        const QString exe = o.value(QLatin1String("exe")).toString();
        if (o.value(QLatin1String("uid")).toInteger() != qint64(::getuid())) continue;
        if (exe != QLatin1String("/usr/bin/zirah-shell") && exe != QLatin1String("/usr/bin/wayfire")) continue;
        if (o.value(QLatin1String("time")).toInteger() > time) { time = o.value(QLatin1String("time")).toInteger(); pid = o.value(QLatin1String("pid")).toInteger(); }
    }
    return pid ? readCrash(pid) : Crash();
}

bool parseOutOfMemory(const QString &message, Crash *into)
{
    static const QRegularExpression head(QStringLiteral("Out of memory: Killed process (\\d+) \\(([^)]*)\\)"));
    const auto m = head.match(message);
    if (!m.hasMatch()) return false;
    into->pid = m.captured(1).toLongLong();
    into->exe = m.captured(2);
    into->signal = 9;
    into->outOfMemory = true;
    // Its figures, as the kernel names them (the UID stays out: it says nothing about the fault)
    static const QRegularExpression figure(QStringLiteral("([a-z_-]+):(-?\\d+)(kB)?"));
    QStringList parts;
    qint64 held = 0;
    auto it = figure.globalMatch(message.mid(m.capturedEnd()));
    while (it.hasNext()) {
        const auto f = it.next();
        const QString name = f.captured(1);
        if (name == QLatin1String("UID") || name.compare(QLatin1String("uid"), Qt::CaseInsensitive) == 0) continue;
        parts << name + u' ' + f.captured(2) + (f.captured(3).isEmpty() ? QString() : QStringLiteral(" kB"));
        if (name == QLatin1String("anon-rss") || name == QLatin1String("file-rss") || name == QLatin1String("shmem-rss")) held += f.captured(2).toLongLong();
    }
    into->memory = parts.join(QStringLiteral(" · "));
    into->heldKb = held;
    return true;
}

Crash readOutOfMemory(qint64 pid, const QDateTime &when)
{
    Crash c;
    if (pid <= 1 || !when.isValid()) return c;
    const qint64 t = when.toSecsSinceEpoch();
    const QString json = run(QStringLiteral("journalctl"), {QStringLiteral("--no-pager"), QStringLiteral("-q"), QStringLiteral("-k"), QStringLiteral("-o"), QStringLiteral("json"),
                                                            QStringLiteral("--since"), QStringLiteral("@%1").arg(t - 120), QStringLiteral("--until"), QStringLiteral("@%1").arg(t + 120),
                                                            QStringLiteral("-g"), QStringLiteral("Out of memory: Killed process %1 ").arg(pid)});
    for (const QString &line : json.split(u'\n', Qt::SkipEmptyParts)) {
        const QJsonObject o = QJsonDocument::fromJson(line.toUtf8()).object();
        Crash got;
        if (!parseOutOfMemory(o.value(QLatin1String("MESSAGE")).toString(), &got) || got.pid != pid) continue;
        c = got;
        c.found = true;
        c.when = QDateTime::fromMSecsSinceEpoch(o.value(QLatin1String("__REALTIME_TIMESTAMP")).toString().toLongLong() / 1000);
        c.bootId = bootKey(o.value(QLatin1String("_BOOT_ID")).toString());
    }
    if (!c.found) return c;
    QFile mem(QStringLiteral("/proc/meminfo"));
    if (mem.open(QIODevice::ReadOnly))
        c.ramKb = QString::fromLatin1(mem.readLine()).section(u':', 1).simplified().section(u' ', 0, 0).toLongLong();
    // What it wrote before Linux stopped it
    c.log = logLines(run(QStringLiteral("journalctl"), {QStringLiteral("--no-pager"), QStringLiteral("-q"), QStringLiteral("-o"), QStringLiteral("json"),
                                                         QStringLiteral("_PID=") + QString::number(pid), QStringLiteral("-n"), QStringLiteral("20"),
                                                         QStringLiteral("--until"), QStringLiteral("@") + QString::number(c.when.toSecsSinceEpoch() + 1)}), 10);
    return c;
}

// journalctl takes no --since with --after-cursor: lines from before "fromSecs" are dropped here
static QString notBefore(const QString &json, qint64 fromSecs)
{
    QStringList keep;
    for (const QString &line : json.split(u'\n', Qt::SkipEmptyParts))
        if (QJsonDocument::fromJson(line.toUtf8()).object().value(QLatin1String("__REALTIME_TIMESTAMP")).toString().toLongLong() / 1000000 >= fromSecs)
            keep << line;
    return keep.join(u'\n');
}

bool cursorLooksRight(const QString &cursor)
{
    static const QRegularExpression rx(QStringLiteral("^[a-z]=[0-9a-f]{1,64}(;[a-z]=[0-9a-f]{1,64}){0,9}$"));
    return cursor.size() <= 400 && rx.match(cursor).hasMatch();
}

Picked readLogLine(const QString &cursor, int around)
{
    Picked p;
    if (!cursorLooksRight(cursor)) return p;
    const QStringList common{QStringLiteral("--no-pager"), QStringLiteral("-q"), QStringLiteral("-o"), QStringLiteral("json")};
    const QJsonObject o = QJsonDocument::fromJson(run(QStringLiteral("journalctl"), common + QStringList{QStringLiteral("--cursor=") + cursor, QStringLiteral("-n"), QStringLiteral("1")})
                                                      .section(u'\n', 0, 0).toUtf8()).object();
    if (o.value(QLatin1String("__CURSOR")).toString() != cursor) return p;
    p.line = logLine(o);
    if (p.line.isEmpty()) return p;
    p.found = true;
    p.when = QDateTime::fromMSecsSinceEpoch(o.value(QLatin1String("__REALTIME_TIMESTAMP")).toString().toLongLong() / 1000);
    const int prio = o.value(QLatin1String("PRIORITY")).toString(QStringLiteral("6")).toInt();
    p.level = prio <= 3 ? QStringLiteral("error") : prio == 4 ? QStringLiteral("warning") : prio == 5 ? QStringLiteral("notice") : QStringLiteral("info");
    const bool kernel = o.value(QLatin1String("_TRANSPORT")).toString() == QLatin1String("kernel");
    p.program = kernel ? QStringLiteral("kernel") : o.value(QLatin1String("SYSLOG_IDENTIFIER")).toString();
    if (p.program.isEmpty()) p.program = o.value(QLatin1String("_COMM")).toString();
    p.unit = o.value(QLatin1String("_SYSTEMD_UNIT")).toString();
    if (p.unit.isEmpty() || p.unit.startsWith(QLatin1String("user@"))) p.unit = o.value(QLatin1String("_SYSTEMD_USER_UNIT")).toString();
    // Its version only when the program file is the one named (not the shell or interpreter it runs in)
    p.exe = o.value(QLatin1String("_EXE")).toString();
    if (p.exe.section(u'/', -1) != p.program) p.exe.clear();
    // The same process's lines around it (the kernel's own, for one of the kernel's), this boot, within ten minutes
    QStringList match;
    const QString pid = o.value(QLatin1String("_PID")).toString();
    if (kernel) match << QStringLiteral("_TRANSPORT=kernel");
    else if (!pid.isEmpty()) match << QStringLiteral("_PID=") + pid;
    else if (!p.program.isEmpty()) match << QStringLiteral("SYSLOG_IDENTIFIER=") + p.program;
    else return p;
    const QString boot = o.value(QLatin1String("_BOOT_ID")).toString();
    if (!boot.isEmpty()) match << QStringLiteral("_BOOT_ID=") + boot;
    const qint64 t = p.when.toSecsSinceEpoch();
    const QStringList most{QStringLiteral("-n"), QString::number(around)};
    p.before = logLines(notBefore(run(QStringLiteral("journalctl"), common + QStringList{QStringLiteral("--after-cursor=") + cursor, QStringLiteral("-r")} + most + match), t - 600),
                        around, kernel);
    std::reverse(p.before.begin(), p.before.end());
    p.after = logLines(run(QStringLiteral("journalctl"), common + QStringList{QStringLiteral("--after-cursor=") + cursor, QStringLiteral("--until"), QStringLiteral("@%1").arg(t + 600)} + most + match),
                       around, kernel);
    return p;
}

QStringList readLog(qint64 pid, int minutes, int maxLines)
{
    if (pid <= 1) return {};
    return logLines(run(QStringLiteral("journalctl"), {QStringLiteral("--no-pager"), QStringLiteral("-q"), QStringLiteral("-o"), QStringLiteral("json"),
                                                       QStringLiteral("_PID=") + QString::number(pid), QStringLiteral("--since"), QStringLiteral("-%1min").arg(minutes),
                                                       QStringLiteral("-n"), QString::number(maxLines)}), maxLines);
}

QString signalName(int signal)
{
    switch (signal) {
    case 3: return QStringLiteral("SIGQUIT");
    case 4: return QStringLiteral("SIGILL");
    case 5: return QStringLiteral("SIGTRAP");
    case 6: return QStringLiteral("SIGABRT");
    case 7: return QStringLiteral("SIGBUS");
    case 8: return QStringLiteral("SIGFPE");
    case 9: return QStringLiteral("SIGKILL");
    case 11: return QStringLiteral("SIGSEGV");
    case 24: return QStringLiteral("SIGXCPU");
    case 25: return QStringLiteral("SIGXFSZ");
    case 31: return QStringLiteral("SIGSYS");
    default: return signal > 0 ? QStringLiteral("signal %1").arg(signal) : QString();
    }
}

QString signalWords(int signal)
{
    switch (signal) {
    case 4: return QStringLiteral("tried something this processor can’t do");
    case 5: return QStringLiteral("stopped at a trap");
    case 6: return QStringLiteral("stopped itself on a problem it found");
    case 7: return QStringLiteral("read something that wasn’t there any more");
    case 8: return QStringLiteral("tried a sum that can’t be done");
    case 11: return QStringLiteral("used memory it didn’t own");
    case 31: return QStringLiteral("tried something its walls don’t allow");
    default: return {};
    }
}

QString appVersion(const QString &exe, const QString &appId)
{
    if (ownProgram(exe, appId)) return osRelease("VERSION_ID");
    if (!exe.startsWith(QLatin1String("/usr/"))) return {};
    const QString pkg = run(QStringLiteral("dpkg-query"), {QStringLiteral("-S"), exe}, 5000).section(u':', 0, 0).trimmed();
    if (pkg.isEmpty() || pkg.contains(u' ')) return {};
    return run(QStringLiteral("dpkg-query"), {QStringLiteral("-W"), QStringLiteral("-f"), QStringLiteral("${Version}"), pkg}, 5000).trimmed();
}

QString parseBootId(const QString &info)
{
    for (const QString &l : info.split(u'\n')) {
        const QString line = l.trimmed();
        if (line.startsWith(QLatin1String("Boot ID:"))) return bootKey(line.mid(8));
    }
    return {};
}

QString bootKey(const QString &id)
{
    QString k = id.trimmed().toLower();
    k.remove(u'-');
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{32}$"));
    return hex.match(k).hasMatch() ? k : QString();
}

Start thisStart()
{
    Start s;
    QFile boot(QStringLiteral("/proc/sys/kernel/random/boot_id"));
    if (boot.open(QIODevice::ReadOnly)) s.boot = bootKey(QString::fromLatin1(boot.read(64)));
    s.zirah = osRelease("VERSION_ID");
    s.recorded = osRelease("IMAGE_VERSION");   // as src/doctor/core/starts.cpp does
    if (s.recorded.isEmpty()) s.recorded = s.zirah;
    const QString state = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    if (state.startsWith(u'/')) s.startsFile = state + QStringLiteral("/zirah/doctor/starts.json");   // Doctor's (src/doctor/core/starts.h)
    QFile stat(QStringLiteral("/proc/stat"));
    if (stat.open(QIODevice::ReadOnly))
        for (const QByteArray &line : stat.readAll().split('\n'))
            if (line.startsWith("btime ")) s.began = QDateTime::fromSecsSinceEpoch(line.mid(6).trimmed().toLongLong());
    return s;
}

QString zirahIn(const QString &boot, const QString &startsFile)
{
    const QString key = bootKey(boot);
    if (key.isEmpty() || startsFile.isEmpty()) return {};
    QFile f(startsFile);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) return {};
    static const QRegularExpression version(QStringLiteral("^[0-9A-Za-z][0-9A-Za-z.+~:_-]{0,63}$"));   // as the receiver takes them
    // Doctor writes {"starts": [...]} (src/doctor/core/starts.cpp); a bare list is read too
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    const QJsonArray starts = doc.isObject() ? doc.object().value(QLatin1String("starts")).toArray() : doc.array();
    for (const QJsonValue &v : starts) {
        const QJsonObject o = v.toObject();
        if (bootKey(o.value(QLatin1String("boot")).toString()) != key) continue;
        const QString ver = o.value(QLatin1String("version")).toString();
        return version.match(ver).hasMatch() ? ver : QString();
    }
    return {};
}

Then versionsAt(const Crash &c, bool own, const Start &now, const std::function<QString()> &appNow)
{
    Then t;
    const QString then = bootKey(c.bootId), today = bootKey(now.boot);
    if (!then.isEmpty() && !today.isEmpty()) t.earlierStart = then != today;
    else t.earlierStart = c.when.isValid() && now.began.isValid() && c.when < now.began;
    if (!t.earlierStart) t.zirah = now.zirah;
    else {
        // Doctor wrote it down its way: the same as this Zirah's is this Zirah
        const QString was = zirahIn(then, now.startsFile);
        t.zirah = !was.isEmpty() && was == now.recorded ? now.zirah : was;
    }
    if (own) t.app = t.zirah;
    else if (!t.zirah.isEmpty() && t.zirah == now.zirah && appNow) t.app = appNow();
    return t;
}

Then versionsAt(const Crash &c, const QString &appId)
{
    // A program Linux stopped for its memory is named, not a path: then the app says whose it is
    const QString exe = c.exe.startsWith(u'/') ? c.exe : QString();
    return versionsAt(c, ownProgram(exe, appId), thisStart(), [&]() { return appVersion(exe, appId); });
}

QString signature(const Draft &d)
{
    QStringList parts{d.appId.isEmpty() ? d.crash.exe.section(u'/', -1) : d.appId};
    if (d.kind == QLatin1String("crash")) {
        parts << signalName(d.crash.signal);
        for (int i = 0; i < d.crash.frames.size() && i < 3; ++i) parts << d.crash.frames.at(i).name;
    } else {
        parts << d.problemKind;
    }
    return parts.join(u'|');
}

// The app's name in the report itself: plain English, as its desktop file
// says it before any translation (the report is read by Zirah's developers,
// and a name in another script turns the report's line around)
static QString reportName(const Draft &d)
{
    if (d.appId == QLatin1String("org.zirah.Desktop")) return QStringLiteral("Zirah’s desktop");
    QFile f(QStringLiteral("/usr/share/applications/%1.desktop").arg(d.appId));
    if (!d.appId.isEmpty() && !d.appId.contains(u'/') && f.open(QIODevice::ReadOnly)) {
        bool entry = false;
        for (const QByteArray &raw : f.readAll().split('\n')) {
            const QByteArray line = raw.trimmed();
            if (line.startsWith('[')) { entry = line == "[Desktop Entry]"; continue; }
            if (entry && line.startsWith("Name=")) return QString::fromUtf8(line.mid(5)).left(80);
        }
    }
    return d.appName.isEmpty() ? d.crash.exe.section(u'/', -1) : d.appName;
}

QString receiverAppId(const QString &id)
{
    QString out;
    for (const QChar c : id.left(200)) out += (c.isLetterOrNumber() && c.unicode() < 128) || c == u'.' || c == u'_' || c == u'+' || c == u'-' ? c : u'-';
    while (!out.isEmpty() && !(out.at(0).isLetterOrNumber() && out.at(0).unicode() < 128)) out.remove(0, 1);
    return out.isEmpty() ? QStringLiteral("unknown") : out;
}

QString text(const Draft &d, const Scrubber &scrubber, QMap<QString, int> *counts)
{
    const bool crash = d.kind == QLatin1String("crash");
    const bool oom = crash && d.about == QLatin1String("oom");
    const bool picked = !crash && d.about == QLatin1String("log");
    const QString name = reportName(d);
    const QLocale en(QLocale::English);
    QString t = QStringLiteral("Zirah problem report · format 1\n");
    QString app = name;
    if (!d.appVersion.isEmpty()) app += u' ' + d.appVersion;
    if (!d.appId.isEmpty()) app += QStringLiteral(" · ") + d.appId;
    t += row(QStringLiteral("App"), app);
    if (picked && !d.picked.unit.isEmpty()) t += row(QStringLiteral("Unit"), d.picked.unit);
    if (crash) {
        QString stopped = en.toString(d.crash.when, QStringLiteral("d MMM HH:mm"));
        if (d.crash.signal) stopped += QStringLiteral(" · ") + signalName(d.crash.signal);
        const QString words = oom ? QStringLiteral("stopped by Linux for using all the memory") : signalWords(d.crash.signal);
        if (!words.isEmpty()) stopped += QStringLiteral(", ") + words;
        if (d.then.earlierStart) stopped += QStringLiteral(" · in an earlier start");
        t += row(QStringLiteral("Stopped"), stopped);
    } else {
        static const QMap<QString, QString> kinds{{"doesnt-work", "Doesn’t work"}, {"looks-wrong", "Looks wrong"}, {"too-slow", "Too slow"},
                                                  {"closed-or-froze", "Closed or froze"}, {"idea", "An idea"}};
        t += row(QStringLiteral("Problem"), kinds.value(d.problemKind, d.problemKind) + (picked ? QStringLiteral(" · a line of the log") : QString()));
    }
    if (d.withFacts) {
        // Zirah's version when it stopped, if that was before an update (or isn't known)
        Facts f = d.facts;
        if (crash && d.then.earlierStart && d.then.zirah != f.zirah)
            f.zirah = d.then.zirah.isEmpty() ? QStringLiteral("%1 now, not known then").arg(f.zirah)
                                             : QStringLiteral("%1 then, %2 now").arg(d.then.zirah, f.zirah);
        t += row(QStringLiteral("Zirah"), f.line());
    }
    if (d.sentBy == QLatin1String("itself"))
        t += row(QStringLiteral("Sent by"), QStringLiteral("itself · agreed %1 to the words of version %2")
                                                .arg(d.consent.since.toString(QStringLiteral("yyyy-MM-dd HH:mm"))).arg(d.consent.words));
    // The person's own words (never in one that goes by itself)
    if (d.sentBy == QLatin1String("person")) {
        if ((crash || picked) && !d.words.trimmed().isEmpty()) t += row(QStringLiteral("Words"), d.words.trimmed().simplified());
        if (!crash && !picked) {
            if (!d.happened.trimmed().isEmpty()) t += QStringLiteral("\nWhat happened\n") + indented(d.happened);
            if (!d.expected.trimmed().isEmpty()) t += QStringLiteral("\nWhat they expected\n") + indented(d.expected);
        }
    }
    if (oom && d.withFrames) {
        // No stack for this kind of stop: how much it held when Linux stopped it
        t += QStringLiteral("\nHow much memory it used\n");
        if (d.crash.heldKb > 0 && d.crash.ramKb > 0)
            t += QStringLiteral("it held %1 of this computer’s %2\n").arg(sizeOf(d.crash.heldKb), sizeOf(d.crash.ramKb));
        if (!d.crash.memory.isEmpty()) t += d.crash.memory + u'\n';
    } else if (crash && d.withFrames) {
        t += QStringLiteral("\nWhere it failed\n");
        if (d.crash.frames.isEmpty()) t += QStringLiteral("  (no stack was written down)\n");
        int width = 0;
        for (int i = 0; i < d.crash.frames.size(); ++i) width = qMax(width, int(d.crash.frames.at(i).name.size()));
        width = qMin(width + 4, 64);
        for (int i = 0; i < d.crash.frames.size(); ++i) {
            const Frame &f = d.crash.frames.at(i);
            t += (QStringLiteral("#%1").arg(i)).leftJustified(4, u' ') + f.name.leftJustified(width, u' ') + f.module + u'\n';
        }
    }
    // A line of the log: it, and (a part that can be switched off) the same process's lines around it
    if (picked) {
        t += QStringLiteral("\nThe line · %1 · %2\n").arg(en.toString(d.picked.when, QStringLiteral("d MMM HH:mm:ss")), d.picked.level) + d.picked.line + u'\n';
        if (d.withLog && d.sentBy == QLatin1String("person") && (!d.picked.before.isEmpty() || !d.picked.after.isEmpty())) {
            t += QStringLiteral("\nWhat %1 wrote around it · %2 before, %3 after\n").arg(name).arg(d.picked.before.size()).arg(d.picked.after.size());
            for (const QString &l : d.picked.before) t += l + u'\n';
            t += QStringLiteral("·· the line ··\n");
            for (const QString &l : d.picked.after) t += l + u'\n';
        }
    }
    // What the app wrote (never in one that goes by itself)
    const QStringList log = crash ? d.crash.log : d.log;
    if (d.withLog && d.sentBy == QLatin1String("person") && !log.isEmpty()) {
        t += crash ? (log.size() == 1 ? QStringLiteral("\nWhat %1 wrote just before · the last line\n").arg(name)
                                      : QStringLiteral("\nWhat %1 wrote just before · the last %2 lines\n").arg(name).arg(log.size()))
                   : QStringLiteral("\nWhat %1 wrote in the last %2 minutes\n").arg(name).arg(d.logMinutes);
        t += log.join(u'\n') + u'\n';
    }
    QString out = scrubber.clean(t, counts);
    for (const QString &part : d.takenOut) {
        int n = 0;
        out = takeOut(out, part, &n);
        if (counts && n) (*counts)[QStringLiteral("taken")] += n;
    }
    if (out.size() > kMaxText) out = out.left(kMaxText - 40) + QStringLiteral("\n(the rest was cut: too long)\n");
    return out;
}

QJsonObject body(const Draft &d, const QString &text, const Scrubber &scrubber)
{
    const QString id = receiverAppId(d.appId.isEmpty() ? d.crash.exe.section(u'/', -1) : d.appId);
    QString name = reportName(d).simplified().left(100);
    if (name.isEmpty()) name = id.left(100);
    QJsonObject app{{"id", id}, {"name", name}, {"version", d.appVersion}};
    // Zirah's version when it happened: for a crash, then (today's when that isn't known)
    const QString zirah = d.kind == QLatin1String("crash") && !d.then.zirah.isEmpty() ? d.then.zirah : d.facts.zirah;
    QJsonObject b{{"format", 1}, {"kind", d.kind}, {"sentBy", d.sentBy}, {"app", app},
                  {"zirah", zirah}, {"arch", d.facts.arch}, {"text", text}};
    if (d.sentBy == QLatin1String("itself"))
        b["consent"] = QJsonObject{{"since", d.consent.since.toString(Qt::ISODate)}, {"words", d.consent.words}};
    if (d.kind == QLatin1String("crash")) {
        if (d.crash.signal) b["signal"] = signalName(d.crash.signal);
        if (d.withFrames && !d.crash.frames.isEmpty()) {
            QJsonArray frames;
            for (const Frame &f : d.crash.frames) frames.append(scrubber.clean(f.name).left(200));
            b["frames"] = frames;
        }
    } else {
        b["problemKind"] = d.problemKind;
    }
    return b;
}
}
