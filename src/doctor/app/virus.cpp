// SPDX-License-Identifier: GPL-3.0-or-later
#include "virus.h"
#include "doctorapp.h"
#include "findings.h"
#include "viruscheck.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QStandardPaths>

using namespace zirah::viruses;

static VirusScan *g_virus = nullptr;

namespace
{
QString settingsFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/doctor.json"); }
QString downloads() { return QStandardPaths::writableLocation(QStandardPaths::DownloadLocation); }
QString number(qint64 n) { return QLocale().toString(n); }

// What a check found, as Virus check says it: never "safe", at most "No known virus found"
QString resultWords(const Check &c, QString *tone)
{
    const int open = qMax(0, c.known - c.away);
    if (c.known == 0) { *tone = QStringLiteral("ok"); return c.stopped ? QCoreApplication::translate("VirusScan", "Stopped; no known virus so far") : QCoreApplication::translate("VirusScan", "No known virus found"); }
    if (open == 0) { *tone = QStringLiteral("info"); return c.known == 1 ? QCoreApplication::translate("VirusScan", "1 known virus, locked away") : QCoreApplication::translate("VirusScan", "%n known viruses, locked away", nullptr, c.known); }
    *tone = QStringLiteral("bad");
    return open == 1 ? QCoreApplication::translate("VirusScan", "1 known virus found") : QCoreApplication::translate("VirusScan", "%n known viruses found", nullptr, open);
}
}

VirusScan::VirusScan(QObject *parent) : DoctorArea(QStringLiteral("virus"), parent)
{
    m_inside = downloadsInCheckUp();
}

bool VirusScan::running() const { return m_checker != nullptr; }

VirusScan *VirusScan::instance()
{
    if (!g_virus) g_virus = new VirusScan(qApp);
    QJSEngine::setObjectOwnership(g_virus, QJSEngine::CppOwnership);
    return g_virus;
}

bool VirusScan::downloadsInCheckUp()
{
    QFile f(settingsFile());
    if (!f.open(QIODevice::ReadOnly) || f.size() > 64 * 1024) return true;
    const QJsonObject v = QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("virus")).toObject();
    return v.value(QLatin1String("downloads")).toBool(true);
}

void VirusScan::setInsideCheckUp(bool on)
{
    if (on == m_inside) return;
    // Its own key; the monthly check-up's and the rest stay as they are
    const QString path = settingsFile();
    QFile in(path);
    QJsonObject all;
    if (in.open(QIODevice::ReadOnly) && in.size() <= 64 * 1024) all = QJsonDocument::fromJson(in.readAll()).object();
    in.close();
    all.insert(QStringLiteral("virus"), QJsonObject{{QStringLiteral("downloads"), on}});
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { DoctorApp::instance()->say(tr("That couldn’t be saved.")); return; }
    f.write(QJsonDocument(all).toJson());
    if (!f.commit()) { DoctorApp::instance()->say(tr("That couldn’t be saved.")); return; }
    m_inside = on;
    emit changed();
}

void VirusScan::readChecks()
{
    m_addon = engineHere();
    const QList<Check> all = lastChecks();
    const QString dl = QDir(downloads()).absolutePath(), home = QDir::homePath();
    m_recent.clear();
    m_last.clear();
    m_downloadsIn.clear();
    m_everythingIn.clear();
    for (const Check &c : all) {
        QString tone;
        const QString words = resultWords(c, &tone);
        const QVariantMap row{{QStringLiteral("when"), c.when}, {QStringLiteral("name"), c.name}, {QStringLiteral("what"), c.what},
                              {QStringLiteral("files"), c.files}, {QStringLiteral("known"), c.known}, {QStringLiteral("words"), words},
                              {QStringLiteral("tone"), tone}};
        if (m_last.isEmpty()) {
            m_last = row;
            QString detail = c.files == 1 ? tr("1 file") : tr("%1 files").arg(number(c.files));
            if (c.seconds > 0) detail += QStringLiteral(" · ") + tr("took %1").arg(lasted(c.seconds));
            m_last.insert(QStringLiteral("detail"), detail);
        }
        if (m_recent.size() < 4) m_recent << row;
        // How long these took the last time they finished, said only when known
        const QString p = QDir(c.path).absolutePath();
        if (!c.stopped && c.seconds > 0 && p == dl && m_downloadsIn.isEmpty()) m_downloadsIn = tr("About %1").arg(lasted(c.seconds));
        if (!c.stopped && c.seconds > 0 && p == home && m_everythingIn.isEmpty()) m_everythingIn = tr("About %1").arg(lasted(c.seconds));
    }
}

void VirusScan::refreshGlance()
{
    readChecks();
    QVariantMap g;
    if (!m_addon) {
        g = {{QStringLiteral("tone"), QStringLiteral("none")}, {QStringLiteral("toneText"), tr("Not added")},
             {QStringLiteral("foot"), tr("Virus check can be added")}};
    } else if (m_last.isEmpty()) {
        g = {{QStringLiteral("tone"), QStringLiteral("none")}, {QStringLiteral("toneText"), tr("Not checked yet")}, {QStringLiteral("foot"), QString()}};
    } else {
        const QString tone = m_last.value(QStringLiteral("tone")).toString();
        g = {{QStringLiteral("tone"), tone == QLatin1String("info") ? QStringLiteral("ok") : tone}, {QStringLiteral("toneText"), m_last.value(QStringLiteral("words"))},
             {QStringLiteral("foot"), tr("%1, %2").arg(m_last.value(QStringLiteral("name")).toString(),
                                                     DoctorApp::instance()->day(m_last.value(QStringLiteral("when")).toLongLong()))}};
    }
    setGlance(g);
    emit changed();
}

void VirusScan::checkUp()
{
    if (checking()) return;
    setChecking(true);
    m_addon = engineHere();
    m_folder = downloads();
    // Only with the engine there and the person's yes; never an offer to add it here
    if (!m_addon || !downloadsInCheckUp() || !QFileInfo(m_folder).isDir()) {
        finishCheckUp({}, {});
        return;
    }
    m_started = QDateTime::currentSecsSinceEpoch();
    m_progress = tr("Getting the list of known viruses ready");
    emit checkUpProgress(m_progress, -1);
    auto *c = new Checker(this);
    m_checker = c;
    connect(c, &Checker::changed, this, [this] {
        if (!m_checker) return;
        const Progress p = m_checker->progress();
        if (p.phase == QLatin1String("counting")) m_progress = tr("Counting the files in Downloads");
        else if (p.phase == QLatin1String("starting")) m_progress = tr("Getting the list of known viruses ready");
        else if (p.phase == QLatin1String("checking"))
            m_progress = p.files == 1 ? tr("Checking 1 file in Downloads") : tr("Checked %1 of %2 files in Downloads").arg(number(p.filesDone), number(p.files));
        const double fraction = p.phase == QLatin1String("checking") && p.bytes > 0 ? double(p.bytesDone) / double(p.bytes) : -1;
        emit checkUpProgress(m_progress, fraction);
        emit changed();
    });
    connect(c, &Checker::finished, this, &VirusScan::ended);
    c->start({m_folder}, true);
    emit changed();
}

void VirusScan::ended()
{
    if (!m_checker) return;
    const Progress p = m_checker->progress();
    m_checker->deleteLater();
    m_checker = nullptr;
    m_progress.clear();
    QVariantList found, fine;
    const QString name = QFileInfo(m_folder).fileName();
    if (p.phase == QLatin1String("failed")) {
        // The engine's own reasons, said plainly; nothing was looked at
        const QString why = p.error == QLatin1String("list") ? tr("Its list of known viruses isn’t on this computer yet; Virus check fetches it.")
                          : p.error == QLatin1String("memory") ? tr("Too little memory was free just then. It can check when fewer apps are open.")
                          : p.error == QLatin1String("busy") ? tr("Another check was running.")
                                                             : tr("Its engine didn’t start.");
        QVariantMap f = doctor::finding(QStringLiteral("virus.failed"), QStringLiteral("virus"), QStringLiteral("info"),
                                        tr("Downloads couldn’t be checked for viruses"), why, 15,
                                        {doctor::action(QStringLiteral("do:virus:pick"), tr("Open Virus check"), true)});
        f.insert(QStringLiteral("short"), tr("Not checked"));
        found << f;
    } else if (p.filesDone > 0) {
        Check c;
        c.what = QStringLiteral("folder");
        c.name = name;
        c.path = m_folder;
        c.when = m_started;
        c.files = p.filesDone;
        c.bytes = p.bytesDone;
        c.seconds = p.seconds;
        c.known = int(p.known.size());
        c.skipped = int(qMin<qint64>(p.skippedCount, 10'000'000));
        c.through = int(p.letThrough);
        c.stopped = p.phase == QLatin1String("stopped");
        remember(c);
        const int n = c.known;
        if (n > 0) {
            QVariantMap f = doctor::finding(QStringLiteral("virus.downloads"), QStringLiteral("virus"), QStringLiteral("bad"),
                                            n == 1 ? tr("A known virus is in Downloads") : tr("%n known viruses are in Downloads", nullptr, n),
                                            tr("Don’t open it. Virus check shows which file it is, and locks it away where it can’t do anything."), 100,
                                            {doctor::action(QStringLiteral("do:virus:downloads"), tr("Open in Virus check"), true)});
            f.insert(QStringLiteral("short"), n == 1 ? tr("1 known virus") : tr("%n known viruses", nullptr, n));
            found << f;
        } else {
            fine << doctor::fine(QStringLiteral("virus"), c.stopped ? tr("Downloads: no known virus in the files checked before it stopped")
                                                                    : c.files == 1 ? tr("Downloads: no known virus found in 1 file")
                                                                                   : tr("Downloads: no known virus found in %1 files").arg(number(c.files)));
        }
    }
    refreshGlance();
    if (checking()) finishCheckUp(found, fine);
}

void VirusScan::stopCheckUp()
{
    // The checker ends soon and says what it got through (ended())
    if (m_checker) m_checker->stop();
    else if (checking()) finishCheckUp({}, {});
}

void VirusScan::act(const QString &name)
{
    DoctorApp *d = DoctorApp::instance();
    // Virus check's own window does the checking (zirah-viruscheck PATH…): it asks before it removes anything
    if (name == QLatin1String("downloads")) d->openApp(QStringLiteral("org.zirah.VirusCheck"), {downloads()});
    else if (name == QLatin1String("home")) d->openApp(QStringLiteral("org.zirah.VirusCheck"), {QDir::homePath()});
    else if (name == QLatin1String("pick")) d->openApp(QStringLiteral("org.zirah.VirusCheck"));
    else if (name == QLatin1String("settings")) d->openSettings(QStringLiteral("security/viruses"));
}
