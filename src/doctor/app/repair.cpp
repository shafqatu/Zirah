// SPDX-License-Identifier: GPL-3.0-or-later
#include "repair.h"
#include "doctorapp.h"
#include "healthwords.h"
#include "logbook.h"
#include "opener.h"
#include "passwordwait.h"
#include "repairread.h"
#include "safetyread.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QStandardPaths>
#include <QUuid>
#include <QtConcurrent>

using namespace doctor::repair;

static RepairCheck *g_repair = nullptr;

namespace
{
QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 1024 * 1024) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

QString config() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation); }
QString state() { return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation); }

// A crash's few words, as Console says them
QString crashWords(int signal)
{
    if (signal == 6) return QCoreApplication::translate("RepairCheck", "Stopped itself after a problem");
    if (signal == 11 || signal == 7) return QCoreApplication::translate("RepairCheck", "Used memory it didn’t own");
    if (signal == 9) return QCoreApplication::translate("RepairCheck", "Stopped from outside");
    return QCoreApplication::translate("RepairCheck", "Stopped unexpectedly");
}

struct Read
{
    Look look;
    QVariantList shortcuts;
};

// Everything, off the window's thread
Read readAll()
{
    Read r;
    Look &l = r.look;
    l.now = QDateTime::currentSecsSinceEpoch();
    // Updates' own account (sealed Zirah only; a development build has no update service)
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Updates"), QStringLiteral("/org/zirah/Updates"),
                                                    QStringLiteral("org.zirah.Updates1"), QStringLiteral("Status"));
    const QDBusMessage reply = QDBusConnection::systemBus().call(m, QDBus::Block, 5000);
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty())
        l.updates = readUpdates(QJsonDocument::fromJson(reply.arguments().first().toString().toUtf8()).object());
    l.sealed = doctor::safety::isSealed();
    QFile starts(QStringLiteral("/var/lib/zirah-updated/starts.log"));
    if (!l.updates.previous.isEmpty() && starts.open(QIODevice::ReadOnly))
        l.previousFailed = failedStarts(QString::fromUtf8(starts.read(256 * 1024)), l.updates.previous);

    l.backup = readBackup(readJson(config() + QStringLiteral("/zirah/backup.json")), readJson(state() + QStringLiteral("/zirah/backup-status.json")));

    // This week's crashes, as Console lists them
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.start(QStringLiteral("coredumpctl"), {QStringLiteral("--json=short"), QStringLiteral("--no-pager"), QStringLiteral("-q"),
                                            QStringLiteral("--since"), QStringLiteral("-7d"), QStringLiteral("list")});
    if (p.waitForStarted(3000)) {
        if (p.waitForFinished(15000)) {
            l.crashesRead = true;
            l.crashes = byProgram(readCrashes(p.readAllStandardOutput().left(4 * 1024 * 1024), l.now - 7 * 86400));
            for (CrashGroup &g : l.crashes) {
                g.appId = zirah::appForProgram(g.exe);
                if (!g.appId.isEmpty()) g.app = zirah::appName(g.appId);
            }
        } else {
            p.kill();
            p.waitForFinished(1000);
        }
    }
    QFile receiver(qEnvironmentVariable("ZIRAH_PROBLEMS_RECEIVER_FILE", QStringLiteral("/usr/share/zirah/problems/receiver")));
    if (receiver.open(QIODevice::ReadOnly)) {
        const QString url = QString::fromUtf8(receiver.readLine(1024)).trimmed();
        l.reports = url.startsWith(QLatin1String("https://")) || url.startsWith(QLatin1String("http://"));
    }

    // Shortcuts the person (or an app's installer) left that lead nowhere now
    const QString desk = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    const QString home = QDir::homePath();
    l.shortcuts = brokenShortcuts(
        {QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/applications"), desk}, desk,
        [](const QString &program) {
            if (program.startsWith(u'/')) return QFileInfo(program).isExecutable();
            return !QStandardPaths::findExecutable(program).isEmpty();
        },
        [&home](const QString &id) {
            return QFileInfo::exists(home + QStringLiteral("/.local/share/flatpak/app/") + id) || QFileInfo::exists(QStringLiteral("/var/lib/flatpak/app/") + id);
        });
    for (const Shortcut &s : std::as_const(l.shortcuts))
        r.shortcuts << QVariantMap{{QStringLiteral("name"), s.name}, {QStringLiteral("path"), s.path}, {QStringLiteral("program"), s.program},
                                   {QStringLiteral("onDesktop"), s.onDesktop}};
    return r;
}
}

RepairCheck::RepairCheck(QObject *parent) : DoctorArea(QStringLiteral("repair"), parent) {}

RepairCheck *RepairCheck::instance()
{
    if (!g_repair) g_repair = new RepairCheck(qApp);
    QJSEngine::setObjectOwnership(g_repair, QJSEngine::CppOwnership);
    return g_repair;
}

void RepairCheck::look(bool forCheckUp)
{
    m_forCheckUp = m_forCheckUp || forCheckUp;
    if (m_busy) return;
    m_busy = true;
    emit changed();
    auto *w = new QFutureWatcher<Read>(this);
    connect(w, &QFutureWatcher<Read>::finished, this, [this, w] {
        w->deleteLater();
        const Read r = w->result();
        const Look &l = r.look;
        const Updates &u = l.updates;
        QVariantList copies;
        for (const Slot &s : u.copies) {
            const Span span = ran(u.history, s.version);
            copies << QVariantMap{{QStringLiteral("letter"), s.letter}, {QStringLiteral("version"), s.version}, {QStringLiteral("state"), s.state},
                                  {QStringLiteral("running"), s.state == QLatin1String("in-use") || (s.version == u.current && !s.version.isEmpty())},
                                  {QStringLiteral("from"), span.from}, {QStringLiteral("to"), span.to}};
        }
        m_updates = {{QStringLiteral("here"), u.here}, {QStringLiteral("current"), u.current}, {QStringLiteral("previous"), u.previous},
                     {QStringLiteral("available"), u.available}, {QStringLiteral("ready"), u.ready}, {QStringLiteral("security"), u.security},
                     {QStringLiteral("lastCheck"), u.lastCheck}, {QStringLiteral("state"), u.state}, {QStringLiteral("wentBack"), u.wentBack},
                     {QStringLiteral("userWentBack"), u.userWentBack}, {QStringLiteral("previousFailed"), l.previousFailed},
                     {QStringLiteral("error"), u.error}, {QStringLiteral("copies"), copies}};
        m_sealed = l.sealed;
        m_backup = {{QStringLiteral("setUp"), l.backup.setUp}, {QStringLiteral("enabled"), l.backup.enabled}, {QStringLiteral("last"), l.backup.last},
                    {QStringLiteral("error"), l.backup.error}, {QStringLiteral("kind"), l.backup.kind},
                    {QStringLiteral("lastText"), l.backup.last > 0 ? whenWords(l.backup.last, l.now) : QString()}};
        m_crashes.clear();
        for (const CrashGroup &g : l.crashes)
            m_crashes << QVariantMap{{QStringLiteral("program"), g.program}, {QStringLiteral("app"), g.app.isEmpty() ? g.program : g.app},
                                     {QStringLiteral("appId"), g.appId}, {QStringLiteral("times"), g.times}, {QStringLiteral("last"), g.last},
                                     {QStringLiteral("words"), crashWords(g.signal)}, {QStringLiteral("pid"), g.pid},
                                     {QStringLiteral("canReport"), l.reports && g.core && g.signal != 9}};
        m_crashesRead = l.crashesRead;
        m_reports = l.reports;
        m_shortcuts = r.shortcuts;
        m_findings = findings(l);
        m_fine = fine(l);
        setGlance(doctor::repair::glance(l));
        m_busy = false;
        m_read = true;
        emit changed();
        if (m_forCheckUp) {
            m_forCheckUp = false;
            finishCheckUp(m_findings, m_fine);
        }
    });
    w->setFuture(QtConcurrent::run(readAll));
}

void RepairCheck::checkUp()
{
    setChecking(true);
    emit checkUpProgress(tr("Asking Updates and Backup, and reading this week’s crashes"), -1);
    look(true);
}

void RepairCheck::stopCheckUp()
{
    if (!m_forCheckUp) return;
    m_forCheckUp = false;
    finishCheckUp(m_findings, m_fine);
}

void RepairCheck::refreshGlance() { look(false); }

void RepairCheck::act(const QString &name)
{
    if (name == QLatin1String("backup")) {
        // Backup's own way of starting at once; without a backup set up, its page asks where to
        const bool ready = m_backup.value(QStringLiteral("setUp")).toBool();
        diskhealth::backUpNow();
        if (ready) DoctorApp::instance()->say(tr("Backing up now. Backup shows how far it is."));
    } else if (name.startsWith(QLatin1String("report:"))) {
        const qint64 pid = name.section(u':', 1).toLongLong();
        for (const QVariant &v : std::as_const(m_crashes)) {
            const QVariantMap c = v.toMap();
            if (c.value(QStringLiteral("pid")).toLongLong() != pid || !c.value(QStringLiteral("canReport")).toBool()) continue;
            // The report is Problems' (it shows what goes before anything is sent)
            QStringList args{QStringLiteral("--crash"), QString::number(pid)};
            if (!c.value(QStringLiteral("appId")).toString().isEmpty()) args << QStringLiteral("--app") << c.value(QStringLiteral("appId")).toString();
            if (!c.value(QStringLiteral("app")).toString().isEmpty()) args << QStringLiteral("--name") << c.value(QStringLiteral("app")).toString();
            if (!QProcess::startDetached(QStringLiteral("zirah-problems"), args)) DoctorApp::instance()->say(tr("Problems isn’t here, so it can’t be reported."));
            return;
        }
    } else if (name == QLatin1String("updates")) {
        DoctorApp::instance()->openSettings(QStringLiteral("updates"));
    }
}

void RepairCheck::goBack()
{
    if (m_goingBack) return;
    m_goingBack = true;
    emit changed();
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Updates"), QStringLiteral("/org/zirah/Updates"),
                                                    QStringLiteral("org.zirah.Updates1"), QStringLiteral("GoBack"));
    // An administrator's password first (polkit org.zirah.updates.goback), then the service restarts the computer
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        m_goingBack = false;
        emit changed();
        const QDBusPendingReply<> r = *w;
        if (!r.isError()) {
            DoctorApp::instance()->say(tr("Restarting into Zirah %1…").arg(m_updates.value(QStringLiteral("previous")).toString()));
            return;
        }
        const QString name = r.error().name();
        QString why;
        if (name.contains(QLatin1String("AccessDenied")) || name.contains(QLatin1String("PolicyKit")) || name.contains(QLatin1String("NotAuthorized")))
            why = tr("That needs an administrator’s password.");
        else if (name.contains(QLatin1String("ServiceUnknown")) || name.contains(QLatin1String("NameHasNoOwner")))
            why = tr("Zirah’s update service isn’t running.");
        else if (name.contains(QLatin1String("NoReply")) || name.contains(QLatin1String("Timeout")))
            why = tr("The update service didn’t answer.");
        else
            why = r.error().message().left(200);
        DoctorApp::instance()->say(why);
        look(false);
    });
}

void RepairCheck::removeShortcuts()
{
    if (m_removing || m_shortcuts.isEmpty()) return;
    m_removing = true;
    const QVariantList list = m_shortcuts;
    const QString entryId = QUuid::createUuid().toString(QUuid::WithoutBraces).left(13);
    const QString logDir = LogBook::instance()->log().dir();
    struct Outcome
    {
        QJsonArray items;
        QStringList why;
    };
    auto *w = new QFutureWatcher<Outcome>(this);
    connect(w, &QFutureWatcher<Outcome>::finished, this, [this, w, entryId] {
        w->deleteLater();
        const Outcome o = w->result();
        m_removing = false;
        const int n = int(o.items.size());
        if (n > 0) {
            const QString until = QLocale().toString(QDate::currentDate().addDays(30), QStringLiteral("d MMM"));
            LogBook::instance()->record(QJsonObject{
                {"id", entryId},
                {"title", n == 1 ? tr("Removed a shortcut that led nowhere") : tr("Removed %n shortcuts that led nowhere", nullptr, n)},
                {"text", tr("Held until %1; Undo brings them back.").arg(until)},
                {"from", QStringLiteral("repair")}, {"items", o.items}, {"undo", QJsonObject{{"kind", QStringLiteral("items")}}}});
        }
        QString said = n == 1 ? tr("1 shortcut removed; Undo is in Doctor’s log.") : n > 1 ? tr("%n shortcuts removed; Undo is in Doctor’s log.", nullptr, n) : QString();
        if (!o.why.isEmpty()) said = (said.isEmpty() ? QString() : said + u' ') + o.why.first();
        if (!said.isEmpty()) DoctorApp::instance()->say(said);
        if (o.why.isEmpty()) emit fixed(QStringLiteral("updates.shortcuts"));
        look(false);
    });
    w->setFuture(QtConcurrent::run([list, entryId, logDir] {
        Outcome o;
        doctor::Log log(logDir);
        for (const QVariant &v : list) {
            const QVariantMap s = v.toMap();
            QJsonObject item{{"name", tr("Shortcut “%1”").arg(s.value(QStringLiteral("name")).toString())}};
            QString why;
            if (log.hold(entryId, s.value(QStringLiteral("path")).toString(), item, &why)) o.items.append(item);
            else o.why << tr("“%1” stayed: %2").arg(s.value(QStringLiteral("name")).toString(), why);
        }
        return o;
    }));
}
