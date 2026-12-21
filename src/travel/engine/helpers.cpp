// SPDX-License-Identifier: GPL-3.0-or-later
#include "helpers.h"

#include "accountsfile.h"
#include "cloudswire.h"
#include "erase.h"
#include "keyringclient.h"
#include "olderversions.h"
#include "tracestext.h"
#include "wire.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QProcess>
#include <QSet>
#include <QSettings>
#include <QStorageInfo>
#include <QThread>
#include <QUrl>

#include <sqlite3.h>

#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

namespace travel
{
namespace
{
QString tr(const char *text) { return QCoreApplication::translate("Travel", text); }

const QStringList kCloudFolders{QStringLiteral(".config/zirah/clouds"), QStringLiteral(".local/share/zirah/clouds"), QStringLiteral(".local/state/zirah/clouds")};

const std::function<bool(const QDBusMessage &)> noDiary = [](const QDBusMessage &m) { return notHere(m, QStringLiteral("/usr/libexec/zirah/zirah-diaryd")); };

// Is a way back left of a locker that lies in one of these folders, or holds one (src/diary/CONTRACT.md)?
// Looked at here too, not only asked: it's a copy of what was packed.
bool waysLeft(const QStringList &folders)
{
    const QString home = QDir::homePath(), share = home + QStringLiteral("/.local/share/zirah/");
    for (const QFileInfo &locker : QDir(share + QStringLiteral("ways")).entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot)) {
        const QString kind = locker.fileName().section(u'_', 0, 0), id = locker.fileName().section(u'_', 1);
        const QStringList places = kind == QLatin1String("windows") ? QStringList{share + QStringLiteral("windows/apps/") + id}
            : kind == QLatin1String("flatpak")                      ? QStringList{home + QStringLiteral("/.var/app/") + id}
                                                                    : QStringList{home + QStringLiteral("/Linux files/") + id, share + QStringLiteral("boxes/") + id};
        bool ours = false;
        for (const QString &f : folders)
            for (const QString &p : places) ours = ours || (p + u'/').startsWith(QDir::cleanPath(f) + u'/') || (QDir::cleanPath(f) + u'/').startsWith(p + u'/');
        // (its small notes may stay: the lock, how much room it took)
        if (ours && !QDir(locker.filePath()).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty()) return true;
    }
    return false;
}

// The keyring's client answers later; here it's waited for, in this thread
template <typename Ask> void wait(Ask ask)
{
    QEventLoop loop;
    bool done = false;
    ask([&] { done = true; loop.quit(); });
    if (!done) loop.exec();
}

Outcome keyringOutcome(const zirah::keyring::Error &e)
{
    if (e.ok()) return Outcome::good();
    if (e.cancelled()) return Outcome::bad(QStringLiteral("keyring"), tr("Your passwords weren’t unlocked, so nothing more was done."));
    return Outcome::bad(QStringLiteral("keyring"), tr("Zirah Passwords: %1").arg(e.message));
}

void unit(const QString &method, const QString &name)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                    QStringLiteral("org.freedesktop.systemd1.Manager"), method);
    if (method == QLatin1String("MaskUnitFiles")) m << QStringList{name} << true << true;
    else if (method == QLatin1String("UnmaskUnitFiles")) m << QStringList{name} << true;
    else if (method != QLatin1String("Reload")) m << name << QStringLiteral("replace");
    QDBusConnection::sessionBus().call(m, QDBus::Block, 60000);
}

/** The files programs keep their small lists in: which way each is read. */
struct TraceFile { QString path, kind; };
QList<TraceFile> traceFiles(const QByteArray &homeBytes)
{
    const QString home = QString::fromLocal8Bit(homeBytes);
    QList<TraceFile> out{{home + QStringLiteral("/.local/state/zirah/recent"), QStringLiteral("lines")},
                         {home + QStringLiteral("/.local/share/recently-used.xbel"), QStringLiteral("xbel")}};
    // Zirah's programs keep theirs as JSON, under these. Left alone: what isn't a list of what was opened
    // (Jobs' and Workflows' own plans, Backup's settings, the keyring, lockers' and Windows apps' files…)
    static const QSet<QString> alone{"travel", "keyring", "clouds", "windows", "sites", "lockers", "jobs", "workflows", "widevine", "ai-models", "models", "captions", "flatpak", "store", "pim", "mail"};
    for (const char *top : {"/.local/state/zirah", "/.local/share/zirah", "/.config/zirah"}) {
        const QDir dir(home + QLatin1String(top));
        for (const QFileInfo &f : dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files | QDir::NoSymLinks | QDir::Hidden))
            if (!f.fileName().startsWith(QLatin1String("backup"))) out.append({f.filePath(), QStringLiteral("json")});
        for (const QFileInfo &d : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
            if (alone.contains(d.fileName())) continue;
            QDirIterator it(d.filePath(), {QStringLiteral("*.json")}, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
            while (it.hasNext()) out.append({it.next(), QStringLiteral("json")});
        }
    }
    return out;
}

QStringList thumbnailNames(const QByteArray &path)
{
    QStringList out;
    for (const QByteArray &uri : {QUrl::fromLocalFile(QString::fromUtf8(path)).toEncoded(), QByteArray("file://") + path.toPercentEncoding("/-_.!~*'()&+,;=:@$")})
        out << QString::fromLatin1(QCryptographicHash::hash(uri, QCryptographicHash::Md5).toHex()) + QStringLiteral(".png");
    return out;
}

/** A database's write-ahead file taken into it, so it's one file. */
void settleDatabase(const QByteArray &path)
{
    sqlite3 *db = nullptr;
    if (sqlite3_open_v2(path.constData(), &db, SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK) sqlite3_exec(db, "PRAGMA wal_checkpoint(TRUNCATE)", nullptr, nullptr, nullptr);
    sqlite3_close(db);
}

/** Rows that were deleted are still in a database's empty pages: it's written anew without them. */
void squeezeDatabase(const QByteArray &path)
{
    sqlite3 *db = nullptr;
    if (sqlite3_open_v2(path.constData(), &db, SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK) {
        sqlite3_busy_timeout(db, 5000);
        sqlite3_exec(db, "PRAGMA secure_delete=ON; VACUUM; PRAGMA wal_checkpoint(TRUNCATE)", nullptr, nullptr, nullptr);
    }
    sqlite3_close(db);
}

QJsonObject readJson(const QByteArray &path) { return QJsonDocument::fromJson(readFile(path)).object(); }

QString clean(const QString &s) { QString o; for (const QChar c : s) if (c.isPrint()) o += c; return o.left(120); }
}

QJsonObject askSocket(const QString &path, const QJsonObject &request, int timeout)
{
    QLocalSocket s;
    s.connectToServer(path);
    if (!s.waitForConnected(5000)) return {};
    QJsonObject r = request;
    r.insert("id", 1);
    s.write(clouds::frame(r));
    QByteArray buffer;
    QJsonObject answer;
    QElapsedTimer t;
    t.start();
    while (answer.isEmpty() && t.elapsed() < timeout) {
        s.waitForReadyRead(500);
        buffer += s.readAll();
        if (!clouds::takeFrames(buffer, [&](const QJsonObject &o) { if (o.value("id").toInt() == 1) answer = o; })) break;
        if (s.state() != QLocalSocket::ConnectedState) break;
    }
    return answer;
}

QList<QByteArray> firefoxProfiles(const QByteArray &home)
{
    QList<QByteArray> out;
    const QString h = QString::fromLocal8Bit(home);
    for (const QString &root : {QStringLiteral(".mozilla/firefox"), QStringLiteral(".config/mozilla/firefox")}) {
        for (const QFileInfo &d : QDir(h + u'/' + root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
            if (QFileInfo::exists(d.filePath() + QStringLiteral("/prefs.js"))) out << (root + u'/' + d.fileName()).toLocal8Bit();
    }
    const QString sites = QStringLiteral(".local/share/zirah/sites");
    for (const QString &under : {sites, sites + QStringLiteral("/own")})
        for (const QFileInfo &d : QDir(h + u'/' + under).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
            if (QFileInfo::exists(d.filePath() + QStringLiteral("/profile/prefs.js"))) out << (under + u'/' + d.fileName() + QStringLiteral("/profile")).toLocal8Bit();
    return out;
}

bool running(const QStringList &names)
{
    const uid_t me = ::getuid();
    for (const QString &pid : QDir(QStringLiteral("/proc")).entryList({QStringLiteral("[0-9]*")}, QDir::Dirs)) {
        struct stat st;
        if (::stat(("/proc/" + pid.toLatin1()).constData(), &st) != 0 || st.st_uid != me) continue;
        QFile f(QStringLiteral("/proc/%1/comm").arg(pid));
        if (f.open(QIODevice::ReadOnly) && names.contains(QString::fromUtf8(f.readAll()).trimmed())) return true;
    }
    return false;
}

QStringList RealHelpers::folders(const Job &job) const
{
    QStringList out;
    for (const Item &i : job.items) if (i.yours) out << QString::fromUtf8(m_home + '/' + i.path);
    return out;
}

// ---- before anything is copied ----------------------------------------------------------------------

Outcome RealHelpers::prepare(Job *job)
{
    job->items.removeIf([](const Item &i) { return !i.yours; });
    auto add = [&](const QByteArray &path) {
        struct stat st;
        if (::lstat((m_home + '/' + path).constData(), &st) != 0) return;
        for (const Item &i : std::as_const(job->items)) if (i.path == path || path.startsWith(i.path + '/')) return;
        job->items << Item{path, false, false};
    };

    QStringList labels;
    const QJsonArray accounts = pim::readAccounts();
    for (const QString &key : std::as_const(job->accountKeys)) {
        if (key.startsWith(QLatin1String("mail:"))) {
            const QString id = key.mid(5);
            const QJsonObject a = pim::findAccount(accounts, id);
            if (a.isEmpty()) continue;
            labels << clean(a.value("mail").toObject().value("label").toString().isEmpty() ? pim::accountLabel(a) : a.value("mail").toObject().value("label").toString());
            if (running({QStringLiteral("zirah-mail")})) return Outcome::bad(QStringLiteral("busy"), tr("Close Mail first: one of its accounts stays at home."));
            // What was changed here and hasn't reached the server would be lost with the account
            sqlite3 *db = nullptr;
            int waiting = 0;
            if (sqlite3_open_v2((m_home + "/.local/share/zirah/pim/pim.sqlite").constData(), &db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK) {
                for (const char *sql : {"SELECT count(*) FROM events e JOIN collections c ON c.id = e.collection WHERE c.account = ? AND e.dirty > 0",
                                        "SELECT count(*) FROM cards e JOIN collections c ON c.id = e.collection WHERE c.account = ? AND e.dirty > 0"}) {
                    sqlite3_stmt *st = nullptr;
                    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) continue;
                    const QByteArray b = id.toUtf8();
                    sqlite3_bind_text(st, 1, b.constData(), int(b.size()), SQLITE_TRANSIENT);
                    if (sqlite3_step(st) == SQLITE_ROW) waiting += sqlite3_column_int(st, 0);
                    sqlite3_finalize(st);
                }
            }
            sqlite3_close(db);
            if (waiting > 0) return Outcome::bad(QStringLiteral("busy"), tr("“%1” has changes that haven’t reached its server yet. Go online for a moment first.").arg(labels.last()));
            // Drafts written with this account
            const QString drafts = QStringLiteral(".local/share/zirah/mail/drafts");
            for (const QFileInfo &f : QDir(QString::fromLocal8Bit(m_home) + u'/' + drafts).entryInfoList({QStringLiteral("*.json")}, QDir::Files)) {
                const QJsonObject d = readJson(QFile::encodeName(f.filePath()));
                if (d.value("account").toString() == id || d.value("accountId").toString() == id || d.value("from").toString().contains(a.value("email").toString(), Qt::CaseInsensitive))
                    add((drafts + u'/' + f.fileName()).toLocal8Bit());
            }
        } else if (key == QLatin1String("clouds")) {
            labels << tr("Cloud drives");
            // Its service would write to what's being packed
            for (const char *u : {"zirah-clouds.socket", "zirah-clouds.service"}) unit(QStringLiteral("MaskUnitFiles"), QLatin1String(u));
            unit(QStringLiteral("Reload"), {});
            for (const char *u : {"zirah-clouds.socket", "zirah-clouds.service"}) unit(QStringLiteral("StopUnit"), QLatin1String(u));
            for (int i = 0; i < 100 && running({QStringLiteral("zirah-clouds"), QStringLiteral("zirah-rclone")}); ++i) QThread::msleep(100);
            for (const QString &f : kCloudFolders) add(f.toLatin1());
        } else if (key == QLatin1String("sites")) {
            labels << tr("Signed-in sites");
            if (running({QStringLiteral("firefox"), QStringLiteral("firefox-esr"), QStringLiteral("firefox-bin")}))
                return Outcome::bad(QStringLiteral("busy"), tr("Close Firefox and your web apps first: the sites you’re signed in to stay at home."));
            for (const QByteArray &p : firefoxProfiles(m_home)) {
                for (const char *db : {"cookies.sqlite", "webappsstore.sqlite"}) settleDatabase(m_home + '/' + p + '/' + db);
                for (const char *f : {"cookies.sqlite", "cookies.sqlite-wal", "cookies.sqlite-shm", "webappsstore.sqlite", "sessionstore.jsonlz4", "sessionstore-backups", "storage/default", "formhistory.sqlite"})
                    add(p + '/' + f);
            }
        }
    }
    job->accounts = labels;

    // The Trash: what was thrown away from these folders
    const QStringList mine = folders(*job);
    const TextTraces traces(mine);
    const QString trash = QStringLiteral(".local/share/Trash");
    for (const QFileInfo &f : QDir(QString::fromLocal8Bit(m_home) + u'/' + trash + QStringLiteral("/info")).entryInfoList({QStringLiteral("*.trashinfo")}, QDir::Files | QDir::Hidden)) {
        for (const QByteArray &line : readFile(QFile::encodeName(f.filePath()), nullptr, 65536).split('\n')) {
            if (!line.startsWith("Path=")) continue;
            if (traces.mentions(QString::fromUtf8(QByteArray::fromPercentEncoding(line.mid(5).trimmed())))) {
                add((trash + QStringLiteral("/files/") + f.fileName().chopped(10)).toLocal8Bit());
                add((trash + QStringLiteral("/info/") + f.fileName()).toLocal8Bit());
            }
            break;
        }
    }
    return Outcome::good();
}

void RealHelpers::release()
{
    for (const char *u : {"zirah-clouds.socket", "zirah-clouds.service"}) unit(QStringLiteral("UnmaskUnitFiles"), QLatin1String(u));
    unit(QStringLiteral("Reload"), {});
    unit(QStringLiteral("StartUnit"), QStringLiteral("zirah-clouds.socket"));
}

// ---- passwords --------------------------------------------------------------------------------------

Outcome RealHelpers::passwordsOut(const QByteArray &file, const QByteArray &password, Job *job)
{
    QList<QMap<QString, QString>> apps{{{"xdg:schema", "org.zirah.Backup"}}};
    if (QDBusConnection::sessionBus().interface()->isServiceRegistered(QStringLiteral("org.zirah.Shell"))) apps << QMap<QString, QString>{{"xdg:schema", "org.zirah.Clipboard"}};
    for (const QString &key : std::as_const(job->accountKeys)) {
        if (key.startsWith(QLatin1String("mail:"))) {
            for (const char *schema : {"org.zirah.Mail", "org.zirah.Pim"}) apps << QMap<QString, QString>{{"xdg:schema", QLatin1String(schema)}, {"account", key.mid(5)}};
        } else if (key == QLatin1String("clouds")) {
            apps << QMap<QString, QString>{{"xdg:schema", "org.zirah.Clouds"}};
        }
    }
    zirah::keyring::Client client;
    Outcome o;
    wait([&](auto done) {
        client.travelOut(QString::fromLocal8Bit(file), QString::fromUtf8(password), job->come, apps, [&, done](zirah::keyring::Client::TravelCounts c, zirah::keyring::Error e) {
            o = keyringOutcome(e);
            if (e.ok()) { job->passwordsHome = c.home; job->passwordsHere = c.here; }
            done();
        });
    });
    return o;
}

Outcome RealHelpers::passwordsForget(const Job &)
{
    zirah::keyring::Client client;
    Outcome o;
    wait([&](auto done) { client.travelForget([&, done](int, zirah::keyring::Error e) { o = keyringOutcome(e); done(); }); });
    return o;
}

Outcome RealHelpers::passwordsBack(const QByteArray &file, const QByteArray &password, QJsonObject *report)
{
    zirah::keyring::Client client;
    Outcome o;
    wait([&](auto done) {
        client.travelBack(QString::fromLocal8Bit(file), QString::fromUtf8(password), [&, done](zirah::keyring::ImportResult r, zirah::keyring::Error e) {
            o = keyringOutcome(e);
            if (e.ok()) report->insert("passwords", r.added);
            done();
        });
    });
    // Pinned copies came back with them: the shell has to read them, or its next pin would be saved over them
    if (o.ok && QDBusConnection::sessionBus().interface()->isServiceRegistered(QStringLiteral("org.zirah.Shell")))
        QDBusInterface(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell/Clipboard"), QStringLiteral("org.zirah.Shell.Clipboard")).call(QStringLiteral("ReadPins"));
    return o;
}

// ---- accounts and traces ----------------------------------------------------------------------------

Outcome RealHelpers::collect(const QByteArray &parcel, Job *job)
{
    const QStringList mine = folders(*job);
    const TextTraces traces(mine);
    QJsonObject out;
    QJsonArray files;
    const QString home = QString::fromLocal8Bit(m_home) + u'/';
    for (const TraceFile &t : traceFiles(m_home)) {
        const QByteArray path = QFile::encodeName(t.path);
        const QByteArray text = readFile(path, nullptr, 8 * 1024 * 1024);
        if (text.isEmpty()) continue;
        QJsonObject o{{"path", t.path.mid(home.size())}, {"kind", t.kind}};
        QJsonObject json;
        QByteArray gone;
        if (t.kind == QLatin1String("json")) traces.fromJson(text, &json);
        else if (t.kind == QLatin1String("lines")) traces.fromLines(text, &gone);
        else traces.fromXbel(text, &gone);
        if (json.isEmpty() && gone.isEmpty()) continue;
        if (json.isEmpty()) o.insert("text", QString::fromUtf8(gone));
        else o.insert("json", json);
        files.append(o);
    }
    out.insert("files", files);

    QJsonArray accounts;
    const QJsonArray all = pim::readAccounts();
    for (const QString &key : std::as_const(job->accountKeys)) {
        if (!key.startsWith(QLatin1String("mail:"))) continue;
        const QJsonObject a = pim::findAccount(all, key.mid(5));
        if (!a.isEmpty()) accounts.append(a);
    }
    out.insert("accounts", accounts);
    if (job->accountKeys.contains(QLatin1String("clouds"))) {
        // The accounts' "files" parts (src/pim/core/accountsfile.h); files-only ones go whole
        QJsonArray cloud;
        for (const QJsonValue &v : all) if (v.toObject().contains("files")) cloud.append(v);
        out.insert("cloudAccounts", cloud);
    }
    // The locker diary's lines that name these files (src/diary/CONTRACT.md)
    QDBusInterface diary(QStringLiteral("org.zirah.Diary1"), QStringLiteral("/org/zirah/Diary"), QStringLiteral("org.zirah.Diary1"), QDBusConnection::systemBus());
    diary.setTimeout(60000);
    QDBusMessage lines;
    const bool asked = mine.isEmpty() || insist("the diary's lines", [&] { return lines = diary.call(QStringLiteral("TakeOut"), mine); }, 3000, noDiary);
    if (asked && lines.type() == QDBusMessage::ReplyMessage) out.insert("diary", lines.arguments().value(0).toString());
    // Not packed, so not forgotten either: the pass says it
    if (asked) job->extra.remove("diaryStays");
    else job->extra.insert("diaryStays", true);
    QString why;
    if (!writeFile(parcel + "/traces.json", QJsonDocument(out).toJson(), 0600, &why)) return Outcome::bad(QStringLiteral("other"), why);
    job->extra.insert("traces", QJsonArray::fromStringList(mine));
    return OlderVersions(QDBusConnection::systemBus()).pack(mine, parcel);
}

Outcome RealHelpers::clear(const QByteArray &parcel, const Job &job)
{
    const QJsonObject kept = readJson(parcel + "/traces.json");
    // Accounts signed out: the list first (then nothing signs in again), what was fetched for them after
    const QJsonArray accounts = kept.value("accounts").toArray(), cloud = kept.value("cloudAccounts").toArray();
    for (const QJsonValue &v : accounts) {
        const QString id = v.toObject().value("id").toString();
        pim::changeAccounts([&](QJsonArray &list) {
            for (int i = 0; i < list.size(); ++i)
                if (list.at(i).toObject().value("id").toString() == id) { list.removeAt(i); return true; }
            return false;
        });
        askSocket(pim::socketPath(), {{"op", "removeAccount"}, {"account", id}});
        EraseStats s;
        if (!id.isEmpty() && !id.contains(u'/')) eraseTree(m_home + "/.cache/zirah/mail/" + id.toUtf8(), &s);
    }
    if (!accounts.isEmpty()) squeezeDatabase(m_home + "/.local/share/zirah/pim/pim.sqlite");
    if (job.accountKeys.contains(QLatin1String("clouds"))) {
        pim::changeAccounts([&](QJsonArray &list) {
            bool changed = false;
            for (int i = list.size() - 1; i >= 0; --i) {
                QJsonObject a = list.at(i).toObject();
                if (!a.contains("files")) continue;
                a.remove("files");
                changed = true;
                const QString kind = a.value("kind").toString();
                if (!a.contains("mail") && !a.contains("calendar") && !a.contains("contacts") && kind != QLatin1String("local")) list.removeAt(i);
                else list.replace(i, a);
            }
            return changed;
        });
        EraseStats s;
        eraseTree(m_home + "/.cache/zirah/clouds", &s);
        for (const QFileInfo &d : QDir(QString::fromLocal8Bit(m_home) + QStringLiteral("/Clouds")).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) QDir().rmdir(d.filePath());
        release();
    }
    if (job.accountKeys.contains(QLatin1String("sites"))) {
        // What the browser fetched for them: it makes it again
        for (const QByteArray &p : firefoxProfiles(m_home)) {
            EraseStats s;
            const QByteArray cache = m_home + "/.cache/" + (p.startsWith('.') ? p.mid(1) : p);
            if (QFileInfo::exists(QString::fromLocal8Bit(cache))) eraseTree(cache, &s);
        }
    }
    QStringList mine;
    for (const QJsonValue &v : job.extra.value("traces").toArray()) mine << v.toString();
    // Small pictures of the packed files, by their names in the list
    Manifest m;
    bool ok = false;
    if (Manifest::fromText(readFile(folderOf(parcel) + "/manifest", &ok), &m)) {
        for (const QString &size : QDir(QString::fromLocal8Bit(m_home) + QStringLiteral("/.cache/thumbnails")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QByteArray dir = m_home + "/.cache/thumbnails/" + size.toLocal8Bit() + '/';
            const int fd = ::open(dir.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            if (fd < 0) continue;
            EraseStats s;
            for (const Entry &e : m.entries)
                if (e.type != 'o')
                    for (const QString &n : thumbnailNames(m_home + '/' + e.path)) eraseFile(fd, n.toLatin1(), &s, false);
            ::close(fd);
        }
    }
    clearTraces(mine);
    // (they may have been followed to where the folders were moved aside)
    const bool versionsGone = OlderVersions(QDBusConnection::systemBus()).forget(mine + QStringList{QString::fromLocal8Bit(m_home) + QStringLiteral("/.local/share/zirah/travel/leaving")});
    // Search: names, words, numbers for search by meaning, small pictures (src/meaning/CONTRACT.md)
    QDBusInterface search(QStringLiteral("org.zirah.Search"), QStringLiteral("/org/zirah/Search"), QStringLiteral("org.zirah.Search"));
    search.setTimeout(60000);
    bool forgotten = mine.isEmpty();
    for (int i = 0; i < 3 && !forgotten; ++i) {
        if (i) QThread::sleep(3);
        const QDBusReply<QString> r = search.call(QStringLiteral("Forget"), mine);
        forgotten = r.isValid() ? r.value().isEmpty() : r.error().type() == QDBusError::ServiceUnknown && !QFileInfo::exists(QStringLiteral("/usr/bin/zirah-search"));
        if (!forgotten) qWarning("zirah-travel-engine: search didn't forget the packed folders: %s", qPrintable(r.isValid() ? r.value() : r.error().message()));
    }
    QDBusInterface clipboard(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell/Clipboard"), QStringLiteral("org.zirah.Shell.Clipboard"));
    clipboard.call(QStringLiteral("ClearPins"));
    clipboard.call(QStringLiteral("Clear"));
    QDBusInterface diary(QStringLiteral("org.zirah.Diary1"), QStringLiteral("/org/zirah/Diary"), QStringLiteral("org.zirah.Diary1"), QDBusConnection::systemBus());
    diary.setTimeout(60000);
    const bool diaryGone = mine.isEmpty() || (!job.extra.value("diaryStays").toBool() && insist("the diary", [&] { return diary.call(QStringLiteral("Forget"), mine); }, 3000, noDiary));
    // And its ways back, for a locker's own place that was packed ("Linux files"): copies of it would stay behind
    bool waysGone = true;
    if (!mine.isEmpty() && QFileInfo::exists(QStringLiteral("/usr/bin/zirah-diary"))) {
        // On its own, outside this service's walls: a box's files open only in a user namespace (podman)
        QProcess p;
        p.setProcessChannelMode(QProcess::ForwardedChannels);
        p.start(QStringLiteral("/usr/bin/systemd-run"), QStringList{QStringLiteral("--user"), QStringLiteral("--quiet"), QStringLiteral("--collect"), QStringLiteral("--wait"), QStringLiteral("--slice=app.slice"),
                                                                    QStringLiteral("--description=Zirah travel mode: ways back"), QStringLiteral("/usr/bin/zirah-diary"), QStringLiteral("forget-ways")} + mine);
        if (!p.waitForFinished(10 * 60 * 1000)) p.kill();
        waysGone = p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0 && !waysLeft(mine);
    }
    Outcome o = Outcome::good();
    // Nothing waits for that: it's said on the pass, what matters most first
    QStringList still;
    if (!versionsGone) still << QStringLiteral("versions");
    if (!diaryGone || !waysGone) still << QStringLiteral("diary");
    if (!forgotten) still << QStringLiteral("search");
    o.kind = still.join(u',');
    return o;
}

void RealHelpers::clearTraces(const QStringList &mine)
{
    if (mine.isEmpty()) return;
    const TextTraces traces(mine);
    for (const TraceFile &t : traceFiles(m_home)) {
        const QByteArray path = QFile::encodeName(t.path);
        const QByteArray text = readFile(path, nullptr, 8 * 1024 * 1024);
        if (text.isEmpty()) continue;
        QJsonObject json;
        QByteArray gone;
        const QByteArray rest = t.kind == QLatin1String("json") ? traces.fromJson(text, &json) : t.kind == QLatin1String("lines") ? traces.fromLines(text, &gone) : traces.fromXbel(text, &gone);
        if (rest == text) continue;
        struct stat st;
        const mode_t mode = ::stat(path.constData(), &st) == 0 ? (st.st_mode & 0777) : 0600;
        // The one with the names in it is written over, as the files are
        const QByteArray old = path + ".before-trip";
        const bool had = ::link(path.constData(), old.constData()) == 0;
        // (not saved: the old one is still the only one, and stays)
        if (!writeFile(path, rest, mode)) { if (had) ::unlink(old.constData()); continue; }
        EraseStats s;
        if (had) eraseTree(old, &s);
    }
}

Outcome RealHelpers::putBack(const QByteArray &parcel, const Job &job, QJsonObject *report)
{
    const QJsonObject kept = readJson(parcel + "/traces.json");
    const QString home = QString::fromLocal8Bit(m_home);
    const TextTraces traces{QStringList()};
    for (const QJsonValue &v : kept.value("files").toArray()) {
        const QJsonObject o = v.toObject();
        const QString rel = o.value("path").toString();
        if (rel.isEmpty() || rel.startsWith(u'/') || (u'/' + rel + u'/').contains(QLatin1String("/../"))) continue;
        const QByteArray path = QFile::encodeName(home + u'/' + rel);
        const QByteArray text = readFile(path, nullptr, 8 * 1024 * 1024);
        const QString kind = o.value("kind").toString();
        QByteArray with;
        if (kind == QLatin1String("json")) with = traces.intoJson(text, o.value("json").toObject());
        else if (kind == QLatin1String("lines")) with = traces.intoLines(text, o.value("text").toString().toUtf8());
        else with = text.isEmpty() ? text : traces.intoXbel(text, o.value("text").toString().toUtf8());
        if (with == text || !makeFolders(folderOf(path))) continue;
        struct stat st;
        writeFile(path, with, ::stat(path.constData(), &st) == 0 ? (st.st_mode & 0777) : 0600);
    }
    int signedIn = 0;
    for (const char *list : {"accounts", "cloudAccounts"}) {
        for (const QJsonValue &v : kept.value(QLatin1String(list)).toArray()) {
            const QJsonObject a = v.toObject();
            pim::changeAccounts([&](QJsonArray &all) {
                for (int i = 0; i < all.size(); ++i) {
                    QJsonObject have = all.at(i).toObject();
                    if (have.value("id") != a.value("id")) continue;
                    if (have.contains("files") || !a.contains("files")) return false;
                    have.insert("files", a.value("files"));
                    all.replace(i, have);
                    return true;
                }
                all.append(a);
                return true;
            });
            ++signedIn;
        }
    }
    if (signedIn) {
        report->insert("accounts", int(job.accounts.size()));
        askSocket(pim::socketPath(), {{"op", "sync"}});
    }
    if (job.accountKeys.contains(QLatin1String("clouds"))) {
        unit(QStringLiteral("StopUnit"), QStringLiteral("zirah-clouds.service"));      // started again with the settings from home
        unit(QStringLiteral("StartUnit"), QStringLiteral("zirah-clouds.socket"));
    }
    OlderVersions(QDBusConnection::systemBus()).back(parcel, report);
    if (const QString text = kept.value("diary").toString(); !text.isEmpty()) {
        QDBusInterface diary(QStringLiteral("org.zirah.Diary1"), QStringLiteral("/org/zirah/Diary"), QStringLiteral("org.zirah.Diary1"), QDBusConnection::systemBus());
        diary.setTimeout(60000);
        insist("the diary's lines aren't back", [&] { return diary.call(QStringLiteral("PutBack"), text); }, 3000, noDiary);
    }
    return Outcome::good();      // (Search finds the folders again by itself)
}

bool RealHelpers::merge(const QByteArray &path, const QByteArray &fromHome)
{
    const QByteArray name = nameOf(path);
    // Firefox's cookies: the ones from home join, but for a site signed in to on the trip the newer one stays
    if (name == "cookies.sqlite") {
        sqlite3 *db = nullptr;
        bool ok = sqlite3_open_v2(path.constData(), &db, SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK;
        if (ok) {
            sqlite3_busy_timeout(db, 3000);
            sqlite3_stmt *at = nullptr;
            ok = sqlite3_prepare_v2(db, "ATTACH ? AS home", -1, &at, nullptr) == SQLITE_OK;
            if (ok) {
                sqlite3_bind_text(at, 1, fromHome.constData(), int(fromHome.size()), SQLITE_TRANSIENT);
                ok = sqlite3_step(at) == SQLITE_DONE;
            }
            sqlite3_finalize(at);
            // The same Firefox made both: the same columns, but for the row's number
            QByteArray columns;
            sqlite3_stmt *info = nullptr;
            if (ok && sqlite3_prepare_v2(db, "SELECT a.name FROM pragma_table_info('moz_cookies') a JOIN pragma_table_info('moz_cookies', 'home') b ON a.name = b.name WHERE a.name <> 'id'", -1, &info, nullptr) == SQLITE_OK)
                while (sqlite3_step(info) == SQLITE_ROW) columns += (columns.isEmpty() ? "\"" : ", \"") + QByteArray(reinterpret_cast<const char *>(sqlite3_column_text(info, 0))) + '"';
            sqlite3_finalize(info);
            ok = ok && !columns.isEmpty()
                 && sqlite3_exec(db, ("INSERT OR IGNORE INTO main.moz_cookies (" + columns + ") SELECT " + columns + " FROM home.moz_cookies").constData(), nullptr, nullptr, nullptr) == SQLITE_OK;
        }
        sqlite3_close(db);
        return ok;
    }
    // The rest of a browser's own files can't be joined: the ones in use stay, the drive keeps the others its 30 days
    return path.contains("/storage/default/") || name == "webappsstore.sqlite" || name == "sessionstore.jsonlz4" || path.contains("/sessionstore-backups/") || name == "formhistory.sqlite";
}

// ---- the empty space --------------------------------------------------------------------------------

bool RealHelpers::sweep(const std::function<void(qint64, qint64)> &progress, const std::function<bool()> &stop)
{
    const QString name = QStringLiteral("zirah-travel-sweep.service");
    QDBusConnection bus = QDBusConnection::systemBus();
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                    QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("StartUnit"));
    m << name << QStringLiteral("replace");
    const QDBusReply<QDBusObjectPath> r = bus.call(m, QDBus::Block, 60000);
    if (!r.isValid()) { qWarning("zirah-travel-engine: the sweep can't start: %s", qPrintable(r.error().message())); return false; }
    const QString path = QStringLiteral("/org/freedesktop/systemd1/unit/zirah_2dtravel_2dsweep_2eservice");
    for (;;) {
        QThread::msleep(700);
        const QJsonObject s = readJson("/run/zirah/travel-sweep.json");
        progress(s.value("done").toInteger(), s.value("total").toInteger());
        QDBusInterface unitOf(QStringLiteral("org.freedesktop.systemd1"), path, QStringLiteral("org.freedesktop.systemd1.Unit"), bus);
        const QString state = unitOf.property("ActiveState").toString();
        if (state != QLatin1String("activating") && state != QLatin1String("active") && state != QLatin1String("reloading")) return s.value("finished").toBool() && state != QLatin1String("failed");
        if (stop()) return false;
    }
}
}
