#include "chromiumflags.h"
#include "gamelaunch.h"
#include <QtConcurrent/QtConcurrentRun>
#include "store.h"
#include "walls.h"
#include "powerstate.h"
#include "lendinfo.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDeadlineTimer>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUrl>
#include <QtConcurrent>

#include <cmath>
#include <ctime>
#include <memory>

namespace store
{
namespace
{
const char *kHelper = "/usr/libexec/zirah-store-helper";
const char *kAdmin = "/usr/libexec/zirah-store-admin";

struct Section
{
    const char *key, *label, *icon, *hue;
};
const Section kSections[] = {
    {"create", QT_TRANSLATE_NOOP("Store", "Create"), "pen", "#DB2777"},
    {"work", QT_TRANSLATE_NOOP("Store", "Work"), "briefcase", "#0369A1"},
    {"play", QT_TRANSLATE_NOOP("Store", "Play"), "gamepad", "#9333EA"},
    {"learn", QT_TRANSLATE_NOOP("Store", "Learn"), "book", "#B45309"},
    {"develop", QT_TRANSLATE_NOOP("Store", "Develop"), "code", "#7C3AED"},
    {"talk", QT_TRANSLATE_NOOP("Store", "Talk & meet"), "chat", "#0284C7"},
    {"media", QT_TRANSLATE_NOOP("Store", "Sound & video"), "music", "#E11D48"},
    {"tools", QT_TRANSLATE_NOOP("Store", "Tools"), "tools", "#475569"},
};

QString trS(const char *s) { return QCoreApplication::translate("Store", s); }

QJsonObject readJsonFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

// An installed app's icon as Flatpak exports it (when the catalogue has none)
QString exportedIcon(const QString &id)
{
    const QString base = QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor/");
    for (const char *size : {"128x128", "256x256", "512x512", "96x96", "64x64", "48x48"}) {
        const QString f = base + QLatin1String(size) + QStringLiteral("/apps/") + id + QStringLiteral(".png");
        if (QFileInfo::exists(f)) return f;
    }
    const QString svg = base + QStringLiteral("scalable/apps/") + id + QStringLiteral(".svg");
    return QFileInfo::exists(svg) ? svg : QString();
}

// While this computer is lent (src/lend): the status, as every program reads it
LendInfo *lend() { return LendInfo::create(nullptr, nullptr); }

QString cacheDir()
{
    const QString d = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(d);
    return d;
}
}   // namespace

Store *Store::instance()
{
    static Store *s = new Store(qApp);
    return s;
}

Store::Store(QObject *parent) : QObject(parent)
{
    const QString samplePath = qEnvironmentVariable("ZIRAH_STORE_SAMPLE");
    m_sample = !samplePath.isEmpty();
    m_stateDir = qEnvironmentVariable("ZIRAH_STORE_STATE", QStringLiteral("/var/lib/zirah-store"));
    QSettings settings;
    m_showReviews = settings.value(QStringLiteral("showReviews"), true).toBool();
    m_net = new QNetworkAccessManager(this);
    // Quitting: the helpers still at work are told to stop and waited for
    // (stopHelpers), so none is left to QProcess's destructor
    connect(qApp, &QCoreApplication::aboutToQuit, this, &Store::stopHelpers);

    m_reload.setSingleShot(true);
    m_reload.setInterval(600);
    connect(&m_reload, &QTimer::timeout, this, [this] { load(true); });
    // Lent or given back: whose installation the pages show, and what may be installed
    connect(lend(), &LendInfo::statusChanged, this, [this] {
        emit lentChanged();
        if (!m_sample) m_reload.start();
    });
    if (m_sample) {
        QTimer::singleShot(0, this, &Store::loadSample);
        return;
    }
    // The timer's runs and other people's changes: the state folder and Flatpak's exports
    for (const QString &d : {m_stateDir, QStringLiteral("/var/lib/flatpak/exports/share/applications"), QStringLiteral("/var/lib/flatpak/repo")})
        if (QFileInfo::exists(d)) m_watch.addPath(d);
    // A borrower's own installation (made by their first install)
    if (lent()) {
        const QString own = QDir::homePath() + QStringLiteral("/.local/share/flatpak");
        QDir().mkpath(own);
        m_watch.addPath(own);
    }
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (m_jobs.isEmpty()) m_reload.start();
    });
    // A browser being installed for Control Panel or at login (zirah-browser)
    {
        const QString run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        if (!run.isEmpty()) {
            const QString dir = run + QStringLiteral("/zirah/store-jobs");
            QDir().mkpath(dir);
            m_outside.addPath(dir);
            connect(&m_outside, &QFileSystemWatcher::directoryChanged, this, &Store::readOutsideJobs);
            QTimer::singleShot(0, this, &Store::readOutsideJobs);
        }
    }
    QTimer::singleShot(0, this, [this] { load(false); });
}

void Store::setStatus(const QString &s, const QString &text)
{
    m_status = s;
    m_statusText = text;
}

void Store::readOutsideJobs()
{
    const QStringList dirs = m_outside.directories();
    if (dirs.isEmpty()) return;
    QSet<QString> seen;
    bool changedAny = false, gone = false;
    for (const QFileInfo &fi : QDir(dirs.first()).entryInfoList({QStringLiteral("*.json")}, QDir::Files)) {
        const QJsonObject o = readJsonFile(fi.filePath());
        const QString id = o.value(QStringLiteral("id")).toString();
        const QString state = o.value(QStringLiteral("state")).toString();
        if (id.isEmpty() || (state != QLatin1String("starting") && state != QLatin1String("waiting") && state != QLatin1String("running"))) continue;
        if (m_jobs.contains(id) && !m_jobs.value(id).toMap().value(QStringLiteral("outside")).toBool()) continue;   // the store's own
        seen.insert(id);
        const double total = o.value(QStringLiteral("total")).toDouble(), done = o.value(QStringLiteral("done")).toDouble();
        QString status = tr("Starting");
        if (state == QLatin1String("waiting")) status = tr("Waiting for another change to finish");
        else if (total > 0) status = tr("%1 of %2 MB").arg(qRound(done / 1e6)).arg(qRound(total / 1e6));
        const QVariantMap j{{"kind", QStringLiteral("install")}, {"progress", total > 0 ? qBound(0, int(done * 100 / total), 100) : o.value(QStringLiteral("progress")).toInt()}, {"status", status}, {"outside", true},
                            {"name", o.value(QStringLiteral("name")).toString()}};
        if (m_jobs.value(id).toMap() != j) {
            m_jobs.insert(id, j);
            changedAny = true;
        }
    }
    for (auto it = m_jobs.begin(); it != m_jobs.end();) {
        if (it.value().toMap().value(QStringLiteral("outside")).toBool() && !seen.contains(it.key())) {
            it = m_jobs.erase(it);
            changedAny = gone = true;
        } else {
            ++it;
        }
    }
    if (changedAny) emit jobsChanged();
    if (gone) m_reload.start();   // it's installed now (or stopped)
}

// ---- loading ---------------------------------------------------------------------

void Store::readState()
{
    m_history = readJsonFile(m_stateDir + QStringLiteral("/history.json"));
    m_held = readJsonFile(m_stateDir + QStringLiteral("/held.json"));
    m_stateStatus = readJsonFile(m_stateDir + QStringLiteral("/status.json"));
    m_settings = readJsonFile(m_stateDir + QStringLiteral("/settings.json"));
}

void Store::load(bool withUpdates)
{
    if (m_loading) { m_reloadAgain = true; return; }
    m_loading = true;
    struct Result
    {
        Snapshot snap;
        QList<App> apps;
    };
    auto *watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher, withUpdates] {
        Result r = watcher->result();
        watcher->deleteLater();
        m_loading = false;
        m_apps = r.apps;
        m_index.clear();
        for (int i = 0; i < m_apps.size(); ++i) m_index.insert(m_apps.at(i).id, i);
        // Without update information, keep what was known
        if (!r.snap.updatesKnown && m_snap.updatesKnown) { r.snap.updates = m_snap.updates; r.snap.updatesKnown = true; }
        applySnapshot(r.snap);
        if (!withUpdates) load(true);   // then ask the remotes for updates (network)
        else if (m_reloadAgain) { m_reloadAgain = false; load(true); }
    });
    watcher->setFuture(QtConcurrent::run([withUpdates, mine = lent()] {
        Result r;
        r.snap = readFlatpak(withUpdates, mine);
        QSet<QString> installed;
        for (const InstalledInfo &in : r.snap.apps) installed.insert(in.id);
        for (const QString &remote : {QStringLiteral("flathub"), QStringLiteral("flathub-community")}) {
            const bool community = remote == QLatin1String("flathub-community");
            if (community && !r.snap.communityPresent) continue;
            const QString file = appstreamFile(remote, r.snap.arch);
            if (file.isEmpty()) continue;
            QSet<QString> have;
            for (const App &a : r.apps) have.insert(a.id);
            for (App &a : readAppstream(file, remote)) {
                if (have.contains(a.id)) continue;
                // Community apps while the switch is off: only the ones installed (their page, updates)
                if (community && !r.snap.communityOn && !installed.contains(a.id)) continue;
                // Only what the remote really offers for this computer
                if (!r.snap.remote.isEmpty() && !r.snap.remote.contains(a.id) && !installed.contains(a.id)) continue;
                if (community && r.snap.checked.contains(a.id)) continue;
                r.apps << a;
            }
        }
        return r;
    }));
}

void Store::applySnapshot(const Snapshot &s)
{
    m_snap = s;
    readState();
    // Sizes to install depend on what's here already (a runtime, its drivers)
    QStringList here;
    for (const InstalledInfo &a : s.apps) here << a.ref;
    for (const RuntimeInfo &r : s.runtimes) here << r.ref;
    here.sort();
    if (here.join(QLatin1Char(' ')) != m_plansFor) {
        m_plansFor = here.join(QLatin1Char(' '));
        m_plans.clear();
    }
    if (!s.flathub) {
        setStatus(QStringLiteral("error"), tr("Flathub isn’t set up on this computer yet. It is set up at the next start (zirah-flathub.service)."));
    } else if (m_apps.isEmpty()) {
        setStatus(QStringLiteral("empty"), tr("Getting the list of apps from Flathub…"));
        if (!m_refreshedOnce) { m_refreshedOnce = true; refresh(); }
    } else {
        setStatus(QStringLiteral("ok"), QString());
        // The list is a day old: fetch a new one quietly
        const qint64 last = qint64(m_stateStatus.value(QStringLiteral("lastRefresh")).toDouble());
        if (!m_refreshedOnce && QDateTime::currentSecsSinceEpoch() - last > 24 * 3600) { m_refreshedOnce = true; refresh(); }
    }
    ++m_revision;
    emit changed();
    if (m_showReviews && m_ratings.isEmpty()) fetchRatings();
}

void Store::loadSample()
{
    QFile f(qEnvironmentVariable("ZIRAH_STORE_SAMPLE"));
    if (!f.open(QIODevice::ReadOnly)) { setStatus(QStringLiteral("error"), tr("No sample file")); emit changed(); return; }
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    Snapshot s;
    s.flathub = true;
    s.communityOn = o.value(QStringLiteral("community")).toBool();
    s.updatesKnown = true;
    for (const QJsonValue &v : o.value(QStringLiteral("apps")).toArray()) {
        const QJsonObject j = v.toObject();
        App a;
        a.id = j.value(QStringLiteral("id")).toString();
        a.name = j.value(QStringLiteral("name")).toString();
        a.summary = j.value(QStringLiteral("summary")).toString();
        a.developer = j.value(QStringLiteral("developer")).toString();
        a.license = j.value(QStringLiteral("license")).toString(QStringLiteral("GPL-3.0-or-later"));
        a.proprietary = a.license.contains(QLatin1String("proprietary"));
        for (const QJsonValue &p : j.value(QStringLiteral("text")).toArray()) a.paragraphs << p.toString();
        a.section = j.value(QStringLiteral("section")).toString(QStringLiteral("tools"));
        a.icon = QStringLiteral("sample:") + j.value(QStringLiteral("hue")).toString() + QLatin1Char('|') + j.value(QStringLiteral("glyph")).toString();
        for (int i = 0; i < 3; ++i) { a.shots << QStringLiteral("mock:%1:%2").arg(i).arg(j.value(QStringLiteral("hue")).toString()); a.thumbs << a.shots.last(); }
        a.remote = j.value(QStringLiteral("community")).toBool() ? QStringLiteral("flathub-community") : QStringLiteral("flathub");
        a.ref = QStringLiteral("app/%1/aarch64/stable").arg(a.id);
        a.runtime = j.value(QStringLiteral("runtime")).toString(QStringLiteral("org.freedesktop.Platform/aarch64/24.08"));
        for (const QJsonValue &r : j.value(QStringLiteral("releases")).toArray()) {
            const QJsonObject rj = r.toObject();
            a.releases << Release{rj.value(QStringLiteral("version")).toString(),
                                  QDateTime::currentSecsSinceEpoch() - qint64(rj.value(QStringLiteral("daysAgo")).toDouble() * 86400),
                                  rj.value(QStringLiteral("text")).toString()};
        }
        a.verified = a.remote == QLatin1String("flathub");
        if (a.verified) s.checked.insert(a.id);
        RemoteInfo ri;
        ri.ref = a.ref;
        ri.remote = a.remote;
        ri.download = qint64(j.value(QStringLiteral("download")).toDouble() * 1e6);
        ri.installed = qint64(j.value(QStringLiteral("installed")).toDouble() * 1e6);
        ri.metadata = j.value(QStringLiteral("metadata")).toString().toUtf8();
        s.remote.insert(a.id, ri);
        if (j.contains(QStringLiteral("installedVersion"))) {
            InstalledInfo in;
            in.id = a.id;
            in.ref = a.ref;
            in.origin = a.remote;
            in.name = a.name;
            in.version = j.value(QStringLiteral("installedVersion")).toString();
            in.size = ri.installed;
            in.metadata = ri.metadata;
            in.runtime = a.runtime;
            s.apps << in;
        }
        if (j.value(QStringLiteral("update")).toBool()) s.updates << UpdateInfo{a.id, a.ref, a.remote, true, ri.download};
        QVariantMap rating{{"avg", j.value(QStringLiteral("rating")).toDouble()}, {"total", j.value(QStringLiteral("reviews")).toInt()}};
        if (rating.value("total").toInt() > 0) m_ratings.insert(a.id, rating);
        m_apps << a;
    }
    for (const QJsonValue &v : o.value(QStringLiteral("runtimes")).toArray()) {
        const QJsonObject j = v.toObject();
        s.runtimes << RuntimeInfo{j.value(QStringLiteral("ref")).toString(), j.value(QStringLiteral("id")).toString(), j.value(QStringLiteral("branch")).toString(),
                                  qint64(j.value(QStringLiteral("size")).toDouble() * 1e6), j.value(QStringLiteral("users")).toInt()};
    }
    for (int i = 0; i < m_apps.size(); ++i) m_index.insert(m_apps.at(i).id, i);
    m_sampleExtra = o.value(QStringLiteral("pages")).toObject().toVariantMap();
    // Times in the sample are days ago
    const double now = double(QDateTime::currentSecsSinceEpoch());
    m_history = o.value(QStringLiteral("history")).toObject();
    for (auto it = m_history.begin(); it != m_history.end(); ++it) {
        QJsonArray list = it.value().toArray();
        for (int i = 0; i < list.size(); ++i) {
            QJsonObject e = list.at(i).toObject();
            e.insert(QStringLiteral("when"), now - e.value(QStringLiteral("when")).toDouble() * 86400);
            list[i] = e;
        }
        it.value() = list;
    }
    m_held = o.value(QStringLiteral("held")).toObject();
    m_stateStatus = o.value(QStringLiteral("status")).toObject();
    QJsonObject days;
    const QJsonArray week = m_stateStatus.value(QStringLiteral("week")).toArray();
    for (int i = 0; i < week.size(); ++i) days.insert(QDate::currentDate().addDays(i - int(week.size()) + 1).toString(Qt::ISODate), week.at(i).toInt());
    m_stateStatus.insert(QStringLiteral("days"), days);
    for (const char *k : {"lastCheck", "lastRefresh"}) m_stateStatus.insert(QLatin1String(k), now - m_stateStatus.value(QLatin1String(k)).toDouble() * 86400);
    m_settings = o.value(QStringLiteral("settings")).toObject();
    m_snap = s;
    setStatus(QStringLiteral("ok"), QString());
    ++m_revision;
    emit changed();
}

void Store::fetchRatings()
{
    if (m_sample) return;
    // One list of every app's stars from ODRS, kept a day
    const QString file = cacheDir() + QStringLiteral("/odrs-ratings.json");
    auto parse = [this](const QByteArray &data) {
        const QJsonObject o = QJsonDocument::fromJson(data).object();
        for (auto it = o.begin(); it != o.end(); ++it) {
            const QJsonObject r = it.value().toObject();
            double sum = 0;
            int total = 0;
            for (int i = 1; i <= 5; ++i) {
                const int n = r.value(QStringLiteral("star%1").arg(i)).toInt();
                sum += i * n;
                total += n;
            }
            if (total == 0) continue;
            QString id = it.key();
            if (id.endsWith(QLatin1String(".desktop"))) id.chop(8);
            const QVariantMap m{{"avg", sum / total}, {"total", total}};
            if (!m_ratings.contains(id) || m_ratings.value(id).value("total").toInt() < total) m_ratings.insert(id, m);
        }
        ++m_revision;
        emit changed();
    };
    QFileInfo fi(file);
    if (fi.exists() && fi.lastModified().secsTo(QDateTime::currentDateTime()) < 24 * 3600) {
        QFile f(file);
        if (f.open(QIODevice::ReadOnly)) { parse(f.readAll()); return; }
    }
    QNetworkRequest req(QUrl(QStringLiteral("https://odrs.gnome.org/1.0/reviews/api/ratings")));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Zirah Store"));
    req.setTransferTimeout(20000);
    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::finished, this, [reply, file, parse] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) return;
        const QByteArray data = reply->readAll();
        QFile f(file);
        if (f.open(QIODevice::WriteOnly)) f.write(data);
        parse(data);
    });
}

// ---- lookups and words ---------------------------------------------------------

const App *Store::find(const QString &id) const
{
    const auto it = m_index.constFind(id);
    return it == m_index.cend() ? nullptr : &m_apps.at(*it);
}

const InstalledInfo *Store::installedInfo(const QString &id) const
{
    for (const InstalledInfo &a : m_snap.apps)
        if (a.id == id) return &a;
    return nullptr;
}

QVariantMap Store::ratingOf(const QString &id) const
{
    if (!m_showReviews) return {};
    return m_ratings.value(id);
}

QString Store::niceSize(double b) const
{
    if (b <= 0) return QStringLiteral("—");
    if (b < 1000 * 1000) return tr("%1 KB").arg(std::max(1, qRound(b / 1000)));
    if (b < 1000.0 * 1000 * 1000) return tr("%1 MB").arg(qRound(b / 1e6));
    return tr("%1 GB").arg(QLocale().toString(b / 1e9, 'f', 1));
}

QString Store::whenWords(double secs, bool withTime) const
{
    if (secs <= 0) return {};
    const QDateTime t = QDateTime::fromSecsSinceEpoch(qint64(secs));
    const qint64 days = t.date().daysTo(QDate::currentDate());
    const QString time = t.time().toString(QStringLiteral("HH:mm"));
    if (days == 0) return withTime ? tr("Today, %1").arg(time) : tr("today");
    if (days == 1) return withTime ? tr("Yesterday, %1").arg(time) : tr("yesterday");
    if (days < 7) return QLocale().dayName(t.date().dayOfWeek());
    return QLocale().toString(t.date(), days > 300 ? QStringLiteral("d MMM yyyy") : QStringLiteral("d MMM"));
}

QString Store::runtimeWords(const QString &runtime) const
{
    // org.freedesktop.Platform/aarch64/24.08 → Freedesktop 24.08
    const QString id = runtime.section(QLatin1Char('/'), 0, 0);
    const QString branch = runtime.section(QLatin1Char('/'), 2, 2);
    QString name = id;
    if (id == QLatin1String("org.freedesktop.Platform")) name = QStringLiteral("Freedesktop");
    else if (id == QLatin1String("org.gnome.Platform")) name = QStringLiteral("GNOME");
    else if (id == QLatin1String("org.kde.Platform")) name = QStringLiteral("KDE");
    else if (id.startsWith(QLatin1String("org.freedesktop.Sdk"))) name = QStringLiteral("Freedesktop SDK");
    else name = id.section(QLatin1Char('.'), -2, -2);
    return branch.isEmpty() ? name : QStringLiteral("%1 %2").arg(name, branch);
}

// One part an install brings, in words
QString Store::partWords(const PlanPart &p, const QString &runtime) const
{
    // runtime/org.freedesktop.Platform.GL.default/aarch64/24.08
    const QString rest = p.ref.section(QLatin1Char('/'), 1);
    const QString id = p.ref.section(QLatin1Char('/'), 1, 1);
    if (p.ref.startsWith(QLatin1String("runtime/")) && rest == runtime) return tr("the %1 runtime").arg(runtimeWords(runtime));
    if (id.contains(QLatin1String(".GL.")) || id.contains(QLatin1String(".GL32.")) || id.contains(QLatin1String(".VAAPI.")))
        return tr("graphics drivers");
    if (id.contains(QLatin1String("openh264"), Qt::CaseInsensitive) || id.contains(QLatin1String("codecs"), Qt::CaseInsensitive)
        || id.contains(QLatin1String("ffmpeg"), Qt::CaseInsensitive))
        return tr("video codecs");
    if (id.endsWith(QLatin1String(".Locale"))) return tr("translations");
    if (id.endsWith(QLatin1String(".Platform"))) return tr("the %1 runtime").arg(runtimeWords(rest));
    return tr("extensions");
}

void Store::planFor(const QString &id, const QString &remote, const QString &ref)
{
    if (m_planning.contains(id)) return;
    m_planning.insert(id);
    const QString against = m_plansFor;
    auto *watcher = new QFutureWatcher<InstallPlan>(this);
    connect(watcher, &QFutureWatcher<InstallPlan>::finished, this, [this, watcher, id, remote, ref, against] {
        const InstallPlan plan = watcher->result();
        watcher->deleteLater();
        m_planning.remove(id);
        // Something was installed or removed meanwhile: work it out again
        if (against != m_plansFor) { planFor(id, remote, ref); return; }
        m_plans.insert(id, plan);   // a failure too: not asked again until what's here changes
        if (!plan.ok) {
            qWarning("zirah-store: couldn't work out what installing %s brings: %s", qPrintable(id), qPrintable(plan.error));
            return;
        }
        ++m_revision;
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run([remote, ref] { return planInstall(remote, ref); }));
}

QVariantMap Store::metered() const
{
    QFile f(qEnvironmentVariable("ZIRAH_NET_FILE", QStringLiteral("/run/zirah-net/network.json")));
    if (!f.open(QIODevice::ReadOnly)) return {{"metered", false}};
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    return {{"metered", o.value(QStringLiteral("metered")).toBool()}, {"name", o.value(QStringLiteral("name")).toString()}};
}

QVariantList Store::sections() const
{
    QVariantList out;
    for (const Section &s : kSections) {
        int n = 0;
        for (const App &a : m_apps)
            if (a.section == QLatin1String(s.key)) ++n;
        out << QVariantMap{{"key", s.key}, {"label", trS(s.label)}, {"icon", s.icon}, {"hue", s.hue}};
    }
    return out;
}

QVariantMap Store::sectionInfo(const QString &key) const
{
    for (const Section &s : kSections)
        if (key == QLatin1String(s.key)) return {{"key", s.key}, {"label", trS(s.label)}, {"icon", s.icon}, {"hue", s.hue}};
    return {};
}

QVariantMap Store::counts() const
{
    int updates = 0;
    for (const UpdateInfo &u : m_snap.updates)
        if (u.app && !m_held.contains(u.id)) ++updates;
    return {{"installed", int(m_snap.apps.size())}, {"updates", updates}, {"held", int(m_held.size())}, {"apps", int(m_apps.size())}};
}

bool Store::communityOn() const { return m_snap.communityOn; }
bool Store::autoUpdate() const { return m_settings.value(QStringLiteral("autoUpdate")).toBool(true); }

double Store::diskBytes() const
{
    double b = 0;
    for (const InstalledInfo &a : m_snap.apps) b += double(a.size);
    for (const RuntimeInfo &r : m_snap.runtimes) b += double(r.size);
    return b;
}

QVariantMap Store::card(const App &a) const
{
    const RemoteInfo ri = m_snap.remote.value(a.id);
    const QVariantMap rating = ratingOf(a.id);
    const bool checked = m_snap.checked.isEmpty() ? a.verified : m_snap.checked.contains(a.id);
    const bool installed = installedInfo(a.id) != nullptr;
    QString icon = a.icon;
    if (!icon.isEmpty() && !icon.startsWith(QLatin1String("sample:"))) icon = QUrl::fromLocalFile(icon).toString();
    // What installing it downloads, with its runtime and extensions, once worked out (planFor)
    const auto plan = m_plans.constFind(a.id);
    const double download = !installed && plan != m_plans.cend() && plan->ok && plan->download > 0 ? double(plan->download) : double(ri.download);
    return {{"id", a.id}, {"name", a.name}, {"summary", a.summary}, {"developer", a.developer.isEmpty() ? tr("Unknown maker") : a.developer},
            {"icon", icon}, {"section", a.section}, {"checked", checked}, {"community", !checked}, {"proprietary", a.proprietary},
            {"rating", rating.isEmpty() ? QString() : QLocale().toString(rating.value("avg").toDouble(), 'f', 1)},
            {"reviews", rating.value("total").toInt()},
            {"download", download}, {"size", niceSize(download)}, {"installed", installed}};
}

// ---- pages ------------------------------------------------------------------------

QVariantMap Store::home() const
{
    QVariantMap out;
    // Today's pick: well liked, with pictures, from checked publishers; a
    // different one each day
    QList<const App *> pool;
    for (const App &a : m_apps)
        if (!a.thumbs.isEmpty() && (m_snap.checked.isEmpty() || m_snap.checked.contains(a.id)) && !a.summary.isEmpty()
            && !wallsFrom(m_snap.remote.value(a.id).metadata).value("risky").toBool())   // never a risky one
            pool << &a;
    std::sort(pool.begin(), pool.end(), [this](const App *l, const App *r) {
        const int lt = m_ratings.value(l->id).value("total").toInt(), rt = m_ratings.value(r->id).value("total").toInt();
        if (lt != rt) return lt > rt;
        return l->latest() > r->latest();
    });
    pool = pool.mid(0, 14);
    QString heroId;
    if (!pool.isEmpty()) {
        const App *h = pool.at(QDate::currentDate().dayOfYear() % pool.size());
        heroId = h->id;
        QVariantMap hero = card(*h);
        const QByteArray md = m_snap.remote.value(h->id).metadata;
        const QVariantMap walls = wallsFrom(md);
        hero.insert("sectionLabel", sectionInfo(h->section).value("label"));
        hero.insert("hue", sectionInfo(h->section).value("hue"));
        hero.insert("shot", h->thumbs.value(0));
        QVariantList chips;
        chips << QVariantMap{{"text", walls.value("filesWord")}, {"icon", walls.value("filesOpen").toBool() ? "warn" : "photo"}};
        chips << QVariantMap{{"text", h->proprietary ? tr("Proprietary") : tr("Open source")}, {"icon", h->proprietary ? "copyright" : "code"}};
        hero.insert("chips", chips);
        hero.insert("risky", walls.value("risky"));
        out.insert("hero", hero);
        // Its Install button says what installing brings (card() once known)
        if (!m_sample && !hero.value("installed").toBool() && !m_plans.contains(h->id) && !h->ref.isEmpty()) {
            const QString id = h->id, remote = h->remote, ref = h->ref;
            QMetaObject::invokeMethod(const_cast<Store *>(this), [this, id, remote, ref] { const_cast<Store *>(this)->planFor(id, remote, ref); },
                                      Qt::QueuedConnection);
        }
    }
    // New and updated: the latest releases from checked publishers
    QList<const App *> fresh;
    for (const App &a : m_apps)
        if (a.id != heroId && (m_snap.checked.isEmpty() || m_snap.checked.contains(a.id)) && a.latest() > 0) fresh << &a;
    std::sort(fresh.begin(), fresh.end(), [](const App *l, const App *r) { return l->latest() > r->latest(); });
    QVariantList cards;
    for (const App *a : fresh.mid(0, 9)) cards << card(*a);
    out.insert("fresh", cards);
    return out;
}

QVariantList Store::section(const QString &key) const
{
    QList<const App *> list;
    for (const App &a : m_apps)
        if (a.section == key) list << &a;
    std::sort(list.begin(), list.end(), [this](const App *l, const App *r) {
        const int lt = m_ratings.value(l->id).value("total").toInt(), rt = m_ratings.value(r->id).value("total").toInt();
        if (lt != rt) return lt > rt;
        return l->name.compare(r->name, Qt::CaseInsensitive) < 0;
    });
    QVariantList out;
    for (const App *a : list.mid(0, 240)) out << card(*a);
    return out;
}

QVariantList Store::search(const QString &text) const
{
    const QString q = text.trimmed();
    if (q.isEmpty()) return {};
    QList<QPair<int, const App *>> hits;
    for (const App &a : m_apps) {
        int score = 0;
        if (a.name.startsWith(q, Qt::CaseInsensitive)) score = 100;
        else if (a.name.contains(q, Qt::CaseInsensitive)) score = 70;
        else if (a.keywords.filter(q, Qt::CaseInsensitive).size() > 0) score = 50;
        else if (a.id.contains(q, Qt::CaseInsensitive)) score = 40;
        else if (a.summary.contains(q, Qt::CaseInsensitive)) score = 30;
        else if (a.developer.contains(q, Qt::CaseInsensitive)) score = 20;
        if (score == 0) continue;
        score += std::min(20, int(std::log1p(m_ratings.value(a.id).value("total").toInt()) * 3));
        hits << qMakePair(score, &a);
    }
    std::stable_sort(hits.begin(), hits.end(), [](const auto &l, const auto &r) { return l.first > r.first; });
    QVariantList out;
    for (const auto &h : hits.mid(0, 120)) out << card(*h.second);
    return out;
}

QVariantMap Store::app(const QString &id)
{
    const App *a = find(id);
    const InstalledInfo *in = installedInfo(id);
    if (!a && !in) return {};
    App fallback;
    if (!a) {   // installed, but no longer listed (community off, or gone from Flathub)
        fallback.id = id;
        fallback.name = in->name.isEmpty() ? id : in->name;
        fallback.summary = in->summary;
        fallback.license = in->license;
        fallback.proprietary = in->license.contains(QLatin1String("proprietary"), Qt::CaseInsensitive);
        fallback.remote = in->origin;
        fallback.ref = in->ref;
        fallback.runtime = in->runtime;
        fallback.icon = exportedIcon(id);
        a = &fallback;
    }
    QVariantMap m = card(*a);
    const RemoteInfo ri = m_snap.remote.value(id);
    QByteArray md = in ? in->metadata : ri.metadata;
    if (md.isEmpty() && !m_sample) {
        if (!m_fetchedMeta.contains(id)) m_fetchedMeta.insert(id, fetchMetadata(a->remote, a->ref));
        md = m_fetchedMeta.value(id);
    }
    const QVariantMap walls = wallsFrom(md);
    m.insert("walls", walls);
    m.insert("risky", walls.value("risky"));
    m.insert("x11Only", walls.value("x11Only"));
    m.insert("paragraphs", a->paragraphs);
    m.insert("shots", a->shots);
    m.insert("thumbs", a->thumbs);
    m.insert("license", a->license);
    m.insert("homepage", a->homepage);
    m.insert("remote", a->remote);
    m.insert("ref", a->ref);
    m.insert("sectionLabel", sectionInfo(a->section).value("label"));
    m.insert("hue", sectionInfo(a->section).value("hue"));
    QVariantList releases;
    for (const Release &r : a->releases) releases << QVariantMap{{"version", r.version}, {"when", whenWords(double(r.when))}, {"text", r.text}};
    m.insert("releases", releases);
    m.insert("version", a->releases.isEmpty() ? QString() : a->releases.first().version);
    m.insert("versionDate", a->releases.isEmpty() ? QString() : QLocale().toString(QDateTime::fromSecsSinceEpoch(a->releases.first().when).date(), QStringLiteral("d MMMM")));

    // Sizes, and the runtime it shares (or brings)
    const QString runtimeRef = QStringLiteral("runtime/") + a->runtime;
    const RuntimeInfo *rt = nullptr;
    for (const RuntimeInfo &r : m_snap.runtimes)
        if (r.ref == runtimeRef) rt = &r;
    const double here = in ? double(in->size) : double(ri.installed);
    m.insert("sizeText", in ? tr("%1 here").arg(niceSize(here)) : tr("%1 download · %2 here").arg(niceSize(double(ri.download)), niceSize(here)));
    QString runtimeText;
    if (!a->runtime.isEmpty()) {
        const int users = rt ? rt->users - (in ? 1 : 0) : 0;
        if (users > 0) runtimeText = (users == 1 ? tr("Shares the %1 runtime with 1 other app here") : tr("Shares the %1 runtime with %2 other apps here").arg(QStringLiteral("%1"), QString::number(users))).arg(runtimeWords(a->runtime));
        else if (rt) runtimeText = tr("Uses the %1 runtime, already here").arg(runtimeWords(a->runtime));
        else {
            const RemoteInfo rr = m_snap.runtimesOffered.value(runtimeRef);
            runtimeText = rr.download > 0 ? tr("Brings the %1 runtime (%2 download), shared by apps that need it").arg(runtimeWords(a->runtime), niceSize(double(rr.download)))
                                          : tr("Brings the %1 runtime, shared by apps that need it").arg(runtimeWords(a->runtime));
            if (!in && rr.download > 0) {
                m.insert("size", tr("%1 with its runtime").arg(niceSize(double(ri.download + rr.download))));
                m.insert("sizeText", tr("%1 download · %2 here, plus its runtime").arg(niceSize(double(ri.download)), niceSize(here)));
            }
        }
    }
    // Not installed: what installing it really brings, as Flatpak works it out
    // (the guesses above until then, or when that can't be asked)
    if (!in && !m_sample && !a->ref.isEmpty()) {
        const auto plan = m_plans.constFind(id);
        if (plan == m_plans.cend()) {
            planFor(id, a->remote, a->ref);
        } else if (plan->ok && plan->download > 0) {
            const QString download = niceSize(double(plan->download)), disk = niceSize(double(plan->installed));
            m.insert("size", download);
            m.insert("sizeLine", tr("%1 download · %2 on disk").arg(download, disk));
            m.insert("sizeText", tr("%1 download · %2 on disk").arg(download, disk));
            // What comes with it, in words: "the GNOME 47 runtime, graphics drivers and translations"
            QStringList brings;
            bool translations = false;
            qint64 withDisk = 0;
            for (const PlanPart &p : plan->parts) {
                if (p.ref == a->ref) continue;
                if (p.partial) { translations = true; continue; }
                const QString w = partWords(p, a->runtime);
                if (!brings.contains(w)) brings << w;
                withDisk += p.installed;
            }
            // (only translations: the runtime words above stay)
            if (!brings.isEmpty()) {
                if (translations && !brings.contains(tr("translations"))) brings << tr("translations");
                const QString list = brings.size() == 1 ? brings.first()
                                   : tr("%1 and %2").arg(brings.mid(0, brings.size() - 1).join(QStringLiteral(", ")), brings.last());
                runtimeText = tr("Comes with %1 (%2), which other apps can share").arg(list, niceSize(double(withDisk)));
            }
        }
    }
    m.insert("runtimeText", runtimeText);

    // Installed: its version, updates, going back
    m.insert("installedVersion", in ? in->version : QString());
    bool update = false;
    for (const UpdateInfo &u : m_snap.updates)
        if (u.id == id) update = true;
    m.insert("updateAvailable", update);
    const QJsonObject held = m_held.value(id).toObject();
    m.insert("held", !held.isEmpty());
    m.insert("heldVersion", held.value(QStringLiteral("version")).toString());
    const QJsonArray hist = m_history.value(id).toArray();
    QString backVersion;
    for (int i = int(hist.size()) - 1; i >= 0; --i) {
        const QJsonObject e = hist.at(i).toObject();
        if (e.value(QStringLiteral("kind")).toString() == QLatin1String("update") && (!in || e.value(QStringLiteral("toCommit")).toString() == in->commit || m_sample)) {
            backVersion = e.value(QStringLiteral("fromVersion")).toString();
            if (backVersion.isEmpty()) backVersion = tr("the version before");
            break;
        }
    }
    m.insert("backVersion", backVersion);
    m.insert("needsAdmin", needsAdmin(id));
    // A borrower's own (src/lend): in their space, theirs to remove
    m.insert("mine", in && in->user);
    return m;
}

bool Store::lent() const { return lend()->borrower(); }

bool Store::noInstalls() const
{
    LendInfo *l = lend();
    return l->borrower() && (l->child() || !l->status().value(QStringLiteral("switches")).toMap().value(QStringLiteral("installs"), true).toBool());
}

bool Store::needsAdmin(const QString &id) const
{
    const App *a = find(id);
    return !a || a->remote != QLatin1String("flathub") || (!m_snap.checked.isEmpty() && !m_snap.checked.contains(id));
}

QVariantMap Store::installedPage() const
{
    struct Row
    {
        QVariantMap m;
        double bytes;
    };
    QList<Row> rows;
    double total = 0, shared = 0;
    for (const InstalledInfo &in : m_snap.apps) {
        const App *a = find(in.id);
        QVariantMap m;
        if (a) m = card(*a);
        else {
            const QString icon = exportedIcon(in.id);
            m = {{"id", in.id}, {"name", in.name.isEmpty() ? in.id : in.name}, {"developer", QString()}, {"checked", in.origin == QLatin1String("flathub")},
                 {"community", in.origin != QLatin1String("flathub")}, {"proprietary", in.license.contains(QLatin1String("proprietary"), Qt::CaseInsensitive)},
                 {"icon", icon.isEmpty() ? QString() : QUrl::fromLocalFile(icon).toString()}};
        }
        m.insert("version", in.version);
        m.insert("sizeBytes", double(in.size));
        m.insert("sizeText", niceSize(double(in.size)));
        // When it last changed
        const QJsonArray hist = m_history.value(in.id).toArray();
        const double when = hist.isEmpty() ? 0 : hist.last().toObject().value(QStringLiteral("when")).toDouble();
        const QString kind = hist.isEmpty() ? QString() : hist.last().toObject().value(QStringLiteral("kind")).toString();
        m.insert("whenText", when <= 0 ? QString() : (kind == QLatin1String("install") ? tr("Installed %1") : tr("Updated %1")).arg(whenWords(when)));
        m.insert("held", m_held.contains(in.id));
        total += double(in.size);
        rows << Row{m, double(in.size)};
    }
    std::sort(rows.begin(), rows.end(), [](const Row &l, const Row &r) { return l.bytes > r.bytes; });
    QStringList runtimeNames;
    for (const RuntimeInfo &r : m_snap.runtimes) {
        shared += double(r.size);
        if (!r.id.contains(QLatin1String(".Locale")) && !r.id.contains(QLatin1String(".GL.")) && !r.id.contains(QLatin1String("codecs"))
            && !r.id.contains(QLatin1String(".Debug")) && !runtimeNames.contains(runtimeWords(r.ref.mid(8))))
            runtimeNames << runtimeWords(r.ref.mid(8));
    }
    total += shared;
    const double biggest = std::max(shared, rows.isEmpty() ? 0.0 : rows.first().bytes);
    QVariantList list, segments;
    segments << QVariantMap{{"name", tr("Shared parts")}, {"bytes", shared}, {"text", niceSize(shared)}, {"shared", true}};
    double rest = 0;
    int restCount = 0;
    for (int i = 0; i < rows.size(); ++i) {
        QVariantMap m = rows.at(i).m;
        m.insert("pct", biggest > 0 ? rows.at(i).bytes / biggest : 0.0);
        list << m;
        if (i < 4) segments << QVariantMap{{"name", m.value("name")}, {"id", m.value("id")}, {"bytes", rows.at(i).bytes}, {"text", niceSize(rows.at(i).bytes)}};
        else { rest += rows.at(i).bytes; ++restCount; }
    }
    if (restCount > 0) segments << QVariantMap{{"name", tr("%1 more").arg(restCount)}, {"bytes", rest}, {"text", niceSize(rest)}, {"more", true}};
    int appsUsing = 0;
    for (const RuntimeInfo &r : m_snap.runtimes) appsUsing = std::max(appsUsing, r.users);
    const QVariantMap sharedRow{{"name", tr("Shared parts")}, {"sizeBytes", shared}, {"sizeText", niceSize(shared)}, {"pct", biggest > 0 ? shared / biggest : 0.0},
                                {"sub", runtimeNames.isEmpty() ? tr("Runtimes the apps share") : (m_snap.apps.size() == 1 ? tr("%1 runtimes · used by 1 app") : tr("%1 runtimes · used by %2 apps").arg(QStringLiteral("%1"), QString::number(m_snap.apps.size()))).arg(runtimeNames.mid(0, 3).join(tr(" and ")))},
                                {"whenText", tr("Go when no app needs them")}};
    const qint64 lastCheck = qint64(m_stateStatus.value(QStringLiteral("lastCheck")).toDouble());
    int waiting = 0;
    for (const UpdateInfo &u : m_snap.updates)
        if (u.app && !m_held.contains(u.id)) ++waiting;
    return {{"total", total}, {"totalText", niceSize(total)}, {"count", int(rows.size())}, {"rows", list}, {"segments", segments},
            {"shared", sharedRow}, {"hasShared", shared > 0}, {"lastCheck", whenWords(double(lastCheck), true)},
            {"lastCheckAgo", lastCheck > 0 ? qint64((QDateTime::currentSecsSinceEpoch() - lastCheck) / 60) : -1}, {"waiting", waiting}};
}

QVariantMap Store::updatesPage() const
{
    // The week's updates, per day
    const QJsonObject days = m_stateStatus.value(QStringLiteral("days")).toObject();
    QVariantList bars;
    int week = 0, most = 1;
    for (int i = 6; i >= 0; --i) {
        const QDate d = QDate::currentDate().addDays(-i);
        const int n = days.value(d.toString(Qt::ISODate)).toInt();
        week += n;
        most = std::max(most, n);
        bars << QVariantMap{{"d", QLocale().dayName(d.dayOfWeek(), QLocale::ShortFormat)}, {"n", n}};
    }
    // Waiting: found by the timer on a metered network, or by the store just now
    QVariantList pending;
    double pendingBytes = 0;
    for (const UpdateInfo &u : m_snap.updates) {
        if (!u.app) continue;
        const App *a = find(u.id);
        const InstalledInfo *in = installedInfo(u.id);
        QVariantMap m = a ? card(*a) : QVariantMap{{"id", u.id}, {"name", in ? in->name : u.id}};
        m.insert("from", in ? in->version : QString());
        m.insert("to", a && !a->releases.isEmpty() ? a->releases.first().version : QString());
        m.insert("what", a && !a->releases.isEmpty() ? a->releases.first().text : QString());
        m.insert("sizeText", niceSize(double(u.download)));
        m.insert("held", m_held.contains(u.id));
        m.insert("heldVersion", m_held.value(u.id).toObject().value(QStringLiteral("version")).toString());
        if (!m_held.contains(u.id)) pendingBytes += double(u.download);
        pending << m;
    }
    // Updated lately, newest first
    struct Done
    {
        QVariantMap m;
        double when;
    };
    QList<Done> recent;
    for (auto it = m_history.begin(); it != m_history.end(); ++it) {
        const QJsonArray list = it.value().toArray();
        const InstalledInfo *in = installedInfo(it.key());
        if (!in && !m_sample) continue;
        for (int i = 0; i < list.size(); ++i) {
            const QJsonObject e = list.at(i).toObject();
            const QString kind = e.value(QStringLiteral("kind")).toString();
            if (kind != QLatin1String("update") && kind != QLatin1String("back")) continue;
            const App *a = find(it.key());
            QVariantMap m = a ? card(*a) : QVariantMap{{"id", it.key()}, {"name", in ? in->name : it.key()}};
            m.insert("from", e.value(QStringLiteral("fromVersion")).toString());
            m.insert("to", e.value(QStringLiteral("toVersion")).toString());
            m.insert("kind", kind);
            m.insert("when", whenWords(e.value(QStringLiteral("when")).toDouble(), true));
            QString what;
            if (kind == QLatin1String("back")) what = tr("Went back; kept here until you let it update");
            else if (a)
                for (const Release &r : a->releases)
                    if (r.version == e.value(QStringLiteral("toVersion")).toString()) what = r.text;
            m.insert("what", what.isEmpty() ? e.value(QStringLiteral("what")).toString() : what);
            // Only the newest change of an app can be undone, and only if it's still the version here
            const bool newest = i == list.size() - 1;
            m.insert("canGoBack", newest && kind == QLatin1String("update") && (m_sample || (in && e.value(QStringLiteral("toCommit")).toString() == in->commit)));
            m.insert("held", kind == QLatin1String("back") && newest && m_held.contains(it.key()));
            m.insert("downloadText", niceSize(e.value(QStringLiteral("bytes")).toDouble()));
            recent << Done{m, e.value(QStringLiteral("when")).toDouble()};
        }
    }
    std::sort(recent.begin(), recent.end(), [](const Done &l, const Done &r) { return l.when > r.when; });
    QVariantList recentList;
    for (const Done &d : recent.mid(0, 20)) recentList << d.m;

    // When the timer looks next
    QString next;
    if (!m_sample) {
        // Plain calls (QDBusInterface would ask systemd to describe itself first)
        auto timerProperty = [](const char *name) -> qint64 {
            QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"),
                                                            QStringLiteral("/org/freedesktop/systemd1/unit/zirah_2dstore_2dupdate_2etimer"),
                                                            QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
            m.setArguments({QStringLiteral("org.freedesktop.systemd1.Timer"), QString::fromLatin1(name)});
            const QDBusMessage reply = QDBusConnection::systemBus().call(m, QDBus::Block, 1000);
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return 0;
            return reply.arguments().first().value<QDBusVariant>().variant().toLongLong();
        };
        const qint64 realtime = timerProperty("NextElapseUSecRealtime");
        const qint64 monotonic = timerProperty("NextElapseUSecMonotonic");
        qint64 secs = 0;
        if (realtime > 0) secs = realtime / 1000000 - QDateTime::currentSecsSinceEpoch();
        if (monotonic > 0) {
            timespec ts{};
            clock_gettime(CLOCK_MONOTONIC, &ts);
            const qint64 m = monotonic / 1000000 - qint64(ts.tv_sec);
            if (secs <= 0 || (m > 0 && m < secs)) secs = m;
        }
        if (secs > 0) {
            const qint64 mins = secs / 60;
            next = mins <= 1 ? tr("in a minute") : mins < 60 ? tr("in %1 minutes").arg(mins) : (mins + 30) / 60 == 1 ? tr("in an hour") : tr("in %1 hours").arg((mins + 30) / 60);
        }
    } else {
        next = tr("in %1 hours").arg(3);
    }
    const QJsonObject wait = m_stateStatus.value(QStringLiteral("waiting")).toObject();
    const QVariantMap m = metered();
    QVariantMap waiting;
    int waitingCount = 0;
    for (const QVariant &p : pending)
        if (!p.toMap().value("held").toBool()) ++waitingCount;
    if (waitingCount > 0)
        waiting = {{"count", waitingCount}, {"bytes", pendingBytes}, {"bytesText", niceSize(pendingBytes)},
                   {"metered", m.value("metered").toBool() || wait.value(QStringLiteral("why")).toString() == QLatin1String("metered")},
                   {"network", m.value("name").toString().isEmpty() ? wait.value(QStringLiteral("network")).toString() : m.value("name").toString()},
                   {"battery", wait.value(QStringLiteral("why")).toString() == QLatin1String("battery") && zirah::power::read().onBattery},
                   {"off", !autoUpdate()}};
    return {{"week", week}, {"bars", bars}, {"most", most}, {"next", next}, {"pending", pending}, {"waiting", waiting}, {"recent", recentList},
            {"autoUpdate", autoUpdate()}, {"lastCheck", whenWords(m_stateStatus.value(QStringLiteral("lastCheck")).toDouble(), true)}};
}

// ---- changes -----------------------------------------------------------------------

void Store::runHelper(const QString &id, const QString &kind, bool admin, const QStringList &args)
{
    if (m_jobs.contains(id)) return;
    m_jobs.insert(id, QVariantMap{{"kind", kind}, {"progress", 0}, {"status", admin ? tr("Waiting for the administrator’s password") : tr("Starting")}});
    emit jobsChanged();
    if (m_sample) { fakeJob(id, kind); return; }
    auto *p = new QProcess(this);
    // --watch-stdin: the helper stops (Flatpak's steps undone or finished,
    // helper.cpp) when this end of its standard input closes: when the store
    // quits, or its unit is stopped, or it crashes. Through pkexec it is
    // root, and no signal of ours (nor of the unit's stop) reaches it
    if (lent()) {
        // A borrower's own installation: as themselves, no root, no polkit
        p->setProgram(QString::fromLatin1(kHelper));
        p->setArguments(QStringList{QStringLiteral("--user"), QStringLiteral("--watch-stdin")} + args);
    } else {
        p->setProgram(QStringLiteral("/usr/bin/pkexec"));
        p->setArguments(QStringList{QString::fromLatin1(admin ? kAdmin : kHelper), QStringLiteral("--watch-stdin")} + args);
    }
    p->setProperty("zirahStoreHelper", true);
    p->setProcessChannelMode(QProcess::SeparateChannels);
    auto lastError = std::make_shared<QString>();
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p, id, lastError] {
        while (p->canReadLine()) {
            const QJsonObject o = QJsonDocument::fromJson(p->readLine()).object();
            if (o.contains(QStringLiteral("error"))) { *lastError = o.value(QStringLiteral("error")).toString(); continue; }
            if (!o.contains(QStringLiteral("progress")) && !o.contains(QStringLiteral("status"))) continue;
            QVariantMap j = m_jobs.value(id).toMap();
            if (o.contains(QStringLiteral("progress"))) j.insert("progress", o.value(QStringLiteral("progress")).toInt());
            const QString st = o.value(QStringLiteral("status")).toString();
            if (st == QLatin1String("waiting")) j.insert("status", tr("Waiting for another change to finish"));
            else if (st == QLatin1String("checking")) j.insert("status", tr("Asking Flathub"));
            else if (st.startsWith(QLatin1String("refreshing"))) j.insert("status", tr("Getting the list of apps"));
            else if (o.contains(QStringLiteral("ref"))) {
                const QString ref = o.value(QStringLiteral("ref")).toString();
                const QString what = ref.startsWith(QLatin1String("runtime/")) ? tr("Shared parts: %1").arg(ref.section(QLatin1Char('/'), 1, 1)) : QString();
                j.insert("status", what.isEmpty() ? tr("%1 of %2").arg(o.value(QStringLiteral("step")).toInt()).arg(o.value(QStringLiteral("steps")).toInt()) : what);
            }
            m_jobs.insert(id, j);
            emit jobsChanged();
        }
    });
    connect(p, &QProcess::finished, this, [this, p, id, kind, lastError](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        m_jobs.remove(id);
        emit jobsChanged();
        const bool ok = st == QProcess::NormalExit && code == 0;
        QString text = *lastError;
        if (!ok && (code == 126 || code == 127) && text.isEmpty()) text = tr("No password was given, so nothing changed.");
        if (!ok && text.isEmpty()) text = QString::fromUtf8(p->readAllStandardError()).trimmed().section(QLatin1Char('\n'), -1);
        emit done(id, kind, ok, text);
        // Chromium-based and Electron apps: Wayland and typing switches (chromiumflags.h)
        if (ok && (kind == QLatin1String("install") || kind == QLatin1String("update") || kind == QLatin1String("remove")))
            (void)QtConcurrent::run([] { zirah::chromium::sweep(); });
        // The first list couldn't be fetched: say so instead of waiting forever
        if (kind == QLatin1String("refresh") && !ok && m_apps.isEmpty()) {
            setStatus(QStringLiteral("error"), tr("Zirah Store couldn’t get the list of apps from Flathub: %1 It tries again when you press F5, and by itself in a while.")
                                                   .arg(text.isEmpty() ? tr("no answer.") : text + QLatin1Char('.')));
            m_refreshedOnce = false;
            ++m_revision;
            emit changed();
            return;
        }
        m_reload.start();
    });
    p->start();
}

// The helpers still at work when the Store quits. Closing their standard
// input stops them (--watch-stdin: Flatpak's steps undone or finished,
// helper.cpp), usually within half a second; they're waited for, briefly, so
// the QProcess isn't destroyed while one runs ("Destroyed while process
// ("/usr/bin/pkexec") is still running", then a kill a root helper doesn't
// get and a 30-s wait). One still asking for the password is pkexec itself,
// the person's own: SIGTERM ends it. One that doesn't stop in time (a Flatpak
// step that doesn't hear the stop) is let go: its input and output close as
// the Store goes, its parent's death sends it SIGTERM, and it ends itself
// 30 s after the stop at the latest (a refresh, 1 s: helper.cpp). The Store's
// unit stopped from outside (log out) comes here too: main.cpp quits on SIGTERM.
void Store::stopHelpers()
{
    QList<QProcess *> running;
    for (QProcess *p : findChildren<QProcess *>(Qt::FindDirectChildrenOnly)) {
        if (!p->property("zirahStoreHelper").toBool() || p->state() == QProcess::NotRunning) continue;
        disconnect(p, nullptr, this, nullptr);   // its answers go nowhere now: nothing of the pages reacts
        p->closeWriteChannel();
        running << p;
    }
    if (running.isEmpty()) return;
    QDeadlineTimer deadline(2500);
    for (QProcess *p : std::as_const(running))
        p->waitForFinished(int(qMax<qint64>(1, deadline.remainingTime())));
    deadline.setRemainingTime(1000);
    for (QProcess *p : std::as_const(running)) {
        if (p->state() == QProcess::NotRunning) continue;
        p->terminate();   // (refused, EPERM, once pkexec has become the root helper)
        p->waitForFinished(int(qMax<qint64>(1, deadline.remainingTime())));
    }
    for (QProcess *p : std::as_const(running)) {
        if (p->state() == QProcess::NotRunning) continue;
        qInfo("zirah-store: a helper (pid %lld) is still stopping; it ends by itself", qint64(p->processId()));
        p->setParent(nullptr);   // kept, never destroyed: the Store is quitting
    }
}

void Store::fakeJob(const QString &id, const QString &kind)
{
    auto *t = new QTimer(this);
    t->setInterval(120);
    connect(t, &QTimer::timeout, this, [this, t, id, kind] {
        QVariantMap j = m_jobs.value(id).toMap();
        const int p = j.value("progress").toInt() + 4;
        if (p >= 100) {
            t->deleteLater();
            m_jobs.remove(id);
            emit jobsChanged();
            emit done(id, kind, true, QString());
            return;
        }
        j.insert("progress", p);
        j.insert("status", tr("%1 of %2").arg(p < 50 ? 1 : 2).arg(2));
        m_jobs.insert(id, j);
        emit jobsChanged();
    });
    t->start();
}

// While it's lent, what's the owner's to do (src/lend)
QString Store::ownersOnly() const { return tr("While this computer is lent, only %1 can change that.").arg(lend()->ownerFirst()); }

void Store::install(const QString &id)
{
    const App *a = find(id);
    if (!a) return;
    const bool admin = needsAdmin(id);
    if (lent()) {
        // Into the borrower's own space, checked apps only; none for a child
        if (noInstalls()) { emit done(id, QStringLiteral("install"), false, tr("%1 lent this computer to %2 without new apps.").arg(lend()->ownerFirst(), lend()->name())); return; }
        if (admin) { emit done(id, QStringLiteral("install"), false, tr("Only apps from checked publishers can be installed while this computer is lent.")); return; }
        runHelper(id, QStringLiteral("install"), false, {QStringLiteral("install"), a->ref});
        return;
    }
    if (admin) runHelper(id, QStringLiteral("install"), true, {QStringLiteral("install"), a->ref, a->remote});
    else runHelper(id, QStringLiteral("install"), false, {QStringLiteral("install"), a->ref});
}

void Store::remove(const QString &id)
{
    if (lent()) {
        // Only the borrower's own; the owner's apps stay
        const InstalledInfo *in = installedInfo(id);
        if (!in || !in->user) {
            const App *a = find(id);
            emit done(id, QStringLiteral("remove"), false, tr("%1 is there for everyone on this computer. Only %2 can remove it.").arg(a ? a->name : id, lend()->ownerFirst()));
            return;
        }
        runHelper(id, QStringLiteral("remove"), false, {QStringLiteral("remove"), id});
        return;
    }
    runHelper(id, QStringLiteral("remove"), true, {QStringLiteral("remove"), id});
}

void Store::updateApps(const QStringList &ids)
{
    const QString key = ids.size() == 1 ? ids.first() : QStringLiteral("*updates");
    // (a borrower's helper sees only their own installation)
    runHelper(key, QStringLiteral("update"), false, QStringList{QStringLiteral("update")} + ids);
}

void Store::goBack(const QString &id)
{
    if (lent()) { emit done(id, QStringLiteral("goback"), false, ownersOnly()); return; }
    runHelper(id, QStringLiteral("goback"), false, {QStringLiteral("goback"), id});
}
void Store::release(const QString &id)
{
    // (kept at a version by the owner: theirs to let go)
    if (lent()) { emit done(id, QStringLiteral("release"), false, ownersOnly()); return; }
    runHelper(id, QStringLiteral("release"), false, {QStringLiteral("release"), id});
}

void Store::setCommunity(bool on)
{
    if (lent()) { emit done(QStringLiteral("*community"), QStringLiteral("community"), false, ownersOnly()); return; }
    runHelper(QStringLiteral("*community"), QStringLiteral("community"), true, {QStringLiteral("community"), on ? QStringLiteral("on") : QStringLiteral("off")});
    if (m_sample) { m_snap.communityOn = on; ++m_revision; emit changed(); }
}

void Store::setAutoUpdate(bool on)
{
    if (lent()) { emit done(QStringLiteral("*autoupdate"), QStringLiteral("autoupdate"), false, ownersOnly()); return; }
    runHelper(QStringLiteral("*autoupdate"), QStringLiteral("autoupdate"), false, {QStringLiteral("autoupdate"), on ? QStringLiteral("on") : QStringLiteral("off")});
    if (m_sample) { m_settings.insert(QStringLiteral("autoUpdate"), on); ++m_revision; emit changed(); }
}

void Store::setShowReviews(bool on)
{
    m_showReviews = on;
    QSettings().setValue(QStringLiteral("showReviews"), on);
    if (on && m_ratings.isEmpty()) fetchRatings();
    ++m_revision;
    emit changed();
}

void Store::refresh()
{
    if (m_sample) return;
    // (the list is the system's, fetched by the owner's store and the timer)
    if (lent()) { load(true); return; }
    runHelper(QStringLiteral("*refresh"), QStringLiteral("refresh"), false, {QStringLiteral("refresh")});
}

void Store::launch(const QString &id)
{
    if (m_sample) return;
    // As a service of its own, like the shell starts apps; a game or an X11 app
    // on an X screen of its own and the NVIDIA card (src/common/gamelaunch.h)
    const App *a = find(id);
    QStringList args{QStringLiteral("--user"), QStringLiteral("--collect"), QStringLiteral("--quiet"), QStringLiteral("--slice=app.slice")};
    for (const QString &e : zirah::gamelaunch::environment(id, a && a->section == QLatin1String("play") ? QStringList{QStringLiteral("Game")} : QStringList()))
        args << QStringLiteral("--setenv=") + e;
    args += zirah::xscreen::wrap({QStringLiteral("/usr/bin/flatpak"), QStringLiteral("run"), id});
    QProcess::startDetached(QStringLiteral("/usr/bin/systemd-run"), args);
}

QVariantMap Store::games() const
{
    static const QString steam = QStringLiteral("com.valvesoftware.Steam");
    // (the sample's pictures of both chips: ZIRAH_STORE_SAMPLE_CHIP=x86_64 on an ARM machine)
    const QString arch = m_sample && qEnvironmentVariableIsSet("ZIRAH_STORE_SAMPLE_CHIP") ? qEnvironmentVariable("ZIRAH_STORE_SAMPLE_CHIP")
                                                                                       : QSysInfo::currentCpuArchitecture();
    const bool x86 = arch == QLatin1String("x86_64");
    const bool installed = installedInfo(steam) != nullptr;
    // Valve makes Steam for x86-64 only (28 Dec 2026). The community listing,
    // when it's on, says so for this chip; else Get Steam finds out
    const bool listed = m_snap.remote.contains(steam);
    const QVariantMap job = m_jobs.value(steam).toMap();
    return {{"installed", installed}, {"chip", x86 ? QStringLiteral("x86_64") : QStringLiteral("aarch64")},
            {"steamHere", x86 || listed}, {"busy", !job.isEmpty()}, {"progress", job.value("progress")},
            {"lent", lent()}, {"sample", m_sample}};
}

void Store::getSteam()
{
    static const QString steam = QStringLiteral("com.valvesoftware.Steam");
    if (installedInfo(steam)) { launch(steam); return; }
    if (lent()) { emit done(steam, QStringLiteral("install"), false, tr("Steam can’t be installed while this computer is lent.")); return; }
    if (m_sample) { fakeJob(steam, QStringLiteral("install")); return; }
    // (zirah-store-admin game: Steam only, from the community remote without listing it)
    runHelper(steam, QStringLiteral("install"), true, {QStringLiteral("game"), steam});
}

QVariantList Store::shelf(bool community) const
{
    QVariantList out;
    // Installed ones first, then the newest from the list
    for (const InstalledInfo &in : m_snap.apps) {
        const App *a = find(in.id);
        if (a && (in.origin == QLatin1String("flathub-community")) == community) out << card(*a);
        if (out.size() == 4) return out;
    }
    QList<const App *> list;
    for (const App &a : m_apps)
        if ((a.remote == QLatin1String("flathub-community")) == community) list << &a;
    std::sort(list.begin(), list.end(), [](const App *l, const App *r) { return l->latest() > r->latest(); });
    for (const App *a : list) {
        bool dup = false;
        for (const QVariant &v : out) dup = dup || v.toMap().value("id").toString() == a->id;
        if (!dup) out << card(*a);
        if (out.size() == 4) return out;
    }
    // Community apps aren't listed while the switch is off: drawn stand-ins
    static const char *glyphs[] = {"briefcase", "box", "book", "pen"};
    static const char *hues[] = {"#16A34A", "#0D9488", "#B45309", "#2563EB"};
    for (int i = int(out.size()); i < 4; ++i)
        out << QVariantMap{{"id", QStringLiteral("x%1").arg(i)}, {"icon", QStringLiteral("sample:%1|%2").arg(QLatin1String(hues[i]), QLatin1String(glyphs[i]))}};
    return out;
}

void Store::startProgram(const QString &name, const QStringList &args)
{
    // Only Zirah's own programs the pages point to
    static const QStringList allowed{QStringLiteral("zirah-lockers"), QStringLiteral("zirah-control-panel"), QStringLiteral("zirah-office")};
    if (!allowed.contains(name) || m_sample) return;
    QProcess::startDetached(QStringLiteral("/usr/bin/systemd-run"),
                            QStringList{QStringLiteral("--user"), QStringLiteral("--collect"), QStringLiteral("--quiet"), QStringLiteral("--slice=app.slice"),
                                        QStringLiteral("/usr/bin/") + name} + args);
}
}
