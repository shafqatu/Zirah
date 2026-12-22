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
#include <QSysInfo>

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

// journalctl's JSON lines → "14:31:40  message"
QStringList logLines(const QString &json, int maxLines)
{
    QStringList out;
    for (const QString &line : json.split(u'\n', Qt::SkipEmptyParts)) {
        const QJsonObject o = QJsonDocument::fromJson(line.toUtf8()).object();
        const QJsonValue msg = o.value(QLatin1String("MESSAGE"));
        if (!msg.isString()) continue;        // not text (journald keeps bytes as numbers)
        // The app's own words only: the kernel's and the audit's lines about it
        // (ANOM_ABEND, with its user and session numbers) aren't what it wrote
        const QString transport = o.value(QLatin1String("_TRANSPORT")).toString();
        if (transport == QLatin1String("kernel") || transport == QLatin1String("audit")) continue;
        const qint64 us = o.value(QLatin1String("__REALTIME_TIMESTAMP")).toString().toLongLong();
        const QString time = QDateTime::fromMSecsSinceEpoch(us / 1000).toString(QStringLiteral("HH:mm:ss"));
        QString m = msg.toString().simplified();
        if (m.size() > 300) m = m.left(299) + u'…';
        out << time + QStringLiteral("  ") + m;
    }
    while (out.size() > maxLines) out.removeFirst();
    return out;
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

QString text(const Draft &d, const Scrubber &scrubber, QMap<QString, int> *counts)
{
    const bool crash = d.kind == QLatin1String("crash");
    const QString name = reportName(d);
    const QLocale en(QLocale::English);
    QString t = QStringLiteral("Zirah problem report · format 1\n");
    QString app = name;
    if (!d.appVersion.isEmpty()) app += u' ' + d.appVersion;
    if (!d.appId.isEmpty()) app += QStringLiteral(" · ") + d.appId;
    t += row(QStringLiteral("App"), app);
    if (crash) {
        QString stopped = en.toString(d.crash.when, QStringLiteral("d MMM HH:mm"));
        if (d.crash.signal) stopped += QStringLiteral(" · ") + signalName(d.crash.signal);
        if (!signalWords(d.crash.signal).isEmpty()) stopped += QStringLiteral(", ") + signalWords(d.crash.signal);
        t += row(QStringLiteral("Stopped"), stopped);
    } else {
        static const QMap<QString, QString> kinds{{"doesnt-work", "Doesn’t work"}, {"looks-wrong", "Looks wrong"}, {"too-slow", "Too slow"},
                                                  {"closed-or-froze", "Closed or froze"}, {"idea", "An idea"}};
        t += row(QStringLiteral("Problem"), kinds.value(d.problemKind, d.problemKind));
    }
    if (d.withFacts) t += row(QStringLiteral("Zirah"), d.facts.line());
    if (d.sentBy == QLatin1String("itself"))
        t += row(QStringLiteral("Sent by"), QStringLiteral("itself · agreed %1 to the words of version %2")
                                                .arg(d.consent.since.toString(QStringLiteral("yyyy-MM-dd HH:mm"))).arg(d.consent.words));
    // The person's own words (never in one that goes by itself)
    if (d.sentBy == QLatin1String("person")) {
        if (crash && !d.words.trimmed().isEmpty()) t += row(QStringLiteral("Words"), d.words.trimmed().simplified());
        if (!crash) {
            if (!d.happened.trimmed().isEmpty()) t += QStringLiteral("\nWhat happened\n") + indented(d.happened);
            if (!d.expected.trimmed().isEmpty()) t += QStringLiteral("\nWhat they expected\n") + indented(d.expected);
        }
    }
    if (crash && d.withFrames) {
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
    QJsonObject app{{"id", d.appId.isEmpty() ? d.crash.exe.section(u'/', -1) : d.appId},
                    {"name", reportName(d)},
                    {"version", d.appVersion}};
    QJsonObject b{{"format", 1}, {"kind", d.kind}, {"sentBy", d.sentBy}, {"app", app},
                  {"zirah", d.facts.zirah}, {"arch", d.facts.arch}, {"text", text}};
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
