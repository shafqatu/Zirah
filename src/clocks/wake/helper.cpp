// zirah-wake-helper: the one root part of Zirah Clocks (designed 6 Dec
// 2026, board "How an alarm wakes a sleeping computer"). systemd lets only
// system timers wake the computer (WakeSystem=), so this keeps one Zirah
// timer, zirah-wake.timer, a minute before the earliest alarm or timer of
// anyone on this computer. Zirah Jobs lists it as "Wake for alarms" (see
// it and its log, not change it). Alarms aren't jobs: they run nothing.
//
//   zirah-wake-helper            started by zirah-wake.socket (/run/zirah-wake.socket,
//                                 one JSON object per line); leaves after 30 s of quiet
//   zirah-wake-helper --apply    write the timer again from what's kept (at boot)
//   zirah-wake-helper --woke     zirah-wake.service, when the timer went off: a line in its log
//
// Requests, each answered with one line:
//   {"op":"set","alarms":[{"at":s,"wake":b,"ring":s,"sound":id,"timer"?:b}]}
//        from a person logged in here (an active or online session): their next 48 hours,
//        times only (no names). Kept in /var/lib/zirah/wake/<uid>.json.
//        → {"ok":true,"wakeAt":s|0,"canWake":b,"sleepKind":"s2idle"|"deep"|""}
//   {"op":"rang"}  from a person: which of their alarms rang at the login screen (and forgets them)
//   {"op":"test"}  from a person at the computer: "Test waking": sleep now, wake after 60 s, report
//        ("seconds": 20–60 instead: Zirah Doctor's "Will Zirah work on this computer?" sleeps 20 s)
//        → {"ok":true,"test":{"slept":s,"woke":s,"onTime":b,"by":"rtc…","sleepKind":…}} (after it wakes)
//   {"op":"due"}   from the login screen (_greetd): alarms ringing now for people who
//        aren't logged in; the time and the sound only → {"due":[{"key","at","ring","sound"}]}
//   {"op":"stop","key":k} / {"op":"snooze","key":k,"minutes":n}  from the login screen
//
// It takes nothing else: no names, no commands, no paths. A person's list is
// at most 64 times within the next eight days.
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QStringList>
#include <QTimeZone>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <poll.h>
#include <pwd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace
{
QString keepDir() { return qEnvironmentVariable("ZIRAH_WAKE_DIR", QStringLiteral("/var/lib/zirah/wake")); }
QString dropIn() { return qEnvironmentVariable("ZIRAH_WAKE_DROPIN", QStringLiteral("/run/systemd/system/zirah-wake.timer.d/50-when.conf")); }
bool dry() { return !qEnvironmentVariableIsEmpty("ZIRAH_WAKE_DRY"); }   // tests: no systemctl, no suspend
const QStringList kSounds{"harbour-bell", "steel-chime", "beacon", "soft-rise", "classic-bell"};

qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

void say(const QString &s) { std::fprintf(stderr, "%s\n", qPrintable(s)); }

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(256 * 1024)).object();
}

bool writeJson(const QString &path, const QJsonObject &o)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    return f.commit();
}

// logind's view of a person: "active", "online", "lingering", "closing", or "" (no sessions)
QString userState(uid_t uid)
{
    QFile f(QStringLiteral("/run/systemd/users/%1").arg(uid));
    if (!f.open(QIODevice::ReadOnly)) return {};
    for (const QByteArray &line : f.readAll().split('\n'))
        if (line.startsWith("STATE=")) return QString::fromLatin1(line.mid(6)).trimmed();
    return {};
}
bool loggedIn(uid_t uid) { const QString s = userState(uid); return s == QLatin1String("active") || s == QLatin1String("online"); }

uid_t greeterUid()
{
    const passwd *pw = getpwnam("_greetd");
    return pw ? pw->pw_uid : uid_t(-1);
}

QString sleepKind()
{
    QFile f(QStringLiteral("/sys/power/mem_sleep"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QString s = QString::fromLatin1(f.readAll());
    const int a = s.indexOf('['), b = s.indexOf(']');
    return a >= 0 && b > a ? s.mid(a + 1, b - a - 1) : QString();
}
bool canWake() { return QFileInfo::exists(QStringLiteral("/sys/class/rtc/rtc0/wakealarm")); }

// ---- what's kept ------------------------------------------------------------

struct Kept { uid_t uid; QJsonObject o; };

QList<Kept> allKept()
{
    QList<Kept> out;
    const QDir d(keepDir());
    for (const QString &name : d.entryList({QStringLiteral("*.json")}, QDir::Files)) {
        bool ok = false;
        const uid_t uid = uid_t(QFileInfo(name).completeBaseName().toUInt(&ok));
        if (!ok) continue;
        out << Kept{uid, readJson(d.filePath(name))};
    }
    return out;
}
QString keptPath(uid_t uid) { return keepDir() + QStringLiteral("/%1.json").arg(uid); }

// The timer: a minute before the earliest wake that is still ahead
qint64 apply()
{
    const qint64 t = now();
    qint64 wakeAt = 0;
    for (const Kept &k : allKept())
        for (const QJsonValue &v : k.o.value("alarms").toArray()) {
            const QJsonObject a = v.toObject();
            if (!a.value("wake").toBool() || a.value("stopped").toBool()) continue;
            const qint64 w = qint64(a.value("at").toDouble()) - 60;
            if (w > t + 1 && (wakeAt == 0 || w < wakeAt)) wakeAt = w;
        }
    // "Test waking": its own point, kept in memory by the test itself
    const QJsonObject test = readJson(keepDir() + QStringLiteral("/test-now"));
    if (const qint64 w = qint64(test.value("wakeAt").toDouble()); w > t + 1 && (wakeAt == 0 || w < wakeAt)) wakeAt = w;

    QString text;
    if (wakeAt > 0)
        text = QStringLiteral("# Written by zirah-wake-helper (Zirah Clocks): a minute before the next alarm\n[Timer]\nOnCalendar=\nOnCalendar=%1 UTC\n")
                   .arg(QDateTime::fromSecsSinceEpoch(wakeAt, QTimeZone::UTC).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    QFile old(dropIn());
    const QString was = old.open(QIODevice::ReadOnly) ? QString::fromUtf8(old.readAll()) : QString();
    old.close();
    if (was == text) return wakeAt;
    if (text.isEmpty()) QFile::remove(dropIn());
    else {
        QDir().mkpath(QFileInfo(dropIn()).absolutePath());
        QSaveFile f(dropIn());
        if (f.open(QIODevice::WriteOnly)) { f.write(text.toUtf8()); f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther); f.commit(); }
    }
    if (!dry()) {
        QProcess::execute(QStringLiteral("systemctl"), {QStringLiteral("daemon-reload")});
        QProcess::execute(QStringLiteral("systemctl"), {QStringLiteral("restart"), QStringLiteral("zirah-wake.timer")});
    }
    return wakeAt;
}

// A person's next 48 hours, cleaned: times within eight days, at most 64
QJsonArray cleanList(const QJsonArray &in, const QJsonArray &old)
{
    const qint64 t = now();
    QJsonArray out;
    for (const QJsonValue &v : in) {
        const QJsonObject a = v.toObject();
        const qint64 at = qint64(a.value("at").toDouble());
        if (at < t - 3600 || at > t + 8LL * 86400) continue;
        QJsonObject c{{"at", double(at)}, {"wake", a.value("wake").toBool(true)}, {"ring", std::clamp(a.value("ring").toInt(600), 30, 1800)},
                      {"sound", kSounds.contains(a.value("sound").toString()) ? a.value("sound").toString() : QStringLiteral("harbour-bell")},
                      {"timer", a.value("timer").toBool()}};
        // What the login screen already did with it stays known
        for (const QJsonValue &o : old)
            if (qint64(o.toObject().value("at").toDouble()) == at) {
                if (o.toObject().value("stopped").toBool()) c.insert("stopped", true);
                if (o.toObject().value("shown").toBool()) c.insert("shown", true);
            }
        out << c;
        if (out.size() >= 64) break;
    }
    return out;
}

// ---- "Test waking" ----------------------------------------------------------

double clockOf(clockid_t id)
{
    timespec ts{};
    clock_gettime(id, &ts);
    return double(ts.tv_sec) + double(ts.tv_nsec) / 1e9;
}

QString wakeReason()
{
    // The interrupt that woke it (kernels with CONFIG_PM_SLEEP_DEBUG), by its name in /proc/interrupts
    QFile f(QStringLiteral("/sys/power/pm_wakeup_irq"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QString irq = QString::fromLatin1(f.readAll()).trimmed();
    QFile p(QStringLiteral("/proc/interrupts"));
    if (irq.isEmpty() || !p.open(QIODevice::ReadOnly)) return irq;
    for (const QByteArray &line : p.readAll().split('\n')) {
        const QString l = QString::fromLatin1(line).trimmed();
        if (l.startsWith(irq + QLatin1Char(':'))) return l.section(QLatin1Char(' '), -1).trimmed();
    }
    return irq;
}

QJsonObject testWaking(int seconds)
{
    const qint64 start = now();
    writeJson(keepDir() + QStringLiteral("/test-now"), {{"wakeAt", double(start + seconds)}});
    apply();
    const double boot0 = clockOf(CLOCK_BOOTTIME), mono0 = clockOf(CLOCK_MONOTONIC);
    QJsonObject r{{"started", double(start)}, {"seconds", seconds}, {"sleepKind", sleepKind()}};
    if (dry()) r.insert("dry", true);
    else if (QProcess::execute(QStringLiteral("systemctl"), {QStringLiteral("suspend")}) != 0) {
        // Not allowed or not possible to sleep here: say so at once
        QFile::remove(keepDir() + QStringLiteral("/test-now"));
        apply();
        r.insert("slept", 0); r.insert("didSleep", false); r.insert("onTime", false); r.insert("woke", double(now()));
        writeJson(keepDir() + QStringLiteral("/last-test.json"), r);
        say(QStringLiteral("Test waking: the computer couldn't go to sleep"));
        return r;
    }
    // Wait until it has slept and woken (CLOCK_BOOTTIME runs on in sleep,
    // CLOCK_MONOTONIC doesn't), five minutes at most
    double slept = 0;
    for (int i = 0; i < 300; ++i) {
        ::sleep(1);
        slept = (clockOf(CLOCK_BOOTTIME) - boot0) - (clockOf(CLOCK_MONOTONIC) - mono0);
        if (slept > 5) { ::sleep(2); break; }
        // Not asleep half a minute after asking: the kernel refused (a clock that can't
        // hold a wake alarm, a device that won't suspend); the journal says which
        if (i >= 30) break;
    }
    QFile::remove(keepDir() + QStringLiteral("/test-now"));
    apply();
    const qint64 woke = now();
    r.insert("slept", qRound(slept));
    r.insert("woke", double(woke));
    r.insert("didSleep", slept > 5);
    // On time: awake within 25 seconds of the time asked (sleeping takes a few seconds too)
    r.insert("onTime", slept > 5 && woke - start >= seconds - 10 && woke - start <= seconds + 25);
    r.insert("by", wakeReason());
    writeJson(keepDir() + QStringLiteral("/last-test.json"), r);
    say(slept > 5 ? QStringLiteral("Test waking: slept %1 s, woke at %2%3").arg(qRound(slept)).arg(QDateTime::fromSecsSinceEpoch(woke).toString(QStringLiteral("HH:mm:ss")),
                                                                                                    r.value("onTime").toBool() ? QStringLiteral(", on time") : QStringLiteral(", late"))
                  : QStringLiteral("Test waking: the computer didn't go to sleep"));
    return r;
}

// ---- one request ------------------------------------------------------------

QJsonObject handle(const QJsonObject &req, uid_t uid)
{
    const QString op = req.value("op").toString();
    const bool greeter = uid == greeterUid();
    // People: ordinary accounts (tests may lower the floor, only in dry runs)
    const uid_t floor = dry() && qEnvironmentVariableIsSet("ZIRAH_WAKE_MIN_UID") ? uid_t(qEnvironmentVariableIntValue("ZIRAH_WAKE_MIN_UID")) : uid_t(1000);
    const bool person = uid >= floor && uid != uid_t(65534) && !greeter;
    if (person && op == QLatin1String("set")) {
        if (!loggedIn(uid)) return {{"error", "Only people logged in here can set wake times."}};
        const QJsonObject old = readJson(keptPath(uid));
        const QJsonArray list = cleanList(req.value("alarms").toArray(), old.value("alarms").toArray());
        if (list.isEmpty()) QFile::remove(keptPath(uid));
        else writeJson(keptPath(uid), {{"alarms", list}, {"set", double(now())}, {"rang", old.value("rang")}});
        const qint64 w = apply();
        return {{"ok", true}, {"wakeAt", double(w)}, {"canWake", canWake()}, {"sleepKind", sleepKind()},
                {"test", readJson(keepDir() + QStringLiteral("/last-test.json"))}};
    }
    if (person && op == QLatin1String("rang")) {
        QJsonObject o = readJson(keptPath(uid));
        const QJsonArray rang = o.value("rang").toArray();
        if (!rang.isEmpty()) { o.remove("rang"); writeJson(keptPath(uid), o); }
        return {{"rang", rang}};
    }
    if (person && op == QLatin1String("test")) {
        if (userState(uid) != QLatin1String("active")) return {{"error", "Only the person at the computer can test waking."}};
        const QJsonObject last = readJson(keepDir() + QStringLiteral("/last-test.json"));
        if (now() - qint64(last.value("woke").toDouble()) < 120) return {{"error", "It was tested a moment ago."}};
        return {{"ok", true}, {"test", testWaking(std::clamp(req.value("seconds").toInt(60), 20, 60))}};
    }
    if (greeter && op == QLatin1String("due")) {
        const qint64 t = now();
        QJsonArray due;
        for (Kept &k : allKept()) {
            if (loggedIn(k.uid)) continue;   // their own session rings it
            QJsonArray list = k.o.value("alarms").toArray();
            bool changed = false;
            for (int i = 0; i < list.size(); ++i) {
                QJsonObject a = list[i].toObject();
                const qint64 at = qint64(a.value("at").toDouble());
                if (a.value("stopped").toBool() || at > t || t >= at + a.value("ring").toInt(600)) continue;
                due << QJsonObject{{"key", QStringLiteral("%1:%2").arg(k.uid).arg(at)}, {"at", double(at)}, {"ring", a.value("ring")}, {"sound", a.value("sound")},
                                   {"timer", a.value("timer")}};
                if (!a.value("shown").toBool()) {
                    a.insert("shown", true);
                    list[i] = a;
                    QJsonArray rang = k.o.value("rang").toArray();
                    rang << double(at);
                    k.o.insert("rang", rang);
                    changed = true;
                }
            }
            if (changed) { k.o.insert("alarms", list); writeJson(keptPath(k.uid), k.o); }
        }
        return {{"due", due}};
    }
    if (greeter && (op == QLatin1String("stop") || op == QLatin1String("snooze"))) {
        const QStringList key = req.value("key").toString().split(QLatin1Char(':'));
        if (key.size() != 2) return {{"error", "No such alarm."}};
        const uid_t who = uid_t(key[0].toUInt());
        const qint64 at = key[1].toLongLong();
        QJsonObject o = readJson(keptPath(who));
        QJsonArray list = o.value("alarms").toArray();
        bool found = false;
        for (int i = 0; i < list.size(); ++i) {
            QJsonObject a = list[i].toObject();
            if (qint64(a.value("at").toDouble()) != at) continue;
            found = true;
            a.insert("stopped", true);
            list[i] = a;
            if (op == QLatin1String("snooze")) {
                const int m = std::clamp(req.value("minutes").toInt(9), 1, 30);
                list << QJsonObject{{"at", double(now() + m * 60)}, {"wake", true}, {"ring", a.value("ring")}, {"sound", a.value("sound")}};
            }
            break;
        }
        if (!found) return {{"error", "No such alarm."}};
        o.insert("alarms", list);
        writeJson(keptPath(who), o);
        apply();
        return {{"ok", true}};
    }
    return {{"error", "Not allowed."}};
}

bool readLine(int fd, QByteArray &line, int ms)
{
    while (!line.contains('\n')) {
        if (line.size() > 64 * 1024) return false;
        pollfd p{fd, POLLIN, 0};
        if (::poll(&p, 1, ms) <= 0) return false;
        char buf[4096];
        const ssize_t n = ::read(fd, buf, sizeof buf);
        if (n <= 0) return false;
        line.append(buf, n);
    }
    line.truncate(line.indexOf('\n'));
    return true;
}

void serve(int listenFd)
{
    for (;;) {
        pollfd p{listenFd, POLLIN, 0};
        const int r = ::poll(&p, 1, 30 * 1000);
        if (r == 0) return;   // quiet for 30 s: systemd starts it again on the next request
        if (r < 0) { if (errno == EINTR) continue; return; }
        const int c = ::accept4(listenFd, nullptr, nullptr, SOCK_CLOEXEC);
        if (c < 0) continue;
        ucred cred{};
        socklen_t len = sizeof cred;
        QByteArray line;
        if (::getsockopt(c, SOL_SOCKET, SO_PEERCRED, &cred, &len) == 0 && readLine(c, line, 3000)) {
            const QJsonObject req = QJsonDocument::fromJson(line).object();
            const QByteArray out = QJsonDocument(handle(req, cred.uid)).toJson(QJsonDocument::Compact) + '\n';
            ssize_t off = 0;
            while (off < out.size()) { const ssize_t n = ::write(c, out.constData() + off, size_t(out.size() - off)); if (n <= 0) break; off += n; }
        }
        ::close(c);
    }
}
}   // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    QDir().mkpath(keepDir());
    if (args.contains(QStringLiteral("--apply"))) {
        // Times that have passed go (a day later, so "rang at the login screen" is still told)
        for (const Kept &k : allKept()) {
            QJsonArray keep;
            for (const QJsonValue &v : k.o.value("alarms").toArray())
                if (qint64(v.toObject().value("at").toDouble()) > now() - 86400) keep << v;
            if (keep.isEmpty() && k.o.value("rang").toArray().isEmpty()) QFile::remove(keptPath(k.uid));
            else { QJsonObject o = k.o; o.insert("alarms", keep); writeJson(keptPath(k.uid), o); }
        }
        const qint64 w = apply();
        say(w > 0 ? QStringLiteral("The computer wakes at %1 for an alarm").arg(QDateTime::fromSecsSinceEpoch(w).toString(QStringLiteral("ddd d MMM HH:mm")))
                  : QStringLiteral("No alarm needs the computer awake"));
        return 0;
    }
    if (args.contains(QStringLiteral("--woke"))) {
        const qint64 t = now();
        bool forAlarm = false;
        for (const Kept &k : allKept())
            for (const QJsonValue &v : k.o.value("alarms").toArray()) {
                const qint64 at = qint64(v.toObject().value("at").toDouble());
                if (v.toObject().value("wake").toBool() && at >= t - 30 && at <= t + 150) forAlarm = true;
            }
        say(forAlarm ? QStringLiteral("Woke the computer a minute before an alarm") : QStringLiteral("Checked the alarm times again (the clock or time zone changed)"));
        const qint64 w = apply();
        if (w > 0) say(QStringLiteral("Next wake: %1").arg(QDateTime::fromSecsSinceEpoch(w).toString(QStringLiteral("ddd d MMM HH:mm"))));
        return 0;
    }
    // Started by zirah-wake.socket: the socket is fd 3 (LISTEN_FDS=1)
    if (qEnvironmentVariableIntValue("LISTEN_FDS") >= 1) { serve(3); return 0; }
    // For tests: ZIRAH_WAKE_SOCKET=path zirah-wake-helper --listen
    if (args.contains(QStringLiteral("--listen"))) {
        const QByteArray path = qgetenv("ZIRAH_WAKE_SOCKET");
        const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        if (path.isEmpty() || size_t(path.size()) >= sizeof addr.sun_path) return 2;
        std::memcpy(addr.sun_path, path.constData(), size_t(path.size()));
        ::unlink(path.constData());
        if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0 || ::listen(fd, 8) != 0) return 2;
        ::chmod(path.constData(), 0666);
        serve(fd);
        return 0;
    }
    std::fprintf(stderr, "zirah-wake-helper: started by zirah-wake.socket, or with --apply or --woke\n");
    return 2;
}
