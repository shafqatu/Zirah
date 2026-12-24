// SPDX-License-Identifier: GPL-3.0-or-later
#include "startup.h"
#include "doctorapp.h"
#include "findings.h"
#include "logbook.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDate>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QtConcurrent>

using namespace doctor::starts;

static StartupCheck *g_startup = nullptr;

namespace
{
const QString kHelper = QStringLiteral("/usr/libexec/zirah/zirah-doctor-helper");

QByteArray readSmall(const QString &path, qint64 max = 256 * 1024)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(max) : QByteArray();
}

qint64 num(const QJsonObject &o, const char *key) { return qint64(o.value(QLatin1String(key)).toDouble()); }

// A Lockers box's app at sign-in starts its box too (Exec=zirah-box run BOX …, src/lockers/boxes.cpp)
QString boxOf(const QString &exec)
{
    static const QRegularExpression run(QStringLiteral("^(?:\\S*/)?zirah-box\\s+run\\s+(\\S+)"));
    const auto m = run.match(exec);
    return m.hasMatch() ? m.captured(1) : QString();
}

// A drive by the name people gave its folder: /mnt/old nas → "old nas"
QString driveName(const QString &mount) { return mount.section(u'/', -1, -1, QString::SectionSkipEmpty); }

QString findingIdOf(const QString &mount)
{
    QString unit = unitForMount(mount);
    unit.chop(6);   // ".mount"
    return QStringLiteral("startup.wait.") + unit;
}
}

StartupCheck::StartupCheck(QObject *parent) : DoctorArea(QStringLiteral("startup"), parent) {}

StartupCheck *StartupCheck::instance()
{
    if (!g_startup) g_startup = new StartupCheck(qApp);
    QJSEngine::setObjectOwnership(g_startup, QJSEngine::CppOwnership);
    return g_startup;
}

int StartupCheck::appsOn() const
{
    int n = 0;
    for (const zirah::autostart::Entry &e : m_entries) n += e.on;
    return n;
}

QString StartupCheck::secondsText(qint64 ms) const
{
    if (ms < 0) return {};
    const double s = ms / 1000.0;
    return QLocale().toString(s, 'f', s < 9.95 ? 1 : 0) + QStringLiteral(" s");
}

QString StartupCheck::dayWords(qint64 when) const
{
    const QDate d = QDateTime::fromSecsSinceEpoch(when).date();
    return QLocale().toString(d, d.year() == QDate::currentDate().year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
}

// ---- reading (away from the window's thread: it asks systemd and walks folders) ----

StartupCheck::Read StartupCheck::readAll()
{
    Read r;
    r.starts = load();
    // This start, if its note isn't written yet (the timer writes it a few minutes after
    // sign-in): shown, not kept, so the note stays systemd's own once the start is over
    const QString boot = QString::fromLatin1(readSmall(QStringLiteral("/proc/sys/kernel/random/boot_id"), 64)).trimmed();
    if (!boot.isEmpty() && (r.starts.isEmpty() || r.starts.first().toObject().value(QLatin1String("boot")).toString() != boot)) {
        bool kept = false;
        for (const QJsonValue &v : r.starts) kept = kept || v.toObject().value(QLatin1String("boot")).toString() == boot;
        if (!kept) {
            const Facts f = readFacts();
            if (f.finish > 0) r.starts = added(r.starts, entryOf(f, boot));
            else r.stillStarting = true;
        }
    }
    r.log = parseStartsLog(QString::fromUtf8(readSmall(QStringLiteral("/var/lib/zirah-updated/starts.log"), 1024 * 1024)));
    r.fstab = parseFstab(QString::fromUtf8(readSmall(QStringLiteral("/etc/fstab"))));
    r.entries = zirah::autostart::list();
    // systemd's own description of the units that took longest, for the ones Doctor has no words of its own for
    QDBusConnection bus = QDBusConnection::systemBus();
    if (bus.isConnected() && !r.starts.isEmpty()) {
        for (const QJsonValue &b : r.starts.first().toObject().value(QLatin1String("blame")).toArray()) {
            const QString unit = b.toObject().value(QLatin1String("unit")).toString();
            QDBusMessage get = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                              QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("GetUnit"));
            get << unit;
            const QDBusMessage path = bus.call(get, QDBus::Block, 1500);
            if (path.type() != QDBusMessage::ReplyMessage || path.arguments().isEmpty()) continue;
            QDBusMessage prop = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), path.arguments().first().value<QDBusObjectPath>().path(),
                                                               QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
            prop << QStringLiteral("org.freedesktop.systemd1.Unit") << QStringLiteral("Description");
            const QDBusMessage d = bus.call(prop, QDBus::Block, 1500);
            if (d.type() == QDBusMessage::ReplyMessage && !d.arguments().isEmpty())
                r.descriptions.insert(unit, d.arguments().first().value<QDBusVariant>().variant().toString());
        }
    }
    return r;
}

void StartupCheck::refresh()
{
    if (m_reading) return;
    m_reading = true;
    emit changed();
    auto *w = new QFutureWatcher<Read>(this);
    connect(w, &QFutureWatcher<Read>::finished, this, [this, w] {
        w->deleteLater();
        m_reading = false;
        apply(w->result());
    });
    w->setFuture(QtConcurrent::run(&StartupCheck::readAll));
}

void StartupCheck::apply(const Read &r)
{
    m_starts = r.starts;
    m_log = r.log;
    m_fstab = r.fstab;
    m_entries = r.entries;
    m_descriptions = r.descriptions;
    m_stillStarting = r.stillStarting;
    m_slower = whySlower(m_starts, m_log);

    // ---- the newest start, step by step ----
    m_latest.clear();
    if (!m_starts.isEmpty()) {
        const QJsonObject e = m_starts.first().toObject();
        const qint64 total = num(e, "total"), when = num(e, "when");
        const int secs = qMax(1, int(qRound(total / 1000.0)));
        QString text = tr("From the power button to your desktop.");
        if (num(e, "unlock") > 0) text += u' ' + tr("The seconds you spend typing your disk password aren’t counted.");
        if (num(e, "atLogin") > 0)
            text += u' ' + (num(e, "unlock") > 0 ? tr("Nor is the time the login screen waits for you.")
                                                 : tr("The time the login screen waits for you isn’t counted."));
        // "This morning, step by step"
        const QDateTime at = QDateTime::fromSecsSinceEpoch(when);
        const QDate today = QDate::currentDate();
        const int hour = at.time().hour();
        QString part;
        if (at.date() == today)
            part = hour < 5 ? tr("Last night, step by step") : hour < 12 ? tr("This morning, step by step")
                 : hour < 18 ? tr("This afternoon, step by step") : tr("This evening, step by step");
        else if (at.date() == today.addDays(-1)) part = tr("Yesterday, step by step");
        else part = tr("On %1, step by step").arg(dayWords(when));
        QVariantList steps;
        const auto step = [&](const char *key, const QString &name, const char *hue) {
            const qint64 ms = num(e, key);
            if (ms > 0) steps << QVariantMap{{"key", QLatin1String(key)}, {"name", name}, {"ms", double(ms)}, {"text", secondsText(ms)}, {"hue", QLatin1String(hue)}};
        };
        step("firmware", tr("Firmware"), "disk");
        step("loader", tr("Boot loader"), "updates");
        step("zirah", tr("Zirah starts"), "safety");
        step("signin", tr("Signing in"), "net");
        m_latest = {{"title", secs == 1 ? tr("Start-up takes 1 second") : tr("Start-up takes %1 seconds").arg(secs)},
                    {"text", text}, {"total", double(total)}, {"seconds", secs}, {"part", part}, {"steps", steps},
                    {"when", when}, {"version", e.value(QLatin1String("version")).toString()},
                    {"signinKnown", num(e, "signin") >= 0}, {"stillStarting", m_stillStarting}};
    } else {
        m_latest = {{"stillStarting", m_stillStarting}};
    }

    // ---- the last ten, oldest first ----
    m_history.clear();
    const int n = int(qMin<qsizetype>(10, m_starts.size()));
    for (int i = n - 1; i >= 0; --i) {
        const QJsonObject e = m_starts.at(i).toObject();
        m_history << QVariantMap{{"seconds", qRound(num(e, "total") / 1000.0)}, {"day", dayWords(num(e, "when"))}, {"slow", i < m_slower.count}};
    }
    // ---- getting slower, and why ----
    if (m_slower.count > 0) {
        const QString since = dayWords(m_slower.since);
        if (m_slower.kind == QLatin1String("app")) m_slowerText = tr("Slower since %1, when %2 was set to start at sign-in.").arg(since, m_slower.name);
        else if (m_slower.kind == QLatin1String("drive")) m_slowerText = tr("Slower since %1, when the drive at %2 stopped answering.").arg(since, m_slower.name);
        else if (m_slower.kind == QLatin1String("update")) m_slowerText = tr("Slower since %1, when Zirah %2 came.").arg(since, m_slower.name);
        else if (m_slower.kind == QLatin1String("unit")) m_slowerText = tr("Slower since %1: “%2” takes longer.").arg(since, plainUnit(m_slower.name, m_descriptions.value(m_slower.name)));
        else m_slowerText = tr("Slower since %1.").arg(since);
    } else if (m_starts.size() >= 3) {
        m_slowerText = tr("About the same each time.");
    } else {
        m_slowerText = tr("Each start is noted from now on, so there’s more to compare after a few.");
    }

    // ---- network drives that held the start up ----
    m_waits.clear();
    if (!m_starts.isEmpty()) {
        const QJsonObject e = m_starts.first().toObject();
        for (const Mount &m : m_fstab) {
            if (!m.network || !m.waits) continue;
            for (const QJsonValue &v : e.value(QLatin1String("waits")).toArray()) {
                const QJsonObject w = v.toObject();
                if (w.value(QLatin1String("mount")).toString() != m.mount) continue;
                const qint64 ms = num(w, "ms");
                const bool ok = w.value(QLatin1String("ok")).toBool();
                if (ms < 3000 && (ok || ms < 1000)) continue;   // it didn't slow the start
                // How many starts in a row it didn't answer
                int missed = 0;
                for (const QJsonValue &s : m_starts) {
                    bool gone = false;
                    for (const QJsonValue &x : s.toObject().value(QLatin1String("waits")).toArray())
                        gone = gone || (x.toObject().value(QLatin1String("mount")).toString() == m.mount && !x.toObject().value(QLatin1String("ok")).toBool());
                    if (!gone) break;
                    ++missed;
                }
                const QString name = driveName(m.mount), host = hostOf(m);
                const QString who = host.isEmpty() ? name : tr("%1 (%2)").arg(name, host);
                const QString secs = secondsText(ms);
                QString text;
                if (ok) text = tr("Zirah waits for %1 at every start, before you can sign in.").arg(who);
                else if (missed <= 1) text = tr("Zirah waits for %1 at every start. It didn’t answer this time.").arg(who);
                else text = tr("Zirah waits for %1 at every start. It hasn’t answered at the last %2 starts.").arg(who).arg(missed);
                m_waits << QVariantMap{{"id", findingIdOf(m.mount)}, {"mount", m.mount}, {"name", name}, {"host", host}, {"seconds", secs},
                                       {"title", ok ? tr("Waits %1 for %2").arg(secs, name) : tr("Waits %1 for a drive that’s gone").arg(secs)},
                                       {"text", text}, {"gone", !ok}};
            }
        }
    }

    // ---- what took longest ----
    m_slowest.clear();
    if (!m_starts.isEmpty()) {
        const QJsonArray blame = m_starts.first().toObject().value(QLatin1String("blame")).toArray();
        double most = 1;
        for (const QJsonValue &b : blame) most = qMax(most, b.toObject().value(QLatin1String("ms")).toDouble());
        for (const QJsonValue &b : blame) {
            if (m_slowest.size() == 5) break;
            const QString unit = b.toObject().value(QLatin1String("unit")).toString();
            const double ms = b.toObject().value(QLatin1String("ms")).toDouble();
            if (ms < 500) break;
            m_slowest << QVariantMap{{"unit", unit}, {"words", plainUnit(unit, m_descriptions.value(unit))}, {"ms", ms},
                                     {"text", secondsText(qint64(ms))}, {"share", ms / most}};
        }
    }
    buildApps();
    refreshGlance();
    emit changed();

    if (m_checkWanted) {
        m_checkWanted = false;
        QVariantList fine;
        const QVariantList found = findings(&fine);
        emit checkUpProgress(tr("Done"), 1);
        finishCheckUp(found, fine);
    }
}

void StartupCheck::buildApps()
{
    // Each app's processor time at the newest start it ran in
    QHash<QString, qint64> newest, earlier;
    for (int i = 0; i < m_starts.size(); ++i)
        for (const QJsonValue &a : m_starts.at(i).toObject().value(QLatin1String("apps")).toArray()) {
            const QString file = a.toObject().value(QLatin1String("file")).toString();
            const qint64 cpu = num(a.toObject(), "cpu");
            if (cpu < 0) continue;
            if (i == 0) newest.insert(file, cpu);
            else if (!earlier.contains(file)) earlier.insert(file, cpu);
        }
    struct Row { QVariantMap row; bool on; qint64 cost; };
    QList<Row> rows;
    for (const zirah::autostart::Entry &e : m_entries) {
        const QString box = boxOf(e.exec);
        const qint64 cost = e.on ? newest.value(e.file, -1) : -1;
        const qint64 was = newest.value(e.file, earlier.value(e.file, -1));
        QString costText = cost >= 0 ? secondsText(cost) : !e.on && was >= 0 ? tr("was %1").arg(secondsText(was)) : QString();
        QString appId = e.file;
        appId.chop(8);   // ".desktop"
        // A Zirah app's own helper (org.zirah.Jobs.Agent) shows the app's icon (org.zirah.Jobs)
        const QStringList parts = appId.split(u'.');
        const QString iconApp = appId.startsWith(QLatin1String("org.zirah.")) && parts.size() > 3 ? parts.mid(0, 3).join(u'.') : appId;
        rows << Row{QVariantMap{{"file", e.file}, {"appId", appId}, {"iconApp", iconApp}, {"icon", e.icon}, {"name", e.name},
                                {"where", !box.isEmpty() ? tr("In the %1 box, which starts with it").arg(box) : e.comment},
                                {"cost", costText}, {"costMs", double(cost)}, {"on", e.on}, {"box", box}, {"system", e.system}},
                    e.on, cost};
    }
    // The ones that start, the busiest first; then the ones switched off
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) { return a.on != b.on ? a.on : a.cost > b.cost; });
    m_apps.clear();
    for (const Row &r : rows) m_apps << r.row;
}

// ---- the check-up ----

QVariantList StartupCheck::findings(QVariantList *fine) const
{
    QVariantList out;
    for (const QVariant &v : m_waits) {
        const QVariantMap w = v.toMap();
        out << doctor::finding(w.value("id").toString(), QStringLiteral("startup"), QStringLiteral("warn"), w.value("title").toString(),
                               w.value("text").toString(), 60,
                               {doctor::action(QStringLiteral("do:startup:wait-less:") + w.value("mount").toString(), tr("Don’t wait for it"), true)});
    }
    if (m_slower.count > 0) {
        const QString text = m_slowerText + u' '
                             + tr("It takes about %1 now, and took %2 before.").arg(secondsText(m_slower.after), secondsText(m_slower.before));
        out << doctor::finding(QStringLiteral("startup.slower"), QStringLiteral("startup"), QStringLiteral("info"), tr("Start-up got slower"), text, 25,
                               {doctor::action(QStringLiteral("go:startup"), tr("See what slows it"))});
    }
    // A sign-in app that keeps the processor busy for five seconds or more each time
    for (const QVariant &v : m_apps) {
        const QVariantMap a = v.toMap();
        if (!a.value("on").toBool() || a.value("costMs").toDouble() < 5000) continue;
        const QString file = a.value("file").toString();
        out << doctor::finding(QStringLiteral("startup.app.") + a.value("appId").toString(), QStringLiteral("startup"), QStringLiteral("info"),
                               tr("%1 is busy for %2 at each sign-in").arg(a.value("name").toString(), a.value("cost").toString()),
                               tr("It starts every time you sign in. Switched off, it still opens when you ask for it."), 20,
                               {doctor::action(QStringLiteral("do:startup:off:") + file, tr("Don’t start it at sign-in")),
                                doctor::action(QStringLiteral("go:startup"), tr("See all"))});
    }
    if (fine) {
        if (!m_starts.isEmpty() && m_slower.count == 0)
            *fine << doctor::fine(QStringLiteral("startup"), tr("Start-up %1").arg(secondsText(num(m_starts.first().toObject(), "total"))));
        const int on = appsOn();
        if (m_waits.isEmpty() && on > 0)
            *fine << doctor::fine(QStringLiteral("startup"), on == 1 ? tr("1 app starts when you sign in") : tr("%n apps start when you sign in", nullptr, on));
    }
    return out;
}

void StartupCheck::checkUp()
{
    if (checking()) return;
    setChecking(true);
    emit checkUpProgress(tr("Reading how the last starts went"), 0.2);
    m_checkWanted = true;
    if (!m_reading) refresh();
}

void StartupCheck::stopCheckUp()
{
    if (!checking() || !m_checkWanted) return;
    // Whatever was read already, or nothing
    m_checkWanted = false;
    QVariantList fine;
    finishCheckUp(m_starts.isEmpty() ? QVariantList() : findings(&fine), fine);
}

void StartupCheck::refreshGlance()
{
    // No tile of its own on the home page: the Speed tile's neighbour in the check-up's rows
    QVariantMap g{{"tone", m_waits.isEmpty() && m_slower.count == 0 ? "ok" : "warn"},
                  {"toneText", m_waits.isEmpty() && m_slower.count == 0 ? tr("Fine", "result") : tr("Worth a look")}};
    if (!m_starts.isEmpty()) {
        const int on = appsOn();
        const QString secs = secondsText(num(m_starts.first().toObject(), "total"));
        g.insert("foot", on == 1 ? tr("%1; 1 app starts when you sign in").arg(secs) : tr("%1; %n apps start when you sign in", nullptr, on).arg(secs));
        g.insert("seconds", qRound(num(m_starts.first().toObject(), "total") / 1000.0));
    } else {
        g.insert("tone", "none");
        g.insert("toneText", tr("Not known yet"));
        g.insert("foot", tr("Each start is noted from now on."));
    }
    setGlance(g);
}

// ---- what it can do ----

void StartupCheck::act(const QString &name)
{
    const QString what = name.section(u':', 0, 0), rest = name.section(u':', 1);
    if (what == QLatin1String("wait-less")) waitLess(rest);
    else if (what == QLatin1String("off")) setOn(rest, false);
    else if (what == QLatin1String("on")) setOn(rest, true);
}

void StartupCheck::setOn(const QString &file, bool on)
{
    QString name = file;
    for (const zirah::autostart::Entry &e : m_entries)
        if (e.file == file) name = e.name;
    if (zirah::autostart::setOn(file, on) != zirah::autostart::Done::Ok) {
        DoctorApp::instance()->say(tr("That couldn’t be changed."));
        return;
    }
    LogBook *book = LogBook::instance();
    if (!on) {
        book->record(QJsonObject{{"title", tr("%1 no longer starts at sign-in").arg(name)},
                                 {"text", tr("It still opens when you ask for it.")},
                                 {"undo", QJsonObject{{"kind", "startup"}, {"file", file}}}});
        QString appId = file;
        appId.chop(8);
        emit fixed(QStringLiteral("startup.app.") + appId);
        DoctorApp::instance()->say(tr("%1 won’t start when you sign in. The Doctor’s log can undo it.").arg(name));
    } else {
        // Switched back on here: the log's note of switching it off is done with
        for (const QJsonValue &v : book->log().entries()) {
            const QJsonObject e = v.toObject(), u = e.value(QLatin1String("undo")).toObject();
            if (u.value(QLatin1String("kind")).toString() == QLatin1String("startup") && u.value(QLatin1String("file")).toString() == file
                && !e.contains(QLatin1String("undone")))
                book->log().markUndone(e.value(QLatin1String("id")).toString());
        }
        book->reload();
    }
    m_entries = zirah::autostart::list();
    buildApps();
    refreshGlance();
    emit changed();
}

void StartupCheck::waitLess(const QString &mount)
{
    if (m_busy || !mount.startsWith(u'/')) return;
    m_busy = true;
    emit changed();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, mount](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        m_busy = false;
        const QString name = driveName(mount);
        if (st == QProcess::NormalExit && code == 0) {
            LogBook::instance()->record(QJsonObject{{"title", tr("Start-up no longer waits for %1").arg(name)},
                                                    {"text", tr("If it answers while Zirah starts, it’s opened as before.")},
                                                    {"undo", QJsonObject{{"kind", "nofail"}, {"mount", mount}}}});
            DoctorApp::instance()->say(tr("Zirah won’t wait for %1 at start any more.").arg(name));
            emit fixed(findingIdOf(mount));
            refresh();
        } else {
            emit changed();
            if (code == 3) DoctorApp::instance()->say(tr("That drive isn’t in the system’s list of drives any more."));
            else if (code != 126 && code != 127) DoctorApp::instance()->say(tr("That couldn’t be changed."));   // 126: no password given
        }
    });
    p->start(QStringLiteral("pkexec"), {kHelper, QStringLiteral("wait-less"), mount});
}
