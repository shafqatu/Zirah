#include "browserlist.h"
#include "browsers.h"
#include "opener.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>

using namespace zirah;

namespace
{
QString siteProgram() { return QStringLiteral("/usr/bin/zirah-site"); }
QString browserProgram() { return QStringLiteral("/usr/bin/zirah-browser"); }

QString sitesCatalog()
{
    const QByteArray test = qgetenv("ZIRAH_SITES_CATALOG");
    return test.isEmpty() ? QStringLiteral("/usr/share/zirah/sites") : QString::fromLocal8Bit(test);
}

bool validSiteId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9][a-z0-9-]{0,62}$"));
    return re.match(id).hasMatch();
}

int mb(qint64 bytes) { return int((bytes + 500000) / 1000000); }
}

BrowserList::BrowserList(QObject *parent)
    : QObject(parent)
{
    m_soon = new QTimer(this);
    m_soon->setSingleShot(true);
    m_soon->setInterval(150);
    connect(m_soon, &QTimer::timeout, this, &BrowserList::refresh);
    m_poll = new QTimer(this);
    m_poll->setInterval(1000);
    connect(m_poll, &QTimer::timeout, this, &BrowserList::refresh);
    refresh();
}

QString BrowserList::arch() const { return browsers::arch(); }

QString BrowserList::snapshotSheet() const
{
    return qEnvironmentVariableIsEmpty("ZIRAH_SNAPSHOT") ? QString() : qEnvironmentVariable("ZIRAH_SNAPSHOT_BROWSER_SHEET");
}

void BrowserList::setLive(bool on)
{
    if (on == m_live) return;
    m_live = on;
    if (on) {
        watch();
        readSites();
        readHelpers();
    } else {
        delete m_watch;
        m_watch = nullptr;
        m_poll->stop();
    }
    emit liveChanged();
}

void BrowserList::watch()
{
    if (m_watch) return;
    m_watch = new QFileSystemWatcher(this);
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    QDir().mkpath(browsers::jobsDir());
    QDir().mkpath(config + QStringLiteral("/zirah"));
    QStringList dirs{browsers::jobsDir(), config + QStringLiteral("/zirah"), config, QStringLiteral("/var/lib/flatpak/app"),
                     data + QStringLiteral("/flatpak/app"), data + QStringLiteral("/applications")};
    for (const QString &d : dirs)
        if (QFileInfo(d).isDir()) m_watch->addPath(d);
    connect(m_watch, &QFileSystemWatcher::directoryChanged, this, [this](const QString &dir) {
        // A web app turned on or off: its .desktop file
        if (dir.endsWith(QLatin1String("/applications"))) readSites();
        m_soon->start();
    });
}

void BrowserList::refresh()
{
    // Said only when something changed: a download writes its progress many times a second
    const QVariantList before{m_list, m_yours, m_otherApp, m_choice, m_pending, m_webApps, m_follow, m_sites, m_movedCount};
    const browsers::Choice c = browsers::readChoice();
    const QString yours = browsers::yours();
    QString other;
    if (yours.isEmpty()) {
        const QString d = browsers::linksDefault();
        other = zirah::appName(d);
        if (other.isEmpty()) other = d;
    }
    bool anyJob = false;
    QVariantList list;
    for (const browsers::Browser &b : browsers::all()) {
        const bool here = browsers::availableHere(b);
        const bool inst = browsers::installed(b);
        QVariantMap m{{"id", b.id}, {"name", b.name}, {"letter", b.letter}, {"color", b.color}, {"flatpakId", b.flatpakId},
                      {"maker", b.maker}, {"packaging", b.packaging}, {"downloadMB", mb(b.downloadBytes)}, {"diskMB", mb(b.diskBytes)},
                      {"x86Only", b.x86Only}, {"protectedVideo", b.protectedVideo}, {"available", here}, {"installed", inst},
                      {"yours", b.id == yours}, {"progress", 0.0}, {"doneMB", 0}, {"totalMB", mb(b.downloadBytes)}, {"error", QString()},
                      {"sharedMB", inst ? 0 : mb(browsers::sharedBytesNeeded(b))}, {"makeDefault", false}};
        QString state = b.builtIn() ? QStringLiteral("builtin") : inst ? QStringLiteral("installed") : here ? QStringLiteral("missing") : QStringLiteral("notforchip");
        if (!b.builtIn() && !inst) {
            QFile f(browsers::jobFile(b));
            if (f.open(QIODevice::ReadOnly)) {
                const QJsonObject j = QJsonDocument::fromJson(f.readAll()).object();
                const QString s = j.value(QStringLiteral("state")).toString();
                if (!s.isEmpty()) {
                    state = s;
                    const double total = j.value(QStringLiteral("total")).toDouble(), done = j.value(QStringLiteral("done")).toDouble();
                    const int pct = j.value(QStringLiteral("progress")).toInt();
                    m.insert(QStringLiteral("progress"), total > 0 ? std::clamp(done / total, 0.0, 1.0) : std::clamp(pct / 100.0, 0.0, 1.0));
                    if (total > 0) m.insert(QStringLiteral("totalMB"), mb(qint64(total)));
                    m.insert(QStringLiteral("doneMB"), mb(qint64(done)));
                    m.insert(QStringLiteral("error"), j.value(QStringLiteral("error")).toString());
                    m.insert(QStringLiteral("makeDefault"), j.value(QStringLiteral("makeDefault")).toBool());
                    if (s != QLatin1String("failed")) anyJob = true;
                }
            }
        }
        m.insert(QStringLiteral("state"), state);
        list << m;
    }
    m_list = list;
    const bool yoursChanged = yours != m_yours;
    m_yours = yours;
    m_otherApp = other;
    m_choice = c.browser;
    m_pending = c.pending;
    m_webApps = c.webApps;
    m_follow = browsers::followTarget();

    // Where each web app opens, from what's set now
    QVariantList sites;
    int moved = 0;
    for (const QVariant &v : std::as_const(m_sites)) {
        QVariantMap s = v.toMap();
        const QString id = s.value(QStringLiteral("id")).toString();
        const bool video = s.value(QStringLiteral("protectedVideo")).toBool();
        const QString where = browsers::forSite(id, video);
        const QString to = c.moved.value(id);
        const bool isMoved = !to.isEmpty() && to == where && where != m_follow;
        s.insert(QStringLiteral("browser"), where);
        s.insert(QStringLiteral("moved"), isMoved);
        if (isMoved) ++moved;
        sites << s;
    }
    m_sites = sites;
    m_movedCount = moved;

    if (m_live) {
        if (anyJob && !m_poll->isActive()) m_poll->start();
        else if (!anyJob) m_poll->stop();
        if (yoursChanged) readHelpers();
    }
    if (before != QVariantList{m_list, m_yours, m_otherApp, m_choice, m_pending, m_webApps, m_follow, m_sites, m_movedCount}) emit changed();
}

QVariantMap BrowserList::browser(const QString &id) const
{
    for (const QVariant &v : m_list)
        if (v.toMap().value(QStringLiteral("id")).toString() == id) return v.toMap();
    return {};
}

void BrowserList::readSites()
{
    if (m_sitesBusy) return;
    // Pictures and tests: a saved `zirah-site list`
    const QByteArray sample = qgetenv("ZIRAH_SITES_LIST");
    auto take = [this](const QByteArray &json) {
        QVariantList raw;
        for (const QJsonValue &v : QJsonDocument::fromJson(json).object().value(QStringLiteral("apps")).toArray()) {
            const QJsonObject a = v.toObject();
            if (!a.value(QStringLiteral("on")).toBool()) continue;
            raw << QVariantMap{{"id", a.value(QStringLiteral("id")).toString()}, {"name", a.value(QStringLiteral("name")).toString()},
                               {"icon", a.value(QStringLiteral("icon")).toString()}, {"letter", a.value(QStringLiteral("letter")).toString()},
                               {"protectedVideo", a.value(QStringLiteral("protectedVideo")).toBool()}};
        }
        m_sites = raw;
        refresh();
    };
    if (!sample.isEmpty()) {
        QFile f(QString::fromLocal8Bit(sample));
        if (f.open(QIODevice::ReadOnly)) take(f.readAll());
        return;
    }
    m_sitesBusy = true;
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, take] {
        m_sitesBusy = false;
        p->deleteLater();
        if (p->exitStatus() == QProcess::NormalExit && p->exitCode() == 0) take(p->readAllStandardOutput());
    });
    p->start(siteProgram(), {QStringLiteral("list")});
}

void BrowserList::readHelpers()
{
    const browsers::Browser *b = browsers::find(m_yours);
    const QString program = browsers::helpersProgram();
    if (program.isEmpty() || !b || b->builtIn()) {
        m_helpers = QVariantMap{{"program", !program.isEmpty()}, {"known", true}};
        m_helpersFor.clear();
        emit changed();
        return;
    }
    if (m_helpersBusy) return;
    m_helpersBusy = true;
    if (m_helpersFor != b->id) m_helpers = QVariantMap{{"program", true}, {"known", false}};
    m_helpersFor = b->id;
    auto *p = new QProcess(this);
    const QString forId = b->id;
    connect(p, &QProcess::finished, this, [this, p, forId] {
        m_helpersBusy = false;
        p->deleteLater();
        const QJsonObject o = QJsonDocument::fromJson(p->readAllStandardOutput().trimmed()).object();
        if (forId != m_yours) {   // changed meanwhile: ask again
            readHelpers();
            return;
        }
        m_helpers = QVariantMap{{"program", true}, {"known", !o.isEmpty()}, {"available", o.value(QStringLiteral("available")).toBool()},
                                {"passwords", o.value(QStringLiteral("passwords")).toBool()},
                                {"downloads", o.value(QStringLiteral("downloads")).toBool()}};
        emit changed();
    });
    p->start(program, {QStringLiteral("status"), b->flatpakId});
}

void BrowserList::setHelper(const QString &kind, bool on)
{
    const browsers::Browser *b = browsers::find(m_yours);
    const QString program = browsers::helpersProgram();
    if (program.isEmpty() || !b || b->builtIn()) return;
    if (kind != QLatin1String("passwords") && kind != QLatin1String("downloads")) return;
    m_helpers.insert(kind, on);   // at once; read back when done
    m_helpers.insert(QStringLiteral("busy"), true);
    emit changed();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p] {
        p->deleteLater();
        if (p->exitStatus() != QProcess::NormalExit || p->exitCode() != 0) {
            const QString why = QString::fromUtf8(p->readAllStandardError()).trimmed();
            emit failed(why.isEmpty() ? tr("That couldn’t be changed.") : why);
        }
        m_helpers.remove(QStringLiteral("busy"));
        readHelpers();
    });
    p->start(program, {on ? QStringLiteral("enable") : QStringLiteral("disable"), b->flatpakId, kind});
}

void BrowserList::get(const QString &id, bool makeIt)
{
    const browsers::Browser *b = browsers::find(id);
    if (!b || b->builtIn() || !browsers::availableHere(*b)) return;
    QStringList args{QStringLiteral("get"), b->id};
    if (makeIt) args << QStringLiteral("--make-default");
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, b] {
        p->deleteLater();
        if (p->exitStatus() != QProcess::NormalExit || p->exitCode() != 0) emit failed(tr("%1 couldn’t be downloaded.").arg(b->name));
        refresh();
    });
    p->start(browserProgram(), args);
    // The job's file is there at once (zirah-browser get writes it first)
    QTimer::singleShot(300, this, &BrowserList::refresh);
}

void BrowserList::stop(const QString &id)
{
    const browsers::Browser *b = browsers::find(id);
    if (!b || b->builtIn()) return;
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p] {
        p->deleteLater();
        refresh();
    });
    p->start(browserProgram(), {QStringLiteral("stop"), b->id});
}

bool BrowserList::use(const QString &id)
{
    const browsers::Browser *b = browsers::find(id);
    if (!b) return false;
    bool ok = true;
    if (b->builtIn()) {
        for (const QString &t : {QStringLiteral("x-scheme-handler/https"), QStringLiteral("x-scheme-handler/http"), QStringLiteral("text/html"),
                                 QStringLiteral("application/xhtml+xml")})
            ok = zirah::setDefaultApp(t, b->desktopId) && ok;
        browsers::setChoice(b->id, false);
    } else {
        QString error;
        ok = browsers::makeDefault(*b, &error);
        if (!ok) emit failed(error);
    }
    refresh();
    return ok;
}

void BrowserList::setWebApps(bool follow)
{
    browsers::setWebApps(follow);
    refresh();
}

QString BrowserList::forSite(const QString &siteId) const
{
    return browsers::forSite(siteId, siteNeedsProtectedVideo(siteId));
}

QString BrowserList::movedTo(const QString &siteId) const
{
    return browsers::readChoice().moved.value(siteId);
}

bool BrowserList::siteNeedsProtectedVideo(const QString &siteId) const
{
    for (const QVariant &v : m_sites) {
        const QVariantMap s = v.toMap();
        if (s.value(QStringLiteral("id")).toString() == siteId) return s.value(QStringLiteral("protectedVideo")).toBool();
    }
    // The shell has no list: the catalog says (own sites need nothing)
    if (!validSiteId(siteId)) return false;
    QFile f(sitesCatalog() + QLatin1Char('/') + siteId + QStringLiteral(".json"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    for (const QJsonValue &n : QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("needs")).toArray())
        if (n.toString() == QLatin1String("protectedVideo")) return true;
    return false;
}

QVariantList BrowserList::hostsFor(const QString &siteId) const
{
    const bool video = siteNeedsProtectedVideo(siteId);
    const QString current = browsers::forSite(siteId, video);
    const QString yours = browsers::yours();
    QVariantList out;
    for (const browsers::Browser &b : browsers::all()) {
        if (!browsers::canHost(b, video)) continue;
        out << QVariantMap{{"id", b.id}, {"name", b.name}, {"letter", b.letter}, {"color", b.color},
                           {"current", b.id == current}, {"yours", b.id == yours}};
    }
    // Yours first, then the others as listed (Firefox first)
    std::stable_sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("yours")).toBool() && !b.toMap().value(QStringLiteral("yours")).toBool();
    });
    return out;
}

void BrowserList::moveApp(const QString &siteId, const QString &browserId)
{
    if (!validSiteId(siteId)) return;
    // The one web apps follow anyway: no exception needed
    QString to = browserId;
    if (to == browsers::followTarget()) to.clear();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p] {
        p->deleteLater();
        const QJsonObject o = QJsonDocument::fromJson(p->readAllStandardOutput().trimmed().split('\n').last()).object();
        if (!o.value(QStringLiteral("ok")).toBool()) {
            const QString why = o.value(QStringLiteral("error")).toString();
            emit failed(why.isEmpty() ? tr("The web app couldn’t be moved.") : why);
        }
        refresh();
    });
    p->start(siteProgram(), {QStringLiteral("move"), siteId, to.isEmpty() ? QStringLiteral("default") : to});
}

void BrowserList::quitApp(const QString &siteId)
{
    if (!validSiteId(siteId)) return;
    QProcess::startDetached(siteProgram(), {QStringLiteral("cmd"), siteId, QStringLiteral("quit")});
}
