// SPDX-License-Identifier: GPL-3.0-or-later
#include "temps.h"
#include "doctorapp.h"
#include "findings.h"
#include "logbook.h"
#include "space.h"
#include "spacescan.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUuid>
#include <QtConcurrent>

#include <unistd.h>
#ifdef Q_OS_LINUX
#include <sys/vfs.h>
#endif

using namespace doctor::temps;

static TempFiles *g_temps = nullptr;

namespace
{
QString downloadsDir()
{
    const QString d = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    return d.isEmpty() ? QDir::homePath() + QStringLiteral("/Downloads") : d;
}

QString stateFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/downloads/state.json"); }

// /tmp in memory (tmpfs): a restart clears it anyway
bool inMemory(const QString &path)
{
#ifdef Q_OS_LINUX
    struct statfs s;
    return ::statfs(QFile::encodeName(path).constData(), &s) == 0 && s.f_type == 0x01021994;
#else
    Q_UNUSED(path)
    return false;
#endif
}

struct Look
{
    Scan scan;
    bool tmpInMemory = false;
    QStringList holdable;      // the piles on the log's own file system
    qint64 kept[4] = {0, 0, 0, 0};
};

Look lookNow(const Roots &roots, const std::shared_ptr<std::atomic_bool> &stop, bool keptToo)
{
    Look l;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const OpenSet open = openFiles(QStringLiteral("/proc"), uint(getuid()));
    l.scan = scan(roots, uint(getuid()), now, open, stop.get());
    l.tmpInMemory = inMemory(roots.tmp);
    const QString logHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const quint64 logDev = doctor::space::deviceOf(logHome);
    if (!l.tmpInMemory && doctor::space::deviceOf(roots.tmp) == logDev) l.holdable << QStringLiteral("tmp");
    if (doctor::space::deviceOf(roots.varTmp) == logDev) l.holdable << QStringLiteral("vartmp");
    if (doctor::space::deviceOf(roots.downloads) == logDev) l.holdable << QStringLiteral("partial");
    if (keptToo) {
        // The caches that stay: only measured, never touched
        const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
        l.kept[0] = doctor::space::sizeOf(cache + QStringLiteral("/thumbnails")).bytes;
        l.kept[1] = doctor::space::sizeOf(cache + QStringLiteral("/mozilla/firefox")).bytes;
        l.kept[2] = doctor::space::sizeOf(logHome + QStringLiteral("/zirah/search")).bytes + doctor::space::sizeOf(cache + QStringLiteral("/zirah/search")).bytes;
        l.kept[3] = doctor::space::sizeOf(cache + QStringLiteral("/fontconfig")).bytes;
    }
    return l;
}
}

TempFiles::TempFiles(QObject *parent) : DoctorArea(QStringLiteral("temps"), parent) {}

TempFiles::~TempFiles()
{
    if (m_stop) m_stop->store(true);
}

TempFiles *TempFiles::instance()
{
    if (!g_temps) g_temps = new TempFiles(qApp);
    QJSEngine::setObjectOwnership(g_temps, QJSEngine::CppOwnership);
    return g_temps;
}

Roots TempFiles::roots() const
{
    Roots r;
    r.downloads = downloadsDir();
    QFile f(stateFile());
    if (f.open(QIODevice::ReadOnly)) r.downloadIds = downloadIds(f.read(8 << 20));
    return r;
}

bool TempFiles::held(const QString &pile) const { return m_holdable.contains(pile); }

qint64 TempFiles::diskBytes() const
{
    qint64 n = 0;
    for (const Item &i : m_scan.items)
        if (i.old && held(i.pile)) n += i.bytes;
    return n;
}

bool TempFiles::allHeld() const
{
    for (const Item &i : m_scan.items)
        if (i.old && !held(i.pile)) return false;
    return true;
}

QString TempFiles::pileName(const QString &pile) const
{
    if (pile == QLatin1String("tmp")) return tr("Files apps left behind");
    if (pile == QLatin1String("vartmp")) return tr("Files apps left for later");
    if (pile == QLatin1String("partial")) return tr("Unfinished downloads");
    return tr("In use right now");
}

QVariantList TempFiles::ages() const
{
    static const char *const kLabels[] = {QT_TR_NOOP("today"), QT_TR_NOOP("1–10 days"), QT_TR_NOOP("10–30 days"), QT_TR_NOOP("1–3 months"), QT_TR_NOOP("older")};
    QVariantList out;
    for (int i = 0; i < 5; ++i)
        out << QVariantMap{{"label", tr(kLabels[i])}, {"bytes", m_scan.ages[i]}, {"size", doctor::size(m_scan.ages[i])}, {"old", i >= 2}};
    return out;
}

void TempFiles::lookAgain() { start(false); }

void TempFiles::checkUp()
{
    setChecking(true);
    m_forCheckUp = true;
    if (!m_busy) start(true);
}

void TempFiles::stopCheckUp()
{
    if (m_stop) m_stop->store(true);
}

void TempFiles::act(const QString &name)
{
    if (name == QLatin1String("look")) lookAgain();
    else if (name == QLatin1String("review")) {
        DoctorApp::instance()->go(QStringLiteral("temps"));
        m_reviewAsked = true;
        emit changed();
    }
}

void TempFiles::reviewShown()
{
    if (!m_reviewAsked) return;
    m_reviewAsked = false;
    emit changed();
}

void TempFiles::start(bool forCheckUp)
{
    if (m_busy) return;
    m_busy = true;
    m_forCheckUp = m_forCheckUp || forCheckUp;
    m_stop = std::make_shared<std::atomic_bool>(false);
    emit changed();
    emit checkUpProgress(tr("Looking at the temporary folders"), -1);
    auto *w = new QFutureWatcher<Look>(this);
    connect(w, &QFutureWatcher<Look>::finished, this, [this, w] {
        w->deleteLater();
        const Look l = w->result();
        m_busy = false;
        m_looked = true;
        m_scan = l.scan;
        m_tmpInMemory = l.tmpInMemory;
        m_holdable = l.holdable;
        for (int i = 0; i < 4; ++i) m_keptBytes[i] = l.kept[i];
        build();
        refreshGlance();
        if (m_forCheckUp) finishWithFindings();
    });
    const Roots r = roots();
    auto stop = m_stop;
    w->setFuture(QtConcurrent::run([r, stop] { return lookNow(r, stop, true); }));
}

void TempFiles::build()
{
    QVariantList rows;
    for (const QString &pile : {QStringLiteral("tmp"), QStringLiteral("vartmp"), QStringLiteral("partial")}) {
        const int all = m_scan.count(pile) - m_scan.count(pile, 3);
        if (all == 0) continue;
        const qint64 bytes = m_scan.bytes(pile) - m_scan.bytes(pile, 3), canGo = m_scan.bytes(pile, 1);
        const int newer = m_scan.count(pile, 2);
        QString detail, why;
        if (pile == QLatin1String("tmp")) detail = m_tmpInMemory ? tr("The temporary folder, kept in memory") : tr("The temporary folder");
        else if (pile == QLatin1String("vartmp")) detail = tr("The temporary folder kept across restarts");
        else detail = tr("Downloads that never finished");
        if (m_scan.count(pile, 1) == 0) why = tr("All newer than 10 days, so they stay");
        else if (canGo == 0) why = tr("The old ones are empty, so they stay");
        else if (newer > 0) why = doctorui::counted(newer, tr("Older than 10 days can go; 1 newer one stays"), tr("Older than 10 days can go; %n newer ones stay", nullptr, newer));
        else why = tr("Older than 10 days, and no app has them open");
        rows << QVariantMap{{"key", pile}, {"name", pileName(pile)}, {"detail", detail}, {"bytes", bytes}, {"size", doctor::size(bytes)},
                            {"canGo", canGo}, {"canGoText", canGo > 0 ? doctor::size(canGo) : QStringLiteral("0")}, {"why", why}, {"tone", "ok"}};
    }
    if (m_scan.count({}, 3) > 0)
        rows << QVariantMap{{"key", "open"}, {"name", pileName(QStringLiteral("open"))}, {"detail", tr("An app has them open")},
                            {"bytes", openBytes()}, {"size", doctor::size(openBytes())}, {"canGo", 0}, {"canGoText", QStringLiteral("0")},
                            {"why", tr("Removing them would break those apps")}, {"tone", "none"}};
    m_rows = rows;

    QVariantList kept;
    const struct { const char *area, *icon, *name, *text; } kKept[] = {
        {"space", "image", QT_TR_NOOP("Picture previews"), QT_TR_NOOP("Folders would open slowly while they’re made again")},
        {"net", "globe", QT_TR_NOOP("Firefox’s cache"), QT_TR_NOOP("Pages would load slower for days")},
        {"disk", "names", QT_TR_NOOP("Search by meaning"), QT_TR_NOOP("It would read every file again")},
        {"speed", "doc", QT_TR_NOOP("Font lists"), QT_TR_NOOP("Apps would start slower once")}};
    for (int i = 0; i < 4; ++i) {
        if (m_keptBytes[i] <= 0) continue;
        kept << QVariantMap{{"area", QLatin1String(kKept[i].area)}, {"icon", QLatin1String(kKept[i].icon)}, {"name", tr(kKept[i].name)},
                            {"text", tr(kKept[i].text)}, {"size", doctor::size(m_keptBytes[i])}};
    }
    m_kept = kept;
    emit changed();
}

QVariantList TempFiles::review() const
{
    QVariantList out;
    const QString until = doctorui::heldUntil();
    for (const QString &pile : {QStringLiteral("tmp"), QStringLiteral("vartmp"), QStringLiteral("partial")}) {
        const int n = m_scan.count(pile, 1);
        if (n == 0 || m_scan.bytes(pile, 1) == 0) continue;     // empty ones free nothing
        QStringList files;
        for (const Item &i : m_scan.items)
            if (i.pile == pile && i.old) files << i.path;
        const bool keep = held(pile);
        QString back = tr("Undo until %1").arg(until);
        if (!keep) back = pile == QLatin1String("tmp") && m_tmpInMemory ? tr("For good: they’re in memory, and a restart would clear them anyway")
                                                                         : tr("For good: they’re on another part of the disk, so they can’t wait in the log");
        out << QVariantMap{{"key", QStringLiteral("temps:") + pile}, {"area", "space"}, {"icon", "clock"}, {"name", pileName(pile)},
                           {"detail", doctorui::counted(n, tr("1 thing older than 10 days"), tr("%n things older than 10 days", nullptr, n))},
                           {"bytes", m_scan.bytes(pile, 1)}, {"size", doctor::size(m_scan.bytes(pile, 1))},
                           {"where", keep ? "held" : "good"}, {"back", back}, {"ticked", true}, {"admin", false}, {"files", files}};
    }
    return out;
}

void TempFiles::removeAll()
{
    // Only what waits in the log: Space's sheet shows them as "Doctor’s log · 30 days"
    QStringList keys;
    for (const QVariant &v : review())
        if (v.toMap().value("where").toString() == QLatin1String("held")) keys << v.toMap().value("key").toString();
    remove(keys);
}

void TempFiles::remove(const QStringList &keys)
{
    if (m_working || m_busy) return;
    QStringList piles;
    for (const QString &k : keys)
        if (k.startsWith(QLatin1String("temps:"))) piles << k.mid(6);
    if (piles.isEmpty()) return;
    // Only what was on the list the person saw, and still old and not open when looked at once more
    QSet<QString> seen;
    for (const Item &i : std::as_const(m_scan.items))
        if (i.old && piles.contains(i.pile)) seen << i.path;
    m_working = true;
    emit changed();
    const Roots r = roots();
    const QStringList holdable = m_holdable;
    const QString logDir = LogBook::instance()->log().dir();
    const QString entryId = QUuid::createUuid().toString(QUuid::WithoutBraces).left(13);
    struct Outcome
    {
        QJsonArray items;
        QStringList why;
        qint64 bytes = 0;
    };
    auto *w = new QFutureWatcher<Outcome>(this);
    connect(w, &QFutureWatcher<Outcome>::finished, this, [this, w, entryId] {
        w->deleteLater();
        const Outcome o = w->result();
        m_working = false;
        if (!o.items.isEmpty())
            LogBook::instance()->record(QJsonObject{{"id", entryId}, {"title", tr("Removed old temporary files · %1").arg(doctor::size(o.bytes))},
                                                    {"text", tr("Older than 10 days, and no app had them open")}, {"from", QStringLiteral("temps")},
                                                    {"items", o.items}, {"undo", QJsonObject{{"kind", QStringLiteral("items")}}}});
        QString said = o.items.isEmpty() ? QString() : tr("Removed %1 of old temporary files.").arg(doctor::size(o.bytes));
        if (!o.why.isEmpty()) said = (said.isEmpty() ? QString() : said + u' ') + o.why.first();
        if (!said.isEmpty()) DoctorApp::instance()->say(said);
        emit fixed(QStringLiteral("temps.old"));
        emit changed();
        lookAgain();
    });
    w->setFuture(QtConcurrent::run([r, seen, piles, holdable, logDir, entryId] {
        Outcome o;
        const Look fresh = lookNow(r, {}, false);
        doctor::Log log(logDir);
        int nowOpen = 0;
        for (const Item &i : fresh.scan.items) {
            if (!piles.contains(i.pile) || !seen.contains(i.path)) continue;
            if (!i.old) { ++nowOpen; continue; }
            QJsonObject item{{"name", QFileInfo(i.path).fileName()}};
            QString why;
            if (holdable.contains(i.pile)) {
                if (log.hold(entryId, i.path, item, &why)) {
                    item.insert("bytes", i.bytes);   // the disk space it takes, as the page and the title count it
                    o.items.append(item);
                    o.bytes += i.bytes;
                }
                else o.why << why;
            } else {
                // In memory or on another file system: gone for good, as the sheet said
                const QFileInfo fi(i.path);
                const bool ok = fi.isDir() && !fi.isSymLink() ? QDir(i.path).removeRecursively() : QFile::remove(i.path);
                if (ok) {
                    o.items.append(QJsonObject{{"name", fi.fileName()}, {"bytes", i.bytes}, {"state", QStringLiteral("deleted")}, {"path", i.path}});
                    o.bytes += i.bytes;
                } else {
                    o.why << TempFiles::tr("%1 stayed: it couldn’t be removed.").arg(fi.fileName());
                }
            }
        }
        if (nowOpen > 0)
            o.why.prepend(doctorui::counted(nowOpen, TempFiles::tr("1 stayed: an app opened it since."), TempFiles::tr("%n stayed: an app opened them since.", nullptr, nowOpen)));
        return o;
    }));
}

void TempFiles::refreshGlance()
{
    if (!m_looked) {
        setGlance({{"tone", "none"}, {"toneText", QString()}, {"foot", QString()}, {"canGo", 0}, {"canGoText", QString()}});
        return;
    }
    const qint64 canGo = canGoBytes();
    const bool worth = canGo >= 200LL * 1000 * 1000;
    setGlance({{"tone", worth ? "warn" : "ok"}, {"toneText", worth ? tr("Worth a look") : tr("Fine", "result")},
               {"foot", canGo > 0 ? tr("%1 can go").arg(doctor::size(canGo)) : tr("Nothing old")},
               {"canGo", canGo}, {"canGoText", canGo > 0 ? doctor::size(canGo) : QString()}});
}

void TempFiles::finishWithFindings()
{
    m_forCheckUp = false;
    QVariantList found, fine;
    const qint64 canGo = canGoBytes();
    if (canGo >= 200LL * 1000 * 1000) {
        QVariantMap f = doctor::finding(QStringLiteral("temps.old"), QStringLiteral("temps"), QStringLiteral("info"),
                                        tr("%1 of old temporary files can go").arg(doctor::size(canGo)),
                                        allHeld() ? tr("Older than 10 days, and no app has them open. They wait in the Doctor’s log first.")
                                                  : tr("Older than 10 days, and no app has them open."),
                                        25, {doctor::action(QStringLiteral("go:temps"), tr("See them"), true)});
        f.insert("short", tr("%1 can go").arg(doctor::size(canGo)));
        found << f;
    } else if (canGo > 0) {
        fine << doctor::fine(QStringLiteral("temps"), tr("Only %1 of old temporary files").arg(doctor::size(canGo)));
    } else {
        fine << doctor::fine(QStringLiteral("temps"), tr("No old temporary files"));
    }
    finishCheckUp(found, fine);
}
