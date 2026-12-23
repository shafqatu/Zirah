// SPDX-License-Identifier: GPL-3.0-or-later
#include "speed.h"
#include "doctorapp.h"
#include "findings.h"
#include "logbook.h"
#include "memory.h"
#include "opener.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QThread>
#include <QtConcurrent>

using namespace doctor::speed;

static SpeedCheck *g_speed = nullptr;

namespace
{
constexpr int kEveryMs = 2000;        // a sample every two seconds while a page shows them
constexpr int kWindow = 16;           // the causes over the last half minute
constexpr int kPoints = 300;          // the lines: ten minutes at most
constexpr int kGlancePoints = 13;     // the home page's tile

QString pct(double v) { return QLocale().toString(qRound(qBound(0.0, v, 100.0))) + u'%'; }

// Names people know for the desktop's own parts and common services (as Task Manager has them)
QString friendly(const QString &what)
{
    static const QHash<QString, const char *> names{
        {"wayfire", QT_TRANSLATE_NOOP("SpeedCheck", "Window manager")}, {"zirah-shell", QT_TRANSLATE_NOOP("SpeedCheck", "Desktop")},
        {"Xwayland", QT_TRANSLATE_NOOP("SpeedCheck", "Older apps’ display")}, {"zirah-lock", QT_TRANSLATE_NOOP("SpeedCheck", "Lock screen")},
        {"pipewire.service", QT_TRANSLATE_NOOP("SpeedCheck", "Sound server")}, {"wireplumber.service", QT_TRANSLATE_NOOP("SpeedCheck", "Sound devices")},
        {"pipewire-pulse.service", QT_TRANSLATE_NOOP("SpeedCheck", "Sound for older apps")},
        {"xdg-desktop-portal.service", QT_TRANSLATE_NOOP("SpeedCheck", "Portals")},
        {"cups.service", QT_TRANSLATE_NOOP("SpeedCheck", "Printing")}, {"zirah-updated.service", QT_TRANSLATE_NOOP("SpeedCheck", "Updates")},
        {"zirah-ai.service", QT_TRANSLATE_NOOP("SpeedCheck", "Built-in AI")}, {"systemd-journald.service", QT_TRANSLATE_NOOP("SpeedCheck", "The computer’s log")}};
    const char *n = names.value(what);
    return n ? QCoreApplication::translate("SpeedCheck", n) : QString();
}

// "org.example.PhotoFrame" is "Photo Frame" (an app that left no name behind)
QString readableId(const QString &id)
{
    if (id.count(u'.') < 2) return id;
    QString last = id.section(u'.', -1);
    static const QRegularExpression word(QStringLiteral("(?<=[a-z0-9])(?=[A-Z])"));
    return last.replace(word, QStringLiteral(" "));
}

QString windowsAppName(const QString &id)
{
    QFile f(QDir::homePath() + QStringLiteral("/.local/share/zirah/windows/apps/") + id + QStringLiteral("/app.json"));
    if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) return {};
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    return o.value(QLatin1String("id")).toString() == id ? o.value(QLatin1String("name")).toString().simplified() : QString();
}

QString containersJson() { return QDir::homePath() + QStringLiteral("/.local/share/containers/storage/overlay-containers/containers.json"); }
}

SpeedCheck::SpeedCheck(QObject *parent) : DoctorArea(QStringLiteral("speed"), parent)
{
    m_timer.setInterval(kEveryMs);
    connect(&m_timer, &QTimer::timeout, this, &SpeedCheck::tick);
    m_checkWait.setSingleShot(true);
}

SpeedCheck *SpeedCheck::instance()
{
    if (!g_speed) g_speed = new SpeedCheck(qApp);
    QJSEngine::setObjectOwnership(g_speed, QJSEngine::CppOwnership);
    return g_speed;
}

void SpeedCheck::setCoolTips(bool on)
{
    if (on == m_coolTips) return;
    m_coolTips = on;
    emit coolTipsChanged();
}

// ---- the lines, only while a page shows them ----

void SpeedCheck::watch(bool on, QObject *who)
{
    const bool was = watching();
    if (on) {
        if (who && !m_watchers.contains(who))
            connect(who, &QObject::destroyed, this, [this, who] { watch(false, who); });
        m_watchers.insert(who);
    } else {
        if (who) disconnect(who, &QObject::destroyed, this, nullptr);
        m_watchers.remove(who);
    }
    if (was == watching()) return;
    if (watching()) {
        // A page just opened: the lines start now (nothing was kept before)
        m_window.clear();
        m_points.clear();
        m_timer.start();
        tick();
    } else {
        m_timer.stop();
    }
    emit watchingChanged();
}

void SpeedCheck::tick()
{
    if (m_reading) return;
    m_reading = true;
    auto *w = new QFutureWatcher<Sample>(this);
    connect(w, &QFutureWatcher<Sample>::finished, this, [this, w] {
        w->deleteLater();
        m_reading = false;
        if (watching()) take(w->result());
    });
    w->setFuture(QtConcurrent::run([] { return collect(); }));
}

void SpeedCheck::loadBoxNames()
{
    // Lockers boxes are podman's containers, named after the box (containers.json, read when it changed)
    const QFileInfo fi(containersJson());
    const qint64 at = fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : 0;
    if (at == m_boxesRead) return;
    m_boxesRead = at;
    QFile f(fi.filePath());
    m_boxes = f.open(QIODevice::ReadOnly) && f.size() < 16 * 1024 * 1024 ? boxNames(f.readAll()) : QHash<QString, QString>();
}

QString SpeedCheck::nameOf(const AppUse &u)
{
    const QString &kind = u.group.kind, &id = u.group.id;
    if (kind == QLatin1String("box")) {
        const QString box = m_boxes.value(id);
        return box.isEmpty() ? tr("A Lockers box") : tr("%1 box").arg(box);
    }
    const QString key = u.group.key();
    if (const auto it = m_names.constFind(key); it != m_names.constEnd()) return *it;
    QString name;
    if (kind == QLatin1String("app")) {
        name = zirah::appName(id);
        if (name.isEmpty() || name == id) name = readableId(id);
    } else if (kind == QLatin1String("autostart")) {
        name = zirah::startupName(id);
        if (name.isEmpty()) name = id;
    } else if (kind == QLatin1String("windows")) {
        name = windowsAppName(id);
        if (name.isEmpty()) name = tr("A Windows app");
    } else {
        name = friendly(id);
        if (name.isEmpty()) name = kind == QLatin1String("process") ? id : id.section(u'.', 0, -2);
    }
    m_names.insert(key, name);
    return name;
}

void SpeedCheck::take(const Sample &s)
{
    if (!m_window.isEmpty()) {
        m_points << pointBetween(m_window.last(), s);
        while (m_points.size() > kPoints) m_points.removeFirst();
    }
    m_window << s;
    while (m_window.size() > kWindow) m_window.removeFirst();
    loadBoxNames();

    // The lines
    QVariantList cpu, mem, disk, heat, times;
    bool hasHeat = false, diskIsWait = true;
    for (const Point &p : m_points) {
        cpu << p.cpu; mem << p.mem; disk << p.disk; heat << p.heat; times << p.at;
        hasHeat = hasHeat || p.heat > 0;
        diskIsWait = p.diskIsWait;
    }
    m_lanes = {{"cpu", cpu}, {"mem", mem}, {"disk", disk}, {"heat", heat}, {"times", times}, {"hasHeat", hasHeat}, {"diskIsWait", diskIsWait}};
    if (!m_points.isEmpty()) {
        const Point &p = m_points.last();
        m_now = {{"cpu", p.cpu}, {"cpuText", cpuWords(p.cpu)}, {"mem", p.mem}, {"memText", memWords(p.mem, p.swapping)},
                 {"disk", p.disk}, {"diskText", diskWords(p.disk, p.diskIsWait)}, {"heat", p.heat}, {"heatText", heatWords(p.heat)},
                 {"swapping", p.swapping}};
    }

    // What uses the most, and what slows it, over the last half minute
    if (m_window.size() >= 2) {
        const Sample &first = m_window.first();
        const QList<AppUse> used = appsBetween(first, s);
        const auto names = [this](const AppUse &u) { return nameOf(u); };
        m_apps.clear();
        for (const AppUse &u : used) {
            if (m_apps.size() == 4) break;
            if (u.group.id.isEmpty() || u.mem < 32LL * 1024 * 1024) continue;
            m_apps << QVariantMap{{"key", u.group.key()}, {"name", nameOf(u)}, {"kind", u.group.kind}, {"mem", double(u.mem)},
                                  {"memText", zirah::memorySize(u.mem)}, {"cpuText", pct(u.cpu)}};
        }
        const QList<Cause> found = doctor::speed::causes(first, s, used, names);
        m_causes.clear();
        for (const Cause &c : found)
            m_causes << QVariantMap{{"id", c.id}, {"title", c.title}, {"text", c.text}, {"tone", c.tone},
                                    {"how", howMuch(c, found)}, {"actions", c.actions}};
        glanceFrom(first, s, &used, &found);
    }
    emit sampled();
}

void SpeedCheck::glanceFrom(const Sample &a, const Sample &b, const QList<AppUse> *usedAlready, const QList<Cause> *foundAlready)
{
    const Point p = pointBetween(a, b);
    QVariantList cpu, mem;
    for (qsizetype i = qMax<qsizetype>(0, m_points.size() - kGlancePoints); i < m_points.size(); ++i) {
        cpu << m_points.at(i).cpu;
        mem << m_points.at(i).mem;
    }
    // With no history yet: one reading now
    if (cpu.isEmpty()) { cpu << p.cpu; mem << p.mem; }
    loadBoxNames();
    const QList<AppUse> used = usedAlready ? *usedAlready : appsBetween(a, b);
    const QList<Cause> found = foundAlready ? *foundAlready : doctor::speed::causes(a, b, used, [this](const AppUse &u) { return nameOf(u); });
    bool busy = false;
    for (const Cause &c : found) busy = busy || c.tone == QLatin1String("warn") || c.share >= 10;
    QString foot = tr("Nothing is working hard.");
    for (const AppUse &u : used) {
        if (u.group.id.isEmpty() || u.group.kind == QLatin1String("service") || u.group.kind == QLatin1String("process")) continue;
        if (u.mem >= 256LL * 1024 * 1024) foot = tr("%1 uses the most memory.").arg(nameOf(u));
        break;
    }
    setGlance({{"tone", busy ? "warn" : "ok"}, {"toneText", busy ? tr("A bit busy") : tr("Fine", "result")}, {"foot", foot},
               {"cpu", cpu}, {"mem", mem}, {"cpuNow", qRound(cpu.last().toDouble())}, {"memNow", qRound(mem.last().toDouble())}});
}

void SpeedCheck::refreshGlance()
{
    if (m_window.size() >= 2) { glanceFrom(m_window.first(), m_window.last()); return; }
    if (m_glancing) return;
    m_glancing = true;
    // Two quick readings half a second apart, away from the window's thread
    using Pair = QPair<Sample, Sample>;
    auto *w = new QFutureWatcher<Pair>(this);
    connect(w, &QFutureWatcher<Pair>::finished, this, [this, w] {
        w->deleteLater();
        m_glancing = false;
        if (m_window.size() < 2) glanceFrom(w->result().first, w->result().second);
    });
    w->setFuture(QtConcurrent::run([] {
        Sample a = collect();
        QThread::msleep(500);
        return Pair(a, collect());
    }));
}

// ---- the check-up: two readings, three seconds apart ----

void SpeedCheck::checkUp()
{
    if (checking()) return;
    setChecking(true);
    const int run = ++m_checkRun;
    emit checkUpProgress(tr("Reading the processor and memory"), 0.1);
    auto *w = new QFutureWatcher<Sample>(this);
    connect(w, &QFutureWatcher<Sample>::finished, this, [this, w, run] {
        w->deleteLater();
        if (run != m_checkRun) return;
        m_checkFirst = w->result();
        emit checkUpProgress(tr("Watching for a few seconds"), 0.4);
        disconnect(&m_checkWait, nullptr, this, nullptr);
        connect(&m_checkWait, &QTimer::timeout, this, [this, run] {
            auto *w2 = new QFutureWatcher<Sample>(this);
            connect(w2, &QFutureWatcher<Sample>::finished, this, [this, w2, run] {
                w2->deleteLater();
                if (run != m_checkRun) return;
                loadBoxNames();
                const Sample b = w2->result();
                const QList<AppUse> used = appsBetween(m_checkFirst, b);
                QVariantList fine;
                const QVariantList found = findings(m_checkFirst, b, used, [this](const AppUse &u) { return nameOf(u); }, &fine);
                glanceFrom(m_checkFirst, b, &used);
                m_checkFirst = Sample();
                emit checkUpProgress(tr("Done"), 1);
                finishCheckUp(found, fine);
            });
            w2->setFuture(QtConcurrent::run([] { return collect(); }));
        });
        m_checkWait.start(3000);
    });
    w->setFuture(QtConcurrent::run([] { return collect(); }));
}

void SpeedCheck::stopCheckUp()
{
    if (!checking()) return;
    ++m_checkRun;
    m_checkWait.stop();
    m_checkFirst = Sample();
    finishCheckUp({}, {});     // nothing is known from one reading
}

// ---- what it can do ----

void SpeedCheck::act(const QString &name)
{
    if (name == QLatin1String("saver-off")) saverOff();
    else if (name == QLatin1String("cool-tips")) {
        DoctorApp::instance()->go(QStringLiteral("speed"));
        setCoolTips(true);
    }
}

// Battery saver came on by itself at the low mark: back to the mode the person
// chose for the battery, until the charger is in (zirah-power-helper, which
// Control Panel › Power & Battery uses; it asks no password at the computer)
void SpeedCheck::saverOff()
{
    if (m_busy) return;
    QString mode, chosen;
    QFile conf(QStringLiteral("/var/lib/zirah/power.conf"));
    if (conf.open(QIODevice::ReadOnly))
        for (const QByteArray &l : conf.read(8192).split('\n')) {
            if (l.startsWith("mode-battery=")) mode = QString::fromLatin1(l.mid(13).trimmed());
            else if (l.startsWith("mode=")) chosen = QString::fromLatin1(l.mid(5).trimmed());
        }
    if (mode.isEmpty() || mode == QLatin1String("power-saver")) mode = chosen == QLatin1String("performance") ? chosen : QStringLiteral("balanced");
    m_busy = true;
    emit busyChanged();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        m_busy = false;
        emit busyChanged();
        if (st == QProcess::NormalExit && code == 0) {
            LogBook::instance()->record(QJsonObject{{"title", tr("Battery saver off until charging")},
                                                    {"text", tr("It comes on by itself again next time the battery is low.")}});
            DoctorApp::instance()->say(tr("Battery saver is off until the computer is charged."));
            emit fixed(QStringLiteral("speed.saver"));
            if (watching()) tick();
            else refreshGlance();
        } else if (code != 126 && code != 127) {
            const QString why = QString::fromUtf8(p->readAllStandardError()).trimmed();
            DoctorApp::instance()->say(why.isEmpty() ? tr("Battery saver couldn’t be turned off.") : why);
        }
    });
    p->start(QStringLiteral("pkexec"), {QStringLiteral("/usr/libexec/zirah/zirah-power-helper"), QStringLiteral("on-battery"), QStringLiteral("mode"), mode});
}
