#include "lendd.h"

#include "../../capture/trust.hpp"
#include "../client/foldername.h"
#include "system.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QThread>

#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <memory>

namespace lend
{
namespace
{
const QString kDir = QString::fromLatin1(kLendDir);
const QString kCurrent = kDir + QStringLiteral("/current.json");
const QString kPrep = kDir + QStringLiteral("/prep.json");        // what preparing made so far (for a cut half-way)
const QString kRecord = kDir + QStringLiteral("/record.json");
const QString kKey = kDir + QStringLiteral("/space.key");
const QString kHistory = kDir + QStringLiteral("/history");
const QString kKeptDir = kDir + QStringLiteral("/kept");
const QString kHeld = kDir + QStringLiteral("/held");             // a closed space opened again to copy from
const QString kStatusDir = QStringLiteral("/run/zirah");
const QString kStatus = kStatusDir + QStringLiteral("/lend.json");
const QString kRules = QStringLiteral("/etc/opensnitchd/rules");
const QString kRuleSites = kRules + QStringLiteral("/001-zirah-lend-sites.json");
const QString kRuleRest = kRules + QStringLiteral("/002-zirah-lend-rest.json");
constexpr qint64 kKeptBytes = 32LL * 1000 * 1000 * 1000;           // a kept desktop: a sparse 32 GB file
constexpr qint64 kMemoryMost = 8LL * 1000 * 1000 * 1000;
constexpr qint64 kYear = 366LL * 86400;

qint64 now() { return QDateTime::currentSecsSinceEpoch(); }
const char *kErr = "org.zirah.Lend.Error.";

QString sessionUnit(const QString &user) { return QStringLiteral("zirah-lent-session@%1.service").arg(user); }
QString keptDir(const QString &id) { return kKeptDir + u'/' + id; }

// The space closed, waiting a moment for whatever still held it (a watcher
// letting go of their folders as their session ends): a space left open would
// keep its key in the kernel until the next restart
bool closeSpace()
{
    QString why;
    for (int i = 0; i < 20; ++i) {
        if (helperClose(&why)) return true;
        ::usleep(250 * 1000);
    }
    qWarning("zirah-lendd: the space couldn’t be closed: %s", qPrintable(why));
    return false;
}

// This start of the computer (the kernel's own id for it)
QString thisBoot()
{
    QFile f(QStringLiteral("/proc/sys/kernel/random/boot_id"));
    return f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.readAll().trimmed()) : QString();
}

bool lentState(const QString &s)
{
    return s == QLatin1String("lent") || s == QLatin1String("handing") || s == QLatin1String("timeup") || s == QLatin1String("restarted");
}

// Up to @limit bytes from a pipe the caller wrote and closed (a password, a key)
QByteArray readFd(const QDBusUnixFileDescriptor &fd, int limit)
{
    QByteArray out;
    if (!fd.isValid()) return out;
    const int f = fd.fileDescriptor();
    char buf[512];
    for (;;) {
        pollfd p{f, POLLIN, 0};
        if (::poll(&p, 1, 2000) <= 0) break;
        const ssize_t n = ::read(f, buf, sizeof buf);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        out.append(buf, n);
        if (out.size() > limit) {
            explicit_bzero(buf, sizeof buf);
            wipe(out);
            return QByteArray(limit + 1, 'x');   // too long: never right
        }
    }
    explicit_bzero(buf, sizeof buf);
    return out;
}

QDBusUnixFileDescriptor pipeWith(const QByteArray &data)
{
    int p[2];
    if (::pipe2(p, O_CLOEXEC) != 0) return {};
    if (!data.isEmpty()) (void)!::write(p[1], data.constData(), size_t(data.size()));
    ::close(p[1]);
    QDBusUnixFileDescriptor fd(p[0]);   // (a copy of it)
    ::close(p[0]);
    return fd;
}

// ---- The walls the service puts up (off the main thread too) ----

// An OpenSnitch rule file, written in place in one write: the engine reloads
// a rule on its file's Write event, never on a rename into place
bool writeRuleFile(const QString &path, const QJsonObject &rule)
{
    const QByteArray text = QJsonDocument(rule).toJson(QJsonDocument::Compact);
    const int fd = ::open(QFile::encodeName(path).constData(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    const bool ok = ::write(fd, text.constData(), size_t(text.size())) == text.size() && ::fsync(fd) == 0;
    ::close(fd);
    return ok;
}

QJsonObject listOperator(const QJsonArray &ops)
{
    return QJsonObject{{"type", "list"}, {"operand", "list"}, {"sensitive", false},
                       {"data", QString::fromUtf8(QJsonDocument(ops).toJson(QJsonDocument::Compact))}, {"list", ops}};
}

// @sitesBlocked: a child whose sites couldn't be set up (the app firewall
// isn't running) gets no internet at all rather than all of it
bool childRules(const Plan &plan);
void netStopped(uint uid, bool stop);

bool wallsUp(const Plan &plan, bool *sitesBlocked = nullptr)
{
    WallSpec w;
    w.internet = plan.sw.internet;
    w.homeDevices = plan.sw.homeDevices;
    w.wifi = plan.sw.wifi;
    w.wifiIfaces = wifiInterfaces();
    w.onLink4 = onLinkPrefixes(false);
    w.onLink6 = onLinkPrefixes(true);
    const bool child = plan.kind == QLatin1String("child");
    if (run({QStringLiteral("/usr/sbin/nft"), QStringLiteral("-f"), QStringLiteral("-")}, nftScript(w), 30000).code != 0) return false;
    if (sitesBlocked) *sitesBlocked = false;
    if (!child) return true;
    // A child: only the sites ticked, through OpenSnitch's rules for the
    // account. Without the engine, nothing at all (the stopped set) until it's
    // back: the 30 s check (Service) watches it the whole lending
    const bool engine = childRules(plan);
    if (!engine) {
        netStopped(kFirstUid, true);
        if (sitesBlocked) *sitesBlocked = true;
    }
    return true;
}

bool childRules(const Plan &plan)
{
    if (!QFileInfo(kRules).isDir() || !opensnitchRunning()) return false;
    {
        const QString stamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        const QJsonObject who{{"type", "simple"}, {"operand", "user.id"}, {"sensitive", false}, {"data", QString::number(kFirstUid)}};
        const QString hosts = sitesRegexp(siteHosts(plan.sites));
        QJsonObject sites{{"created", stamp}, {"updated", stamp}, {"name", "001-zirah-lend-sites"},
                          {"description", "Zirah: the sites a child this computer is lent to may reach"},
                          {"enabled", !hosts.isEmpty()}, {"precedence", true}, {"nolog", false}, {"action", "allow"}, {"duration", "always"},
                          {"operator", listOperator(QJsonArray{who, QJsonObject{{"type", "regexp"}, {"operand", "dest.host"}, {"sensitive", false},
                                                                                {"data", hosts.isEmpty() ? QStringLiteral("^$") : hosts}}})}};
        QJsonObject rest{{"created", stamp}, {"updated", stamp}, {"name", "002-zirah-lend-rest"},
                         {"description", "Zirah: nothing else for a child this computer is lent to"},
                         {"enabled", true}, {"precedence", true}, {"nolog", false}, {"action", "reject"}, {"duration", "always"}, {"operator", who}};
        if (!writeRuleFile(kRuleSites, sites) || !writeRuleFile(kRuleRest, rest)) return false;
    }
    return true;
}

// The home networks, again: a new network joined while it's lent is walled too
void moreHomeNetworks()
{
    for (const bool v6 : {false, true}) {
        QStringList clean;
        for (const QString &p : onLinkPrefixes(v6))
            if (const QString c = cleanPrefix(p, v6); !c.isEmpty()) clean.append(c);
        if (clean.isEmpty()) continue;
        run({QStringLiteral("/usr/sbin/nft"), QStringLiteral("add"), QStringLiteral("element"), QStringLiteral("inet"), QString::fromLatin1(kTable),
             v6 ? QStringLiteral("lan6") : QStringLiteral("lan4"), QStringLiteral("{ ") + clean.join(QStringLiteral(", ")) + QStringLiteral(" }")},
            {}, 10000);
    }
}

// Every socket of theirs stopped (time's up, or a child's engine gone), or not
void netStopped(uint uid, bool stop)
{
    run({QStringLiteral("/usr/sbin/nft"), stop ? QStringLiteral("add") : QStringLiteral("delete"), QStringLiteral("element"), QStringLiteral("inet"),
         QString::fromLatin1(kTable), QStringLiteral("stopped"), QStringLiteral("{ %1 }").arg(uid)},
        {}, 10000);
}

void wallsDown()
{
    removeDisksPresent();
    run({QStringLiteral("/usr/sbin/nft"), QStringLiteral("delete"), QStringLiteral("table"), QStringLiteral("inet"), QString::fromLatin1(kTable)}, {}, 30000);
    QFile::remove(kRuleSites);
    QFile::remove(kRuleRest);
}

// The owner's languages and keyboard for a fresh desktop (they can change them on Hello)
void firstSettings(const QString &home, uint uid, uint gid, const QString &ownerHome)
{
    const QJsonObject ownerShell = loadJson(ownerHome + QStringLiteral("/.config/zirah/shell.json"));
    const QJsonObject ownerPrefs = ownerShell.value(QLatin1String("prefs")).toObject();
    QJsonObject prefs{{"tour", "done"}};
    for (const char *k : {"region.languages", "region.formats"})
        if (ownerPrefs.value(QLatin1String(k)).isString()) prefs.insert(QLatin1String(k), ownerPrefs.value(QLatin1String(k)).toString().left(200));
    const QJsonObject ownerSession = loadJson(ownerHome + QStringLiteral("/.config/zirah/session.json"));
    QJsonObject options;
    const QJsonObject ownerOptions = ownerSession.value(QLatin1String("options")).toObject();
    for (auto it = ownerOptions.begin(); it != ownerOptions.end(); ++it)
        if (it.key().startsWith(QLatin1String("input/xkb_")) && it.value().isString()) options.insert(it.key(), it.value().toString().left(200));
    const QString config = home + QStringLiteral("/.config/zirah");
    for (const QString &d : {home + QStringLiteral("/.config"), config}) {
        ::mkdir(QFile::encodeName(d).constData(), 0700);
        if (::chown(QFile::encodeName(d).constData(), uid, gid) != 0)
            qWarning("zirah-lendd: %s stays root's: %s", qPrintable(d), strerror(errno));
    }
    const auto put = [uid, gid](const QString &path, const QJsonObject &o) {
        if (saveJson(path, o, 0600) && ::chown(QFile::encodeName(path).constData(), uid, gid) != 0)
            qWarning("zirah-lendd: %s stays root's: %s", qPrintable(path), strerror(errno));
    };
    put(config + QStringLiteral("/shell.json"), QJsonObject{{"prefs", prefs}});
    if (!options.isEmpty()) put(config + QStringLiteral("/session.json"), QJsonObject{{"options", options}});
    // The session's language from the start (zirah-session reads it)
    const QString lang = prefs.value(QLatin1String("region.languages")).toString().section(u':', 0, 0).section(u',', 0, 0);
    static const QRegularExpression ok(QStringLiteral("^[a-z]{2,3}_[A-Z]{2}$"));
    if (ok.match(lang).hasMatch()) {
        QFile env(config + QStringLiteral("/session.env"));
        if (env.open(QIODevice::WriteOnly)) {
            env.write("LANG=" + lang.toLatin1() + ".UTF-8\nLANGUAGE=" + lang.toLatin1() + ':' + lang.section(u'_', 0, 0).toLatin1() + '\n');
            env.close();
            if (::chown(QFile::encodeName(env.fileName()).constData(), uid, gid) != 0)
                qWarning("zirah-lendd: %s stays root's: %s", qPrintable(env.fileName()), strerror(errno));
            ::chmod(QFile::encodeName(env.fileName()).constData(), 0600);
        }
    }
}

qint64 spaceSize(const QString &home)
{
    struct statvfs s{};
    if (::statvfs(QFile::encodeName(home).constData(), &s) != 0) return 0;
    return qint64(s.f_blocks) * qint64(s.f_frsize);
}

qint64 allocated(const QString &file)
{
    struct stat st{};
    return ::stat(QFile::encodeName(file).constData(), &st) == 0 ? qint64(st.st_blocks) * 512 : 0;
}

// A uid for a new kept desktop: one no account and no kept desktop has
uint freeKeptUid()
{
    QSet<uint> used;
    for (const QString &id : QDir(kKeptDir).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        used.insert(uint(loadJson(keptDir(id) + QStringLiteral("/kept.json")).value(QLatin1String("uid")).toInt()));
    for (uint u = kFirstUid + 1; u <= kLastUid; ++u)
        if (!used.contains(u) && !person(u)) return u;
    return 0;
}

QStringList groupsFor(const Plan &plan)
{
    QStringList groups{QStringLiteral("zirah-lent")};
    if (plan.sw.firmware) groups << QStringLiteral("zirah-lent-firmware");
    if (plan.sw.addons) groups << QStringLiteral("zirah-lent-addons");
    // (network drives at home: only with "Your home devices", 05-zirah-lend.rules)
    if (plan.sw.homeDevices) groups << QStringLiteral("zirah-lent-home");
    // (bus names closed to them: Avahi without home devices, resolved without
    // the internet; org.zirah.Lend.conf)
    else groups << QStringLiteral("zirah-lent-nohome");
    if (!plan.sw.internet) groups << QStringLiteral("zirah-lent-offline");
    return groups;
}

// ---- Preparing (Start) ----

QJsonObject prepare(QJsonObject cur, QByteArray keptKey, std::shared_ptr<QByteArray> newKey, const std::function<void(const QString &)> &progress)
{
    const Plan plan = Plan::fromJson(cur.value(QLatin1String("plan")).toObject());
    const auto fail = [&cur, &keptKey](const QString &why) {
        wipe(keptKey);
        return QJsonObject{{"ok", false}, {"why", why}, {"cur", cur}};
    };
    const auto note = [&cur] { saveJson(kPrep, cur, 0600); };
    const uint ownerUid = uint(cur.value(QLatin1String("ownerUid")).toInt());
    const QString ownerHome = cur.value(QLatin1String("ownerHome")).toString();
    progress(QStringLiteral("space"));

    uint uid = kFirstUid;
    QString file;
    bool returning = false;
    if (plan.kind == QLatin1String("partner") && plan.keep) {
        QString id = plan.keptId;
        if (!id.isEmpty()) {
            const QJsonObject k = loadJson(keptDir(id) + QStringLiteral("/kept.json"));
            if (k.isEmpty() || uint(k.value(QLatin1String("owner")).toInt()) != ownerUid) return fail(QStringLiteral("That kept desktop isn’t here any more."));
            if (keptKey.size() != 64) return fail(QStringLiteral("The kept desktop’s key didn’t come from your keyring."));
            uid = uint(k.value(QLatin1String("uid")).toInt());
            if (!isLentUid(uid) || uid == kFirstUid) return fail(QStringLiteral("That kept desktop isn’t here any more."));
            returning = true;
        } else {
            id = QString::fromLatin1(randomBytes(8).toHex());
            uid = freeKeptUid();
            if (id.size() != 16 || !uid) return fail(QStringLiteral("No more desktops can be kept here. Remove one in Security Center › Lending."));
            if (!QDir().mkpath(keptDir(id)) || ::chmod(QFile::encodeName(keptDir(id)).constData(), 0700) != 0) return fail(QStringLiteral("The kept desktop couldn’t be made."));
        }
        file = keptDir(id) + QStringLiteral("/desktop.img");
        cur.insert(QStringLiteral("keptId"), id);
        cur.insert(QStringLiteral("spaceFile"), file);
        cur.insert(QStringLiteral("keptNew"), !returning);
    }
    const QString user = accountFor(uid), home = QStringLiteral("/home/") + user;
    cur.insert(QStringLiteral("uid"), int(uid));
    cur.insert(QStringLiteral("user"), user);
    cur.insert(QStringLiteral("home"), home);
    cur.insert(QStringLiteral("returning"), returning);
    note();

    // Their account first: its group owns the space. Expired until the
    // switch: nothing can sign in as it before the walls are up
    QString why;
    if (!makeAccount(uid, plan.name, groupsFor(plan), &why)) return fail(why);
    cur.insert(QStringLiteral("account"), true);
    note();
    if (!setAccountOpen(uid, false)) return fail(QStringLiteral("Their account couldn’t be made."));
    const auto acct = person(uid);
    if (!acct) return fail(QStringLiteral("Their account couldn’t be made."));
    const uint gid = acct->gid;
    cur.insert(QStringLiteral("gid"), int(gid));

    QString space;
    QByteArray key;
    if (!file.isEmpty()) {
        space = QStringLiteral("kept");
        key = returning ? keptKey : randomBytes(64);
        if (key.size() != 64 || !writeSecret(kKey, key)) { wipe(key); return fail(QStringLiteral("The space’s key couldn’t be written down.")); }
        cur.insert(QStringLiteral("space"), space);
        note();
        const bool made = returning ? helperOpen(key, file, &why) : helperMake(key, file, kKeptBytes, &why);
        if (!made) { wipe(key); return fail(QStringLiteral("Their kept desktop couldn’t be opened: %1").arg(why)); }
        if (!returning) *newKey = key;
        if (!mountSpace(home, &why)) { wipe(key); return fail(why); }
        // Written down now, so it's listed even if this lending is cut short
        if (!returning)
            saveJson(keptDir(cur.value(QLatin1String("keptId")).toString()) + QStringLiteral("/kept.json"),
                     QJsonObject{{"id", cur.value(QLatin1String("keptId"))}, {"name", plan.name}, {"uid", int(uid)}, {"owner", int(ownerUid)},
                                 {"since", double(now())}, {"last", double(now())}},
                     0600);
    } else if (swapPartHere()) {
        key = randomBytes(64);
        if (key.size() == 64 && writeSecret(kKey, key)) {
            cur.insert(QStringLiteral("space"), QStringLiteral("swap"));
            note();
            if (helperMake(key, QString(), 0, &why)) {
                space = QStringLiteral("swap");
                if (!mountSpace(home, &why)) { wipe(key); return fail(why); }
            } else {
                // (swap couldn't be turned off just now: memory, and the note says why)
                cur.insert(QStringLiteral("memoryWhy"), why);
                helperWipe(QString(), nullptr);
                QFile::remove(kKey);
            }
        }
    }
    wipe(key);
    wipe(keptKey);
    if (space.isEmpty()) {
        space = QStringLiteral("memory");
        cur.insert(QStringLiteral("space"), space);
        note();
        if (!mountMemory(home, qMin(kMemoryMost, memoryBytes() / 4), uid, gid, &why)) return fail(why);
    }
    fillHome(home, uid, gid, !returning);
    if (!returning) firstSettings(home, uid, gid, ownerHome);
    cur.insert(QStringLiteral("spaceBytes"), double(spaceSize(home)));
    note();

    progress(QStringLiteral("walls"));
    cur.insert(QStringLiteral("homesBefore"), closeHomes());
    note();
    if (!plan.share.isEmpty()) {
        const auto owner = person(ownerUid);
        const QString folder = QFileInfo(plan.share).fileName();
        if (owner && plan.share.startsWith(QDir::cleanPath(owner->home) + u'/') && !folder.isEmpty()) {
            const QString to = home + u'/' + firstName(cur.value(QLatin1String("ownerName")).toString()) + QStringLiteral("’s ") + folder;
            cur.insert(QStringLiteral("shareMount"), to);
            note();
            if (!bindShare(plan.share, to, ownerUid, owner->gid, uid, gid, &why)) {
                cur.insert(QStringLiteral("shareWhy"), why);
                cur.remove(QStringLiteral("shareMount"));
                QDir().rmdir(to);
            }
        }
    }
    bool sitesBlocked = false;
    if (!wallsUp(plan, &sitesBlocked)) return fail(QStringLiteral("The walls couldn’t be put up."));
    cur.insert(QStringLiteral("walls"), true);
    cur.insert(QStringLiteral("sitesBlocked"), sitesBlocked);
    writeDisksPresent();
    QJsonArray allowed, present;
    for (const uint id : Recorder::devicesPresent(QStringLiteral("allow"))) allowed.append(int(id));
    for (const uint id : Recorder::devicesPresent()) present.append(int(id));
    cur.insert(QStringLiteral("usbAllowedBefore"), allowed);
    cur.insert(QStringLiteral("usbPresentBefore"), present);
    cur.insert(QStringLiteral("startupPrint"), QString::fromLatin1(startupPrint()));
    if (!writeDropIns(uid, user, plan.sw.homeDevices, plan.sw.internet)) return fail(QStringLiteral("Their desktop’s walls couldn’t be written."));
    note();
    return QJsonObject{{"ok", true}, {"cur", cur}};
}

// Everything preparing made, taken down (Cancel, a failed Start, a cut while preparing)
void unprepare(const QJsonObject &cur)
{
    const uint uid = uint(cur.value(QLatin1String("uid")).toInt(int(kFirstUid)));
    const QString user = accountFor(uid), home = QStringLiteral("/home/") + user;
    const QString space = cur.value(QLatin1String("space")).toString(), file = cur.value(QLatin1String("spaceFile")).toString();
    stopUnit(sessionUnit(user));
    removeDropIns(uid, user);
    wallsDown();
    if (const QString share = cur.value(QLatin1String("shareMount")).toString(); !share.isEmpty()) {
        unmount(share);
        QDir().rmdir(share);
    }
    reopenHomes(cur.value(QLatin1String("homesBefore")).toObject());
    if (mounted(home)) unmount(home);
    if (space == QLatin1String("kept")) {
        closeSpace();
        if (cur.value(QLatin1String("keptNew")).toBool() && !file.isEmpty()) {
            helperWipe(file, nullptr);
            QDir(keptDir(cur.value(QLatin1String("keptId")).toString())).removeRecursively();
        }
    } else if (space == QLatin1String("swap") || QFileInfo::exists(QStringLiteral("/var/lib/zirah/disk/swap-lent"))) {
        helperWipe(QString(), nullptr);   // (closes it, wipes it, swap again)
    }
    removeAccount(uid);
    QDir().rmdir(home);
    QFile::remove(kKey);
    QFile::remove(kPrep);
    QFile::remove(kRecord);
}

// ---- Ending (TakeBack) ----

QJsonObject endWork(const QJsonObject &cur)
{
    QJsonObject facts;
    const uint uid = uint(cur.value(QLatin1String("uid")).toInt());
    const uint ownerUid = uint(cur.value(QLatin1String("ownerUid")).toInt());
    const QString user = accountFor(uid), home = cur.value(QLatin1String("home")).toString();
    const QString space = cur.value(QLatin1String("space")).toString();

    // 1. Nothing signs in as them from now on; their desktop and every process
    // of theirs ended (thawed first if the time was up: a frozen app can't stop)
    setAccountOpen(uid, false);
    freezeApps(uid, false);
    // Their typing helper (Fcitx) goes first, while their compositor is still
    // there: their shell ends it the clean way as soon as it reads "ending"
    // (Fcitx saves its settings and what it learnt of their typing, which a
    // kept desktop keeps). Ended by the signals that end everything else, at
    // the moment Wayfire went, it crashed now and then (SIGILL on arm64, 0.9.11)
    for (int i = 0; i < 30 && programRunning(uid, "fcitx5"); ++i) QThread::msleep(100);
    stopUnit(sessionUnit(user));
    terminateUser(uid);
    for (int i = 0; i < 20 && processesLeft(uid); ++i) QThread::msleep(250);
    if (processesLeft(uid)) {
        killUser(uid, SIGKILL);
        stopUnit(QStringLiteral("user@%1.service").arg(uid));
        for (int i = 0; i < 20 && processesLeft(uid); ++i) QThread::msleep(100);
    }
    // A process that outlived SIGKILL (stuck in the kernel): the walls and the
    // expired account stay until the next start, and nobody is lent to before
    const bool stuck = processesLeft(uid);
    facts.insert(QStringLiteral("stuck"), stuck);
    // Their network drives and sticks
    unmountUnder({QStringLiteral("/run/zirah-net/%1").arg(uid), QStringLiteral("/media/") + user});

    // 2. What's in their space, and the shop's check-up (read now, while it's open)
    if (mounted(home) && !stuck) {
        const Things t = countThings(home);
        facts.insert(QStringLiteral("things"), QJsonObject{{"files", t.files}, {"bytes", double(t.bytes)}});
        const QString checkup = home + QStringLiteral("/.local/state/zirah/doctor/repair-checkup.json");
        const QFileInfo ci(checkup);
        struct stat st{};
        // Exactly that file, theirs, no link on the way (their processes are gone)
        if (ci.exists() && ci.canonicalFilePath() == checkup && ::lstat(QFile::encodeName(checkup).constData(), &st) == 0 && S_ISREG(st.st_mode)
            && st.st_uid == uid && st.st_size < 256 * 1024)
            facts.insert(QStringLiteral("checkup"), loadJson(checkup));
    }

    // 3. The walls down, the space closed (its key kept until the owner decides)
    if (!stuck) {
        wallsDown();
        removeDropIns(uid, user);
    }
    if (const QString share = cur.value(QLatin1String("shareMount")).toString(); !share.isEmpty()) {
        unmount(share);
        QDir().rmdir(share);
    }
    if (!stuck) reopenHomes(cur.value(QLatin1String("homesBefore")).toObject());
    if (space != QLatin1String("memory")) {
        // (memory stays where it is until the owner decides: closing it is throwing it away)
        unmount(home);
        facts.insert(QStringLiteral("spaceClosed"), closeSpace());
    }
    if (!stuck) removeAccount(uid);
    if (space != QLatin1String("memory")) QDir().rmdir(home);
    // What the app firewall was told for them (the next borrower may get the same uid)
    facts.insert(QStringLiteral("answersForgotten"), forgetFirewallAnswers());

    // 4. USB devices let in while it was lent: blocked again, so the owner is asked
    QSet<uint> before;
    for (const QJsonValue &v : cur.value(QLatin1String("usbAllowedBefore")).toArray()) before.insert(uint(v.toInt()));
    for (const uint id : Recorder::devicesPresent(QStringLiteral("allow"))) {
        if (before.contains(id)) continue;
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.usbguard1"), QStringLiteral("/org/usbguard1/Devices"),
                                                        QStringLiteral("org.usbguard.Devices1"), QStringLiteral("applyDevicePolicy"));
        m << id << uint(1) << false;
        QDBusConnection::systemBus().call(m, QDBus::Block, 10000);
    }
    QSet<uint> presentBefore;
    for (const QJsonValue &v : cur.value(QLatin1String("usbPresentBefore")).toArray()) presentBefore.insert(uint(v.toInt()));
    QJsonArray newIn;
    for (const uint id : Recorder::devicesPresent())
        if (!presentBefore.contains(id)) newIn.append(int(id));
    facts.insert(QStringLiteral("pluggedIn"), newIn);

    // 5. The checks
    facts.insert(QStringLiteral("startup"), QString::fromLatin1(startupPrint()) == cur.value(QLatin1String("startupPrint")).toString());
    struct stat rt{};
    const QByteArray runtime = QByteArray("/run/user/") + QByteArray::number(ownerUid);
    const bool runtimeWalled = ::lstat(runtime.constData(), &rt) != 0 || (rt.st_uid == ownerUid && (rt.st_mode & 077) == 0);
    const bool ownerSession = seatSessionOf(ownerUid).has_value();
    // Their keyring stayed shut to them: locked before the switch (which isn't
    // made unless the owner's lock is up), and its folder walled off all along.
    // (After a restart the session it lived in is gone: one now is the owner's
    // own new sign-in, so that's no sign of anything)
    facts.insert(QStringLiteral("keyring"), runtimeWalled);
    facts.insert(QStringLiteral("ownerSession"), ownerSession);

    // The add-ons the shop installed, with their names
    const QJsonArray addons = cur.value(QLatin1String("addons")).toArray();
    if (!addons.isEmpty()) {
        QStringList names;
        for (const QJsonValue &v : addons) names.append(v.toString());
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Updates"), QStringLiteral("/org/zirah/Updates"),
                                                        QStringLiteral("org.zirah.Updates1"), QStringLiteral("AddonsNamed"));
        m << names;
        const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 15000);
        QJsonObject titles;
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty())
            for (const QJsonValue &v : QJsonDocument::fromJson(r.arguments().constFirst().toString().toUtf8()).array())
                titles.insert(v.toObject().value(QLatin1String("name")).toString(), v.toObject().value(QLatin1String("title")).toString());
        facts.insert(QStringLiteral("addonTitles"), titles);
    }
    return facts;
}

// The owner's shell asks for the name in their language; without direction marks
// either way (client/foldername.h), since it's a folder's name
QString thingsFolderName(const QString &name, const QVariant &asked)
{
    QString n = folderName(asked.toString());
    if (n.isEmpty())
        n = folderName(name + QStringLiteral("’s things · ") + QLocale::c().toString(QDate::currentDate(), QStringLiteral("d MMM")));
    return n;
}
}

// =====================================================================

Service::Service(QObject *parent) : QObject(parent)
{
    QDir().mkpath(kDir);
    ::chmod(QFile::encodeName(kDir).constData(), 0700);
    QDir().mkpath(kHistory);
    QDir().mkpath(kKeptDir);
    m_cur = loadJson(kCurrent);
    if (m_cur.value(QLatin1String("state")).toString().isEmpty()) m_cur = QJsonObject{{"state", "none"}};

    for (QTimer *t : {&m_end, &m_warn10, &m_warn1}) t->setSingleShot(true);
    connect(&m_end, &QTimer::timeout, this, [this] {
        if (state() != QLatin1String("lent") && state() != QLatin1String("handing")) return;
        timeUp();
    });
    const auto warn = [this](int minutes) {
        if (state() != QLatin1String("lent")) return;
        m_cur.insert(QStringLiteral("warned"), minutes);
        save();
        publish();
        emit Warn(minutes);
    };
    connect(&m_warn10, &QTimer::timeout, this, [warn] { warn(10); });
    connect(&m_warn1, &QTimer::timeout, this, [warn] { warn(1); });
    // A network joined while it's lent is walled off too (without "Your home devices")
    m_networks.setInterval(30 * 1000);
    connect(&m_networks, &QTimer::timeout, this, [this] {
        if (!lentState(state()) || m_busy || m_cur.value(QLatin1String("ending")).toBool()) return;
        const Plan plan = Plan::fromJson(m_cur.value(QLatin1String("plan")).toObject());
        if (!plan.sw.homeDevices) moreHomeNetworks();
        if (plan.kind != QLatin1String("child")) return;
        // A child's sites hold only while OpenSnitch's engine runs: without it,
        // nothing gets through (it lets everything by when it's gone)
        const uint uid = uint(m_cur.value(QLatin1String("uid")).toInt());
        const bool blocked = m_cur.value(QLatin1String("sitesBlocked")).toBool();
        const bool running = opensnitchRunning();
        if (running == !blocked) return;
        // (back: its rules written again, which it reads at once)
        const bool engine = running && childRules(plan);
        if (engine == !blocked) return;
        m_cur.insert(QStringLiteral("sitesBlocked"), !engine);
        if (!engine) qWarning("zirah-lendd: the app firewall stopped; the child's internet is off until it's back");
        netStopped(uid, !engine || state() == QLatin1String("timeup"));
        save();
        publish();
    });
    m_networks.start();

    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.login1.Manager"),
                QStringLiteral("SessionNew"), this, SLOT(onSessionNew(QString,QDBusObjectPath)));
    bus.connect(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.login1.Manager"),
                QStringLiteral("SessionRemoved"), this, SLOT(onSessionRemoved(QString,QDBusObjectPath)));
}

// Time's up: their desktop locks, their apps freeze and their internet
// stops; their files wait for the owner
void Service::timeUp()
{
    const uint uid = uint(m_cur.value(QLatin1String("uid")).toInt());
    setState(QStringLiteral("timeup"));
    save();
    publish();
    stopAll(uid, true);
    if (const auto s = seatSessionOf(uid)) lockSession(s->id);
}

void Service::stopAll(uint uid, bool stop)
{
    // Time's up: their apps frozen and their sockets stopped; undone with more
    // time, except the sockets while a child's engine is away
    freezeApps(uid, stop);
    netStopped(uid, stop || m_cur.value(QLatin1String("sitesBlocked")).toBool());
}

// ---- State ----

QString Service::state() const { return m_cur.value(QLatin1String("state")).toString(); }
void Service::setState(const QString &s) { m_cur.insert(QStringLiteral("state"), s); }
void Service::save() { saveJson(kCurrent, m_cur, 0600); }

void Service::setSwitching(bool on)
{
    if (m_switching == on) return;
    m_switching = on;
    publish();
}

void Service::publish()
{
    const QString s = state();
    QJsonObject o{{"state", s}};
    if (s != QLatin1String("none")) {
        const Plan plan = Plan::fromJson(m_cur.value(QLatin1String("plan")).toObject());
        for (const char *k : {"id", "user", "uid", "owner", "ownerUid", "ownerName", "since", "space", "spaceBytes", "pin", "returning", "warned", "back",
                              "asked", "sitesBlocked", "noContinue", "keptId", "thingsLost", "ending"})
            if (m_cur.contains(QLatin1String(k))) o.insert(QLatin1String(k), m_cur.value(QLatin1String(k)));
        o.insert(QStringLiteral("kind"), plan.kind);
        o.insert(QStringLiteral("preset"), plan.preset);
        o.insert(QStringLiteral("name"), plan.name);
        o.insert(QStringLiteral("until"), double(m_cur.value(QLatin1String("until")).toDouble(double(plan.until))));
        o.insert(QStringLiteral("switches"), QJsonObject{{"internet", plan.sw.internet}, {"homeDevices", plan.sw.homeDevices}, {"wifi", plan.sw.wifi},
                                                         {"installs", plan.sw.installs}, {"tests", plan.sw.tests}, {"addons", plan.sw.addons},
                                                         {"firmware", plan.sw.firmware}});
        // The shared folder's name only, as the borrower sees it
        if (const QString share = m_cur.value(QLatin1String("shareMount")).toString(); !share.isEmpty()) o.insert(QStringLiteral("share"), QFileInfo(share).fileName());
        o.insert(QStringLiteral("note"), plan.note);
        // (the owner's lock shows "Starting Alex's desktop…" while it's true)
        o.insert(QStringLiteral("switching"), m_switching);
        if (s == QLatin1String("back")) o.insert(QStringLiteral("backId"), m_cur.value(QLatin1String("id")));
    }
    QDir().mkpath(kStatusDir);
    saveJson(kStatus, o, 0644);
    emit Changed();
}

void Service::armTimers()
{
    stopTimers();
    const qint64 until = qint64(m_cur.value(QLatin1String("until")).toDouble());
    if (until <= 0 || state() != QLatin1String("lent")) return;
    const qint64 left = until - now();
    const auto at = [](QTimer &t, qint64 seconds) {
        if (seconds > 0) t.start(int(qMin<qint64>(seconds, 24LL * 86400) * 1000));
    };
    const int warned = m_cur.value(QLatin1String("warned")).toInt();
    if (warned == 0 || warned > 10) at(m_warn10, left - 600);
    if (warned == 0 || warned > 1) at(m_warn1, left - 60);
    if (left <= 0) m_end.start(0);
    else at(m_end, left);
}

void Service::stopTimers()
{
    m_end.stop();
    m_warn10.stop();
    m_warn1.stop();
}

void Service::startRecording()
{
    m_rec.start(uint(m_cur.value(QLatin1String("uid")).toInt()), m_cur.value(QLatin1String("home")).toString(),
                m_cur.value(QLatin1String("shareMount")).toString(), kRecord);
}

void Service::inWorker(std::function<QJsonObject()> work, std::function<void(const QJsonObject &)> done)
{
    m_busy = true;
    QThread *t = QThread::create([this, work = std::move(work), done = std::move(done)] {
        const QJsonObject result = work();
        QMetaObject::invokeMethod(this, [this, done, result] {
            m_busy = false;
            done(result);
        }, Qt::QueuedConnection);
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start();
}

// ---- Callers ----

Service::Who Service::who() const
{
    Who w;
    if (!calledFromDBus()) {
        w.uid = 0;
        return w;
    }
    QDBusMessage ask = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                      QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetConnectionCredentials"));
    ask << message().service();
    const QDBusMessage reply = connection().call(ask, QDBus::Block, 5000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return w;
    const QVariantMap creds = qdbus_cast<QVariantMap>(reply.arguments().constFirst());
    bool okUid = false, okPid = false;
    w.uid = creds.value(QStringLiteral("UnixUserID")).toUInt(&okUid);
    w.pid = creds.value(QStringLiteral("ProcessID")).toUInt(&okPid);
    if (!okUid || !okPid || !w.pid) {
        w.uid = uint(-1);
        return w;
    }
    QDBusUnixFileDescriptor desc;
    if (const QVariant fd = creds.value(QStringLiteral("ProcessFD")); fd.isValid()) desc = qdbus_cast<QDBusUnixFileDescriptor>(fd);
    const int pidfd = desc.isValid() ? desc.fileDescriptor() : -1;
    w.shell = zirah_trust::is_protected(pid_t(w.pid), pidfd, zirah_trust::protected_program::shell, uid_t(w.uid));
    w.lock = !w.shell && zirah_trust::is_protected(pid_t(w.pid), pidfd, zirah_trust::protected_program::lock, uid_t(w.uid));
    if (const auto s = sessionOfPid(w.pid)) w.seat = s->seat == QLatin1String("seat0") && !s->remote;
    if (const auto g = uidOf(QStringLiteral("_greetd"))) w.greeter = *g == w.uid;
    return w;
}

bool Service::refuse(const char *error, const QString &why)
{
    if (calledFromDBus()) sendErrorReply(QString::fromLatin1(kErr) + QLatin1String(error), why);
    return false;
}

bool Service::checkOwnerPassword(const QDBusUnixFileDescriptor &fd, QByteArray *keep, bool greeter)
{
    QByteArray pw = readFd(fd, 1024);
    const QString owner = m_cur.value(QLatin1String("owner")).toString();
    qint64 wait = 0;
    // The sign-in screen's tries count apart: someone at it can't make the
    // owner's own lock wait
    PasswordCheck &check = greeter ? m_pwGreeter : m_pw;
    const PasswordCheck::Result r = check.check(owner, pw, now(), &wait);
    if (r == PasswordCheck::Result::Right) {
        if (keep) *keep = pw;
        wipe(pw);
        return true;
    }
    wipe(pw);
    qWarning("zirah-lendd: a wrong password for %s", qPrintable(owner));
    if (r == PasswordCheck::Result::Wait || check.waiting(owner, now(), &wait))
        return refuse("Wait", QString::number(qMax<qint64>(1, wait)));
    return refuse("WrongPassword", QStringLiteral("That isn’t %1’s password.").arg(firstName(m_cur.value(QLatin1String("ownerName")).toString())));
}

// ---- Start-up ----

void Service::recover()
{
    const QString s = state();
    if (s == QLatin1String("preparing") || s == QLatin1String("ready")) {
        // A lending that never began: undone, with what preparing wrote down
        QJsonObject cur = m_cur;
        const QJsonObject prep = loadJson(kPrep);
        for (auto it = prep.begin(); it != prep.end(); ++it) cur.insert(it.key(), it.value());
        unprepare(cur);
        m_cur = QJsonObject{{"state", "none"}};
        save();
    } else if (m_cur.value(QLatin1String("ending")).toBool()) {
        // Taking it back was cut half-way: finished now
        const QJsonObject facts = endWork(m_cur);
        m_cur.insert(QStringLiteral("restarted"), true);
        endDone(facts);
    } else if (s != QLatin1String("restarted") && !m_cur.value(QLatin1String("boot")).toString().isEmpty()
               && m_cur.value(QLatin1String("boot")).toString() == thisBoot()
               && seatSessionOf(uint(m_cur.value(QLatin1String("uid")).toInt()))) {
        // Only this service stopped (an update, a crash), the computer didn't:
        // their desktop, space and account are as they were. The walls are
        // put up again as they should be, and it carries on
        const Plan plan = Plan::fromJson(m_cur.value(QLatin1String("plan")).toObject());
        const uint uid = uint(m_cur.value(QLatin1String("uid")).toInt());
        bool sitesBlocked = false;
        if (!wallsUp(plan, &sitesBlocked) || !writeDropIns(uid, accountFor(uid), plan.sw.homeDevices, plan.sw.internet))
            qWarning("zirah-lendd: the walls couldn’t all be put up again after this service restarted");
        m_cur.insert(QStringLiteral("sitesBlocked"), sitesBlocked);
        save();
        startRecording();
        armTimers();
        if (s == QLatin1String("timeup")) stopAll(uid, true);
    } else if (lentState(s)) {
        // A cut while it was lent: their space, account and walls back; the
        // sign-in screen offers only the two ways in
        const Plan plan = Plan::fromJson(m_cur.value(QLatin1String("plan")).toObject());
        const uint uid = uint(m_cur.value(QLatin1String("uid")).toInt());
        const QString home = m_cur.value(QLatin1String("home")).toString(), space = m_cur.value(QLatin1String("space")).toString();
        QString why;
        // (their PIN, if they chose one, stays: the sign-in screen asks for it on
        // Continue). Expired until every wall is back up
        makeAccount(uid, plan.name, groupsFor(plan), &why, m_cur.value(QLatin1String("pin")).toBool());
        setAccountOpen(uid, false);
        const auto acct = person(uid);
        const uint gid = acct ? acct->gid : uid;
        QByteArray key = readSecret(kKey, 64);
        bool open = false;
        if (space == QLatin1String("swap") || space == QLatin1String("kept")) {
            const QString file = space == QLatin1String("kept") ? m_cur.value(QLatin1String("spaceFile")).toString() : QString();
            open = key.size() == 64 && helperOpen(key, file, &why) && mountSpace(home, &why);
        }
        wipe(key);
        if (!open) {
            // In memory (or a space that wouldn't open): a fresh one; their things went with the restart
            mountMemory(home, qMin(kMemoryMost, memoryBytes() / 4), uid, gid, &why);
            fillHome(home, uid, gid, true);
            m_cur.insert(QStringLiteral("thingsLost"), space == QLatin1String("memory") || !open);
            m_cur.insert(QStringLiteral("space"), QStringLiteral("memory"));
        }
        fillHome(home, uid, gid, false);
        const auto owner = person(uint(m_cur.value(QLatin1String("ownerUid")).toInt()));
        if (!plan.share.isEmpty() && owner) {
            const QString to = m_cur.value(QLatin1String("shareMount")).toString();
            if (!to.isEmpty() && !bindShare(plan.share, to, owner->uid, owner->gid, uid, gid, &why)) m_cur.remove(QStringLiteral("shareMount"));
        }
        closeHomes();   // (the modes from before the lending stay written down)
        bool sitesBlocked = false;
        const bool walls = wallsUp(plan, &sitesBlocked) && writeDropIns(uid, accountFor(uid), plan.sw.homeDevices, plan.sw.internet);
        writeDisksPresent();
        m_cur.insert(QStringLiteral("sitesBlocked"), sitesBlocked);
        // Without every wall, they can't carry on: only the owner's Take it back
        m_cur.insert(QStringLiteral("noContinue"), !walls);
        if (walls) setAccountOpen(uid, true);
        else qWarning("zirah-lendd: the walls didn’t come back after the restart; only taking it back is offered");
        m_cur.insert(QStringLiteral("restarted"), true);
        m_cur.remove(QStringLiteral("asked"));
        setState(QStringLiteral("restarted"));
        save();
        startRecording();
    } else {
        // Nothing lent: no lent account may be left (one whose process outlived
        // taking it back stayed, walled, until this start)
        for (uint uid = kFirstUid; uid <= kLastUid; ++uid)
            if (person(uid)) removeAccount(uid);
    }
    publish();
}

// ---- The bus ----

QString Service::Start(const QVariantMap &planMap, const QDBusUnixFileDescriptor &password, const QDBusUnixFileDescriptor &keptKey, QDBusUnixFileDescriptor &)
{
    const Who w = who();
    if (!(w.shell && isPerson(w.uid) && w.seat)) return refuse("NotAllowed", QStringLiteral("Only the person at the computer lends it, from their desktop.")), QString();
    if (m_busy || state() != QLatin1String("none")) {
        if (state() == QLatin1String("back")) return refuse("NotNow", QStringLiteral("First decide what happens to the things from the last lending.")), QString();
        return refuse("NotNow", QStringLiteral("This computer is lent already.")), QString();
    }
    QString why;
    const Plan plan = Plan::from(planMap, now(), &why);
    if (!plan.valid()) return sendErrorReply(QDBusError::InvalidArgs, why), QString();
    const auto owner = person(w.uid);
    if (!owner) return refuse("NotAllowed", QStringLiteral("Your account isn’t known here.")), QString();
    if (!plan.share.isEmpty() && !plan.share.startsWith(QDir::cleanPath(owner->home) + u'/'))
        return sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Only a folder of yours can be shared.")), QString();
    // Driver add-ons and firmware are an administrator's to allow: lending
    // must not be a way round their password
    if ((plan.sw.addons || plan.sw.firmware) && !isAdmin(owner->user, owner->gid))
        return refuse("NotAllowed", QStringLiteral("Only an administrator can allow driver add-ons or firmware updates.")), QString();
    // A process of the last borrower that outlived taking it back: not before a restart
    if (anyLentProcess()) return refuse("NotNow", QStringLiteral("Restart the computer before lending it again.")), QString();
    m_cur = QJsonObject{{"state", "none"}, {"owner", owner->user}, {"ownerName", owner->name.isEmpty() ? owner->user : owner->name}};
    if (!checkOwnerPassword(password)) {
        m_cur = QJsonObject{{"state", "none"}};
        return {};
    }
    QByteArray kept = readFd(keptKey, 64);

    const QString id = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const auto session = sessionOfPid(w.pid);
    m_cur = QJsonObject{{"state", "preparing"}, {"id", id}, {"plan", plan.toJson()}, {"owner", owner->user}, {"ownerUid", int(owner->uid)},
                        {"ownerGid", int(owner->gid)}, {"ownerName", owner->name.isEmpty() ? owner->user : owner->name}, {"ownerHome", owner->home},
                        {"ownerSession", session ? session->id : QString()}, {"until", double(plan.until)}, {"warned", 0}, {"pin", false}};
    save();
    publish();
    m_cancelAsked = false;
    setDelayedReply(true);
    const QDBusMessage call = message();
    auto newKey = std::make_shared<QByteArray>();
    const QJsonObject cur = m_cur;
    inWorker([cur, kept, newKey, this]() mutable {
        return prepare(cur, kept, newKey, [this](const QString &step) {
            QMetaObject::invokeMethod(this, [this, step] { emit Progress(step); }, Qt::QueuedConnection);
        });
    },
             [this, call, newKey](const QJsonObject &r) {
                 const QJsonObject cur = r.value(QLatin1String("cur")).toObject();
                 if (!r.value(QLatin1String("ok")).toBool() || m_cancelAsked) {
                     const QString why = m_cancelAsked ? QStringLiteral("Cancelled.") : r.value(QLatin1String("why")).toString();
                     wipe(*newKey);
                     inWorker([cur] { unprepare(cur); return QJsonObject(); }, [this, call, why](const QJsonObject &) {
                         m_cur = QJsonObject{{"state", "none"}};
                         save();
                         publish();
                         QDBusConnection::systemBus().send(call.createErrorReply(QString::fromLatin1(kErr) + QStringLiteral("Failed"), why));
                     });
                     return;
                 }
                 m_cur = cur;
                 setState(QStringLiteral("ready"));
                 save();
                 QFile::remove(kPrep);
                 publish();
                 QDBusMessage reply = call.createReply();
                 reply << m_cur.value(QLatin1String("id")).toString() << QVariant::fromValue(pipeWith(*newKey));
                 wipe(*newKey);
                 QDBusConnection::systemBus().send(reply);
             });
    return {};
}

void Service::Switch()
{
    const Who w = who();
    const uint ownerUid = uint(m_cur.value(QLatin1String("ownerUid")).toInt());
    if (!(w.shell && w.uid == ownerUid && w.seat)) return void(refuse("NotAllowed", QStringLiteral("Only the one lending it switches.")));
    if (m_busy || m_switching || state() != QLatin1String("ready")) return void(refuse("NotNow", QStringLiteral("It isn’t ready to switch.")));
    setDelayedReply(true);
    setSwitching(true);
    const QDBusMessage call = message();
    // The owner's screen locked first (the keyring was locked before): the
    // shell asks for the lock just before, so it may take a moment to come
    auto waited = std::make_shared<int>(0);
    auto *lockWait = new QTimer(this);
    lockWait->setInterval(200);
    connect(lockWait, &QTimer::timeout, this, [this, lockWait, waited, call, ownerUid] {
        if (lockUp(ownerUid)) {
            lockWait->deleteLater();
            switchNow(call);
        } else if (++*waited > 25 || state() != QLatin1String("ready")) {
            lockWait->deleteLater();
            setSwitching(false);
            QDBusConnection::systemBus().send(call.createErrorReply(QString::fromLatin1(kErr) + QStringLiteral("NoLock"), QStringLiteral("Your screen has to be locked first.")));
        }
    });
    if (lockUp(ownerUid)) {
        lockWait->deleteLater();
        switchNow(call);
    } else {
        lockWait->start();
    }
}

void Service::switchNow(const QDBusMessage &call)
{
    const Plan plan = Plan::fromJson(m_cur.value(QLatin1String("plan")).toObject());
    const uint uid = uint(m_cur.value(QLatin1String("uid")).toInt());
    setAccountOpen(uid, true);
    setState(QStringLiteral("lent"));
    m_cur.insert(QStringLiteral("since"), double(now()));
    m_cur.insert(QStringLiteral("until"), double(plan.until));
    m_cur.insert(QStringLiteral("boot"), thisBoot());
    save();
    publish();
    emit Progress(QStringLiteral("desktop"));
    m_restarts = 0;
    startRecording();
    armTimers();
    startDesktop(call, [this, uid] {
        // It didn't come: back to ready, the owner's lock in front again
        setAccountOpen(uid, false);
        m_rec.stop();
        stopTimers();
        setState(QStringLiteral("ready"));
        save();
        publish();
    });
}

void Service::startDesktop(const QDBusMessage &call, std::function<void()> failed)
{
    setSwitching(true);
    const QString unit = sessionUnit(m_cur.value(QLatin1String("user")).toString());
    const auto fail = [this, call, failed, unit] {
        stopUnit(unit);
        setSwitching(false);
        failed();
        QDBusConnection::systemBus().send(call.createErrorReply(QString::fromLatin1(kErr) + QStringLiteral("Failed"), QStringLiteral("Their desktop didn’t start.")));
    };
    if (!startUnit(unit)) return fail();
    // Their session comes up on its own terminal; then it's the one in front
    auto tries = std::make_shared<int>(0);
    auto *poll = new QTimer(this);
    poll->setInterval(250);
    connect(poll, &QTimer::timeout, this, [this, poll, tries, call, fail] {
        const auto s = seatSessionOf(uint(m_cur.value(QLatin1String("uid")).toInt()));
        if (s && activateSession(s->id)) {
            poll->deleteLater();
            setSwitching(false);
            QDBusConnection::systemBus().send(call.createReply());
            return;
        }
        if (++*tries < 120) return;
        poll->deleteLater();
        fail();
    });
    poll->start();
}

void Service::Cancel()
{
    const Who w = who();
    const uint ownerUid = uint(m_cur.value(QLatin1String("ownerUid")).toInt());
    if (!(w.shell && w.uid == ownerUid)) return void(refuse("NotAllowed", QStringLiteral("Only the one lending it cancels.")));
    if (state() == QLatin1String("preparing")) {
        m_cancelAsked = true;   // (undone when preparing stops)
        return;
    }
    if (m_busy || state() != QLatin1String("ready")) return void(refuse("NotNow", QStringLiteral("There’s nothing to cancel.")));
    const QJsonObject cur = m_cur;
    setState(QStringLiteral("preparing"));
    publish();
    setDelayedReply(true);
    const QDBusMessage call = message();
    inWorker([cur] { unprepare(cur); return QJsonObject(); }, [this, call](const QJsonObject &) {
        m_cur = QJsonObject{{"state", "none"}};
        save();
        publish();
        QDBusConnection::systemBus().send(call.createReply());
    });
}

void Service::GiveBack(const QString &want)
{
    // The borrower never types the owner's password on their own screen (an
    // app of theirs could draw a copy of anything there): they hand it back,
    // or ask for more time, and the owner answers on the owner's own lock
    const Who w = who();
    const uint uid = uint(m_cur.value(QLatin1String("uid")).toInt());
    if (!((w.shell || w.lock) && w.uid == uid && isLentUid(w.uid) && w.seat))
        return void(refuse("NotAllowed", QStringLiteral("Only they can give it back.")));
    const QString s = state();
    if (m_busy || (s != QLatin1String("lent") && s != QLatin1String("timeup") && s != QLatin1String("handing")))
        return void(refuse("NotNow", QStringLiteral("It isn’t lent just now.")));
    if (s == QLatin1String("lent")) setState(QStringLiteral("handing"));
    m_cur.insert(QStringLiteral("asked"), want == QLatin1String("time") ? QStringLiteral("time") : QStringLiteral("back"));
    save();
    publish();
    // The owner's lock in front: "Taking it back from Alex" / "Alex asks for more time"
    if (const auto o = seatSessionOf(uint(m_cur.value(QLatin1String("ownerUid")).toInt()))) activateSession(o->id);
}

void Service::Resume()
{
    const Who w = who();
    const uint ownerUid = uint(m_cur.value(QLatin1String("ownerUid")).toInt()), uid = uint(m_cur.value(QLatin1String("uid")).toInt());
    if (!(w.lock && w.uid == ownerUid && w.seat)) return void(refuse("NotAllowed", QStringLiteral("Only your lock screen does that.")));
    const QString s = state();
    // (also while it's lent: the owner's lock can come to the front by itself, a
    // terminal-switch key say, and then this is the way back to their desktop)
    if (m_busy || (s != QLatin1String("handing") && s != QLatin1String("timeup") && s != QLatin1String("lent")))
        return void(refuse("NotNow", QStringLiteral("It isn’t lent just now.")));
    if (s == QLatin1String("handing")) setState(QStringLiteral("lent"));
    m_cur.remove(QStringLiteral("asked"));
    save();
    publish();
    if (const auto b = seatSessionOf(uid)) activateSession(b->id);
}

void Service::Continue(const QDBusUnixFileDescriptor &pinFd)
{
    const Who w = who();
    if (!(w.greeter && w.seat)) return void(refuse("NotAllowed", QStringLiteral("Only the sign-in screen does that.")));
    if (m_busy || m_switching || state() != QLatin1String("restarted")) return void(refuse("NotNow", QStringLiteral("It isn’t lent just now.")));
    if (m_cur.value(QLatin1String("noContinue")).toBool()) return void(refuse("NotAllowed", QStringLiteral("Their walls couldn’t come back, so only the owner can go on.")));
    const QString user = m_cur.value(QLatin1String("user")).toString();
    if (m_cur.value(QLatin1String("pin")).toBool()) {
        QByteArray pin = readFd(pinFd, 16);
        qint64 wait = 0;
        const PasswordCheck::Result r = m_pinCheck.check(user, pin, now(), &wait);
        wipe(pin);
        if (r == PasswordCheck::Result::Wait) return void(refuse("Wait", QString::number(qMax<qint64>(1, wait))));
        if (r != PasswordCheck::Result::Right) return void(refuse("WrongPin", QStringLiteral("That isn’t their PIN.")));
    }
    setDelayedReply(true);
    // Their walled desktop on its own terminal, never a sign-in session of the
    // greeter's (that one would be outside the walls); SessionNew does the rest
    startDesktop(message(), [] {});
}

void Service::TakeBack(const QDBusUnixFileDescriptor &password)
{
    const Who w = who();
    const uint ownerUid = uint(m_cur.value(QLatin1String("ownerUid")).toInt());
    const bool ownerLock = w.lock && w.uid == ownerUid && w.seat;
    // (after a cut, or if the owner's session ended, the sign-in screen asks;
    // it's Zirah's own protected screen, never the borrower's)
    const bool greeter = w.greeter && w.seat;
    if (!(ownerLock || greeter || w.uid == 0)) return void(refuse("NotAllowed", QStringLiteral("Only your own lock screen or the sign-in screen takes it back.")));
    if (m_busy || !lentState(state())) return void(refuse("NotNow", QStringLiteral("It isn’t lent just now.")));
    if (!checkOwnerPassword(password, nullptr, greeter && !ownerLock)) return;
    m_cur.remove(QStringLiteral("asked"));
    beginEnd(ownerLock ? QStringLiteral("owner") : greeter ? QStringLiteral("greeter") : QStringLiteral("root"));
}

void Service::beginEnd(const QString &by)
{
    stopTimers();
    m_rec.stop();   // (the last readings, while the firewall's counters are there)
    m_cur.insert(QStringLiteral("ending"), true);
    m_cur.insert(QStringLiteral("endedBy"), by);
    m_cur.insert(QStringLiteral("back"), double(now()));
    save();
    publish();
    // The owner's desktop in front (its lock takes the password)
    if (const auto s = seatSessionOf(uint(m_cur.value(QLatin1String("ownerUid")).toInt()))) activateSession(s->id);
    const QJsonObject cur = m_cur;
    inWorker([cur] { return endWork(cur); }, [this](const QJsonObject &facts) { endDone(facts); });
}

void Service::endDone(const QJsonObject &facts)
{
    const QJsonObject note = buildNote(facts);
    QDir().mkpath(kHistory);
    saveJson(kHistory + u'/' + m_cur.value(QLatin1String("id")).toString() + QStringLiteral(".json"), note, 0600);
    QFile::remove(kRecord);
    // A Partner's kept desktop: when it was last used, how big it is
    if (m_cur.value(QLatin1String("space")).toString() == QLatin1String("kept")) {
        const QString file = keptDir(m_cur.value(QLatin1String("keptId")).toString()) + QStringLiteral("/kept.json");
        QJsonObject k = loadJson(file);
        if (!k.isEmpty()) {
            k.insert(QStringLiteral("last"), double(now()));
            k.insert(QStringLiteral("bytes"), double(allocated(m_cur.value(QLatin1String("spaceFile")).toString())));
            saveJson(file, k, 0600);
        }
    }
    m_cur.remove(QStringLiteral("ending"));
    m_cur.insert(QStringLiteral("things"), facts.value(QLatin1String("things")));
    setState(QStringLiteral("back"));
    save();
    publish();
}

QJsonObject Service::buildNote(const QJsonObject &facts) const
{
    const Plan plan = Plan::fromJson(m_cur.value(QLatin1String("plan")).toObject());
    const QJsonObject rec = m_rec.used() ? m_rec.result() : loadJson(kRecord);
    const qint64 since = qint64(m_cur.value(QLatin1String("since")).toDouble()), back = qint64(m_cur.value(QLatin1String("back")).toDouble(double(now())));
    QJsonArray pluggedIn;
    const QJsonArray devices = rec.value(QLatin1String("devices")).toArray();
    for (const QJsonValue &v : facts.value(QLatin1String("pluggedIn")).toArray())
        for (const QJsonValue &d : devices)
            if (d.toObject().value(QLatin1String("id")).toInt() == v.toInt()) pluggedIn.append(d.toObject().value(QLatin1String("name")));
    const bool restarted = m_cur.value(QLatin1String("restarted")).toBool();
    QJsonObject checks{{"keyring", facts.value(QLatin1String("keyring")).toBool()},
                       {"files", rec.value(QLatin1String("filesOpened")).toInt() == 0},
                       {"filesOpened", rec.value(QLatin1String("filesOpened")).toInt()},
                       {"opened", rec.value(QLatin1String("opened")).toArray()},
                       {"looked", rec.value(QLatin1String("looked")).toInt()},
                       {"startup", facts.value(QLatin1String("startup")).toBool()},
                       {"secureBoot", facts.value(QLatin1String("startup")).toBool()},
                       {"pluggedIn", pluggedIn},
                       {"apps", !restarted && facts.value(QLatin1String("ownerSession")).toBool()},
                       {"restarted", restarted},
                       {"homeOpen", !m_cur.value(QLatin1String("homesBefore")).toObject().isEmpty()}};
    QJsonObject things = facts.value(QLatin1String("things")).toObject();
    things.insert(QStringLiteral("decided"), QString());
    things.insert(QStringLiteral("lost"), m_cur.value(QLatin1String("thingsLost")).toBool());
    QJsonObject note{{"id", m_cur.value(QLatin1String("id"))}, {"kind", plan.kind}, {"preset", plan.preset}, {"name", plan.name},
                     {"owner", m_cur.value(QLatin1String("owner"))}, {"ownerUid", m_cur.value(QLatin1String("ownerUid"))},
                     {"since", double(since)}, {"back", double(back)}, {"minutes", int(qMax<qint64>(0, back - since) / 60)},
                     {"endedBy", m_cur.value(QLatin1String("endedBy"))}, {"space", m_cur.value(QLatin1String("space"))},
                     {"sites", int(plan.sites.size())}, {"shared", !m_cur.value(QLatin1String("shareMount")).toString().isEmpty()},
                     {"apps", rec.value(QLatin1String("apps")).toArray()}, {"devices", devices},
                     {"internet", rec.value(QLatin1String("internet")).toObject()}, {"walls", rec.value(QLatin1String("walls")).toArray()},
                     {"checks", checks}, {"things", things}};
    if (plan.kind == QLatin1String("others")) {
        QJsonArray addons;
        const QJsonObject titles = facts.value(QLatin1String("addonTitles")).toObject();
        for (const QJsonValue &v : m_cur.value(QLatin1String("addons")).toArray())
            addons.append(QJsonObject{{"name", v.toString()}, {"title", titles.value(v.toString()).toString(v.toString())}, {"decided", ""}});
        const QJsonObject checkup = facts.value(QLatin1String("checkup")).toObject();
        note.insert(QStringLiteral("repair"), QJsonObject{{"addons", addons}, {"firmware", checkup.value(QLatin1String("firmware")).toArray()},
                                                          {"checkup", checkup}, {"note", plan.note}});
    }
    return note;
}

void Service::MoreTime(const QDBusUnixFileDescriptor &password, qlonglong until)
{
    const Who w = who();
    const uint ownerUid = uint(m_cur.value(QLatin1String("ownerUid")).toInt()), uid = uint(m_cur.value(QLatin1String("uid")).toInt());
    // Only on the owner's own lock: the owner's password is never typed on the borrower's screen
    if (!(w.lock && w.uid == ownerUid && w.seat)) return void(refuse("NotAllowed", QStringLiteral("More time is given on your own lock screen.")));
    const QString s = state();
    if (m_busy || (s != QLatin1String("lent") && s != QLatin1String("handing") && s != QLatin1String("timeup")))
        return void(refuse("NotNow", QStringLiteral("It isn’t lent just now.")));
    if (until != 0 && (until < now() + 60 || until > now() + 400LL * 86400)) return void(sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("That end time has passed.")));
    if (!checkOwnerPassword(password)) return;
    m_cur.insert(QStringLiteral("until"), double(until));
    m_cur.insert(QStringLiteral("warned"), 0);
    m_cur.remove(QStringLiteral("asked"));
    setState(QStringLiteral("lent"));
    save();
    publish();
    armTimers();
    if (s == QLatin1String("timeup")) stopAll(uid, false);
    // Back to them: their desktop in front (this lock was), and unlocked if time had run out
    if (const auto b = seatSessionOf(uid)) {
        if (s == QLatin1String("timeup")) unlockSession(b->id);
        activateSession(b->id);
    }
}

void Service::SetPin(const QDBusUnixFileDescriptor &pinFd)
{
    const Who w = who();
    const uint uid = uint(m_cur.value(QLatin1String("uid")).toInt());
    if (!(w.shell && w.uid == uid && isLentUid(uid))) return void(refuse("NotAllowed", QStringLiteral("Only they choose their PIN.")));
    if (state() != QLatin1String("lent")) return void(refuse("NotNow", QStringLiteral("It isn’t lent just now.")));
    QByteArray pin = readFd(pinFd, 16);
    if (!validPin(pin)) {
        wipe(pin);
        return void(sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("A PIN has 4 to 8 digits.")));
    }
    const bool done = setPin(uid, pin);
    const bool any = !pin.isEmpty();
    wipe(pin);
    if (!done) return void(refuse("Failed", QStringLiteral("The PIN couldn’t be set.")));
    m_cur.insert(QStringLiteral("pin"), any);
    save();
    publish();
}

QString Service::Note(const QString &id)
{
    const Who w = who();
    static const QRegularExpression ok(QStringLiteral("^[0-9]{8}-[0-9]{6}$"));
    if (!ok.match(id).hasMatch()) return sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("No such lending.")), QString();
    const QJsonObject note = loadJson(kHistory + u'/' + id + QStringLiteral(".json"));
    if (note.isEmpty()) return refuse("NotNow", QStringLiteral("That lending’s note isn’t here any more.")), QString();
    if (w.uid != 0 && uint(note.value(QLatin1String("ownerUid")).toInt()) != w.uid) return refuse("NotAllowed", QStringLiteral("That note is someone else’s.")), QString();
    return QString::fromUtf8(QJsonDocument(note).toJson(QJsonDocument::Compact));
}

void Service::Decide(const QString &id, const QVariantMap &choices)
{
    const Who w = who();
    const uint ownerUid = uint(m_cur.value(QLatin1String("ownerUid")).toInt());
    if (!(w.shell && w.uid == ownerUid)) return void(refuse("NotAllowed", QStringLiteral("Only the one who lent it decides.")));
    if (m_busy || state() != QLatin1String("back") || id != m_cur.value(QLatin1String("id")).toString())
        return void(refuse("NotNow", QStringLiteral("There’s nothing to decide for that lending.")));
    const Plan plan = Plan::fromJson(m_cur.value(QLatin1String("plan")).toObject());
    const QString space = m_cur.value(QLatin1String("space")).toString();
    QString things = choices.value(QStringLiteral("things"), QStringLiteral("throw")).toString();
    if (things != QLatin1String("throw") && things != QLatin1String("folder") && things != QLatin1String("keep")) things = QStringLiteral("throw");
    if (things == QLatin1String("keep") && space != QLatin1String("kept")) things = QStringLiteral("folder");
    // Only add-ons installed during this lending (an administrator's decision otherwise)
    QStringList installed;
    for (const QJsonValue &v : m_cur.value(QLatin1String("addons")).toArray()) installed.append(v.toString());
    QStringList removeAddons;
    for (auto it = choices.cbegin(); it != choices.cend(); ++it)
        if (it.key().startsWith(QLatin1String("addon:")) && it.value().toString() == QLatin1String("remove") && installed.contains(it.key().mid(6)))
            removeAddons.append(it.key().mid(6));
    const QJsonObject cur = m_cur;
    const QString folder = thingsFolderName(plan.name, choices.value(QStringLiteral("folder")));
    setDelayedReply(true);
    const QDBusMessage call = message();
    inWorker([cur, things, space, folder, removeAddons]() {
        QJsonObject out{{"ok", true}};
        const QString home = cur.value(QLatin1String("home")).toString(), file = cur.value(QLatin1String("spaceFile")).toString();
        const auto owner = person(uint(cur.value(QLatin1String("ownerUid")).toInt()));
        QString why;
        if (things == QLatin1String("folder") && owner) {
            QString from = home;
            if (space != QLatin1String("memory")) {
                QByteArray key = readSecret(kKey, 64);
                const bool open = key.size() == 64 && helperOpen(key, space == QLatin1String("kept") ? file : QString(), &why) && mountSpace(kHeld, &why);
                wipe(key);
                from = open ? kHeld : QString();
            }
            if (from.isEmpty() || !copyThings(from, QDir::cleanPath(owner->home) + u'/' + folder, owner->uid, owner->gid,
                                                 Plan::fromJson(cur.value(QLatin1String("plan")).toObject()).name, &why)) out.insert(QStringLiteral("why"), why);
            else out.insert(QStringLiteral("folder"), QDir::cleanPath(owner->home) + u'/' + folder);
        }
        if (things != QLatin1String("keep")) {
            if (space == QLatin1String("memory")) {
                unmount(home);
                QDir().rmdir(home);
            } else {
                if (mounted(kHeld)) unmount(kHeld);
                if (space == QLatin1String("kept")) {
                    helperWipe(file, nullptr);
                    QDir(keptDir(cur.value(QLatin1String("keptId")).toString())).removeRecursively();
                } else {
                    helperWipe(QString(), nullptr);
                }
            }
            QDir().rmdir(kHeld);
        }
        QFile::remove(kKey);
        for (const QString &a : removeAddons) {
            QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Updates"), QStringLiteral("/org/zirah/Updates"),
                                                            QStringLiteral("org.zirah.Updates1"), QStringLiteral("RemoveAddon"));
            m << a;
            QDBusConnection::systemBus().call(m, QDBus::Block, 60000);
        }
        return out;
    },
             [this, call, things, choices, id](const QJsonObject &r) {
                 // The note says what was decided
                 const QString path = kHistory + u'/' + id + QStringLiteral(".json");
                 QJsonObject note = loadJson(path);
                 QJsonObject t = note.value(QLatin1String("things")).toObject();
                 t.insert(QStringLiteral("decided"), things);
                 if (r.contains(QLatin1String("folder"))) t.insert(QStringLiteral("folder"), r.value(QLatin1String("folder")));
                 t.insert(QStringLiteral("copied"), r.contains(QLatin1String("folder")));
                 note.insert(QStringLiteral("things"), t);
                 QJsonObject repair = note.value(QLatin1String("repair")).toObject();
                 QJsonArray addons = repair.value(QLatin1String("addons")).toArray();
                 for (int i = 0; i < addons.size(); ++i) {
                     QJsonObject a = addons.at(i).toObject();
                     a.insert(QStringLiteral("decided"), choices.value(QStringLiteral("addon:") + a.value(QLatin1String("name")).toString(), QStringLiteral("keep")).toString());
                     addons[i] = a;
                 }
                 if (!repair.isEmpty()) {
                     repair.insert(QStringLiteral("addons"), addons);
                     note.insert(QStringLiteral("repair"), repair);
                 }
                 saveJson(path, note, 0600);
                 m_cur = QJsonObject{{"state", "none"}};
                 save();
                 publish();
                 if (r.contains(QLatin1String("why")))
                     QDBusConnection::systemBus().send(call.createErrorReply(QString::fromLatin1(kErr) + QStringLiteral("Failed"), r.value(QLatin1String("why")).toString()));
                 else
                     QDBusConnection::systemBus().send(call.createReply());
             });
}

QString Service::History()
{
    const Who w = who();
    if (!(w.uid == 0 || isPerson(w.uid))) return refuse("NotAllowed", QStringLiteral("Only the people who live here see it.")), QString();
    QJsonArray out;
    const qint64 cut = now() - kYear;
    QStringList files = QDir(kHistory).entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name | QDir::Reversed);
    for (const QString &f : files) {
        const QJsonObject n = loadJson(kHistory + u'/' + f);
        if (qint64(n.value(QLatin1String("back")).toDouble()) < cut) {
            QFile::remove(kHistory + u'/' + f);   // kept a year, then gone
            continue;
        }
        if (w.uid != 0 && uint(n.value(QLatin1String("ownerUid")).toInt()) != w.uid) continue;
        int sticks = 0, sticksAllowed = 0, stopped = n.value(QLatin1String("walls")).toArray().size();
        for (const QJsonValue &d : n.value(QLatin1String("devices")).toArray())
            if (d.toObject().value(QLatin1String("kind")).toString() == QLatin1String("storage")) {
                ++sticks;
                if (d.toObject().value(QLatin1String("allowed")).toBool()) ++sticksAllowed;
            }
        const QJsonObject things = n.value(QLatin1String("things")).toObject();
        const QJsonObject checks = n.value(QLatin1String("checks")).toObject();
        int kept = 0, removed = 0;
        for (const QJsonValue &a : n.value(QLatin1String("repair")).toObject().value(QLatin1String("addons")).toArray())
            (a.toObject().value(QLatin1String("decided")).toString() == QLatin1String("remove") ? removed : kept)++;
        QJsonArray spans = n.value(QLatin1String("internet")).toObject().value(QLatin1String("spans")).toArray();
        if (spans.isEmpty())
            for (const QJsonValue &a : n.value(QLatin1String("apps")).toArray())
                spans.append(QJsonArray{a.toObject().value(QLatin1String("from")), a.toObject().value(QLatin1String("to"))});
        out.append(QJsonObject{{"id", n.value(QLatin1String("id"))}, {"kind", n.value(QLatin1String("kind"))}, {"preset", n.value(QLatin1String("preset"))},
                               {"name", n.value(QLatin1String("name"))}, {"since", n.value(QLatin1String("since"))}, {"back", n.value(QLatin1String("back"))},
                               {"minutes", n.value(QLatin1String("minutes"))}, {"apps", n.value(QLatin1String("apps")).toArray().size()},
                               {"devices", n.value(QLatin1String("devices")).toArray().size()}, {"sticks", sticks}, {"sticksAllowed", sticksAllowed}, {"stopped", stopped},
                               {"sites", n.value(QLatin1String("sites"))}, {"decided", things.value(QLatin1String("decided"))},
                               {"kept", things.value(QLatin1String("decided")).toString() == QLatin1String("keep")},
                               {"addonsKept", kept}, {"addonsRemoved", removed}, {"spans", spans},
                               {"nothingReached", checks.value(QLatin1String("files")).toBool() && checks.value(QLatin1String("keyring")).toBool()}});
    }
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

QString Service::Kept()
{
    const Who w = who();
    if (!(w.uid == 0 || isPerson(w.uid))) return refuse("NotAllowed", QStringLiteral("Only the people who live here see them.")), QString();
    QJsonArray out;
    for (const QString &id : QDir(kKeptDir).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QJsonObject k = loadJson(keptDir(id) + QStringLiteral("/kept.json"));
        if (k.isEmpty() || (w.uid != 0 && uint(k.value(QLatin1String("owner")).toInt()) != w.uid)) continue;
        out.append(QJsonObject{{"id", id}, {"name", k.value(QLatin1String("name"))}, {"uid", k.value(QLatin1String("uid"))},
                               {"bytes", double(allocated(keptDir(id) + QStringLiteral("/desktop.img")))}, {"since", k.value(QLatin1String("since"))},
                               {"last", k.value(QLatin1String("last"))}});
    }
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

void Service::RemoveKept(const QString &id)
{
    const Who w = who();
    static const QRegularExpression ok(QStringLiteral("^[0-9a-f]{8,32}$"));
    if (!ok.match(id).hasMatch()) return void(sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("No such kept desktop.")));
    const QJsonObject k = loadJson(keptDir(id) + QStringLiteral("/kept.json"));
    if (k.isEmpty() || !(w.shell && w.uid == uint(k.value(QLatin1String("owner")).toInt())))
        return void(refuse("NotAllowed", QStringLiteral("Only the one who kept it removes it.")));
    if (m_busy || (state() != QLatin1String("none") && m_cur.value(QLatin1String("keptId")).toString() == id))
        return void(refuse("NotNow", QStringLiteral("That desktop is lent just now.")));
    setDelayedReply(true);
    const QDBusMessage call = message();
    inWorker([id] {
        QString why;
        const bool done = helperWipe(keptDir(id) + QStringLiteral("/desktop.img"), &why);
        if (done) QDir(keptDir(id)).removeRecursively();
        return QJsonObject{{"ok", done}, {"why", why}};
    },
             [this, call](const QJsonObject &r) {
                 publish();
                 if (r.value(QLatin1String("ok")).toBool()) QDBusConnection::systemBus().send(call.createReply());
                 else QDBusConnection::systemBus().send(call.createErrorReply(QString::fromLatin1(kErr) + QStringLiteral("Failed"), r.value(QLatin1String("why")).toString()));
             });
}

void Service::InstallAddon(const QString &name)
{
    const Who w = who();
    const uint uid = uint(m_cur.value(QLatin1String("uid")).toInt());
    const Plan plan = Plan::fromJson(m_cur.value(QLatin1String("plan")).toObject());
    if (!(w.shell && w.uid == uid && isLentUid(uid) && plan.sw.addons)) return void(refuse("NotAllowed", QStringLiteral("Add-ons aren’t part of this lending.")));
    if (state() != QLatin1String("lent")) return void(refuse("NotNow", QStringLiteral("It isn’t lent just now.")));
    static const QRegularExpression ok(QStringLiteral("^[a-z0-9][a-z0-9-]{0,40}$"));
    if (!ok.match(name).hasMatch()) return void(sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("No such add-on.")));
    // Zirah's own add-on install, as root (signed by Zirah; it comes in at the next start)
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Updates"), QStringLiteral("/org/zirah/Updates"),
                                                    QStringLiteral("org.zirah.Updates1"), QStringLiteral("InstallAddon"));
    m << name;
    setDelayedReply(true);
    const QDBusMessage call = message();
    auto *watch = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 120000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, call, name] {
        watch->deleteLater();
        const QDBusMessage r = watch->reply();
        if (r.type() == QDBusMessage::ErrorMessage) {
            QDBusConnection::systemBus().send(call.createErrorReply(QString::fromLatin1(kErr) + QStringLiteral("Failed"), r.errorMessage()));
            return;
        }
        QJsonArray addons = m_cur.value(QLatin1String("addons")).toArray();
        if (!addons.contains(name)) addons.append(name);
        m_cur.insert(QStringLiteral("addons"), addons);
        save();
        QDBusConnection::systemBus().send(call.createReply());
    });
}

// ---- Sessions coming and going ----

void Service::onSessionNew(const QString &id, const QDBusObjectPath &)
{
    if (state() != QLatin1String("restarted")) return;
    // After a cut: they came in through the sign-in screen (Continue)
    for (const Session &s : sessions()) {
        if (s.id != id || s.uid != uint(m_cur.value(QLatin1String("uid")).toInt()) || s.seat != QLatin1String("seat0")) continue;
        const qint64 until = qint64(m_cur.value(QLatin1String("until")).toDouble());
        setState(until > 0 && until <= now() ? QStringLiteral("timeup") : QStringLiteral("lent"));
        m_cur.insert(QStringLiteral("boot"), thisBoot());
        save();
        publish();
        if (!m_rec.running()) startRecording();
        armTimers();
        if (state() == QLatin1String("timeup")) {
            stopAll(uint(m_cur.value(QLatin1String("uid")).toInt()), true);
            lockSession(id);
        }
        return;
    }
}

void Service::onSessionRemoved(const QString &, const QDBusObjectPath &)
{
    const QString s = state();
    if (m_busy || m_cur.value(QLatin1String("ending")).toBool() || (s != QLatin1String("lent") && s != QLatin1String("timeup"))) return;
    if (m_switching) return;
    const uint uid = uint(m_cur.value(QLatin1String("uid")).toInt());
    QTimer::singleShot(2000, this, [this, uid] {
        if (seatSessionOf(uid) || m_busy || (state() != QLatin1String("lent") && state() != QLatin1String("timeup"))) return;
        // Their desktop stopped by itself: back, at most three times; then the owner's lock
        if (m_restarts < 3 && startUnit(sessionUnit(accountFor(uid)))) {
            ++m_restarts;
            auto tries = std::make_shared<int>(0);
            auto *poll = new QTimer(this);
            poll->setInterval(500);
            connect(poll, &QTimer::timeout, this, [this, poll, tries, uid] {
                if (const auto b = seatSessionOf(uid)) {
                    activateSession(b->id);
                    if (state() == QLatin1String("timeup")) lockSession(b->id);
                    poll->deleteLater();
                } else if (++*tries > 60) {
                    poll->deleteLater();
                }
            });
            poll->start();
            return;
        }
        setState(QStringLiteral("handing"));
        save();
        publish();
        if (const auto o = seatSessionOf(uint(m_cur.value(QLatin1String("ownerUid")).toInt()))) activateSession(o->id);
    });
}

}
