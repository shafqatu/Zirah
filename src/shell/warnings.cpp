#include "warnings.h"
#include "diary.h"
#include "../common/travelsweep.h"
#include "../problems/core/store.h"

#include "notifications.h"
#include "onbattery.h"
#include "shell.h"
#include "language.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QProcess>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>
#include <QtConcurrent>

#include <algorithm>
#include <fts.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/xattr.h>
#include <unistd.h>

static Warnings *s_instance = nullptr;

namespace {
constexpr int kCritical = 90;            // takes the place of any other card
constexpr int kNews = 10;                // an answer gives way to any warning
constexpr int kAnswer = 12;              // seconds an answer ("Paint is open again.") stays
constexpr double kDiskLow = 5e9;         // bytes free
const char *const kCores = "/var/lib/systemd/coredump";

qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }

QString readText(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
}

QString sys(const QString &path)
{
    static const QString root = qEnvironmentVariable("ZIRAH_POWER_TEST_ROOT");
    return root + path;
}

QVariantMap button(const QString &key, const QString &label) { return {{"key", key}, {"label", label}}; }
QVariantMap part(double share, const QString &tone) { return {{"part", share}, {"tone", tone}}; }

// "97 GB", "4.7 GB", "640 MB": decimal, as everywhere in Zirah
QString sizeWords(double bytes)
{
    const QLocale loc;
    if (bytes >= 9.95e9) return Warnings::tr("%1 GB").arg(loc.toString(qRound64(bytes / 1e9)));
    if (bytes >= 1e9) {
        const double tenths = qRound(bytes / 1e8) / 10.0;
        return Warnings::tr("%1 GB").arg(loc.toString(tenths, 'f', tenths == int(tenths) ? 0 : 1));
    }
    return Warnings::tr("%1 MB").arg(loc.toString(qRound64(bytes / 1e6)));
}

// A process's start, so that a number used again by another is never mistaken for it
QString startOf(qint64 pid)
{
    const QString stat = readText(QStringLiteral("/proc/%1/stat").arg(pid));
    return stat.section(u')', -1).simplified().section(u' ', 19, 19);
}
bool gone(qint64 pid, const QString &start)
{
    const QString stat = readText(QStringLiteral("/proc/%1/stat").arg(pid));
    return stat.isEmpty() || startOf(pid) != start || stat.section(u')', -1).simplified().startsWith(u'Z');
}
bool mine(qint64 pid)
{
    struct stat st;
    return pid > 1 && pid != getpid() && ::stat(QByteArray("/proc/" + QByteArray::number(pid)).constData(), &st) == 0 && st.st_uid == getuid();
}

// The report systemd-coredump wrote for this program, or "". Its name says whose:
// core.NAME.UID.BOOT.PID.TIME.zst
QString coreOf(qint64 pid)
{
    static const QString boot = readText(QStringLiteral("/proc/sys/kernel/random/boot_id")).remove(u'-');
    const QRegularExpression rx(QStringLiteral("^core\\..*\\.%1\\.%2\\.%3\\.\\d+(\\.[a-z0-9]+)?$").arg(getuid()).arg(boot).arg(pid));
    for (const QString &name : QDir(QString::fromLatin1(kCores)).entryList({QStringLiteral("core.*.%1.*").arg(pid)}, QDir::Files | QDir::Hidden))
        if (rx.match(name).hasMatch()) return QString::fromLatin1(kCores) + '/' + name;
    return {};
}

// What ended it (systemd-coredump keeps that with the file)
int signalOf(const QString &core)
{
    char buf[16] = {};
    return getxattr(QFile::encodeName(core).constData(), "user.coredump.signal", buf, sizeof buf - 1) > 0 ? atoi(buf) : 0;
}

// The documents a program was started with, to open it with them again
QStringList documentsOf(qint64 pid)
{
    QFile f(QStringLiteral("/proc/%1/cmdline").arg(pid));
    if (!f.open(QIODevice::ReadOnly)) return {};
    QStringList out;
    const QList<QByteArray> argv = f.read(1 << 16).split('\0');
    for (int i = 1; i < argv.size() && out.size() < 8; ++i) {
        QString a = QString::fromUtf8(argv.at(i));
        if (a.startsWith(QLatin1String("file://"))) a = QUrl(a).toLocalFile();
        if (!a.startsWith(u'/')) continue;
        const bool yours = a.startsWith(QDir::homePath() + '/') || a.startsWith(QLatin1String("/media/")) || a.startsWith(QLatin1String("/mnt/"));
        const QFileInfo fi(a);
        if (yours && fi.isFile() && !fi.isExecutable()) out << a;
    }
    return out;
}

// ---- the disk, measured away from everything else ----------------------------

qint64 treeSize(const QString &path)
{
    QByteArray p = QFile::encodeName(path);
    char *roots[] = {p.data(), nullptr};
    FTS *f = fts_open(roots, FTS_PHYSICAL | FTS_XDEV | FTS_NOCHDIR, nullptr);
    if (!f) return 0;
    qint64 total = 0;
    while (const FTSENT *e = fts_read(f)) {
        if (e->fts_info == FTS_DP || e->fts_info == FTS_ERR || e->fts_info == FTS_NS || !e->fts_statp) continue;
        // (a file with several names counts each time it's met: rare in a home)
        total += qint64(e->fts_statp->st_blocks) * 512;
    }
    fts_close(f);
    return total;
}

QString trashRoot() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Trash"; }

// Low priority for this thread: the measuring can wait, what you're doing can't
void stepBack()
{
    setpriority(PRIO_PROCESS, 0, 19);                       // (on Linux: this thread)
    syscall(SYS_ioprio_set, 1, 0, 3 << 13);                 // the disk only when nobody else wants it
}

QVariantMap measure()
{
    stepBack();
    QVariantList folders;
    const QDir home = QDir::home();
    for (const QFileInfo &fi : home.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
        folders << QVariantMap{{"name", fi.fileName()}, {"bytes", treeSize(fi.filePath())}};
    std::sort(folders.begin(), folders.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("bytes").toLongLong() > b.toMap().value("bytes").toLongLong();
    });
    return {{"folders", folders}, {"trash", treeSize(trashRoot() + "/files")}};
}

// Empties the Trash as Files does: never through a link, and a thing's note with it
int emptyIt()
{
    const QDir files(trashRoot() + "/files"), info(trashRoot() + "/info");
    int failed = 0;
    for (const QFileInfo &fi : files.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
        const bool ok = fi.isDir() && !fi.isSymLink() ? QDir(fi.filePath()).removeRecursively() : QFile::remove(fi.filePath());
        if (ok) QFile::remove(info.filePath(fi.fileName() + ".trashinfo"));
        else ++failed;
    }
    return failed;
}

// ---- power modes ---------------------------------------------------------------

// Whether this computer has a power saver at all (as powersettings.cpp reads it)
bool hasPowerSaver()
{
    const QString epp = readText(sys(QStringLiteral("/sys/devices/system/cpu/cpufreq/policy0/energy_performance_available_preferences")));
    const QString profiles = readText(sys(QStringLiteral("/sys/firmware/acpi/platform_profile_choices")));
    return epp.contains(QLatin1String("power")) || profiles.contains(QLatin1String("low-power")) || profiles.contains(QLatin1String("quiet"));
}
// The one in force now (on battery it's another than plugged in, and Power
// saver comes on by itself at 20%), as zirah-power-helper says it
QString powerMode()
{
    for (const QString &file : {QStringLiteral("/run/zirah/power"), QStringLiteral("/var/lib/zirah/power.conf")})
        for (const QString &line : readText(file).split(u'\n'))
            if (line.startsWith(QLatin1String("mode="))) return line.mid(5).trimmed();
    return QStringLiteral("balanced");
}
void setPowerMode(const QString &mode)
{
    static const QStringList known{"power-saver", "balanced", "performance"};
    if (known.contains(mode)) powerHelper({QStringLiteral("mode"), mode});
}
}

// ---- the cards -------------------------------------------------------------------

Warnings::Warnings(QObject *parent) : QObject(parent)
{
    s_instance = this;
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &Warnings::tick);
    if (!qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE")) return;   // pictures: sample() only
    noteOom();
    // The kernel also says so in the people's control group, at once: the
    // battery's reading, which looks too, comes every 30 s on battery
    auto *oom = new QFileSystemWatcher({QStringLiteral("/sys/fs/cgroup/user.slice/memory.events")}, this);
    connect(oom, &QFileSystemWatcher::fileChanged, this, &Warnings::noteOom);
    QTimer::singleShot(0, this, [this] {
        if (ShellController *s = ShellController::instance()) {
            connect(s, &ShellController::windowsChanged, this, &Warnings::remember);
            remember();
        }
        if (NotificationServer *n = NotificationServer::instance())
            connect(n, &NotificationServer::changed, this, [this, n, was = n->quiet()]() mutable {
                if (n->quiet() == was) return;
                was = n->quiet();
                arrange();
            });
    });
    // The disk: a little after login, then once a minute (one statfs call)
    m_diskTimer.setInterval(60 * 1000);
    connect(&m_diskTimer, &QTimer::timeout, this, &Warnings::checkDisk);
    m_diskTimer.start();
    QTimer::singleShot(40 * 1000, this, &Warnings::checkDisk);
}

Warnings *Warnings::instance() { return s_instance; }

Warnings *Warnings::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new Warnings(nullptr);
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

Warnings::Card *Warnings::find(const QString &id)
{
    for (Card &c : m_cards) if (c.id == id) return &c;
    return nullptr;
}

Warnings::Card &Warnings::put(const Card &card)
{
    if (Card *old = find(card.id)) { *old = card; return *old; }
    m_cards << card;
    return m_cards.last();
}

void Warnings::remove(const QString &id)
{
    m_cards.removeIf([&](const Card &c) { return c.id == id; });
    arrange();
}

void Warnings::say(Card &c, const QString &step, const QString &move, const QString &title, const QString &body,
                   const QVariantList &buttons, int limit, bool loop)
{
    c.step = step;
    c.limit = limit;
    c.shownFor = 0;
    c.hidden = false;
    for (const char *k : {"gauge", "legend", "busy"}) c.view.remove(QLatin1String(k));
    c.view["move"] = move;
    c.view["loop"] = loop;
    c.view["title"] = title;
    c.view["body"] = body;
    c.view["buttons"] = buttons;
}

static QVariantMap toQml(const QString &id, const QString &kind, const QString &step, bool urgent, qint64 since, QVariantMap view)
{
    view["id"] = id;
    view["kind"] = kind;
    view["step"] = step;
    view["urgent"] = urgent;
    view["time"] = zirah::language::clock(QDateTime::fromSecsSinceEpoch(since));
    return view;
}

QVariantMap Warnings::current() const
{
    for (const Card &c : m_cards) if (c.id == m_current) return toQml(c.id, c.kind, c.step, c.urgent, c.since, c.view);
    return {};
}

QVariantList Warnings::list() const
{
    QVariantList first, rest;
    for (const Card &c : m_cards) {
        if (c.hidden) continue;
        (c.id == m_current ? first : rest) << toQml(c.id, c.kind, c.step, c.urgent, c.since, c.view);
    }
    return first + rest;
}

int Warnings::unseen() const
{
    return int(std::count_if(m_cards.cbegin(), m_cards.cend(), [this](const Card &c) { return !c.hidden && !c.seen && c.id != m_current; }));
}

void Warnings::markSeen()
{
    for (Card &c : m_cards) c.seen = true;
    emit changed();
}

// Who shows: the one that already does, unless a critical one came up; else the
// most pressing, the oldest first. Held back while it's quiet, except urgent
// ones and the answers to a button just pressed.
void Warnings::arrange()
{
    // How a button turned out ("Paint is open again.") asks nothing any more
    const auto pressing = [](const Card &c) {
        const bool news = c.step == QLatin1String("open") || c.step == QLatin1String("closed") || c.step == QLatin1String("charging") || c.step == QLatin1String("emptied");
        return news ? kNews : c.priority;
    };
    const bool quiet = NotificationServer::instance() && NotificationServer::instance()->quiet();
    const Card *best = nullptr, *now = nullptr;
    for (Card &c : m_cards) {
        if (c.hidden || !c.show) continue;
        if (quiet && !c.urgent && c.step == QLatin1String("main")) {
            // An app that stopped is old news by the time it's over: it waits in the clock's panel
            if (c.kind == QLatin1String("stopped")) c.show = false;
            continue;
        }
        if (c.id == m_current) now = &c;
        if (!best || pressing(c) > pressing(*best)) best = &c;
    }
    if (now && pressing(*now) == kNews && pressing(*best) > kNews) {
        // It has been read, or is no news by the time it could come back
        const QString over = now->id, next = best->id;
        m_cards.removeIf([&](const Card &c) { return c.id == over; });
        best = find(next);
    } else if (now && (pressing(*best) < kCritical || pressing(*now) >= pressing(*best))) {
        best = now;
    }
    m_current = best ? best->id : QString();
    if (m_cards.isEmpty()) m_tick.stop();
    else if (!m_tick.isActive()) m_tick.start();
    emit changed();
}

void Warnings::expire(Card &c)
{
    if (c.kind == QLatin1String("stopped") && c.step == QLatin1String("main")) {
        // Nobody was looking: it stays in the clock's panel, with its buttons
        c.show = false;
        c.seen = false;
        arrange();
        return;
    }
    remove(QString(c.id));
}

void Warnings::tick()
{
    const qint64 t = nowSecs();
    // An app that never opened again: nothing more to say
    for (const Card &c : std::as_const(m_cards))
        if (c.hidden && t - c.data.value("opening").toLongLong() > 40) { remove(QString(c.id)); return; }
    Card *c = find(m_current);
    if (!c) return;
    ++c->shownFor;
    if (c->kind == QLatin1String("battery") && c->step == QLatin1String("countdown")) {
        const int left = c->data.value("left").toInt() - 1;
        c->data["left"] = left;
        if (left <= 0) { press(QString(c->id), QStringLiteral("off")); return; }
        c->view["title"] = left == 1 ? tr("Turning off in 1 second.") : tr("Turning off in %1 seconds.").arg(left);
        emit changed();
        return;
    }
    if (c->kind == QLatin1String("frozen") && c->step == QLatin1String("main")) {
        const QString body = frozenBody(*c);
        if (body != c->view.value("body").toString()) { c->view["body"] = body; emit changed(); }
    }
    if (c->limit > 0 && c->shownFor >= c->limit) expire(*c);
}

void Warnings::dismiss(const QString &id)
{
    Card *c = find(id);
    if (!c) return;
    // The computer turns itself off at 2% whether the card is in the way or not
    if (c->step == QLatin1String("countdown")) return;
    remove(QString(c->id));
}

void Warnings::press(const QString &idRef, const QString &key)
{
    const QString id = idRef;            // (a copy: it may be the card's own)
    ShellController *shell = ShellController::instance();
    Card *c = find(id);
    if (!c || !shell || c->view.value("busy").toBool()) return;
    // (A report's buttons answer where they are: from the clock's panel, at night or after
    // nobody was looking, the card stays there and doesn't come up again)
    if (!key.startsWith(QLatin1String("report-"))) c->show = true;
    c->seen = true;
    if (key == QLatin1String("ok")) { remove(id); return; }

    if (key == QLatin1String("open")) openAgain(*c);
    else if (key == QLatin1String("why")) whyStopped(*c);
    else if (key.startsWith(QLatin1String("report-"))) { reportPressed(*c, key); }
    else if (key == QLatin1String("report")) { shell->launchArgs(QStringLiteral("org.zirah.Console"), {QStringLiteral("--crashes")}); remove(id); return; }
    else if (key == QLatin1String("tasks")) { shell->openTaskManager(); remove(id); return; }
    else if (key == QLatin1String("update")) {
        const bool store = c->data.value("store").toBool();
        if (store) shell->launchArgs(QStringLiteral("org.zirah.Store"), {QStringLiteral("--page"), QStringLiteral("updates")});
        else shell->openSettingsPage(QStringLiteral("updates"));
        remove(id);
        return;
    }
    else if (key == QLatin1String("close")) closeFrozen(*c);
    else if (key == QLatin1String("save")) savePower();
    else if (key == QLatin1String("off")) {
        const bool atOnce = c->step == QLatin1String("countdown");
        m_turningOff = atOnce;
        remove(id);
        // At 2% apps get 20 seconds; before that they may ask about your work as long as it takes
        shell->turnOffNow(atOnce ? 20 : 0);
        return;
    }
    else if (key == QLatin1String("empty")) {
        const QString trash = sizeWords(c->data.value("trash").toDouble());
        say(*c, QStringLiteral("sure"), QStringLiteral("thinking"), tr("Empty the Trash?"), tr("Everything in it, %1, is deleted for good, older versions too.").arg(trash),
            {button("emptyNow", tr("Empty Trash")), button("ok", tr("Keep it"))});
    }
    else if (key == QLatin1String("emptyNow")) { emptyTrash(id); return; }
    else if (key == QLatin1String("usage")) { shell->launchOrFocus(QStringLiteral("org.zirah.DiskUsage")); remove(id); return; }
    else if (key == QLatin1String("diskpass")) { shell->openSettingsPage(QStringLiteral("security/startpassword")); remove(id); return; }
    arrange();
}

// ---- an app that stopped -------------------------------------------------------

// What each open window belongs to, while there's a program to ask
void Warnings::remember()
{
    ShellController *shell = ShellController::instance();
    if (!shell) return;
    QHash<int, Window> now;
    for (const QVariant &v : shell->windows()) {
        const QVariantMap w = v.toMap();
        const int id = w.value("id").toInt();
        Window known = m_windows.value(id);
        if (!known.pid) {
            known.pid = w.value("pid").toLongLong();
            known.files = documentsOf(known.pid);
        }
        known.appId = w.value("appId").toString();
        known.app = w.value("app").toString();
        known.name = w.value("name").toString();
        known.icon = w.value("icon").toString();
        // An app being opened again: there it is
        if (!m_windows.contains(id))
            for (Card &c : m_cards) {
                if (known.app.isEmpty() || c.data.value("app").toString() != known.app) continue;
                if (!c.hidden) {
                    // Opened by hand: "Paint is closed." is over, and nothing offers to open it again
                    if (c.step == QLatin1String("closed")) QTimer::singleShot(0, this, [this, id = c.id] { remove(id); });
                    else if (c.kind == QLatin1String("stopped")) {
                        QVariantList buttons = c.view.value("buttons").toList();
                        buttons.removeIf([](const QVariant &b) { return b.toMap().value("key").toString() == QLatin1String("open"); });
                        c.view["buttons"] = buttons;
                        QTimer::singleShot(0, this, &Warnings::changed);
                    }
                    continue;
                }
                const QStringList files = c.data.value("files").toStringList();
                say(c, QStringLiteral("open"), QStringLiteral("happy"), tr("%1 is open again.").arg(known.name),
                    files.size() == 1 ? tr("With %1 as you last saved it.").arg(QFileInfo(files.first()).fileName())
                    : files.isEmpty() ? tr("Everything you saved is still there.") : tr("With your files as you last saved them."),
                    {button("ok", tr("Good"))}, kAnswer);
                QTimer::singleShot(0, this, &Warnings::arrange);
            }
        now.insert(id, known);
    }
    // (one that just went is kept a moment: its event may still be on its way)
    for (auto it = m_windows.cbegin(); it != m_windows.cend(); ++it)
        if (!now.contains(it.key()) && now.size() < 400) QTimer::singleShot(10000, this, [this, id = it.key()] {
            const QVariantList open = ShellController::instance()->windows();
            if (std::none_of(open.cbegin(), open.cend(), [id](const QVariant &v) { return v.toMap().value("id").toInt() == id; })) m_windows.remove(id);
        });
    for (auto it = now.cbegin(); it != now.cend(); ++it) m_windows.insert(it.key(), it.value());
}

// The kernel's count of programs it ended for lack of memory
void Warnings::noteOom()
{
    QFile f(QStringLiteral("/proc/vmstat"));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QByteArray all = f.readAll();
    const qsizetype at = all.indexOf("\noom_kill ");
    const qint64 count = at < 0 ? 0 : all.mid(at + 10, 20).split('\n').first().trimmed().toLongLong();
    if (m_oomCount >= 0 && count > m_oomCount) m_oomAt = nowSecs();
    m_oomCount = count;
}

void Warnings::windowEvent(const QString &name, const QJsonObject &data)
{
    if (name != QLatin1String("view-unmapped")) return;
    const QJsonObject view = data.value(QLatin1String("view")).toObject();
    const int id = view.value(QLatin1String("id")).toInt();
    Window w = m_windows.value(id);
    if (!w.pid) {
        if (view.value(QLatin1String("role")).toString() != QLatin1String("toplevel")) return;
        w.pid = view.value(QLatin1String("pid")).toInteger();
        w.appId = view.value(QLatin1String("app-id")).toString();
        const QVariantMap app = ShellController::instance()->app(w.appId);
        w.app = app.isEmpty() ? w.appId : app.value("id").toString();
        w.name = app.isEmpty() ? view.value(QLatin1String("title")).toString() : app.value("name").toString();
        w.icon = app.value("icon").toString();
    }
    if (w.pid <= 1) return;
    // A frozen app's window went: whatever becomes of it, it isn't waiting any more
    if (Card *c = find(QStringLiteral("frozen:%1").arg(w.pid)); c && c->step == QLatin1String("main")) remove(QString(c->id));
    const qint64 t = nowSecs();
    m_handled.removeIf([t](auto it) { return t - it.value() > 120; });
    if (m_handled.contains(w.pid)) return;                           // closed here, or told already
    if (!ShellController::instance()->powerStage().isEmpty()) return;   // everything is closing
    // The kernel keeps a program that crashed, its windows with it, until its
    // report is written. One that stumbles on its way out, after you closed it,
    // lost nothing: its report isn't there yet now, and is never asked for.
    if (const QString core = coreOf(w.pid); !core.isEmpty()) {
        m_handled.insert(w.pid, t);
        appStopped(w.pid, w, signalOf(core), false);
        return;
    }
    // Ended for lack of memory: no report, the program simply gone
    QTimer::singleShot(400, this, [this, w] {
        noteOom();
        if (m_handled.contains(w.pid) || QFileInfo::exists(QStringLiteral("/proc/%1").arg(w.pid)) || nowSecs() - m_oomAt > 12) return;
        m_handled.insert(w.pid, nowSecs());
        appStopped(w.pid, w, 9, true);
    });
}

void Warnings::appStopped(qint64 pid, const Window &w, int signal, bool memory)
{
    const bool known = !ShellController::instance()->app(w.app).isEmpty();
    const QString today = QDate::currentDate().toString(Qt::ISODate), key = w.app.isEmpty() ? w.name : w.app;
    // How often today
    QVariantMap st = state(), stops = st.value("stops").toMap();
    for (const QString &k : stops.keys()) if (stops.value(k).toMap().value("day").toString() != today) stops.remove(k);
    const int times = stops.value(key).toMap().value("times").toInt() + 1;
    stops[key] = QVariantMap{{"day", today}, {"times", times}};
    st["stops"] = stops;
    saveState(st);

    Card c;
    c.id = QStringLiteral("stopped:") + (key.isEmpty() ? QString::number(pid) : key);
    c.kind = QStringLiteral("stopped");
    c.priority = 70;
    c.since = nowSecs();
    c.data = {{"pid", pid}, {"app", w.app}, {"name", w.name}, {"files", w.files}, {"signal", signal}, {"memory", memory}, {"known", known},
              {"store", ShellController::instance()->app(w.app).value("path").toString().contains(QLatin1String("/flatpak/"))}};
    c.view = {{"icon", w.icon}, {"appId", known ? w.app : QString()}};
    // (as the top bar's clock: the person's choice, else their formats' language's)
    QString body = tr("It closed by itself at %1. Anything you hadn’t saved may be lost.").arg(zirah::language::clock(QDateTime::currentDateTime()));
    QVariantList buttons;
    if (known) buttons << button("open", tr("Open again"));
    buttons << button("why", tr("What happened?"));
    if (times >= 3) {
        body += ' ' + (times == 3 ? tr("That’s the third time today; an update may help.") : tr("It has stopped %1 times today; an update may help.").arg(times));
        buttons << button("update", tr("Look for an update"));
    }
    say(c, QStringLiteral("main"), QStringLiteral("sad"), tr("%1 stopped.").arg(w.name.isEmpty() ? tr("A program") : w.name), body, buttons, 60);
    if (!memory) offerReport(c, pid, w.app, w.name, false);
    put(c);
    arrange();
    if (LockerDiary *d = LockerDiary::instance()) d->stopped(w.app);
}

// No app of the person's was touched: they belong to Wayfire, not to the desktop
void Warnings::desktopCameBack(int signal)
{
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    QVariantMap st = state();
    const QVariantMap before = st.value("desktop").toMap();
    const int times = before.value("day").toString() == today ? before.value("times").toInt() + 1 : 1;
    st["desktop"] = QVariantMap{{"day", today}, {"times", times}};
    saveState(st);

    Card c;
    c.id = QStringLiteral("stopped:desktop");
    c.kind = QStringLiteral("stopped");
    c.priority = 70;
    c.since = nowSecs();
    c.data = {{"desktop", true}, {"signal", signal}};
    c.view = {{"icon", QStringLiteral("zirah")}};
    QString body = tr("The bar, the dock and the menus were gone for a moment. Your open apps are just as you left them.");
    QVariantList buttons{button("ok", tr("OK")), button("why", tr("What happened?"))};
    if (times >= 3) {
        body += ' ' + (times == 3 ? tr("That’s the third time today; an update may help.") : tr("It has stopped %1 times today; an update may help.").arg(times));
        buttons << button("update", tr("Look for an update"));
    }
    say(c, QStringLiteral("main"), QStringLiteral("surprised"), tr("The desktop stopped and came back."), body, buttons, 60);
    offerReport(c, 0, QStringLiteral("org.zirah.Desktop"), tr("Zirah’s desktop"), true);
    put(c);
    arrange();
}

// ---- its report (src/problems) ---------------------------------------------------

void Warnings::offerReport(Card &c, qint64 pid, const QString &appId, const QString &name, bool desktop)
{
    if (!problems::available()) return;           // this Zirah has no report server
    const problems::Choice choice = problems::choice();
    if (choice.mode == QLatin1String("never")) return;
    const bool own = desktop || problems::ownProgram({}, appId);
    c.data["reportPid"] = pid;
    c.data["reportApp"] = appId;
    c.data["reportName"] = name;
    c.data["reportDesktop"] = desktop;
    // By themselves: only Zirah's own; the agent keeps to five a day, the same crash once.
    // Handed over is not sent: it goes when it can (now, or once online), and the line says
    // "was sent" only when the receiver has it (reportsMoved())
    if (choice.mode == QLatin1String("itself") && own) {
        const QString asked = problems::ask(pid, appId, name, desktop);
        if (!asked.isEmpty()) {
            startReportAgent();
            c.data["reportAsk"] = asked;
            c.view["report"] = reportWaiting();
            watchReports();
        }
        return;
    }
    c.view["report"] = QVariantMap{{"mode", "ask"}, {"own", own}, {"itself", false}};
}

void Warnings::reportPressed(Card &c, const QString &key)
{
    QVariantMap report = c.view.value("report").toMap();
    if (report.value("mode").toString() != QLatin1String("ask")) return;
    const qint64 pid = c.data.value("reportPid").toLongLong();
    const QString appId = c.data.value("reportApp").toString(), name = c.data.value("reportName").toString();
    const bool desktop = c.data.value("reportDesktop").toBool();
    if (key == QLatin1String("report-itself")) {
        report["itself"] = !report.value("itself").toBool() && report.value("own").toBool();
        c.view["report"] = report;
    } else if (key == QLatin1String("report-privacy")) {
        QProcess::startDetached(QStringLiteral("zirah-problems"), {QStringLiteral("--privacy")});
    } else if (key == QLatin1String("report-look")) {
        // Look and send…: the report window shows the report, cleaned, as it will arrive, and
        // it goes only with that window's Send. Nothing is sent from the card itself.
        // The box: from now on Zirah's own go by themselves (the words of version 1, as in Welcome)
        if (report.value("itself").toBool() && report.value("own").toBool()) problems::setChoice(QStringLiteral("itself"));
        QStringList args{QStringLiteral("--crash"), QString::number(pid), QStringLiteral("--app"), appId, QStringLiteral("--name"), name};
        if (desktop) args = QStringList{QStringLiteral("--crash"), QStringLiteral("desktop"), QStringLiteral("--app"), appId, QStringLiteral("--name"), name};
        QProcess::startDetached(QStringLiteral("zirah-problems"), args);
        c.view.remove(QStringLiteral("report"));
        // The report window opens where the card is: the card steps aside into the clock's
        // panel (Open again and What happened? stay there), as when nobody was looking
        c.show = false;
    } else if (key == QLatin1String("report-no")) {
        c.view.remove(QStringLiteral("report"));
    }
}

QVariantMap Warnings::reportWaiting()
{
    return {{"mode", "waiting"}, {"line", tr("The report will be sent when it can be. You can still delete it in Control Panel › Privacy.")}};
}

QVariantMap Warnings::reportSent(const QString &name)
{
    return {{"mode", "sent"}, {"line", tr("A crash report about %1 was sent. See it or delete it in Control Panel › Privacy.").arg(name)}};
}

void Warnings::watchReports()
{
    if (!m_reportWatch) {
        m_reportWatch = new QFileSystemWatcher(this);
        connect(m_reportWatch, &QFileSystemWatcher::directoryChanged, this, &Warnings::reportsMoved);
    }
    // (problems::ask() made both folders)
    const QString top = problems::folder();
    for (const QString &dir : {top + QStringLiteral("/asks"), top + QStringLiteral("/reports")})
        if (!m_reportWatch->directories().contains(dir)) m_reportWatch->addPath(dir);
    // (the agent may be quicker; and the card is put in its place first)
    QTimer::singleShot(0, this, &Warnings::reportsMoved);
}

void Warnings::reportsMoved()
{
    bool waits = false, moved = false;
    for (Card &c : m_cards) {
        const QString asked = c.data.value("reportAsk").toString();
        if (asked.isEmpty()) continue;
        const QString state = problems::askState(asked);
        if (state == QLatin1String("waiting")) { waits = true; continue; }
        c.data.remove("reportAsk");
        if (state == QLatin1String("sent")) c.view["report"] = reportSent(c.data.value("reportName").toString());
        else c.view.remove(QStringLiteral("report"));    // none made (the same crash went today…), refused, or gone
        moved = true;
    }
    if (!waits && m_reportWatch && !m_reportWatch->directories().isEmpty()) m_reportWatch->removePaths(m_reportWatch->directories());
    if (moved) emit changed();
}

void Warnings::startReportAgent()
{
    QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("--no-block"), QStringLiteral("start"), QStringLiteral("zirah-problems.service")});
}

void Warnings::whyStopped(Card &c)
{
    const QString name = c.view.value("title").toString().isEmpty() ? QString() : c.data.value("name").toString();
    const bool known = c.data.value("known").toBool();
    QVariantList buttons;
    if (known) buttons << button("open", tr("Open again"));
    if (c.data.value("memory").toBool()) {
        buttons << button("tasks", tr("Open Task Manager"));
        say(c, QStringLiteral("why"), QStringLiteral("talking"), tr("The computer ran out of memory."),
            tr("%1 was using the most, so it was stopped to keep the rest running. Closing apps or browser tabs you don’t need helps.").arg(name), buttons, 0);
        return;
    }
    QString what;
    switch (c.data.value("signal").toInt()) {
    case 11: what = tr("It tried to use memory that wasn’t its own, so Zirah stopped it."); break;
    case 7: what = tr("It tried to read something that wasn’t there any more, such as a file that changed."); break;
    case 8: what = tr("It tried a sum that can’t be done, such as dividing by zero."); break;
    case 4: what = tr("It tried something this processor can’t do. It may be made for another kind of computer."); break;
    case 31: what = tr("It tried something its walls don’t allow, so Zirah stopped it."); break;
    case 9: what = tr("Something else ended it; most often that’s the computer running out of memory."); break;
    default: what = tr("It found a problem it couldn’t get past and stopped itself."); break;
    }
    buttons << button("report", tr("Full report"));
    if (c.data.value("desktop").toBool()) {
        say(c, QStringLiteral("why"), QStringLiteral("talking"), tr("The fault is in Zirah’s desktop, not in anything you did."),
            tr("%1 Nothing else was touched.").arg(what), buttons, 0);
        return;
    }
    say(c, QStringLiteral("why"), QStringLiteral("talking"), tr("The fault is in %1, not in anything you did.").arg(name),
        tr("%1 Nothing else was touched.").arg(what), buttons, 0);
}

void Warnings::openAgain(Card &c)
{
    const QString app = c.data.value("app").toString(), name = c.data.value("name").toString();
    if (!ShellController::instance()->launchArgs(app, c.data.value("files").toStringList())) {
        say(c, QStringLiteral("open"), QStringLiteral("sad"), tr("%1 didn’t open.").arg(name), tr("Try it from All apps."), {button("ok", tr("OK"))}, kAnswer);
        return;
    }
    // Back with the good news when its window is there (remember())
    c.hidden = true;
    c.data["opening"] = nowSecs();
}

// ---- an app that stopped answering ----------------------------------------------

void Warnings::frozenNow(const QJsonObject &reply)
{
    for (const QJsonValue &v : reply.value(QLatin1String("frozen")).toArray()) {
        QJsonObject o = v.toObject();
        o["kind"] = QStringLiteral("frozen");
        frozenEvent(o);
    }
}

void Warnings::frozenEvent(const QJsonObject &data)
{
    const QString kind = data.value(QLatin1String("kind")).toString();
    const qint64 pid = data.value(QLatin1String("pid")).toInteger();
    const QString id = QStringLiteral("frozen:%1").arg(pid);
    if (kind == QLatin1String("answers")) {
        // (an answer given after Close was pressed changes nothing: it is being closed)
        if (Card *c = find(id); c && c->step == QLatin1String("main")) remove(id);
    } else if (kind == QLatin1String("frozen") || (kind == QLatin1String("again") && !find(id))) {
        showFrozen(data.value(QLatin1String("id")).toInt(), data);
    }
}

QString Warnings::frozenBody(const Card &c) const
{
    const qint64 secs = nowSecs() - c.data.value("clicked").toLongLong();
    const QString why = c.data.value("why").toString();
    if (secs >= 120) return tr("It hasn’t answered for %1 minutes. It may only be busy.").arg(secs / 60);
    if (secs >= 60) return tr("It hasn’t answered for a minute. It may only be busy.");
    const int n = c.data.value("seconds").toInt();
    return why == QLatin1String("key") ? tr("You typed %1 seconds ago. It may only be busy.").arg(n)
         : why == QLatin1String("close") ? tr("You asked it to close %1 seconds ago. It may only be busy.").arg(n)
         : tr("You clicked %1 seconds ago. It may only be busy.").arg(n);
}

void Warnings::showFrozen(int view, const QJsonObject &data)
{
    const qint64 pid = data.value(QLatin1String("pid")).toInteger();
    Window w = m_windows.value(view);
    if (!w.pid) {
        const QString appId = data.value(QLatin1String("app-id")).toString();
        const QVariantMap app = ShellController::instance()->app(appId);
        w.app = app.isEmpty() ? appId : app.value("id").toString();
        w.name = app.isEmpty() ? appId : app.value("name").toString();
        w.icon = app.value("icon").toString();
        w.files = documentsOf(pid);
    }
    if (w.name.isEmpty()) w.name = tr("This app");
    const bool known = !ShellController::instance()->app(w.app).isEmpty();
    const int seconds = qMax(1, data.value(QLatin1String("seconds")).toInt());
    Card c;
    c.id = QStringLiteral("frozen:%1").arg(pid);
    c.kind = QStringLiteral("frozen");
    c.priority = 80;
    c.since = nowSecs();
    c.data = {{"pid", pid}, {"app", w.app}, {"name", w.name}, {"files", w.files}, {"known", known}, {"seconds", seconds},
              {"clicked", nowSecs() - seconds}, {"why", data.value(QLatin1String("why")).toString()}};
    c.view = {{"icon", w.icon}, {"appId", known ? w.app : QString()}};
    QVariantList buttons{button("ok", tr("Wait"))};
    if (mine(pid)) buttons << button("close", tr("Close %1").arg(w.name));
    say(c, QStringLiteral("main"), QStringLiteral("waiting"), tr("%1 isn’t answering.").arg(w.name), frozenBody(c), buttons, 0, true);
    put(c);
    arrange();
}

// Close: asked first (it may still tidy up), ended a second and a half later
void Warnings::closeFrozen(Card &c)
{
    const qint64 pid = c.data.value("pid").toLongLong();
    const QString id = c.id, name = c.data.value("name").toString();
    if (!mine(pid)) return;
    const QString start = startOf(pid);
    m_handled.insert(pid, nowSecs());
    c.step = QStringLiteral("closing");
    c.view["busy"] = true;
    kill(pid_t(pid), SIGTERM);
    auto *look = new QTimer(this);
    look->setInterval(250);
    connect(look, &QTimer::timeout, this, [this, look, pid, start, id, name, n = 0]() mutable {
        ++n;
        const bool over = gone(pid, start);
        if (!over && n == 6) kill(pid_t(pid), SIGKILL);
        if (!over && n < 22) return;
        look->deleteLater();
        look->stop();
        m_handled.insert(pid, nowSecs());
        Card *c = find(id);
        if (!c) return;
        if (over) {
            QVariantList buttons;
            if (c->data.value("known").toBool()) buttons << button("open", tr("Open again"));
            buttons << button("ok", tr("OK"));
            say(*c, QStringLiteral("closed"), QStringLiteral("calm"), tr("%1 is closed.").arg(name), tr("Changes since your last save may be lost."), buttons, 60);
        } else {
            // Stuck inside the kernel: it goes the moment that lets go of it
            say(*c, QStringLiteral("closed"), QStringLiteral("waiting"), tr("%1 can’t be closed yet.").arg(name),
                tr("It’s waiting for a drive or the network, and closes by itself when that answers."), {button("ok", tr("OK"))}, 60);
        }
        arrange();
    });
    look->start();
}

// ---- the battery -----------------------------------------------------------------

QString Warnings::batteryBody(int minutes) const
{
    if (minutes < 1) return tr("Plug in soon.");
    if (minutes >= 90) return tr("About %1 hours at this pace.").arg(qRound(minutes / 60.0));
    // To five minutes: it's an estimate
    const int m = minutes > 10 ? qRound(minutes / 5.0) * 5 : minutes;
    return m == 1 ? tr("About a minute at this pace.") : tr("About %1 minutes at this pace.").arg(m);
}

void Warnings::batteryRead()
{
    ShellController *shell = ShellController::instance();
    if (!shell || !qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE")) return;
    noteOom();                                             // (a reading of the kernel's count every few seconds)
    const QVariantMap bat = shell->battery();
    const QString id = QStringLiteral("battery");
    const bool on = bat.value("present").toBool() && bat.value("onBattery").toBool();
    const int percent = bat.value("percent").toInt(), minutes = bat.value("minutes", -1).toInt();
    auto gauge = [percent](const QString &tone) { return QVariantList{part(percent / 100.0, tone)}; };

    if (!on) {
        // Plugged in: all of it starts over, and the power mode goes back
        const bool was = m_onBattery;
        m_onBattery = m_asked10 = m_asked3 = false;
        m_readings2 = 0;
        if (m_turningOff) { m_turningOff = false; shell->cancelPower(); }
        if (was || !state().value("powerBefore").toString().isEmpty()) restorePower();
        if (Card *c = find(id)) {
            if (c->step == QLatin1String("countdown")) {
                say(*c, QStringLiteral("charging"), QStringLiteral("happy"), tr("Charging. Carry on."), tr("The computer stays on."), {button("ok", tr("Good"))}, kAnswer);
                c->view["gauge"] = gauge(QStringLiteral("good"));
                arrange();
            } else if (c->step != QLatin1String("charging")) {
                remove(id);
            }
        }
        return;
    }
    m_onBattery = true;
    if (m_turningOff) return;

    Card c;
    c.id = id;
    c.kind = QStringLiteral("battery");
    c.since = nowSecs();
    c.view = {{"glyph", "battery"}};
    if (percent <= 2) {
        // Not on one odd reading: three in a row, ten seconds apart in all
        if (++m_readings2 < 3) return;
        if (const Card *now = find(id); now && now->step == QLatin1String("countdown")) return;
        m_asked10 = m_asked3 = true;
        c.priority = 100;
        c.urgent = true;
        c.data = {{"left", 60}};
        say(c, QStringLiteral("countdown"), QStringLiteral("surprised"), tr("Turning off in %1 seconds.").arg(60), tr("Plug in to stop this. Save your work now."),
            {button("off", tr("Turn off now"))});
        c.view["gauge"] = gauge(QStringLiteral("low"));
        put(c);
        arrange();
        return;
    }
    m_readings2 = 0;
    if (percent <= 3 && !m_asked3) {
        m_asked10 = m_asked3 = true;
        c.priority = 95;
        c.urgent = true;
        say(c, QStringLiteral("main"), QStringLiteral("surprised"), tr("%1% left. Save your work now.").arg(percent), tr("At 2% the computer turns itself off properly."),
            {button("off", tr("Turn off now")), button("ok", tr("OK"))});
        c.view["gauge"] = gauge(QStringLiteral("low"));
        put(c);
        arrange();
        return;
    }
    if (percent <= 10 && !m_asked10) {
        m_asked10 = true;
        c.priority = 60;
        c.data = {{"minutes", minutes}};
        const bool saving = powerMode() == QLatin1String("power-saver");
        QVariantList buttons;
        if (hasPowerSaver() && !saving) buttons << button("save", tr("Save power"));
        buttons << button("ok", tr("OK"));
        say(c, QStringLiteral("main"), QStringLiteral("sleepy"), tr("%1% battery left.").arg(percent), batteryBody(minutes), buttons);
        c.view["gauge"] = gauge(QStringLiteral("low"));
        put(c);
        arrange();
        return;
    }
    // A card that stays up keeps up with the battery
    Card *now = find(id);
    if (!now) return;
    if (now->step == QLatin1String("main") && !now->urgent) {
        const QString title = tr("%1% battery left.").arg(percent), body = batteryBody(minutes);
        if (now->view.value("title") == title && now->view.value("body") == body) return;
        now->view["title"] = title;
        now->view["body"] = body;
        now->view["gauge"] = gauge(QStringLiteral("low"));
        emit changed();
    } else if (now->step == QLatin1String("saving")) {
        // The draw has settled when the estimate is better than it was
        const int before = now->data.value("minutes").toInt(), m = qRound(minutes / 5.0) * 5;
        if (before < 1 || minutes < before + 5) return;
        now->view["title"] = minutes >= 90 ? tr("Now about %1 hours.").arg(qRound(minutes / 60.0)) : tr("Now about %1 minutes.").arg(m);
        now->view["body"] = tr("Power saver is on until you plug in.");
        now->limit = now->shownFor + kAnswer;
        now->step = QStringLiteral("saved");
        emit changed();
    }
}

void Warnings::savePower()
{
    Card *c = find(QStringLiteral("battery"));
    if (!c) return;
    // (the helper itself lets go of it when the charger comes)
    if (powerMode() != QLatin1String("power-saver")) powerHelper({QStringLiteral("on-battery"), QStringLiteral("saver-now")});
    const QVariant gauge = c->view.value("gauge");
    say(*c, QStringLiteral("saving"), QStringLiteral("happy"), tr("Power saver is on."), tr("It stays on until you plug in."), {button("ok", tr("Good"))}, 45);
    QVariantList g = gauge.toList();
    if (!g.isEmpty()) { QVariantMap first = g.first().toMap(); first["tone"] = "good"; g[0] = first; }
    c->view["gauge"] = g;
}

// Only after an update in the middle of it: up to 0.9.2 the shell itself
// remembered the mode from before "Save power"
void Warnings::restorePower()
{
    QVariantMap st = state();
    const QString before = st.take("powerBefore").toString();
    if (before.isEmpty()) return;
    saveState(st);
    // Changed by hand meanwhile: that stands
    if (powerMode() == QLatin1String("power-saver")) setPowerMode(before);
}

// ---- the disk ----------------------------------------------------------------------

void Warnings::checkDisk()
{
    if (zirah::travel::sweeping()) return;      // (it only looks full: travel mode writes over the empty space)
    const QStorageInfo disk(QDir::homePath());
    if (!disk.isValid() || disk.isReadOnly()) return;
    const double total = double(disk.bytesTotal()), freeNow = double(disk.bytesAvailable()), low = qMin(kDiskLow, total * 0.1);
    const QString id = QStringLiteral("disk");
    if (freeNow > low * 1.1) {
        m_diskLow = false;
        if (Card *c = find(id); c && (c->step == QLatin1String("main") || c->step == QLatin1String("sure"))) remove(id);
        return;
    }
    if (freeNow >= low || m_diskLow || m_measuring) return;
    m_diskLow = true;
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    QVariantMap st = state();
    if (st.value("diskTold").toString() == today) { m_diskLow = false; return; }
    // What takes the most space, then the card (without it if that takes long)
    m_measuring = true;
    auto *w = new QFutureWatcher<QVariantMap>(this);
    connect(w, &QFutureWatcher<QVariantMap>::finished, this, [this, w] {
        w->deleteLater();
        m_measuring = false;
        if (m_diskLow) measured(w->result());
    });
    QTimer::singleShot(25000, w, [this] { if (m_diskLow) diskCard({}); });
    w->setFuture(QtConcurrent::run([] { return measure(); }));
}

// ---- a disk that opens without a password -------------------------------------
// No security chip, and no start-up password yet: the disk is encrypted, but anyone can open it.
// Zirah 0.9.1 and 0.9.2 left some disks so (on computers with little memory Welcome couldn't read
// the disk's state, and skipped the password). Once a day, a minute after signing in, until it's
// set; the button opens Security Center's "Set a start-up password".
void Warnings::diskLockRead(bool open)
{
    if (!qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE")) return;
    const QString id = QStringLiteral("disklock");
    if (!open) {
        m_openSeenAt = 0;
        if (find(id)) { remove(id); arrange(); }
        return;
    }
    const qint64 t = nowSecs();
    if (!m_openSeenAt) m_openSeenAt = t;
    if (t - m_openSeenAt < 60 || find(id)) return;
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    QVariantMap st = state();
    if (st.value("diskLockTold").toString() == today) return;
    st["diskLockTold"] = today;
    saveState(st);
    Card c;
    c.id = id;
    c.kind = QStringLiteral("disklock");
    c.priority = 60;
    c.since = t;
    c.view["glyph"] = "lock";
    say(c, QStringLiteral("main"), QStringLiteral("surprised"), tr("Your disk opens without a password."),
        tr("Anyone who has this computer can read your files. Set a start-up password and Zirah asks for it at every start."),
        {button("diskpass", tr("Set a password…")), button("ok", tr("Not now"))});
    put(c);
    arrange();
}

void Warnings::measured(const QVariantMap &what)
{
    const Card *c = find(QStringLiteral("disk"));
    if (c) {
        if (c->step == QLatin1String("main")) diskCard(what);
        return;
    }
    // Shown without it already, and answered
    if (state().value("diskTold").toString() != QDate::currentDate().toString(Qt::ISODate)) diskCard(what);
}

void Warnings::diskCard(const QVariantMap &what)
{
    const QStorageInfo disk(QDir::homePath());
    QVariantMap facts = what;
    facts["total"] = double(disk.bytesTotal());
    facts["free"] = double(disk.bytesAvailable());
    QVariantMap st = state();
    st["diskTold"] = QDate::currentDate().toString(Qt::ISODate);
    saveState(st);

    const double total = qMax(1.0, facts.value("total").toDouble()), freeNow = facts.value("free").toDouble(), trash = facts.value("trash").toDouble();
    const bool worth = trash >= 1e8;                       // worth emptying: 100 MB
    Card c;
    if (const Card *old = find(QStringLiteral("disk"))) c = *old;
    c.id = QStringLiteral("disk");
    c.kind = QStringLiteral("disk");
    c.priority = 50;
    if (!c.since) c.since = nowSecs();
    c.data = {{"trash", trash}};
    c.view["glyph"] = "disk";
    // The three biggest, the Trash always among them when it's worth emptying
    struct Big { QString name; double bytes; };
    QList<Big> big;
    for (const QVariant &v : facts.value("folders").toList()) {
        const QVariantMap f = v.toMap();
        if (big.size() < (worth ? 2 : 3) && f.value("bytes").toDouble() >= total * 0.005) big << Big{f.value("name").toString(), f.value("bytes").toDouble()};
    }
    if (worth) big << Big{tr("Trash"), trash};
    std::stable_sort(big.begin(), big.end(), [](const Big &a, const Big &b) { return a.bytes > b.bytes; });
    QVariantList buttons;
    if (worth) buttons << button("empty", tr("Empty Trash, %1").arg(sizeWords(trash)));
    buttons << button("usage", tr("See what’s using it"));
    const int shown = c.shownFor;
    say(c, QStringLiteral("main"), QStringLiteral("books"), tr("Only %1 left on this computer.").arg(sizeWords(freeNow)),
        big.isEmpty() ? tr("When it’s full, apps can’t save your work.") : tr("These take the most space:"), buttons);
    c.shownFor = shown;
    if (!big.isEmpty()) {
        QVariantList parts, legend;
        double sum = 0;
        for (int i = 0; i < big.size(); ++i) {
            const QString tone = QString::number(i + 1);
            parts << part(big.at(i).bytes / total, tone);
            legend << QVariantMap{{"tone", tone}, {"label", tr("%1 %2", "a folder's name, its size").arg(big.at(i).name, sizeWords(big.at(i).bytes))}};
            sum += big.at(i).bytes;
        }
        parts << part(qMax(0.0, total - freeNow - sum) / total, QStringLiteral("rest"));
        c.view["gauge"] = parts;
        c.view["legend"] = legend;
    }
    put(c);
    arrange();
}

void Warnings::emptyTrash(const QString &id)
{
    Card *c = find(id);
    if (!c) return;
    say(*c, QStringLiteral("emptying"), QStringLiteral("thinking"), tr("Emptying the Trash…"), tr("This can take a moment."), {}, 0, true);
    arrange();
    auto *w = new QFutureWatcher<int>(this);
    connect(w, &QFutureWatcher<int>::finished, this, [this, w, id] {
        w->deleteLater();
        const double freeNow = double(QStorageInfo(QDir::homePath()).bytesAvailable());
        Card *c = find(id);
        if (!c) return;
        m_diskLow = false;
        const int left = w->result();
        say(*c, QStringLiteral("emptied"), QStringLiteral("happy"), tr("%1 free now.").arg(sizeWords(freeNow)),
            left == 0 ? tr("The Trash is empty.") : left == 1 ? tr("One thing couldn’t be deleted and is still in the Trash.")
                                                              : tr("%1 things couldn’t be deleted and are still in the Trash.").arg(left),
            {button("ok", tr("Good"))}, kAnswer);
        arrange();
    });
    w->setFuture(QtConcurrent::run([] { return emptyIt(); }));
}

// ---- kept ---------------------------------------------------------------------------

static QString statePath() { return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/professor.json"); }

QVariantMap Warnings::state() const
{
    QFile f(statePath());
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(1 << 18)).object().toVariantMap() : QVariantMap();
}

void Warnings::saveState(const QVariantMap &s) const
{
    QDir().mkpath(QFileInfo(statePath()).path());
    QSaveFile f(statePath());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject::fromVariantMap(s)).toJson());
    f.commit();
}

// ---- pictures -------------------------------------------------------------------------

void Warnings::sample(const QString &what)
{
    m_cards.clear();
    Window w;
    w.pid = 1234; w.app = "org.zirah.Paint"; w.name = tr("Paint"); w.icon = "org.zirah.Paint";
    w.files = {"/home/alex/Pictures/Harbour.png"};
    auto again = [&](const QString &key) { if (!m_cards.isEmpty()) press(QString(m_cards.last().id), key); };
    auto paint = [&](const QString &id, const QString &kind) {
        Card c;
        c.id = id; c.kind = kind; c.priority = 70; c.since = nowSecs();
        c.data = {{"app", w.app}, {"name", w.name}, {"files", w.files}, {"signal", 11}, {"known", true}, {"seconds", 8}, {"clicked", nowSecs() - 8}};
        c.view = {{"icon", w.icon}, {"appId", w.app}};
        return c;
    };
    if (what.startsWith(QLatin1String("stopped")) || what == QLatin1String("why") || what == QLatin1String("third")) {
        Card c = paint(QStringLiteral("stopped:paint"), QStringLiteral("stopped"));
        QVariantList b{button("open", tr("Open again")), button("why", tr("What happened?"))};
        QString body = tr("It closed by itself at %1. Anything you hadn’t saved may be lost.").arg(zirah::language::clock(QDateTime(QDate::currentDate(), QTime(14, 32))));
        if (what == QLatin1String("third")) { body += ' ' + tr("That’s the third time today; an update may help."); b << button("update", tr("Look for an update")); }
        say(c, "main", "sad", tr("%1 stopped.").arg(w.name), body, b);
        // Its report going by itself: still waiting to go, or sent
        if (what == QLatin1String("stoppedwaiting")) c.view["report"] = reportWaiting();
        else if (what == QLatin1String("stoppedsent")) c.view["report"] = reportSent(w.name);
        put(c);
        arrange();
        if (what == QLatin1String("why")) again("why");
    } else if (what.startsWith(QLatin1String("desktop"))) {
        desktopCameBack(11);
        if (what == QLatin1String("desktopwhy")) again("why");
    } else if (what == QLatin1String("frozen")) {
        Card c = paint(QStringLiteral("frozen:1234"), QStringLiteral("frozen"));
        say(c, "main", "waiting", tr("%1 isn’t answering.").arg(w.name), frozenBody(c), {button("ok", tr("Wait")), button("close", tr("Close %1").arg(w.name))}, 0, true);
        put(c);
    } else if (what.startsWith(QLatin1String("battery"))) {
        Card c;
        c.id = c.kind = "battery"; c.priority = 60; c.since = nowSecs(); c.view = {{"glyph", "battery"}};
        if (what == QLatin1String("battery2")) {
            c.data = {{"left", 600}};
            say(c, "main", "surprised", tr("Turning off in %1 seconds.").arg(60), tr("Plug in to stop this. Save your work now."), {button("off", tr("Turn off now"))});
        } else if (what == QLatin1String("battery3")) {
            say(c, "main", "surprised", tr("%1% left. Save your work now.").arg(3), tr("At 2% the computer turns itself off properly."), {button("off", tr("Turn off now")), button("ok", tr("OK"))});
        } else {
            say(c, "main", "sleepy", tr("%1% battery left.").arg(10), batteryBody(25), {button("save", tr("Save power")), button("ok", tr("OK"))});
        }
        c.view["gauge"] = QVariantList{part(what == QLatin1String("battery") ? 0.10 : what == QLatin1String("battery3") ? 0.03 : 0.02, "low")};
        put(c);
    } else if (what.startsWith(QLatin1String("disk")) || what == QLatin1String("empty")) {
        Card c;
        c.id = c.kind = "disk"; c.priority = 50; c.since = nowSecs(); c.view = {{"glyph", "disk"}}; c.data = {{"trash", 23e9}};
        say(c, "main", "books", tr("Only %1 left on this computer.").arg(sizeWords(4e9)), tr("These take the most space:"),
            {button("empty", tr("Empty Trash, %1").arg(sizeWords(23e9))), button("usage", tr("See what’s using it"))});
        c.view["gauge"] = QVariantList{part(0.38, "1"), part(0.27, "2"), part(0.09, "3"), part(0.23, "rest")};
        c.view["legend"] = QVariantList{QVariantMap{{"tone", "1"}, {"label", "Downloads 97 GB"}}, QVariantMap{{"tone", "2"}, {"label", "Videos 69 GB"}},
                                        QVariantMap{{"tone", "3"}, {"label", "Trash 23 GB"}}};
        put(c);
        if (what == QLatin1String("empty")) { arrange(); again("empty"); }
    }
    arrange();
}
