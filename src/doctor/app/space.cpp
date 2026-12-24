// SPDX-License-Identifier: GPL-3.0-or-later
#include "space.h"
#include "copies.h"
#include "doctorapp.h"
#include "findings.h"
#include "logbook.h"
#include "temps.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QUuid>
#include <QtConcurrent>

#include <sys/stat.h>
#include <unistd.h>

using namespace doctor::space;

static SpaceCheck *g_space = nullptr;

struct SpaceCheck::Result
{
    Disk disk;
    QString model;
    qint64 system = 0, apps = 0, lockersData = 0, thumbs = 0, firefox = 0;
    HomeScan home;
    bool podman = false, flatpak = false, ai = false, stopped = false;
    Images images;
    QList<Box> boxes;
    QList<Leftover> leftovers;
    Trash trash;
    QList<Model> models;
};

namespace
{
QString home() { return QDir::homePath(); }
QString trashDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/Trash"); }
QString downloadsDir()
{
    const QString d = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    return d.isEmpty() ? home() + QStringLiteral("/Downloads") : d;
}
QStringList lockersFolders() { return {home() + QStringLiteral("/Linux files"), home() + QStringLiteral("/Virtual machines")}; }

bool halted(const std::shared_ptr<std::atomic_bool> &stop) { return stop && stop->load(); }

// A command, waited for on this (worker) thread; its output when it ended well
QByteArray runQuietly(const QString &program, const QStringList &args, int ms, bool *ok, const std::shared_ptr<std::atomic_bool> &stop = {})
{
    *ok = false;
    const QString exe = QStandardPaths::findExecutable(program);
    if (exe.isEmpty()) return {};
    QProcess p;
    p.setProgram(exe);
    p.setArguments(args);
    p.start(QIODevice::ReadOnly);
    if (!p.waitForStarted(5000)) return {};
    for (int waited = 0; !p.waitForFinished(250); waited += 250) {
        if (waited >= ms || halted(stop)) {
            p.kill();
            p.waitForFinished(2000);
            return {};
        }
    }
    *ok = p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    return p.readAllStandardOutput();
}

qint64 sameDiskSize(const QString &path, quint64 dev)
{
    return QFileInfo::exists(path) && deviceOf(path) == dev ? sizeOf(path).bytes : 0;
}

// When zirah-box last opened something in the box, since this start (Lockers' lock file)
qint64 boxOpened(const QString &name)
{
    QString run = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (run.isEmpty()) run = QStringLiteral("/run/user/%1").arg(getuid());
    struct stat sb;
    return ::stat(QFile::encodeName(run + QStringLiteral("/zirah-lockers/") + name + QStringLiteral(".lock")).constData(), &sb) == 0
               ? qint64(sb.st_mtime) : 0;
}

QVariantMap row(const QString &key, const QString &area, const QString &icon, const QString &name, const QString &detail, qint64 bytes,
                const QString &where, const QString &back, bool ticked)
{
    return {{"key", key}, {"area", area}, {"icon", icon}, {"name", name}, {"detail", detail}, {"bytes", bytes},
            {"size", bytes > 0 ? doctor::size(bytes) : QString()}, {"where", where}, {"back", back}, {"ticked", ticked}, {"admin", false}};
}

QString monthOf(qint64 when)
{
    const QDate d = QDateTime::fromSecsSinceEpoch(when).date();
    return QLocale().toString(d, d.year() == QDate::currentDate().year() ? QStringLiteral("MMMM") : QStringLiteral("MMMM yyyy"));
}

QString listOf(const QStringList &names)
{
    if (names.size() <= 3) return QLocale().createSeparatedList(names);
    const int more = int(names.size()) - 3;
    return doctorui::counted(more, SpaceCheck::tr("%1 and 1 more").arg(names.mid(0, 3).join(QStringLiteral(", "))),
                             SpaceCheck::tr("%1 and %n more", nullptr, more).arg(names.mid(0, 3).join(QStringLiteral(", "))));
}
}

SpaceCheck::SpaceCheck(QObject *parent) : DoctorArea(QStringLiteral("space"), parent)
{
    // The temporary files' and the copies' rows follow those pages
    connect(TempFiles::instance(), &TempFiles::changed, this, [this] { if (m_last) build(); });
    connect(CopyFinder::instance(), &CopyFinder::changed, this, [this] { if (m_last) build(); });
}

SpaceCheck::~SpaceCheck()
{
    if (m_stop) m_stop->store(true);
}

SpaceCheck *SpaceCheck::instance()
{
    if (!g_space) g_space = new SpaceCheck(qApp);
    QJSEngine::setObjectOwnership(g_space, QJSEngine::CppOwnership);
    return g_space;
}

QString SpaceCheck::trashFolder() const { return trashDir() + QStringLiteral("/files"); }

QVariantMap SpaceCheck::disk() const
{
    return {{"name", m_diskName.isEmpty() ? tr("This computer’s disk") : m_diskName}, {"total", m_disk.total}, {"free", m_disk.free},
            {"used", m_disk.used}, {"percent", qRound(m_disk.percent() * 100)}, {"totalText", doctor::size(m_disk.total)},
            {"freeText", doctor::size(m_disk.free)}, {"usedText", doctor::size(m_disk.used)}};
}

qint64 SpaceCheck::safeBytes() const
{
    qint64 n = 0;
    for (const QVariant &v : m_safe) n += v.toMap().value("bytes").toLongLong();
    return n;
}

qint64 SpaceCheck::lookBytes() const
{
    qint64 n = 0;
    for (const QVariant &v : m_look) n += v.toMap().value("bytes").toLongLong();
    return n;
}

void SpaceCheck::lookAgain() { start(false); }

void SpaceCheck::checkUp()
{
    setChecking(true);
    m_forCheckUp = true;
    if (!m_busy) start(true);
}

void SpaceCheck::stopCheckUp()
{
    if (m_stop) m_stop->store(true);
}

void SpaceCheck::act(const QString &name)
{
    if (name == QLatin1String("look")) lookAgain();
    else if (name == QLatin1String("review")) ask(QStringLiteral("safe"));
    else if (name.startsWith(QLatin1String("review:"))) ask(name.mid(7));
}

void SpaceCheck::ask(const QString &set)
{
    DoctorApp::instance()->go(QStringLiteral("space"));
    m_reviewAsked = set;
    emit reviewAskedChanged();
}

void SpaceCheck::reviewShown()
{
    if (m_reviewAsked.isEmpty()) return;
    m_reviewAsked.clear();
    emit reviewAskedChanged();
}

void SpaceCheck::openBox(const QString &name) { DoctorApp::instance()->openApp(QStringLiteral("org.zirah.Lockers"), {name}); }

void SpaceCheck::start(bool forCheckUp)
{
    if (m_busy) return;
    m_busy = true;
    m_forCheckUp = m_forCheckUp || forCheckUp;
    m_stop = std::make_shared<std::atomic_bool>(false);
    m_progress = tr("Reading the disk…");
    m_fraction = -1;
    emit changed();
    auto stop = m_stop;
    QPointer<SpaceCheck> self(this);
    // Words on the way, from the worker to this thread
    auto say = [self](const QString &words, double fraction) {
        QMetaObject::invokeMethod(qApp, [self, words, fraction] {
            if (!self) return;
            self->m_progress = words;
            self->m_fraction = fraction;
            emit self->changed();
            emit self->checkUpProgress(words, fraction);
        }, Qt::QueuedConnection);
    };
    auto *w = new QFutureWatcher<Result>(this);
    connect(w, &QFutureWatcher<Result>::finished, this, [this, w] {
        w->deleteLater();
        done(w->result());
    });
    w->setFuture(QtConcurrent::run([stop, say] {
        Result r;
        const QString h = home();
        const quint64 dev = deviceOf(h);
        r.disk = diskOf(h);
        r.model = diskModel(h);
        // The person's own folders, and the old downloads and build folders in them
        const qint64 before = QDateTime::currentSecsSinceEpoch() - 90 * kDay;
        r.home = scanHome(h, downloadsDir(), lockersFolders(), before, [say](qint64 n) {
            say(doctorui::counted(int(n), tr("Looked at 1 file"), tr("Looked at %1 files").arg(QLocale().toString(qlonglong(n)))), -1);
        }, stop.get());
        r.stopped = r.home.stopped || halted(stop);
        if (r.stopped) return r;
        // Lockers: Podman's own count; boxes by when they were last used
        say(tr("Asking Lockers what its images and boxes take"), 0.55);
        bool ok = false;
        const QByteArray df = runQuietly(QStringLiteral("podman"), {QStringLiteral("system"), QStringLiteral("df"), QStringLiteral("--format"), QStringLiteral("json")}, 60000, &ok, stop);
        if (ok) {
            r.images = parseSystemDf(df);
            r.podman = r.images.known;
            const QByteArray ps = runQuietly(QStringLiteral("podman"), {QStringLiteral("ps"), QStringLiteral("--all"), QStringLiteral("--size"), QStringLiteral("--filter"),
                                                                        QStringLiteral("label=org.zirah.box=1"), QStringLiteral("--format"), QStringLiteral("json")}, 90000, &ok, stop);
            if (ok) {
                r.boxes = parseBoxes(ps);
                for (Box &b : r.boxes) b.lastUsed = qMax(b.lastUsed, boxOpened(b.name));
            }
        }
        for (const QString &f : lockersFolders()) r.lockersData += sameDiskSize(f, dev);
        if (halted(stop)) { r.stopped = true; return r; }
        // Apps that were removed but left their settings: only when the list of what's installed could be read
        say(tr("Looking for settings of removed apps"), 0.7);
        const QByteArray fl = runQuietly(QStringLiteral("flatpak"), {QStringLiteral("list"), QStringLiteral("--app"), QStringLiteral("--columns=application")}, 30000, &ok, stop);
        if (ok) {
            r.flatpak = true;
            r.leftovers = findLeftovers(h + QStringLiteral("/.var/app"), parseFlatpakList(fl),
                                        {h + QStringLiteral("/.local/share/flatpak/app"), QStringLiteral("/var/lib/flatpak/app")},
                                        QDateTime::currentSecsSinceEpoch());
        }
        r.trash = readTrash(trashDir());
        // AI models on the computer that aren't the one in use (the AI service's own list)
        say(tr("Asking the AI service about its models"), 0.8);
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.AI"), QStringLiteral("/org/zirah/AI"),
                                                        QStringLiteral("org.zirah.AI1"), QStringLiteral("Status"));
        const QDBusMessage reply = QDBusConnection::systemBus().call(m, QDBus::Block, 5000);
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            r.ai = true;
            r.models = idleModels(reply.arguments().first().toString().toUtf8());
        }
        // The rest of the bar: the system (when it shares the disk) and the apps
        say(tr("Measuring the system and the apps"), 0.88);
        r.system = sameDiskSize(QStringLiteral("/usr"), dev);
        for (const QString &a : {QStringLiteral("/var/lib/flatpak"), h + QStringLiteral("/.local/share/flatpak"), QStringLiteral("/opt")})
            r.apps += sameDiskSize(a, dev);
        const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
        r.thumbs = sizeOf(cache + QStringLiteral("/thumbnails")).bytes;
        r.firefox = sizeOf(cache + QStringLiteral("/mozilla/firefox")).bytes;
        r.stopped = halted(stop);
        return r;
    }));
}

void SpaceCheck::done(const Result &r)
{
    m_busy = false;
    m_last = std::make_shared<Result>(r);
    m_looked = true;
    m_disk = r.disk;
    m_diskName = r.model;
    m_progress.clear();
    m_fraction = -1;
    build();
    refreshGlance();
    if (m_forCheckUp) finishWithFindings();
}

void SpaceCheck::build()
{
    if (!m_last) return;
    const Result &r = *m_last;
    const qint64 monthAgo = QDateTime::currentSecsSinceEpoch() - 30 * kDay;
    const QString until = doctorui::heldUntil();

    // ---- Can go safely: nothing the person made ----
    QVariantList safe;
    if (r.podman && r.images.unusedBytes > 0) {
        const int n = r.images.unused;
        safe << row(QStringLiteral("images"), QStringLiteral("safety"), QStringLiteral("box"), tr("Unused container images"),
                    n > 0 ? doctorui::counted(n, tr("1 image no box or container uses"), tr("%n images no box or container uses", nullptr, n))
                          : tr("No box or container uses them"),
                    r.images.unusedBytes, QStringLiteral("gone"), tr("Fetched again when a box needs one"), true);
    }
    if (!r.leftovers.isEmpty()) {
        QStringList names, paths;
        qint64 bytes = 0;
        for (const Leftover &l : r.leftovers) { names << l.name; paths << l.path; bytes += l.bytes; }
        QVariantMap left = row(QStringLiteral("leftovers"), QStringLiteral("speed"), QStringLiteral("doc"), tr("Settings of removed apps"),
                               listOf(names), bytes, QStringLiteral("held"), tr("Undo until %1").arg(until), true);
        left.insert("files", paths);
        safe << left;
    }
    TempFiles *temps = TempFiles::instance();
    if (temps->looked() && temps->diskBytes() > 0) {
        QVariantMap t = row(QStringLiteral("temps"), QStringLiteral("space"), QStringLiteral("clock"), tr("Old temporary files"),
                            tr("Older than 10 days, and no app has them open"), temps->diskBytes(), QStringLiteral("held"),
                            tr("Undo until %1").arg(until), true);
        t.insert("action", QStringLiteral("go:temps"));
        t.insert("actionLabel", tr("See them"));
        safe << t;
    }
    if (r.trash.count > 0) {
        QString detail = doctorui::counted(r.trash.count, tr("1 thing; emptying it is for good"), tr("%n things; emptying it is for good", nullptr, r.trash.count));
        if (r.trash.oldest > 0) detail = doctorui::counted(r.trash.count, tr("1 thing, from %1").arg(monthOf(r.trash.oldest)),
                                                           tr("%n things, the oldest from %1", nullptr, r.trash.count).arg(monthOf(r.trash.oldest)));
        safe << row(QStringLiteral("trash"), QStringLiteral("net"), QStringLiteral("trash"), tr("Trash"), detail, r.trash.bytes,
                    QStringLiteral("good"), tr("Can’t be undone: tick it only if you’re sure"), false);
    }
    m_safe = safe;

    // ---- Look first: Doctor asks about each ----
    QVariantList look;
    QStringList usedBoxes;
    for (const Box &b : r.boxes) {
        if (!boxIsOld(b, monthAgo)) { usedBoxes << b.name; continue; }
        QVariantMap x = row(QStringLiteral("box:") + b.name, QStringLiteral("safety"), QStringLiteral("box"),
                            b.system.isEmpty() ? tr("Old box “%1”").arg(b.name) : tr("Old %1 box “%2”").arg(b.system, b.name),
                            tr("Not opened since %1; Lockers asks about its home folder").arg(monthOf(b.lastUsed)), b.bytes,
                            QStringLiteral("opens"), tr("Lockers removes it, if you choose"), false);
        x.insert("action", QStringLiteral("app:org.zirah.Lockers ") + b.name);
        x.insert("actionLabel", tr("Open in Lockers"));
        look << x;
    }
    for (const Model &m : r.models) {
        QVariantMap x = row(QStringLiteral("model:") + m.id, QStringLiteral("disk"), QStringLiteral("model"), tr("AI model “%1”").arg(m.name),
                            m.since.isEmpty() ? tr("Not the one in use")
                                              : tr("Not the one in use; here since %1").arg(QLocale().toString(QDate::fromString(m.since, Qt::ISODate), QStringLiteral("d MMM yyyy"))),
                            m.bytes, QStringLiteral("gone"), tr("Downloaded again from Control Panel › Professor"), true);
        x.insert("admin", true);
        x.insert("action", QStringLiteral("do:space:review:model:") + m.id);
        x.insert("actionLabel", tr("Review…"));
        look << x;
    }
    CopyFinder *copies = CopyFinder::instance();
    {
        QVariantMap x = row(QStringLiteral("copies"), QStringLiteral("space"), QStringLiteral("image"), tr("Exact copies"), QString(), 0,
                            QStringLiteral("trash"), tr("From the Trash, or Undo in the Doctor’s log"), false);
        if (copies->busy()) {
            x.insert("detail", tr("Looking for them now…"));
        } else if (copies->looked()) {
            const int n = copies->copyCount(), g = copies->groupCount();
            x.insert("detail", n == 0 ? tr("None of 1 MB or more")
                               : doctorui::counted(n, tr("1 copy of a file"), doctorui::counted(g, tr("%n copies of one file", nullptr, n),
                                                                                                 tr("%n copies in %1 groups", nullptr, n).arg(g))));
            x.insert("bytes", copies->spareBytes());
            x.insert("size", copies->spareBytes() > 0 ? doctor::size(copies->spareBytes()) : QString());
        } else {
            x.insert("detail", tr("Not looked for yet: it reads your files, so it takes a while"));
        }
        x.insert("action", QStringLiteral("go:copies"));
        x.insert("actionLabel", !copies->looked() ? tr("Look for them") : copies->copyCount() > 0 ? tr("See them") : tr("Look again"));
        look << x;
    }
    if (!r.home.downloads.isEmpty()) {
        qint64 bytes = 0;
        for (const Found &f : r.home.downloads) bytes += f.bytes;
        const int n = int(r.home.downloads.size());
        QVariantMap x = row(QStringLiteral("downloads"), QStringLiteral("updates"), QStringLiteral("folder"), tr("Old downloads"),
                            doctorui::counted(n, tr("1 file not opened for 90 days"), tr("%n files not opened for 90 days", nullptr, n)), bytes,
                            QStringLiteral("trash"), tr("From the Trash, or Undo in the Doctor’s log"), false);
        x.insert("action", QStringLiteral("do:space:review:downloads"));
        x.insert("actionLabel", tr("Choose…"));
        look << x;
    }
    if (!r.home.builds.isEmpty()) {
        qint64 bytes = 0;
        for (const Found &f : r.home.builds) bytes += f.bytes;
        const int n = int(r.home.builds.size());
        QVariantMap x = row(QStringLiteral("builds"), QStringLiteral("disk"), QStringLiteral("zip"), tr("Build folders"),
                            doctorui::counted(n, tr("1 folder its project can make again; untouched for 90 days"),
                                              tr("%n folders their projects can make again; untouched for 90 days", nullptr, n)),
                            bytes, QStringLiteral("trash"), tr("From the Trash, or Undo in the Doctor’s log"), false);
        x.insert("action", QStringLiteral("do:space:review:builds"));
        x.insert("actionLabel", tr("Choose…"));
        look << x;
    }
    m_look = look;

    // ---- Never touched ----
    QVariantList never;
    never << QVariantMap{{"name", tr("Your documents, pictures, music")}, {"text", tr("Only ever with your say, one by one")}, {"size", QString()}};
    never << QVariantMap{{"name", tr("Picture previews (thumbnails)")}, {"text", tr("Folders would open slowly while they’re made again")},
                         {"size", r.thumbs > 0 ? doctor::size(r.thumbs) : QString()}};
    if (r.firefox > 0)
        never << QVariantMap{{"name", tr("Firefox’s cache")}, {"text", tr("Pages would load slower for days")}, {"size", doctor::size(r.firefox)}};
    never << QVariantMap{{"name", tr("The system")}, {"text", tr("It’s sealed; updates look after it")}, {"size", QString()}};
    never << QVariantMap{{"name", usedBoxes.isEmpty() ? tr("Boxes used this month") : tr("Boxes used this month: %1").arg(listOf(usedBoxes))},
                         {"text", tr("And anything a box still needs")}, {"size", QString()}};
    m_never = never;

    // ---- the bar: each part with what can go taken out of it ----
    qint64 filesGo = copies->looked() ? copies->spareBytes() : 0, lockersGo = 0, otherGo = 0;
    for (const Found &f : r.home.downloads) filesGo += f.bytes;
    for (const Found &f : r.home.builds) filesGo += f.bytes;
    for (const QVariant &v : std::as_const(m_look)) {
        const QVariantMap x = v.toMap();
        if (x.value("key").toString().startsWith(QLatin1String("box:"))) lockersGo += x.value("bytes").toLongLong();
    }
    if (r.podman) lockersGo += r.images.unusedBytes;
    for (const QVariant &v : std::as_const(m_safe)) {
        const QString key = v.toMap().value("key").toString();
        if (key != QLatin1String("images")) otherGo += v.toMap().value("bytes").toLongLong();
    }
    for (const Model &m : r.models) otherGo += m.bytes;
    const qint64 lockers = (r.podman ? r.images.all() : 0) + r.lockersData;
    m_segments = doctor::space::segments(r.disk, {{QStringLiteral("system"), r.system},
                                   {QStringLiteral("apps"), r.apps},
                                   {QStringLiteral("files"), r.home.files - filesGo},
                                   {QStringLiteral("lockers"), lockers - lockersGo},
                                   {QStringLiteral("cango"), filesGo + lockersGo + otherGo}});
    emit changed();
}

QVariantList SpaceCheck::review(const QString &set) const
{
    QVariantList out;
    if (!m_last) return out;
    if (set == QLatin1String("safe")) {
        for (const QVariant &v : m_safe) {
            QVariantMap x = v.toMap();
            x.remove("action");     // on the sheet it's ticked, not opened
            out << x;
        }
    } else if (set == QLatin1String("downloads")) {
        for (const Found &f : m_last->home.downloads) {
            QVariantMap x = row(QStringLiteral("dl:") + f.path, QStringLiteral("updates"), QStringLiteral("doc"), QFileInfo(f.path).fileName(),
                                QString(), f.bytes, QStringLiteral("trash"), tr("From the Trash"), false);
            x.insert("path", f.path);
            x.insert("detail", tr("Last opened %1").arg(QLocale().toString(QDateTime::fromSecsSinceEpoch(f.touched).date(), QStringLiteral("d MMM yyyy"))));
            out << x;
        }
    } else if (set == QLatin1String("builds")) {
        for (const Found &f : m_last->home.builds) {
            const QFileInfo fi(f.path);
            const QString how = f.kind == QLatin1String("node") ? tr("npm install makes it again")
                              : f.kind == QLatin1String("rust") ? tr("The next build makes it again")
                                                                : tr("The next build makes it again");
            QVariantMap x = row(QStringLiteral("build:") + f.path, QStringLiteral("disk"), QStringLiteral("zip"),
                                tr("%1 in %2").arg(fi.fileName(), QFileInfo(fi.path()).fileName()), how, f.bytes, QStringLiteral("trash"),
                                tr("From the Trash"), false);
            x.insert("path", f.path);
            out << x;
        }
    } else if (set.startsWith(QLatin1String("model:"))) {
        for (const QVariant &v : m_look)
            if (v.toMap().value("key").toString() == set) {
                QVariantMap x = v.toMap();
                x.remove("action");
                out << x;
            }
    }
    return out;
}

void SpaceCheck::remove(const QStringList &keys)
{
    if (m_working || !m_last || keys.isEmpty()) return;
    // Only what Doctor itself found: a key names a row, never a path from outside
    struct Job
    {
        bool images = false, leftovers = false, trash = false;
        QList<Found> toTrash;
        QList<Leftover> held;
        QList<Model> models;
        qint64 imageBytes = 0;
    } job;
    for (const QString &k : keys) {
        if (k == QLatin1String("images")) { job.images = m_last->podman && m_last->images.unusedBytes > 0; job.imageBytes = m_last->images.unusedBytes; }
        else if (k == QLatin1String("leftovers")) job.held = m_last->leftovers;
        else if (k == QLatin1String("trash")) job.trash = true;
        else if (k == QLatin1String("temps")) TempFiles::instance()->removeAll();
        else if (k.startsWith(QLatin1String("dl:"))) {
            for (const Found &f : m_last->home.downloads) if (f.path == k.mid(3)) job.toTrash << f;
        } else if (k.startsWith(QLatin1String("build:"))) {
            for (const Found &f : m_last->home.builds) if (f.path == k.mid(6)) job.toTrash << f;
        } else if (k.startsWith(QLatin1String("model:"))) {
            for (const Model &m : m_last->models) if (m.id == k.mid(6)) job.models << m;
        }
    }
    if (!job.images && !job.trash && job.held.isEmpty() && job.toTrash.isEmpty() && job.models.isEmpty()) return;
    m_working = true;
    emit changed();
    const QString entryId = QUuid::createUuid().toString(QUuid::WithoutBraces).left(13);
    const QString logDir = LogBook::instance()->log().dir();
    struct Outcome
    {
        QJsonArray items;
        QStringList why;
        QStringList gonePaths, goneModels;
        bool images = false, leftovers = false, trash = false;
    };
    auto *w = new QFutureWatcher<Outcome>(this);
    connect(w, &QFutureWatcher<Outcome>::finished, this, [this, w, entryId] {
        w->deleteLater();
        const Outcome o = w->result();
        m_working = false;
        qint64 now = 0, held = 0, trashed = 0;
        bool allTrash = true;
        for (const QJsonValue &v : o.items) {
            const QJsonObject it = v.toObject();
            const QString st = it.value(QLatin1String("state")).toString();
            const qint64 b = qint64(it.value(QLatin1String("bytes")).toDouble());
            if (st == QLatin1String("held")) held += b;
            else if (st == QLatin1String("trash")) trashed += b;
            else now += b;
            allTrash = allTrash && st == QLatin1String("trash");
        }
        QStringList words;
        if (now > 0) words << tr("%1 freed now").arg(doctor::size(now));
        if (held > 0) words << tr("%1 held until %2").arg(doctor::size(held), doctorui::heldUntil());
        if (trashed > 0) words << tr("%1 in the Trash").arg(doctor::size(trashed));
        const int n = int(o.items.size());
        if (n > 0) {
            const QString total = doctor::size(now + held + trashed);
            const QString title = allTrash ? doctorui::counted(n, tr("Moved 1 thing to the Trash · %1"), tr("Moved %n things to the Trash · %1", nullptr, n)).arg(total)
                                           : doctorui::counted(n, tr("Removed 1 thing · %1"), tr("Removed %n things · %1", nullptr, n)).arg(total);
            LogBook::instance()->record(QJsonObject{{"id", entryId}, {"title", title}, {"text", words.join(QStringLiteral("; "))},
                                                    {"from", QStringLiteral("space")}, {"items", o.items},
                                                    {"undo", QJsonObject{{"kind", QStringLiteral("items")}}}});
        }
        // What's gone leaves the piles; the disk is read again
        if (o.images) {
            m_last->images.unusedBytes = 0;
            m_last->images.unused = 0;
        }
        if (o.leftovers) m_last->leftovers.clear();
        if (o.trash || trashed > 0) m_last->trash = readTrash(trashDir());
        m_last->home.downloads.removeIf([&](const Found &f) { return o.gonePaths.contains(f.path); });
        m_last->home.builds.removeIf([&](const Found &f) { return o.gonePaths.contains(f.path); });
        m_last->models.removeIf([&](const Model &m) { return o.goneModels.contains(m.id); });
        m_last->disk = diskOf(home());
        m_disk = m_last->disk;
        build();
        refreshGlance();
        QString said = words.isEmpty() ? QString() : words.join(QStringLiteral("; ")) + u'.';
        if (!o.why.isEmpty()) said = (said.isEmpty() ? QString() : said + u' ') + o.why.first();
        if (!said.isEmpty()) DoctorApp::instance()->say(said);
        if (m_safe.isEmpty()) emit fixed(QStringLiteral("space.cango"));
        if (m_disk.percent() < 0.9 && m_disk.free >= 5LL * 1000 * 1000 * 1000) emit fixed(QStringLiteral("space.full"));
        emit changed();
    });
    w->setFuture(QtConcurrent::run([job, entryId, logDir] {
        Outcome o;
        doctor::Log log(logDir);
        if (job.images) {
            bool ok = false;
            runQuietly(QStringLiteral("podman"), {QStringLiteral("image"), QStringLiteral("prune"), QStringLiteral("--all"), QStringLiteral("--force")}, 600000, &ok);
            if (ok) {
                o.images = true;
                o.items.append(QJsonObject{{"name", tr("Unused container images")}, {"bytes", job.imageBytes}, {"state", QStringLiteral("gone")}});
            } else {
                o.why << tr("Podman couldn’t remove the unused images; Lockers shows why.");
            }
        }
        for (const Leftover &l : job.held) {
            QJsonObject item{{"name", tr("Settings of %1").arg(l.name)}};
            QString why;
            if (log.hold(entryId, l.path, item, &why)) o.items.append(item);
            else o.why << tr("%1 stayed: %2").arg(l.name, why);
        }
        o.leftovers = !job.held.isEmpty();
        for (const Found &f : job.toTrash) {
            QJsonObject item{{"name", QFileInfo(f.path).fileName()}};
            QString why;
            if (log.trash(f.path, item, &why)) { o.items.append(item); o.gonePaths << f.path; }
            else o.why << tr("%1 stayed: %2").arg(QFileInfo(f.path).fileName(), why);
        }
        for (const Model &m : job.models) {
            // The AI service asks for an administrator's password itself (polkit)
            QDBusMessage msg = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.AI"), QStringLiteral("/org/zirah/AI"),
                                                              QStringLiteral("org.zirah.AI1"), QStringLiteral("Remove"));
            msg << m.id;
            msg.setInteractiveAuthorizationAllowed(true);
            const QDBusMessage reply = QDBusConnection::systemBus().call(msg, QDBus::Block, 300000);
            if (reply.type() == QDBusMessage::ReplyMessage) {
                o.items.append(QJsonObject{{"name", tr("AI model “%1”").arg(m.name)}, {"bytes", m.bytes}, {"state", QStringLiteral("gone")}});
                o.goneModels << m.id;
            } else if (reply.errorName() != QLatin1String("org.freedesktop.DBus.Error.AccessDenied")) {
                o.why << tr("The AI model stayed: %1").arg(reply.errorMessage());
            }
        }
        if (job.trash) {
            const Trash t = readTrash(trashDir());
            QString why;
            const bool ok = emptyTrash(trashDir(), &why);
            if (t.count > 0)
                o.items.append(QJsonObject{{"name", tr("The Trash")}, {"bytes", ok ? t.bytes : t.bytes - readTrash(trashDir()).bytes},
                                           {"state", QStringLiteral("deleted")}});
            if (!ok) o.why << why;
            o.trash = true;
        }
        return o;
    }));
}

void SpaceCheck::refreshGlance()
{
    const Disk d = m_looked ? m_disk : diskOf(home());
    if (!m_looked) m_disk = d;
    const double pct = d.percent();
    const qint64 gb = 1000LL * 1000 * 1000;
    QString tone = QStringLiteral("ok"), words = tr("Fine", "result");
    if (d.total <= 0) { tone = QStringLiteral("none"); words = QString(); }
    else if (d.free < gb || pct >= 0.98) { tone = QStringLiteral("bad"); words = tr("Nearly full"); }
    else if (pct >= 0.9 || d.free < 5 * gb) { tone = QStringLiteral("warn"); words = tr("Getting full"); }
    const qint64 canGo = m_looked ? safeBytes() + lookBytes() : 0;
    setGlance({{"tone", tone}, {"toneText", words},
               {"foot", d.total > 0 ? tr("%1 free of %2").arg(doctor::size(d.free), doctor::size(d.total)) : QString()},
               {"percent", qRound(pct * 100)}, {"used", d.used}, {"free", d.free}, {"total", d.total},
               {"usedText", doctor::size(d.used)}, {"freeText", doctor::size(d.free)}, {"totalText", doctor::size(d.total)},
               {"canGo", canGo}, {"canGoText", canGo > 0 ? doctor::size(canGo) : QString()}, {"segments", m_segments}});
}

void SpaceCheck::finishWithFindings()
{
    m_forCheckUp = false;
    QVariantList found, fine;
    const Disk d = m_disk;
    const double pct = d.percent();
    const qint64 gb = 1000LL * 1000 * 1000;
    const qint64 safeB = safeBytes(), canGo = safeB + lookBytes();
    const QString percent = QString::number(qRound(pct * 100));
    const bool bad = d.free < gb || pct >= 0.98, full = bad || pct >= 0.9 || d.free < 5 * gb;
    QVariantMap vis{{"kind", "bar"}, {"value", pct}, {"left", tr("%1 used").arg(doctor::size(d.used))}, {"right", tr("%1 free").arg(doctor::size(d.free))}};
    if (d.total > 0 && full) {
        // Worth naming only when it's more than a rounding error; the sheet opens only on what can go safely
        const bool some = canGo >= 100LL * 1000 * 1000;
        // A small disk can be short of room while its percentage still looks low: then say what's left
        const bool byPercent = pct >= 0.9;
        const QString title = byPercent ? tr("The disk is %1% full").arg(percent) : tr("Only %1 free on the disk").arg(doctor::size(d.free));
        QVariantMap f = some && safeB > 0
            ? doctor::finding(QStringLiteral("space.full"), QStringLiteral("space"), bad ? QStringLiteral("bad") : QStringLiteral("warn"),
                              title,
                              (safeB == canGo ? tr("%1 free. %2 can go safely; nothing goes before you’ve seen the list.").arg(doctor::size(d.free), doctor::size(safeB))
                                              : tr("%1 free. Up to %2 can go, %3 of it safely; nothing goes before you’ve seen the list.")
                                                    .arg(doctor::size(d.free), doctor::size(canGo), doctor::size(safeB))),
                              bad ? 95 : 80,
                              {doctor::action(QStringLiteral("do:space:review"), tr("Review what can go…"), true),
                               doctor::action(QStringLiteral("go:space"), tr("See what fills it"))})
            : some
            ? doctor::finding(QStringLiteral("space.full"), QStringLiteral("space"), bad ? QStringLiteral("bad") : QStringLiteral("warn"),
                              title,
                              tr("%1 free. Up to %2 could go if you agree: Doctor asks about each.").arg(doctor::size(d.free), doctor::size(canGo)),
                              bad ? 95 : 80,
                              {doctor::action(QStringLiteral("go:space"), tr("See what could go"), true),
                               doctor::action(QStringLiteral("app:org.zirah.DiskUsage"), tr("Open Disks"))})
            : doctor::finding(QStringLiteral("space.full"), QStringLiteral("space"), bad ? QStringLiteral("bad") : QStringLiteral("warn"),
                              title,
                              tr("%1 free, and nothing Doctor could free safely. Disks shows the biggest folders.").arg(doctor::size(d.free)),
                              bad ? 95 : 80,
                              {doctor::action(QStringLiteral("app:org.zirah.DiskUsage"), tr("Open Disks"), true)});
        f.insert("short", some ? tr("%1 can go").arg(doctor::size(canGo)) : byPercent ? tr("%1% full").arg(percent) : tr("%1 free").arg(doctor::size(d.free)));
        f.insert("vis", vis);
        found << f;
    } else if (safeB >= gb) {
        QStringList what;
        for (const QVariant &v : std::as_const(m_safe)) {
            const QString key = v.toMap().value("key").toString();
            if (key == QLatin1String("images")) what << tr("unused container images");
            else if (key == QLatin1String("leftovers")) what << tr("settings of removed apps");
            else if (key == QLatin1String("temps")) what << tr("old temporary files");
            else if (key == QLatin1String("trash")) what << tr("the Trash");
        }
        QVariantMap f = doctor::finding(QStringLiteral("space.cango"), QStringLiteral("space"), QStringLiteral("info"),
                                        tr("%1 can go safely").arg(doctor::size(safeB)),
                                        tr("Nothing you made: %1. You see the list before anything goes.").arg(QLocale().createSeparatedList(what)), 40,
                                        {doctor::action(QStringLiteral("do:space:review"), tr("Review…"), true)});
        f.insert("short", tr("%1 can go").arg(doctor::size(safeB)));
        f.insert("vis", vis);
        found << f;
    }
    qint64 boxBytes = 0;
    int boxes = 0;
    for (const QVariant &v : std::as_const(m_look)) {
        const QVariantMap x = v.toMap();
        if (!x.value("key").toString().startsWith(QLatin1String("box:"))) continue;
        ++boxes;
        boxBytes += x.value("bytes").toLongLong();
    }
    if (boxes > 0 && (full || boxBytes >= gb / 2)) {
        found << doctor::finding(QStringLiteral("space.boxes"), QStringLiteral("space"), QStringLiteral("info"),
                                 doctorui::counted(boxes, tr("A Linux box wasn’t opened this month"), tr("%n Linux boxes weren’t opened this month", nullptr, boxes)),
                                 tr("Together they changed %1 of their systems. Lockers can remove one, and asks about its home folder.").arg(doctor::size(boxBytes)),
                                 20, {doctor::action(QStringLiteral("app:org.zirah.Lockers --page boxes"), tr("Open Lockers"), true)});
    }
    if (d.total > 0 && !full) fine << doctor::fine(QStringLiteral("space"), tr("Disk %1% full: %2 free").arg(percent, doctor::size(d.free)));
    finishCheckUp(found, fine);
}
