// SPDX-License-Identifier: GPL-3.0-or-later
#include "remote.h"

#include "linerules.h"

#include "secondstep.h"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSysInfo>
#include <QTimer>

#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>

namespace {
const QString kSshChoices = QStringLiteral("/etc/ssh/sshd_config.d/50-zirah-choices.conf");
constexpr quint16 kSshPort = 22;
constexpr quint16 kDesktopPort = 4741;   // Zirah Remote, UDP and TCP (the shell's door, src/shell/remotedesktop.h; src/remote/line/src/tcp.rs)
constexpr int kPairSeconds = 300;
// A paired app unused this long is forgotten by itself (the Zirah Remote boards: 6 months)
constexpr qint64 kUnusedSeconds = 183LL * 24 * 3600;
#ifdef ZIRAH_REMOTE_TESTS
// (tests/tst_remotesecond.cpp only: a folder of its own and a clock it moves)
QString kKeys = QStringLiteral("/var/lib/zirah-security/remote");
qint64 testClock = 0;
#else
const QString kKeys = QStringLiteral("/var/lib/zirah-security/remote");   // <uid>.json: this computer's keys for Zirah Remote
#endif

// An app's own name for itself, as the shell passed it on: shown, so letters,
// digits and a few marks only
QString plain(QString s)
{
    static const QRegularExpression other(QStringLiteral("[^\\p{L}\\p{N} ._'’()-]"));
    s.remove(other);
    return s.left(40).trimmed();
}

// A line of the shell's for the log: its words and ordinary marks, on one line
// (names in it were made plain by the shell; nothing that could be markup or
// a control character, whatever reaches here)
QString logLine(const QString &text)
{
    static const QRegularExpression space(QStringLiteral("\\s+"));
    // (the quotes are the shell's, around an app's own name: its plainName keeps none)
    static const QRegularExpression other(QStringLiteral("[^\\p{L}\\p{M}\\p{N} .,;:!?'’“”()\\-–…/+%·]"));
    QString s = text.left(400);
    s.replace(space, QStringLiteral(" "));
    s.remove(other);
    return s.left(200).trimmed();
}

// An app's own name (or system) in a line of the log, and so in the
// company's: in quotes, so words it chose for itself can't pass for the
// log's own
QString quotedName(QString s)
{
    s.remove(u'“');
    s.remove(u'”');
    s.remove(u'"');
    return u'“' + s.simplified().left(80) + u'”';
}

bool hexOf(const QString &s, int bytes)
{
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]+\\z"));
    return s.size() == bytes * 2 && hex.match(s).hasMatch();
}

#ifdef ZIRAH_REMOTE_TESTS
qint64 now() { return testClock ? testClock : QDateTime::currentSecsSinceEpoch(); }
#else
qint64 now() { return QDateTime::currentSecsSinceEpoch(); }
#endif

QString userName(uint uid)
{
    const passwd *pw = getpwuid(uid);
    return pw ? QString::fromLocal8Bit(pw->pw_name) : QString::number(uid);
}

// Runs a program and returns what it printed (and whether it worked)
QByteArray run(const QString &program, const QStringList &args, bool *ok = nullptr, int ms = 15000)
{
    QProcess p;
    p.start(program, args);
    const bool done = p.waitForFinished(ms);
    if (ok) *ok = done && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    return p.readAllStandardOutput();
}

QString clock(qint64 t) { return QDateTime::fromSecsSinceEpoch(t).toString(QStringLiteral("HH:mm")); }

// The computer's address on the network it's on now (the interface is the
// first part of the network's id, "iface/gateway")
QString addressOn(const QString &networkId)
{
    const QNetworkInterface nif = QNetworkInterface::interfaceFromName(networkId.section(u'/', 0, 0));
    for (const QNetworkAddressEntry &e : nif.addressEntries())
        if (e.ip().protocol() == QAbstractSocket::IPv4Protocol && !e.ip().isLoopback()) return e.ip().toString();
    for (const QNetworkAddressEntry &e : nif.addressEntries())
        if (!e.ip().isLoopback() && !e.ip().isLinkLocal()) return e.ip().toString();
    return {};
}
// (below: a relay's host as an address, or null for a name)
QHostAddress literal(const QString &host);
}   // namespace

RemoteAccess::RemoteAccess(QObject *parent) : QObject(parent)
{
    startWork();
}

qint64 RemoteAccess::timeNow() { return now(); }
QString RemoteAccess::nameOf(uint uid) { return userName(uid); }

#ifdef ZIRAH_REMOTE_TESTS
namespace remotetests {
void setKeys(const QString &dir) { kKeys = dir; }
void setClock(qint64 t) { testClock = t; }
}
#endif

// ---- saved state ---------------------------------------------------------

static QJsonObject partJson(bool on, uint owner, qint64 until, int hours, const QString &where, const QJsonArray &networks, const QJsonObject &choices)
{
    return QJsonObject{{"on", on}, {"owner", qint64(owner)}, {"until", until}, {"hours", hours}, {"where", where},
                       {"networks", networks}, {"choices", choices}};
}

void RemoteAccess::load(const QJsonObject &saved, const QJsonObject &whereFile, const QJsonObject &work)
{
    m_held = saved.value(QLatin1String("held")).toObject();
    for (auto [part, key] : {std::pair{&m_login, "login"}, std::pair{&m_desktop, "desktop"}}) {
        const QJsonObject o = saved.value(QLatin1String(key)).toObject();
        part->on = o.value(QLatin1String("on")).toBool();
        part->owner = uint(o.value(QLatin1String("owner")).toInteger());
        part->until = o.value(QLatin1String("until")).toInteger();
        part->hours = o.value(QLatin1String("hours")).toInt(4);
        part->where = o.value(QLatin1String("where")).toString(QStringLiteral("trusted"));
        part->networks = o.value(QLatin1String("networks")).toArray();
        part->choices = o.value(QLatin1String("choices")).toObject();
        // Before the trusted list, each switch kept its own networks
        for (const QJsonValue &n : std::as_const(part->networks))
            if (!m_trusted.contains(n.toString())) m_trusted.insert(n.toString(), QString());
    }
    const QJsonObject trusted = saved.value(QLatin1String("trusted")).toObject();
    for (auto it = trusted.begin(); it != trusted.end(); ++it) m_trusted.insert(it.key(), it.value());
    m_apps = saved.value(QLatin1String("apps")).toObject();
    pruneKnocks();
    m_comeBack = std::clamp(saved.value(QLatin1String("comeBack")).toInt(kComeBackDefault), kComeBackLeast, kComeBackMost);
    m_endAfter = endAfterOf(saved.value(QLatin1String("endAfter")).toInt(0));
    m_second = saved.value(QLatin1String("second")).toObject();
    // (a setting that doesn't pass today's checks is no relay.) "relay" as
    // 0.9.13 keeps it, host, port and key, since 0.9.13's check takes no
    // other field; where it is from its own file (whereSaved), only while
    // that's for the same host and key (0.9.13 may have set another relay)
    QJsonObject relay = saved.value(QLatin1String("relay")).toObject();
    relay.remove(QStringLiteral("where"));
    relay.remove(QStringLiteral("guessed"));
    Relay r;
    if (!relay.isEmpty() && checkRelay(relay, &r).isEmpty()) {
        const QString w = whereFile.value(QLatin1String("where")).toString();
        if (literal(r.host).isNull() && whereFile.value(QLatin1String("host")).toString() == r.host
            && whereFile.value(QLatin1String("key")).toString() == r.key && (w == QLatin1String("office") || w == QLatin1String("internet"))) {
            r.where = w;
            r.guessed = whereFile.value(QLatin1String("guessed")).toBool();
            r.mixed = r.guessed && w == QLatin1String("internet") && whereFile.value(QLatin1String("mixed")).toBool();
        }
        m_relay = r;
    }
    relayGone();
    loadWork(work);
}

// (only names 0.9.13 knows, each as it takes it: see load; a new part
// goes in savedWork's file, remotework.cpp)
QJsonObject RemoteAccess::saved() const
{
    return QJsonObject{
        {"login", partJson(m_login.on, m_login.owner, m_login.until, m_login.hours, m_login.where, m_login.networks, m_login.choices)},
        {"desktop", partJson(m_desktop.on, m_desktop.owner, m_desktop.until, m_desktop.hours, m_desktop.where, m_desktop.networks, m_desktop.choices)},
        {"trusted", m_trusted}, {"held", m_held}, {"apps", m_apps}, {"comeBack", m_comeBack}, {"endAfter", m_endAfter}, {"second", m_second},
        {"relay", hasRelay() ? QJsonObject{{"host", m_relay.host}, {"port", m_relay.port}, {"key", m_relay.key}} : QJsonObject()}};
}

QJsonObject RemoteAccess::whereSaved() const
{
    if (!hasRelay() || m_relay.where.isEmpty()) return {};
    QJsonObject o{{"host", m_relay.host}, {"key", m_relay.key}, {"where", m_relay.where}};
    if (m_relay.guessed) o.insert(QStringLiteral("guessed"), true);
    if (m_relay.mixed) o.insert(QStringLiteral("mixed"), true);
    return o;
}

void RemoteAccess::setEndAfter(int seconds)
{
    const int s = endAfterOf(seconds);
    if (s == m_endAfter) return;
    m_endAfter = s;
    emit logged(QStringLiteral("remote"), s ? QStringLiteral("Zirah Remote sessions now end %1 after signing in").arg(s == 3600 ? QStringLiteral("an hour") : s % 3600 == 0 ? QStringLiteral("%1 hours").arg(s / 3600) : QStringLiteral("%1 minutes").arg(s / 60))
                                            : QStringLiteral("Zirah Remote sessions no longer end after a set time"));
    emit changed();
}

void RemoteAccess::setComeBack(int seconds)
{
    const int s = std::clamp(seconds, kComeBackLeast, kComeBackMost);
    if (s == m_comeBack) return;
    m_comeBack = s;
    const QString kept = s % 3600 == 0 ? (s == 3600 ? QStringLiteral("an hour") : QStringLiteral("%1 hours").arg(s / 3600))
                                       : QStringLiteral("%1 minutes").arg(s / 60);
    emit logged(QStringLiteral("remote"), QStringLiteral("A Zirah Remote session whose line dropped is now kept for %1 for its app to come back").arg(kept));
    emit changed();
}

// ---- Zirah Remote's second step ------------------------------------------------

namespace {
QString secondFile(uint uid) { return kKeys + u'/' + QString::number(uid) + QStringLiteral(".second"); }
void wipeBytes(QByteArray &b) { if (!b.isEmpty()) OPENSSL_cleanse(b.data(), size_t(b.size())); }
void wipeText(QString &s) { if (!s.isEmpty()) s.fill(u'\0'); }
// When a pairing was paired, as its knock secret's file says it (readKnock)
qint64 sinceOf(const QJsonObject &app) { return qMax<qint64>(app.value(QLatin1String("since")).toInteger(), 0); }
QString requireOf(const QJsonObject &o)
{
    // (nothing said, or something unknown: every app, never less than asked)
    const QString r = o.value(QLatin1String("require")).toString();
    return r == QLatin1String("off") || r == QLatin1String("old") ? r : QStringLiteral("all");
}
}

RemoteAccess::Second::~Second() { wipeBytes(key); }

int RemoteAccess::readSecond(uint uid, Second *out) const
{
    QFile f(secondFile(uid));
    if (!f.exists()) return 0;
    if (!f.open(QIODevice::ReadOnly)) return -1;
    QByteArray raw = f.readAll();
    QJsonParseError e;
    QJsonObject o = QJsonDocument::fromJson(raw, &e).object();
    wipeBytes(raw);
    QString text = o.value(QLatin1String("key")).toString();
    out->made = o.value(QLatin1String("made")).toInteger();
    o = QJsonObject();
    QByteArray hex = text.toLatin1();
    wipeText(text);
    out->key = QByteArray::fromHex(hex);
    wipeBytes(hex);
    if (e.error != QJsonParseError::NoError || out->key.size() != secondstep::kKeyBytes) {
        wipeBytes(out->key);
        out->key.clear();
        return -1;
    }
    const QJsonObject s = m_second.value(QString::number(uid)).toObject();
    out->last = std::max(s.value(QLatin1String("last")).toInteger(-1), m_usedStep.value(uid, -1));
    out->require = requireOf(s);
    return 1;
}

bool RemoteAccess::writeSecondKey(uint uid, const QByteArray &key, qint64 made)
{
    // Written once, when it's set up (what changes later is in saved()), so
    // the disk holds no older copies of it
    QDir().mkpath(kKeys);
    ::chmod(kKeys.toLocal8Bit().constData(), 0700);
    QSaveFile f(secondFile(uid));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    QByteArray hex = key.toHex();
    QByteArray json = QByteArrayLiteral("{\"key\":\"") + hex + QByteArrayLiteral("\",\"made\":") + QByteArray::number(made) + '}';
    wipeBytes(hex);
    const bool ok = f.write(json) == json.size() && f.commit();
    wipeBytes(json);
    return ok;
}

bool RemoteAccess::asksMore(const QString &from, const QString &to)
{
    const auto rank = [](const QString &r) { return r == QLatin1String("all") ? 2 : r == QLatin1String("old") ? 1 : 0; };
    return rank(to) > rank(from);
}

QJsonObject RemoteAccess::secondStep(uint uid) const
{
    // (whether it's there and asked of whom: the secret itself isn't read)
    QFile f(secondFile(uid));
    if (!f.exists()) return QJsonObject{{"set", false}, {"require", "off"}};
    const QJsonObject s = m_second.value(QString::number(uid)).toObject();
    const QFileInfo i(f);
    return QJsonObject{{"set", true}, {"require", requireOf(s)}, {"made", i.lastModified().toSecsSinceEpoch()}};
}

bool RemoteAccess::secondStepAsked(uint uid, const QString &keyId) const
{
    Second s;
    const int read = readSecond(uid, &s);
    if (read == 0) return false;
    if (read < 0 || s.require == QLatin1String("all")) return true;
    if (s.require == QLatin1String("off")) return false;
    // "old": apps paired more than 30 days ago (an app that isn't listed: asked)
    for (const QJsonValue &v : appsOf(uid)) {
        const QJsonObject a = v.toObject();
        const QByteArray id = QCryptographicHash::hash(QByteArray::fromHex(a.value(QLatin1String("ed25519")).toString().toLatin1()),
                                                       QCryptographicHash::Sha256).left(8).toHex();
        if (QString::fromLatin1(id) != keyId.toLower()) continue;
        const qint64 since = a.value(QLatin1String("since")).toInteger();
        return since <= 0 || now() - since > kOldAfter;
    }
    return true;
}

void RemoteAccess::prunePending()
{
    const qint64 t = now();
    for (auto it = m_pendingSecond.begin(); it != m_pendingSecond.end();) {
        if (it->until < t) {
            wipeBytes(it->key);
            it = m_pendingSecond.erase(it);
        } else {
            ++it;
        }
    }
}

QString RemoteAccess::beginSecondStep(uint uid, const QString &caller, QString *link, QString *typed)
{
    prunePending();
    Pending p{secondstep::makeKey(), caller, now() + 600, 0};
    if (p.key.isEmpty()) return QStringLiteral("This computer couldn’t make a secret just now. Try again.");
    const QString computer = QSysInfo::machineHostName();
    *link = secondstep::link(p.key, userName(uid), computer.isEmpty() ? QStringLiteral("zirah") : computer);
    *typed = secondstep::typed(p.key);
    // (another one begun before: gone, and its program's numbers are refused)
    if (auto old = m_pendingSecond.find(uid); old != m_pendingSecond.end()) wipeBytes(old->key);
    m_pendingSecond.insert(uid, p);
    return {};
}

QString RemoteAccess::confirmSecondStep(uint uid, const QString &caller, const QString &code)
{
    prunePending();
    auto p = m_pendingSecond.find(uid);
    if (p == m_pendingSecond.end()) return QStringLiteral("That took longer than 10 minutes. Set it up again.");
    // Only the program that began it, which showed its secret
    if (p->caller != caller) return QStringLiteral("Something else began setting it up meanwhile. Set it up again.");
    const qint64 step = secondstep::check(p->key, code, now(), -1);
    if (step < 0) {
        // (10 wrong ones and this secret is dropped: set it up again)
        if (++p->wrong >= 10) {
            wipeBytes(p->key);
            m_pendingSecond.erase(p);
            return QStringLiteral("Those numbers were wrong 10 times. Set it up again.");
        }
        return QStringLiteral("wrong");
    }
    const qint64 made = now();
    const bool ok = writeSecondKey(uid, p->key, made);
    wipeBytes(p->key);
    m_pendingSecond.erase(p);
    if (!ok) return QStringLiteral("The second step couldn’t be saved.");
    m_usedStep.insert(uid, step);
    for (auto it = m_wrongCodes.begin(); it != m_wrongCodes.end();)
        it = it.key() == QString::number(uid) || it.key().startsWith(QString::number(uid) + u'/') ? m_wrongCodes.erase(it) : std::next(it);
    m_second.insert(QString::number(uid), QJsonObject{{"require", "all"}, {"last", step}});
    emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote: a second step was set up for %1; every paired app now needs six numbers from an authenticator app").arg(userName(uid)));
    emit changed();
    return {};
}

QString RemoteAccess::setSecondStepRequire(uint uid, const QString &require)
{
    if (require != QLatin1String("off") && require != QLatin1String("all") && require != QLatin1String("old")) return QStringLiteral("That isn’t a choice.");
    if (!QFile::exists(secondFile(uid))) return require == QLatin1String("off") ? QString() : QStringLiteral("Set up the second step first.");
    QJsonObject s = m_second.value(QString::number(uid)).toObject();
    if (requireOf(s) == require && s.contains(QLatin1String("require"))) return {};
    s.insert(QStringLiteral("require"), require);
    m_second.insert(QString::number(uid), s);
    const QString which = require == QLatin1String("all") ? QStringLiteral("every paired app")
                        : require == QLatin1String("old") ? QStringLiteral("apps paired more than a month ago")
                                                          : QString();
    emit logged(QStringLiteral("remote"), which.isEmpty() ? QStringLiteral("Zirah Remote: the second step is off for %1").arg(userName(uid))
                                                          : QStringLiteral("Zirah Remote: the second step is needed of %1 for %2").arg(which, userName(uid)));
    emit changed();
    return {};
}

bool RemoteAccess::removeSecondStep(uint uid)
{
    if (QFile::exists(secondFile(uid))) {
        // (its bytes overwritten first, then gone: it was written once, so
        // this is the only copy the file system knows of)
        {
            QFile f(secondFile(uid));
            if (f.open(QIODevice::ReadWrite)) {
                const qint64 n = f.size();
                f.write(QByteArray(int(n), '\0'));
                f.flush();
                ::fsync(f.handle());
            }
        }
        if (!QFile::remove(secondFile(uid))) return false;
    }
    m_second.remove(QString::number(uid));
    m_usedStep.remove(uid);
    for (auto it = m_wrongCodes.begin(); it != m_wrongCodes.end();)
        it = it.key() == QString::number(uid) || it.key().startsWith(QString::number(uid) + u'/') ? m_wrongCodes.erase(it) : std::next(it);
    emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote: the second step was removed for %1").arg(userName(uid)));
    emit changed();
    return true;
}

bool RemoteAccess::locked(CodeLock &lock, qint64 t) const
{
    lock.wrong.erase(std::remove_if(lock.wrong.begin(), lock.wrong.end(), [t](qint64 w) { return t - w >= 600; }), lock.wrong.end());
    return t < lock.until;
}

bool RemoteAccess::countWrong(CodeLock &lock, qint64 t, int enough)
{
    lock.wrong.append(t);
    if (lock.wrong.size() < enough) return false;
    // Locked, for longer each time: 10 minutes, 20, 40… a day at most
    const qint64 minutes = std::min<qint64>(10LL << std::min(lock.level, 8), 24 * 60);
    lock.until = t + minutes * 60;
    ++lock.level;
    lock.wrong.clear();
    return true;
}

QString RemoteAccess::checkCode(uint uid, const QString &keyId, const QString &code)
{
    const qint64 t = now();
    const QString all = QString::number(uid);
    const QString one = all + u'/' + keyId.toLower();
    CodeLock &account = m_wrongCodes[all];
    CodeLock &app = m_wrongCodes[one];
    if (locked(account, t) || locked(app, t)) return QStringLiteral("too-many");
    Second s;
    if (readSecond(uid, &s) != 1) return QStringLiteral("none");
    const qint64 step = secondstep::check(s.key, code, t, s.last);
    if (step < 0) {
        const auto said = [this, uid](const QString &who, const CodeLock &l) {
            emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote: %1 typed the six numbers of %2’s second step wrong 10 times or more; none are taken from it until %3")
                                                       .arg(who, userName(uid), QDateTime::fromSecsSinceEpoch(l.until).toString(QStringLiteral("d MMM HH:mm"))));
        };
        if (countWrong(app, t, 10)) said(QStringLiteral("an app"), app);
        if (countWrong(account, t, 20)) said(QStringLiteral("apps together"), account);
        return QStringLiteral("wrong");
    }
    // (right ones end this app's lock and the account's count, not another app's)
    m_wrongCodes.remove(one);
    account.wrong.clear();
    m_usedStep.insert(uid, step);
    QJsonObject saved = m_second.value(QString::number(uid)).toObject();
    saved.insert(QStringLiteral("last"), step);
    m_second.insert(QString::number(uid), saved);
    emit saveOnly();
    return {};
}

void RemoteAccess::applyAtStart(bool strict)
{
    const bool expired = m_login.until > 0 && now() >= m_login.until;
    if (m_login.on && !strict && !expired) {
        run(QStringLiteral("ssh-keygen"), {QStringLiteral("-A")});
        writeSshChoices();
        run(QStringLiteral("systemctl"), {QStringLiteral("start"), QStringLiteral("ssh.service")});
        refreshSessions();
    } else {
        if (m_login.on) emit logged(QStringLiteral("remote"), strict ? QStringLiteral("Remote login turned off: Strict keeps it off")
                                                                     : QStringLiteral("Remote login turned off by itself"));
        m_login.on = false;
        run(QStringLiteral("systemctl"), {QStringLiteral("stop"), QStringLiteral("ssh.service"), QStringLiteral("ssh.socket")});
    }
    if (m_desktop.on && (strict || (m_desktop.until > 0 && now() >= m_desktop.until))) {
        m_desktop.on = false;
        emit logged(QStringLiteral("remote"), QStringLiteral("Remote desktop turned off by itself"));
    }
}

// ---- what Control Panel and the shell read --------------------------------

bool RemoteAccess::reachable(const Part &p, const QString &networkId) const
{
    if (!p.on || networkId == QLatin1String("none")) return false;
    return p.where == QLatin1String("any") || m_trusted.contains(networkId);
}

QJsonObject RemoteAccess::status(const QString &networkId, const QString &networkName) const
{
    const QString ip = addressOn(networkId);
    QJsonArray sessions;
    for (const Session &s : m_sessions)
        sessions.append(QJsonObject{{"id", s.id}, {"user", s.user}, {"from", s.from}, {"since", s.since}});
    const QJsonObject lc = m_login.choices, dc = m_desktop.choices;
    return QJsonObject{
        {"network", networkName}, {"address", ip}, {"trusted", m_trusted.contains(networkId)},
        {"login", QJsonObject{
            {"on", m_login.on}, {"until", m_login.until}, {"hours", m_login.hours}, {"where", m_login.where},
            {"here", reachable(m_login, networkId)}, {"owner", userName(m_login.owner)}, {"ownerUid", qint64(m_login.owner)},
            {"who", lc.value(QLatin1String("who")).toString(QStringLiteral("me"))}, {"keys", lc.value(QLatin1String("keys")).toBool(true)},
            {"fingerprint", m_login.on ? fingerprint() : QString()}, {"port", kSshPort}, {"sessions", sessions}}},
        {"desktop", QJsonObject{
            {"on", m_desktop.on}, {"until", m_desktop.until}, {"hours", m_desktop.hours}, {"where", m_desktop.where},
            {"here", reachable(m_desktop, networkId)}, {"owner", userName(m_desktop.owner)}, {"ownerUid", qint64(m_desktop.owner)},
            {"can", dc.value(QLatin1String("can")).toString(QStringLiteral("use"))},
            {"port", kDesktopPort}, {"proto", "udp"}, {"apps", publicApps(m_desktop.owner, appsOf(m_desktop.owner))}, {"comeBack", comeBack()}, {"endAfter", endAfter()},
            // (what may go across in sessions, and who set it: remotework.cpp)
            {"rules", rulesStatus()},
            {"pairing", QJsonObject{{"open", m_pairUntil > now()}, {"until", m_pairUntil}, {"may", m_pairMay}}},
            {"print", m_door.value(QLatin1String("print"))}, {"sessions", m_door.value(QLatin1String("sessions")).toArray()},
            {"away", m_door.value(QLatin1String("away")).toArray()},
            {"trouble", m_desktop.on ? m_door.value(QLatin1String("trouble")).toString() : QString()},
            {"stopped", m_desktop.on && m_door.value(QLatin1String("stopped")).toBool()},
            // (the relay: as set, what its lookups found, and its link as the line says)
            {"relay", QJsonObject{
                {"host", m_relay.host}, {"port", m_relay.port}, {"key", m_relay.key},
                {"where", m_relay.where}, {"guessed", m_relay.guessed}, {"mixed", m_relay.mixed}, {"keptOut", m_relayKeptOut},
                {"addresses", QJsonArray::fromStringList(relayAddresses())}, {"found", m_relayFound == QLatin1String("yes") && relayIps().isEmpty() ? QStringLiteral("no") : m_relayFound},
                {"used", relayUsed(networkId)},
                {"state", m_relayLine.state}, {"why", m_relayLine.why}, {"via", m_relayLine.via},
                {"address", m_relayLine.address}, {"since", m_relayLine.since}}}}}};
}

QList<quint16> RemoteAccess::ports(const QString &networkId) const
{
    QList<quint16> out;
    if (reachable(m_login, networkId)) out << kSshPort;
    return out;
}

bool RemoteAccess::webDoor(const QString &networkId) const
{
    return reachable(m_desktop, networkId);
}

QList<quint16> RemoteAccess::portsUdp(const QString &networkId) const
{
    QList<quint16> out;
    if (reachable(m_desktop, networkId)) out << kDesktopPort;
    return out;
}

QList<quint16> RemoteAccess::portsTrusted() const
{
    QList<quint16> out;
    if (m_login.on) out << kSshPort;
    return out;
}

QList<quint16> RemoteAccess::portsTrustedUdp() const
{
    QList<quint16> out;
    if (m_desktop.on) out << kDesktopPort;
    return out;
}

QString RemoteAccess::fingerprint() const
{
    if (m_fingerprint.isEmpty()) {
        // "256 SHA256:abc… root@host (ED25519)"
        const QString line = QString::fromUtf8(run(QStringLiteral("ssh-keygen"), {QStringLiteral("-l"), QStringLiteral("-f"), QStringLiteral("/etc/ssh/ssh_host_ed25519_key.pub")})).trimmed();
        m_fingerprint = line.section(u' ', 1, 1);
    }
    return m_fingerprint;
}

// ---- turning on and off --------------------------------------------------

RemoteAccess::Part RemoteAccess::partFrom(const QJsonObject &choices, uint uid, const QString &networkId)
{
    Part p;
    p.on = true;
    p.owner = uid;
    p.hours = choices.value(QLatin1String("hours")).toInt(4);
    if (p.hours < 0 || p.hours > 24) p.hours = 4;
    p.until = p.hours > 0 ? now() + qint64(p.hours) * 3600 : 0;
    p.where = choices.value(QLatin1String("where")).toString() == QLatin1String("any") ? QStringLiteral("any") : QStringLiteral("trusted");
    if (p.where == QLatin1String("trusted") && networkId != QLatin1String("none")) p.networks = QJsonArray{networkId};
    p.choices = choices;
    return p;
}

QString RemoteAccess::describe(const Part &p, const QString &networkName)
{
    QString s = p.until > 0 ? QStringLiteral(", until %1").arg(clock(p.until)) : QStringLiteral(", with no end time");
    // (no name: the company's copy, which names no network)
    s += p.where == QLatin1String("any") ? QStringLiteral(", on any network")
       : networkName.isEmpty()           ? QStringLiteral(", only on the network it was turned on for")
                                         : QStringLiteral(", only on %1").arg(networkName);
    return s;
}

void RemoteAccess::writeSshChoices()
{
    const QJsonObject c = m_login.choices;
    const bool keysOnly = c.value(QLatin1String("keys")).toBool(true);
    const bool admins = c.value(QLatin1String("who")).toString() == QLatin1String("admins");
    QByteArray conf = "# Written by Zirah's security service: the choices made in Control Panel >\n"
                      "# Sharing when remote login was turned on. 40-zirah-base.conf has the rest.\n";
    conf += keysOnly ? "PasswordAuthentication no\n" : "PasswordAuthentication yes\n";
    conf += "PubkeyAuthentication yes\n";
    conf += admins ? QByteArray("AllowGroups sudo\n") : "AllowUsers " + userName(m_login.owner).toLocal8Bit() + '\n';
    QSaveFile f(kSshChoices);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(conf);
        if (f.commit()) QFile::setPermissions(kSshChoices, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    }
}

QString RemoteAccess::setLogin(bool on, const QJsonObject &choices, uint uid, const QString &networkId, const QString &networkName, bool strict)
{
    if (!on) {
        if (m_login.on) stopLogin(QStringLiteral("by %1").arg(userName(uid)));
        return {};
    }
    if (strict) return QStringLiteral("Strict keeps remote access off. Choose Standard in Security Center first.");
    const bool was = m_login.on;
    m_login = partFrom(choices, uid, networkId);
    if (m_login.where == QLatin1String("trusted")) setTrusted(networkId, networkName, true);
    // This computer's own host keys, made the first time (the image has none)
    run(QStringLiteral("ssh-keygen"), {QStringLiteral("-A")});
    m_fingerprint.clear();
    writeSshChoices();
    bool ok = false;
    run(QStringLiteral("systemctl"), {was ? QStringLiteral("reload-or-restart") : QStringLiteral("restart"), QStringLiteral("ssh.service")}, &ok, 30000);
    if (!ok) {
        m_login.on = false;
        run(QStringLiteral("systemctl"), {QStringLiteral("stop"), QStringLiteral("ssh.service")});
        emit changed();
        return QStringLiteral("Remote login couldn't start. Console has the details.");
    }
    emit logged(QStringLiteral("remote"), QStringLiteral("Remote login turned on by %1").arg(userName(uid)) + describe(m_login, networkName));
    refreshSessions();
    emit changed();
    return {};
}

QString RemoteAccess::setDesktop(bool on, const QJsonObject &choices, uint uid, const QString &networkId, const QString &networkName, bool strict)
{
    if (!on) {
        if (m_desktop.on) {
            m_desktop.on = false;
            m_pairUntil = 0;
            m_door = {};
            m_relayLine = {};
            emit logged(QStringLiteral("remote"), QStringLiteral("Remote desktop turned off by %1").arg(userName(uid)));
            emit changed();
        }
        return {};
    }
    if (strict) return QStringLiteral("Strict keeps remote access off. Choose Standard in Security Center first.");
    m_desktop = partFrom(choices, uid, networkId);
    if (m_desktop.where == QLatin1String("trusted")) setTrusted(networkId, networkName, true);
    // (Zirah Remote: only paired apps, each with the password; no question on the screen)
    const QString by = QStringLiteral("Remote desktop turned on by %1").arg(userName(uid));
    const QString can = m_desktop.choices.value(QLatin1String("can")).toString() == QLatin1String("see") ? QStringLiteral(", for paired apps to see the screen")
                                                                                                        : QStringLiteral(", for paired apps to see and use the screen");
    // (here with the network's name; the company's copy without it: less of
    // this computer's goes out, and "what's sent" on the page doesn't name it)
    m_doorWork = true;
    emit logged(QStringLiteral("remote"), by + describe(m_desktop, networkName) + can);
    m_doorWork = false;
    emit workLine(QStringLiteral("desktop"), by + describe(m_desktop, QString()) + can, false, false);
    emit changed();
    return {};
}

void RemoteAccess::stopLogin(const QString &why)
{
    m_login.on = false;
    run(QStringLiteral("systemctl"), {QStringLiteral("stop"), QStringLiteral("ssh.service"), QStringLiteral("ssh.socket")});
    // Stopping the service leaves logins that already started: end them too
    for (const Session &s : std::as_const(m_sessions)) run(QStringLiteral("loginctl"), {QStringLiteral("terminate-session"), s.id});
    m_sessions.clear();
    m_since.clear();
    emit logged(QStringLiteral("remote"), QStringLiteral("Remote login turned off ") + why);
    emit changed();
}

void RemoteAccess::keepOn(const QString &which)
{
    Part &p = which == QLatin1String("desktop") ? m_desktop : m_login;
    if (!p.on || p.until == 0) return;
    p.until = qMax(p.until, now()) + qint64(p.hours) * 3600;
    emit logged(QStringLiteral("remote"), (which == QLatin1String("desktop") ? QStringLiteral("Remote desktop") : QStringLiteral("Remote login"))
                                              + QStringLiteral(" kept on until %1").arg(clock(p.until)));
    emit changed();
}

void RemoteAccess::allOff(const QString &why)
{
    if (m_login.on) stopLogin(why);
    if (m_desktop.on) {
        m_desktop.on = false;
        m_pairUntil = 0;
        m_door = {};
        m_relayLine = {};
        emit logged(QStringLiteral("remote"), QStringLiteral("Remote desktop turned off ") + why);
        emit changed();
    }
}

void RemoteAccess::hold(bool on, bool strict)
{
    if (on == held()) return;
    if (on) {
        m_held = QJsonObject{{"login", m_login.on}, {"desktop", m_desktop.on}};
        allOff(QStringLiteral("while you travel"));
        return;
    }
    const QJsonObject was = m_held;
    m_held = {};
    const auto still = [](const Part &p) { return p.until == 0 || now() < p.until; };
    if (strict) return;
    if (was.value(QLatin1String("login")).toBool() && still(m_login)) {
        m_login.on = true;
        applyAtStart(false);
        emit logged(QStringLiteral("remote"), QStringLiteral("Remote login is on again, as before the trip"));
    }
    if (was.value(QLatin1String("desktop")).toBool() && still(m_desktop)) {
        m_desktop.on = true;
        emit logged(QStringLiteral("remote"), QStringLiteral("Remote desktop is on again, as before the trip"));
    }
    emit changed();
}

bool RemoteAccess::disconnect(const QString &session)
{
    for (const Session &s : std::as_const(m_sessions)) {
        if (s.id != session) continue;
        run(QStringLiteral("loginctl"), {QStringLiteral("terminate-session"), s.id});
        emit logged(QStringLiteral("remote"), QStringLiteral("%1's remote login from %2 was ended").arg(s.user, s.from));
        refreshSessions();
        emit changed();
        return true;
    }
    return false;
}

void RemoteAccess::setTrusted(const QString &networkId, const QString &name, bool on)
{
    if (networkId.isEmpty() || networkId == QLatin1String("none") || m_trusted.contains(networkId) == on) return;
    if (on) m_trusted.insert(networkId, name);
    else m_trusted.remove(networkId);
    emit logged(QStringLiteral("network"), on ? QStringLiteral("Trusted %1").arg(name) : QStringLiteral("No longer trusting %1").arg(name));
    emit changed();
}

// ---- every 2 seconds -----------------------------------------------------

void RemoteAccess::refreshSessions()
{
    QList<Session> found;
    if (m_login.on) {
        QStringList ids;
        const QJsonArray list = QJsonDocument::fromJson(run(QStringLiteral("loginctl"), {QStringLiteral("list-sessions"), QStringLiteral("--json=short")})).array();
        for (const QJsonValue &v : list) ids << v.toObject().value(QLatin1String("session")).toString();
        if (!ids.isEmpty()) {
            // Blocks of key=value, one per session, in the order asked
            const QString out = QString::fromUtf8(run(QStringLiteral("loginctl"), QStringList{QStringLiteral("show-session")} + ids
                                                      + QStringList{QStringLiteral("-p"), QStringLiteral("Id"), QStringLiteral("-p"), QStringLiteral("Name"),
                                                                    QStringLiteral("-p"), QStringLiteral("Service"), QStringLiteral("-p"), QStringLiteral("RemoteHost"),
                                                                    QStringLiteral("-p"), QStringLiteral("State")}));
            for (const QString &block : out.split(QStringLiteral("\n\n"), Qt::SkipEmptyParts)) {
                QHash<QString, QString> kv;
                for (const QString &line : block.split(u'\n', Qt::SkipEmptyParts)) kv.insert(line.section(u'=', 0, 0), line.section(u'=', 1));
                if (kv.value(QStringLiteral("Service")) != QLatin1String("sshd") || kv.value(QStringLiteral("State")) == QLatin1String("closing")) continue;
                Session s;
                s.id = kv.value(QStringLiteral("Id"));
                s.user = kv.value(QStringLiteral("Name"));
                s.from = kv.value(QStringLiteral("RemoteHost"));
                if (s.from.isEmpty()) s.from = QStringLiteral("another computer");
                if (!m_since.contains(s.id)) {
                    m_since.insert(s.id, now());
                    emit logged(QStringLiteral("remote"), QStringLiteral("%1 logged in remotely from %2").arg(s.user, s.from));
                }
                s.since = m_since.value(s.id);
                found << s;
            }
        }
    }
    QSet<QString> present;
    for (const Session &s : std::as_const(found)) present.insert(s.id);
    for (auto it = m_since.begin(); it != m_since.end();) it = present.contains(it.key()) ? std::next(it) : m_since.erase(it);
    const bool differ = found.size() != m_sessions.size()
                        || !std::equal(found.cbegin(), found.cend(), m_sessions.cbegin(), [](const Session &a, const Session &b) { return a.id == b.id; });
    m_sessions = found;
    if (differ) emit changed();
}

void RemoteAccess::tick()
{
    const qint64 t = now();
    prunePending();   // (a setup nobody finished: its secret goes)
    if (m_login.on && m_login.until > 0 && t >= m_login.until) stopLogin(QStringLiteral("by itself"));
    if (m_desktop.on && m_desktop.until > 0 && t >= m_desktop.until) {
        m_desktop.on = false;
        m_pairUntil = 0;
        m_door = {};
        m_relayLine = {};
        emit logged(QStringLiteral("remote"), QStringLiteral("Remote desktop turned off by itself"));
        emit changed();
    }
    if (m_pairUntil > 0 && t >= m_pairUntil) closePairing(QStringLiteral("time"));
    forgetUnused(t);
    readCompany();
    if (m_login.on || !m_sessions.isEmpty()) refreshSessions();
}

void RemoteAccess::forgetUnused(qint64 t)
{
    // Paired apps nobody used for 6 months (since pairing, or since they last
    // connected) are forgotten by themselves; one connected now never is
    bool any = false;
    for (auto it = m_apps.begin(); it != m_apps.end(); ++it) {
        QJsonArray apps = it.value().toArray();
        for (qsizetype i = apps.size() - 1; i >= 0; --i) {
            const QJsonObject a = apps.at(i).toObject();
            const qint64 last = std::max(a.value(QLatin1String("since")).toInteger(), a.value(QLatin1String("used")).toInteger());
            if (t - last < kUnusedSeconds) continue;
            bool connected = false;
            for (const QJsonValue &s : m_door.value(QLatin1String("sessions")).toArray())
                connected = connected || s.toObject().value(QLatin1String("key")).toString() == a.value(QLatin1String("ed25519")).toString();
            if (connected) continue;
            apps.removeAt(i);
            any = true;
            wipeKnock(it.key().toUInt(), a.value(QLatin1String("ed25519")).toString());
            emit logged(QStringLiteral("remote"), QStringLiteral("Forgot %1: unused for 6 months, it can't connect with Zirah Remote any more")
                                                      .arg(quotedName(a.value(QLatin1String("name")).toString())));
        }
        *it = apps;
    }
    if (any) emit changed();
}

// ---- Zirah Remote ------------------------------------------------------------------

QJsonArray RemoteAccess::publicApps(uint uid, const QJsonArray &apps)
{
    // For Control Panel: who, not their ML-DSA keys (long, and only the door
    // needs them), nor their knock secrets: only how they knock. One whose
    // app holds its own gets no answer without its secret: "lost" when its
    // file isn't there at all (only pairing it again helps), "unreadable" when
    // it's there but can't be read now (it's kept, and may read again)
    QJsonArray out;
    for (const QJsonValue &v : apps) {
        const QJsonObject a = v.toObject();
        QString knock = knockOf(a);
        if (knock == QLatin1String("own")) {
            const QString ed = a.value(QLatin1String("ed25519")).toString();
            QByteArray hex = readKnock(uid, ed);
            if (hex.isEmpty()) knock = knockMissing(uid, ed) ? QStringLiteral("lost") : QStringLiteral("unreadable");
            wipeBytes(hex);
        }
        out.append(QJsonObject{{"key", a.value(QLatin1String("ed25519"))}, {"name", a.value(QLatin1String("name"))},
                               {"system", a.value(QLatin1String("system"))}, {"may", a.value(QLatin1String("may"))},
                               {"since", a.value(QLatin1String("since"))}, {"used", a.value(QLatin1String("used"))},
                               {"knock", knock}});
    }
    return out;
}

QString RemoteAccess::openPairing(uint uid, const QString &may)
{
    if (!m_desktop.on || uid != m_desktop.owner) return QStringLiteral("Turn on remote desktop first.");
    m_pairUntil = now() + kPairSeconds;
    m_pairMay = may == QLatin1String("see") ? QStringLiteral("see") : QStringLiteral("use");
    emit logged(QStringLiteral("remote"), QStringLiteral("Pairing an app with Zirah Remote opened by %1 for 5 minutes (%2)")
                                              .arg(userName(uid), m_pairMay == QLatin1String("see") ? QStringLiteral("it may only see the screen")
                                                                                                    : QStringLiteral("it may see and use the screen")));
    emit changed();
    return {};
}

void RemoteAccess::closePairing(const QString &why)
{
    if (m_pairUntil == 0) return;
    m_pairUntil = 0;
    if (why == QLatin1String("time")) emit logged(QStringLiteral("remote"), QStringLiteral("Pairing closed: no app paired in 5 minutes"));
    else if (why == QLatin1String("tries")) emit logged(QStringLiteral("remote"), QStringLiteral("Pairing closed: the six numbers were typed wrong 3 times"));
    emit changed();
}

QString RemoteAccess::paired(uint uid, const QJsonObject &app)
{
    if (m_pairUntil <= now() || !m_desktop.on || uid != m_desktop.owner) return QStringLiteral("Pairing isn't open.");
    const QString ed = app.value(QLatin1String("ed25519")).toString(), mldsa = app.value(QLatin1String("mldsa")).toString();
    // (Ed25519: 32 bytes; ML-DSA-65's public key: 1952)
    if (!hexOf(ed, 32) || !hexOf(mldsa, 1952)) return QStringLiteral("That isn't an app's key.");
    // (while the company's rules list it to be forgotten, it can't pair again)
    if (forgotten(ed)) return QStringLiteral("Your company's rules don't let this app connect.");
    const QString name = plain(app.value(QLatin1String("name")).toString()), system = plain(app.value(QLatin1String("system")).toString());
    QJsonArray apps = appsOf(uid);
    for (qsizetype i = apps.size() - 1; i >= 0; --i)
        if (apps.at(i).toObject().value(QLatin1String("ed25519")).toString() == ed) apps.removeAt(i);
    const qint64 since = now();
    apps.append(QJsonObject{{"ed25519", ed}, {"mldsa", mldsa}, {"name", name.isEmpty() ? QStringLiteral("An app") : name}, {"system", system},
                            {"may", m_pairMay}, {"since", since}});
    m_apps.insert(QString::number(uid), apps);
    m_pairUntil = 0;
    // Its knock secret, new (paired again: the one before is gone); none made
    // now (no randomness, a full disk): the door's next look makes one
    wipeKnock(uid, ed);
    makeKnock(uid, ed, since);
    emit logged(QStringLiteral("remote"), QStringLiteral("Paired %1%2 with Zirah Remote; %3")
                                              .arg(name.isEmpty() ? QStringLiteral("an app") : quotedName(name),
                                                   system.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(quotedName(system)),
                                                   m_pairMay == QLatin1String("see") ? QStringLiteral("it may only see the screen")
                                                                                     : QStringLiteral("it may see and use the screen")));
    emit changed();
    return {};
}

bool RemoteAccess::forgetApp(const QString &key)
{
    for (auto it = m_apps.begin(); it != m_apps.end(); ++it) {
        QJsonArray apps = it.value().toArray();
        for (qsizetype i = 0; i < apps.size(); ++i) {
            const QJsonObject a = apps.at(i).toObject();
            if (a.value(QLatin1String("ed25519")).toString() != key) continue;
            apps.removeAt(i);
            *it = apps;
            wipeKnock(it.key().toUInt(), key);
            emit logged(QStringLiteral("remote"), QStringLiteral("Forgot %1: it can't connect with Zirah Remote any more").arg(quotedName(a.value(QLatin1String("name")).toString())));
            emit changed();
            return true;
        }
    }
    return false;
}

bool RemoteAccess::setAppMay(const QString &key, const QString &may)
{
    const QString m = may == QLatin1String("see") ? QStringLiteral("see") : QStringLiteral("use");
    for (auto it = m_apps.begin(); it != m_apps.end(); ++it) {
        QJsonArray apps = it.value().toArray();
        for (qsizetype i = 0; i < apps.size(); ++i) {
            QJsonObject a = apps.at(i).toObject();
            if (a.value(QLatin1String("ed25519")).toString() != key) continue;
            if (a.value(QLatin1String("may")).toString() == m) return true;
            a.insert(QStringLiteral("may"), m);
            apps.replace(i, a);
            *it = apps;
            emit logged(QStringLiteral("remote"), m == QLatin1String("see") ? QStringLiteral("%1 may now only see the screen").arg(quotedName(a.value(QLatin1String("name")).toString()))
                                                                            : QStringLiteral("%1 may now see and use the screen").arg(quotedName(a.value(QLatin1String("name")).toString())));
            emit changed();
            return true;
        }
    }
    return false;
}

// ---- Zirah Remote: each pairing's knock secret (CONTRACT.md "A knock of its own") ----

namespace {
bool edKey(const QString &ed25519)
{
    static const QRegularExpression hex64(QStringLiteral("^[0-9a-f]{64}$"));
    return hex64.match(ed25519).hasMatch();
}

// Overwritten, then gone (written once, so the file system knows no other copy)
void wipeFile(const QString &path)
{
    if (!QFile::exists(path)) return;
    {
        QFile f(path);
        if (f.open(QIODevice::ReadWrite)) {
            f.write(QByteArray(int(f.size()), '\0'));
            f.flush();
            ::fsync(f.handle());
        }
    }
    QFile::remove(path);
}
}

QString RemoteAccess::knockFile(uint uid, const QString &ed25519)
{
    return kKeys + u'/' + QString::number(uid) + QStringLiteral(".knock-") + ed25519;
}

QString RemoteAccess::knockOf(const QJsonObject &app)
{
    return app.value(QLatin1String("knock")).toString() == QLatin1String("own") ? QStringLiteral("own") : QStringLiteral("old");
}

QByteArray RemoteAccess::readKnock(uint uid, const QString &ed25519, qint64 *made)
{
    // "<64 hex digits>\n<since>\n": the secret, and when the pairing it was
    // made for was paired (one paired again, forgotten first or not, has
    // another: review low 2). Anything else can't be read
    constexpr qint64 kMost = 64 + 1 + 19 + 1;
    if (!edKey(ed25519)) return {};
    QFile f(knockFile(uid, ed25519));
    if (!f.open(QIODevice::ReadOnly) || f.size() < 64 + 1 + 1 + 1 || f.size() > kMost) return {};
    QByteArray text = f.read(kMost);
    bool ok = text.size() >= 64 + 3 && text.at(64) == '\n' && text.endsWith('\n');
    for (qsizetype i = 0; ok && i < text.size() - 1; ++i) {
        const char c = text.at(i);
        ok = i < 64 ? (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') : i == 64 || (c >= '0' && c <= '9');
    }
    const qint64 since = ok ? QByteArrayView(text).sliced(65, text.size() - 66).toLongLong(&ok) : 0;
    QByteArray hex;
    if (ok) {
        hex = text.left(64);
        if (made) *made = since;
    }
    wipeBytes(text);
    return hex;
}

bool RemoteAccess::knockMissing(uint uid, const QString &ed25519)
{
    if (!edKey(ed25519)) return false;
    struct stat st;
    return ::lstat(QFile::encodeName(knockFile(uid, ed25519)).constData(), &st) != 0 && errno == ENOENT;
}

bool RemoteAccess::makeKnock(uint uid, const QString &ed25519, qint64 since)
{
    if (!edKey(ed25519)) return false;
    QByteArray raw(32, '\0');
    if (RAND_bytes(reinterpret_cast<unsigned char *>(raw.data()), int(raw.size())) != 1) {
        wipeBytes(raw);
        return false;
    }
    // (with the pairing it's for: readKnock; room kept, so nothing is copied and left unwiped)
    QByteArray hex;
    hex.reserve(96);
    {
        QByteArray digits = raw.toHex();
        hex.append(QByteArrayView(digits));
        wipeBytes(digits);
    }
    hex.append('\n').append(QByteArray::number(qMax<qint64>(since, 0))).append('\n');
    wipeBytes(raw);
    QDir().mkpath(kKeys);
    ::chmod(kKeys.toLocal8Bit().constData(), 0700);
    // (written once, whole or not at all, readable by root alone)
    QSaveFile f(knockFile(uid, ed25519));
    bool ok = f.open(QIODevice::WriteOnly);
    if (ok) {
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        ok = f.write(hex) == hex.size() && f.commit();
    }
    wipeBytes(hex);
    return ok;
}

void RemoteAccess::wipeKnock(uint uid, const QString &ed25519)
{
    if (edKey(ed25519)) wipeFile(knockFile(uid, ed25519));
}

void RemoteAccess::pruneKnocks()
{
    // A secret whose app isn't paired any more (forgotten while this service
    // couldn't write, or a state file from before): wiped
    static const QRegularExpression name(QStringLiteral("^([0-9]{1,10})\\.knock-([0-9a-f]{64})$"));
    const QStringList files = QDir(kKeys).entryList({QStringLiteral("*.knock-*")}, QDir::Files | QDir::Hidden | QDir::System);
    for (const QString &file : files) {
        const QRegularExpressionMatch m = name.match(file);
        bool paired = false;
        if (m.hasMatch())
            for (const QJsonValue &v : appsOf(m.captured(1).toUInt()))
                paired = paired || v.toObject().value(QLatin1String("ed25519")).toString() == m.captured(2);
        if (!paired) wipeFile(kKeys + u'/' + file);
    }
}

QJsonArray RemoteAccess::doorApps(uint uid)
{
    const QJsonArray apps = appsOf(uid);
    QJsonArray out;
    for (qsizetype i = 0; i < apps.size(); ++i) {
        QJsonObject a = apps.at(i).toObject();
        const QString ed = a.value(QLatin1String("ed25519")).toString();
        const qint64 since = sinceOf(a);
        qint64 made = 0;
        QByteArray hex = readKnock(uid, ed, &made);
        const QString said = QString::number(uid) + u'/' + ed;
        // Made for another pairing of these keys (forgotten and paired again on
        // 0.9.13, which keeps the files: review low 2): wiped, and a new one
        // made below; this pairing is "old", so no app holds that secret yet.
        // One whose app holds its own keeps what's there (what it knocks with:
        // a new one would shut it out)
        if (!hex.isEmpty() && made != since && knockOf(a) != QLatin1String("own")) {
            wipeBytes(hex);
            wipeKnock(uid, ed);
        }
        // A pairing from before 0.9.14 (no file yet): a new one, and it knocks
        // the old way until its app holds it. Never a new one for a file that's
        // there but can't be read (it may read the next time, and its app may
        // hold it), nor for one whose app holds it (a new one would shut that
        // app out for good): none is given, the file is kept, and the log says
        // so once. One whose app holds it gets no answer without it (never
        // back to the old way) until it's forgotten and paired again
        if (hex.isEmpty()) {
            const bool own = knockOf(a) == QLatin1String("own");
            const bool missing = knockMissing(uid, ed);
            if (!own && missing && makeKnock(uid, ed, since)) {
                hex = readKnock(uid, ed);
            } else if (const QString once = said + (own && missing ? QStringLiteral("/lost") : QStringLiteral("/unread")); !m_knockSaid.contains(once)) {
                m_knockSaid.insert(once);
                const QString name = a.value(QLatin1String("name")).toString();
                emit logged(QStringLiteral("remote"),
                            own && missing ? QStringLiteral("Zirah Remote: %1's knock secret was lost on this computer; to connect it again, forget it on this Zirah first, then pair it again").arg(name)
                            : own ? QStringLiteral("Zirah Remote: %1's knock secret can't be read on this computer, so it gets no answer; the file is kept as it is. If it stays so, forget it on this Zirah first, then pair it again").arg(name)
                                  : QStringLiteral("Zirah Remote: %1's knock secret can't be read on this computer; the file is kept as it is, and %1 still knocks the old way").arg(name));
            }
        }
        if (!hex.isEmpty()) {
            m_knockSaid.remove(said + QStringLiteral("/lost"));
            m_knockSaid.remove(said + QStringLiteral("/unread"));
        }
        QJsonObject d = a;
        d.remove(QStringLiteral("knock"));
        d.insert(QStringLiteral("own"), knockOf(a) == QLatin1String("own"));
        if (!hex.isEmpty()) d.insert(QStringLiteral("knockSecret"), QString::fromLatin1(hex));
        wipeBytes(hex);
        out.append(d);
    }
    return out;
}

bool RemoteAccess::knockHeld(uint uid, const QString &key)
{
    QJsonArray apps = appsOf(uid);
    for (qsizetype i = 0; i < apps.size(); ++i) {
        QJsonObject a = apps.at(i).toObject();
        if (a.value(QLatin1String("ed25519")).toString() != key) continue;
        // (only a secret that is here, and, for one still "old", one made for
        // this pairing: one it can't have been given isn't held)
        qint64 made = 0;
        QByteArray hex = readKnock(uid, key, &made);
        const bool have = !hex.isEmpty();
        wipeBytes(hex);
        if (!have) return false;
        if (knockOf(a) == QLatin1String("own")) return true;
        if (made != sinceOf(a)) return false;
        a.insert(QStringLiteral("knock"), QStringLiteral("own"));
        apps.replace(i, a);
        m_apps.insert(QString::number(uid), apps);
        emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote: %1 now knocks with a knock of its own; this computer's public key no longer lets it knock")
                                                  .arg(a.value(QLatin1String("name")).toString()));
        emit changed();
        return true;
    }
    return false;
}

QByteArray RemoteAccess::keys(uint uid) const
{
    QFile f(kKeys + u'/' + QString::number(uid) + QStringLiteral(".json"));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

bool RemoteAccess::saveKeys(uint uid, const QByteArray &json)
{
    // (once: the door made them; a second set would leave every paired app unable to connect)
    if (json.size() > 64 * 1024 || !QJsonDocument::fromJson(json).isObject() || !keys(uid).isEmpty()) return false;
    QDir().mkpath(kKeys);
    ::chmod(kKeys.toLocal8Bit().constData(), 0700);
    QSaveFile f(kKeys + u'/' + QString::number(uid) + QStringLiteral(".json"));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(json);
    return f.commit();
}

void RemoteAccess::doorState(uint uid, const QJsonObject &state)
{
    if (uid != m_desktop.owner) return;
    static const QRegularExpression address(QStringLiteral("[^0-9A-Fa-f.:\\[\\]%]"));
    // (away: sessions whose line dropped, kept for their app to come back until then)
    const auto listed = [&](const QString &which) {
        QJsonArray out;
        for (const QJsonValue &v : state.value(which).toArray()) {
            const QJsonObject s = v.toObject();
            const QString key = s.value(QLatin1String("key")).toString();
            QJsonObject o{{"name", plain(s.value(QLatin1String("name")).toString())}, {"system", plain(s.value(QLatin1String("system")).toString())},
                          {"address", s.value(QLatin1String("address")).toString().remove(address).left(64)}, {"since", s.value(QLatin1String("since")).toInteger()},
                          {"can", s.value(QLatin1String("can")).toString() == QLatin1String("see") ? "see" : "use"},
                          {"key", hexOf(key, 32) ? key : QString()}};
            if (s.contains(QLatin1String("until"))) o.insert(QStringLiteral("until"), s.value(QLatin1String("until")).toInteger());
            out.append(o);
            if (out.size() >= 8) break;
        }
        return out;
    };
    const QJsonArray sessions = listed(QStringLiteral("sessions")), away = listed(QStringLiteral("away"));
    // When each paired app was last used (kept to the hour: no save each second)
    bool used = false;
    QJsonArray apps = appsOf(uid);
    for (qsizetype i = 0; i < apps.size(); ++i) {
        QJsonObject a = apps.at(i).toObject();
        for (const QJsonValue &s : std::as_const(sessions)) {
            if (s.toObject().value(QLatin1String("key")).toString() != a.value(QLatin1String("ed25519")).toString()) continue;
            if (now() - a.value(QLatin1String("used")).toInteger() < 3600) break;
            a.insert(QStringLiteral("used"), now());
            apps.replace(i, a);
            used = true;
            break;
        }
    }
    if (used) m_apps.insert(QString::number(uid), apps);
    static const QRegularExpression print(QStringLiteral("^[0-9A-Za-z :-]{0,80}$"));
    const QString p = state.value(QLatin1String("print")).toString();
    QJsonObject door{{"print", print.match(p).hasMatch() ? p : QString()}, {"sessions", sessions}, {"away", away}};
    // (why the door couldn't open, in the shell's one word: Control Panel says it)
    const QString trouble = state.value(QLatin1String("trouble")).toString();
    if (trouble == QLatin1String("user-manager") || trouble == QLatin1String("firewall") || trouble == QLatin1String("firewall-library")
        || trouble == QLatin1String("stopped-often") || trouble == QLatin1String("service-away"))
        door.insert(QStringLiteral("trouble"), trouble);
    // (and whether it's stopped for now, its line having stopped too often:
    // Control Panel offers Try again, and the top bar's Remote isn't lit)
    if (state.value(QLatin1String("stopped")).toBool()) door.insert(QStringLiteral("stopped"), true);
    const bool relayMoved = relayFromDoor(state.value(QLatin1String("relay")).toObject());
    if (door == m_door && !used && !relayMoved) return;
    m_door = door;
    emit changed();
}

void RemoteAccess::doorLog(uint uid, const QString &text, const QString &kind)
{
    if (uid != m_desktop.owner || text.isEmpty()) return;
    const QString line = logLine(text);
    if (line.isEmpty()) return;
    // (only the door's own kinds, CONTRACT.md "Rules": never one of this
    // service's, and the line marked as the shell's)
    static const QStringList doorKinds = {QStringLiteral("in"), QStringLiteral("out"), QStringLiteral("dropped"), QStringLiteral("refused"),
                                          QStringLiteral("parts"), QStringLiteral("files"), QStringLiteral("send"), QStringLiteral("print"),
                                          QStringLiteral("clipboard"), QStringLiteral("mic"), QStringLiteral("door")};
    const QString k = doorKinds.contains(kind) ? kind : QStringLiteral("door");
    // Refused tries and a microphone going on and off: a few a minute, then
    // counted (the log's room is for what happened, not one thing again)
    if (k == QLatin1String("refused") || k == QLatin1String("mic")) {
        Fold &f = m_fold[k];
        const qint64 t = QDateTime::currentMSecsSinceEpoch();
        if (t - f.since >= foldWindowMs) {
            foldSay(k);
            f.since = t;
            f.said = 0;
        }
        if (f.said >= kFoldAfter) {
            ++f.more;
            if (!m_foldTimer) {
                m_foldTimer = new QTimer(this);
                m_foldTimer->setSingleShot(true);
                connect(m_foldTimer, &QTimer::timeout, this, [this] {
                    for (const QString &kind : {QStringLiteral("refused"), QStringLiteral("mic")}) foldSay(kind);
                });
            }
            if (!m_foldTimer->isActive()) m_foldTimer->start(int(std::max<qint64>(f.since + foldWindowMs - t, 0)) + 50);
            return;
        }
        ++f.said;
    }
    doorLine(k, line, true);
}

void RemoteAccess::doorLine(const QString &kind, const QString &line, bool door)
{
    m_doorWork = true;
    emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote: ") + line);
    m_doorWork = false;
    emit workLine(kind, line, kind == QLatin1String("refused"), door);
}

// (the ones counted in the minute gone by, in one line of this service's)
void RemoteAccess::foldSay(const QString &kind)
{
    auto f = m_fold.find(kind);
    if (f == m_fold.end() || f->more == 0) return;
    const int n = f->more;
    f->more = 0;
    // (the next minute starts afresh: its first few said again)
    f->since = 0;
    f->said = 0;
    doorLine(kind, kind == QLatin1String("refused") ? (n == 1 ? QStringLiteral("1 more refused try in the same minute") : QStringLiteral("%1 more refused tries in the same minute").arg(n))
                                                    : (n == 1 ? QStringLiteral("1 more microphone change in the same minute") : QStringLiteral("%1 more microphone changes in the same minute").arg(n)),
             false);
}

// ---- Zirah Remote through a relay (CONTRACT.md "Through a relay") --------------------

namespace {
// (the relay's own words in the log: its host, and its port when it isn't 443)
QString whereWords(const QString &where)
{
    return where == QLatin1String("office") ? QStringLiteral("inside the office") : where == QLatin1String("internet") ? QStringLiteral("on the internet")
                                                                                                                       : QStringLiteral("by its numbers");
}

QString hostWithPort(const QString &host, int port)
{
    const QString h = host.contains(u':') ? u'[' + host + u']' : host;
    return port == RemoteAccess::kRelayPort ? host : h + u':' + QString::number(port);
}

using remoterules::odd;
using remoterules::plainAddress;

// "ip:port" or "[ip6]:port" as the line says it, written the same way; "" for anything else
QString socketAddress(const QString &said)
{
    static const QRegularExpression form(QStringLiteral("^(?:\\[([0-9A-Fa-f:.]{2,45})\\]|([0-9.]{7,15})):([0-9]{1,5})\\z"));
    const QRegularExpressionMatch m = form.match(said);
    if (!m.hasMatch()) return {};
    const bool v6 = !m.captured(1).isEmpty();
    const QHostAddress a(v6 ? m.captured(1) : m.captured(2));
    const int port = m.captured(3).toInt();
    if (a.isNull() || port < 1 || port > 65535 || (a.protocol() == QAbstractSocket::IPv6Protocol) != v6) return {};
    return RemoteAccess::withPort(a, port);
}

// A name or an address as typed (no brackets): the address, or null for a name
using remoterules::literal;

// This computer's own addresses now, as plainAddress makes them
QList<QHostAddress> ownAddresses()
{
    QList<QHostAddress> out;
    for (const QHostAddress &a : QNetworkInterface::allAddresses()) out << plainAddress(a);
    return out;
}

// An Ed25519 public key no relay has (remoterules.h, tested in tests/tst_remotesecond.cpp)
using remoterules::weakKey;

// The Ed25519 public key of a key pair kept as PKCS#8 (ring's: v2, with the
// public key after the seed, which must agree; or v1, the seed alone)
QString publicOf(const QByteArray &pkcs8)
{
    static const unsigned char v2[16] = {0x30, 0x53, 0x02, 0x01, 0x01, 0x30, 0x05, 0x06, 0x03, 0x2b, 0x65, 0x70, 0x04, 0x22, 0x04, 0x20};
    static const unsigned char v1[16] = {0x30, 0x2e, 0x02, 0x01, 0x00, 0x30, 0x05, 0x06, 0x03, 0x2b, 0x65, 0x70, 0x04, 0x22, 0x04, 0x20};
    static const unsigned char pub[5] = {0xa1, 0x23, 0x03, 0x21, 0x00};
    // (as the line's ring writes it: the public key as [1] IMPLICIT, 83 bytes)
    static const unsigned char ring[16] = {0x30, 0x51, 0x02, 0x01, 0x01, 0x30, 0x05, 0x06, 0x03, 0x2b, 0x65, 0x70, 0x04, 0x22, 0x04, 0x20};
    static const unsigned char ringPub[3] = {0x81, 0x21, 0x00};
    const auto *d = reinterpret_cast<const unsigned char *>(pkcs8.constData());
    QByteArray embedded;
    if (pkcs8.size() == 85 && std::memcmp(d, v2, 16) == 0 && std::memcmp(d + 48, pub, 5) == 0) embedded = pkcs8.mid(53, 32);
    else if (pkcs8.size() == 83 && std::memcmp(d, ring, 16) == 0 && std::memcmp(d + 48, ringPub, 3) == 0) embedded = pkcs8.mid(51, 32);
    else if (pkcs8.size() != 48 || std::memcmp(d, v1, 16) != 0) return {};
    EVP_PKEY *k = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, nullptr, d + 16, 32);
    if (!k) return {};
    unsigned char out[32];
    size_t n = sizeof out;
    const bool ok = EVP_PKEY_get_raw_public_key(k, out, &n) == 1 && n == sizeof out;
    EVP_PKEY_free(k);
    if (!ok) return {};
    const QByteArray key(reinterpret_cast<const char *>(out), 32);
    if (!embedded.isEmpty() && embedded != key) return {};
    return QString::fromLatin1(key.toHex());
}

// The key's print as people compare it, as the line makes it (keys.rs
// print_of): 4 groups of 4 from SHA-256 of both public halves, the ML-DSA-65
// one from its saved private key. Only public things come out
QString printOf(const QString &ed25519Hex, const QByteArray &mldsaPrivate)
{
    constexpr qsizetype kPrivate = 4032, kPublic = 1952;   // ML-DSA-65 (ossl.rs)
    const QByteArray ed = QByteArray::fromHex(ed25519Hex.toLatin1());
    if (ed.size() != 32 || mldsaPrivate.size() != kPrivate) return {};
    EVP_PKEY *k = EVP_PKEY_new_raw_private_key_ex(nullptr, "ML-DSA-65", nullptr, reinterpret_cast<const unsigned char *>(mldsaPrivate.constData()),
                                                  size_t(mldsaPrivate.size()));
    if (!k) return {};
    QByteArray pub(kPublic, '\0');
    size_t n = size_t(pub.size());
    const bool ok = EVP_PKEY_get_raw_public_key(k, reinterpret_cast<unsigned char *>(pub.data()), &n) == 1 && n == size_t(kPublic);
    EVP_PKEY_free(k);
    if (!ok) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    h.addData(QByteArray("zirah-remote print v1"));
    h.addData(ed);
    h.addData(pub);
    const QString x = QString::fromLatin1(h.result().left(8).toHex()).toUpper();
    return x.mid(0, 4) + u' ' + x.mid(4, 4) + u' ' + x.mid(8, 4) + u' ' + x.mid(12, 4);
}
}   // namespace

QString RemoteAccess::checkRelay(const QJsonObject &in, Relay *out)
{
    const QString notOne = QStringLiteral("That isn’t a relay’s setting.");
    static const QStringList fields{QStringLiteral("host"), QStringLiteral("port"), QStringLiteral("key"), QStringLiteral("where"), QStringLiteral("guessed")};
    for (auto it = in.begin(); it != in.end(); ++it)
        if (!fields.contains(it.key())) return notOne;
    const QJsonValue hv = in.value(QLatin1String("host")), pv = in.value(QLatin1String("port")), kv = in.value(QLatin1String("key"));
    if (!hv.isString() || !kv.isString() || (in.contains(QLatin1String("port")) && !pv.isDouble())) return notOne;
    // Where it is, for a name: "office" or "internet" (none: set before
    // Zirah asked, or numbers); "guessed", taken from a first lookup
    const QJsonValue wv = in.value(QLatin1String("where")), gv = in.value(QLatin1String("guessed"));
    if (in.contains(QLatin1String("where")) && wv != QLatin1String("office") && wv != QLatin1String("internet")) return notOne;
    if (in.contains(QLatin1String("guessed")) && !gv.isBool()) return notOne;

    // The host: a name (letters, digits and hyphens, in parts of 1 to 63
    // between dots, 253 in all) or an address, IPv4 as four numbers or IPv6
    const QString badHost = QStringLiteral("That isn’t an address: a name like relay.example.com, or numbers like 203.0.113.5.");
    QString host = hv.toString().trimmed();
    if (host.isEmpty()) return QStringLiteral("Type the relay’s address.");
    if (host.size() > 255) return badHost;
    if (host.startsWith(u'[') && host.endsWith(u']')) host = host.mid(1, host.size() - 2);
    static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9.:-]+\\z"));
    if (!allowed.match(host).hasMatch()) return badHost;
    host = host.toLower();
    if (host.endsWith(u'.') && !host.contains(u':')) host.chop(1);
    if (host.isEmpty() || host.size() > 253) return badHost;
    static const QRegularExpression numbers(QStringLiteral("^[0-9.]+\\z"));
    const bool byNumbers = host.contains(u':') || numbers.match(host).hasMatch();
    if (byNumbers) {
        const QHostAddress a = plainAddress(literal(host));
        if (a.isNull()) return badHost;
        if (odd(a)) return QStringLiteral("That address is this computer itself, or not one another computer can have.");
        host = a.toString();
    } else {
        static const QRegularExpression label(QStringLiteral("^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?\\z"));
        static const QRegularExpression digits(QStringLiteral("^[0-9]+\\z"));
        const QStringList labels = host.split(u'.');
        for (const QString &l : labels) if (!label.match(l).hasMatch()) return badHost;
        if (digits.match(labels.last()).hasMatch()) return badHost;
        if (host == QLatin1String("localhost") || host.endsWith(QLatin1String(".localhost")))
            return QStringLiteral("That address is this computer itself, or not one another computer can have.");
        // (looked up over DNS alone: a name of one part, or one in .local,
        // would be anyone's on the network to answer, so it isn't one)
        if (labels.size() < 2 || labels.last() == QLatin1String("local")) return badHost;
    }

    // The port: UDP's (TCP to the relay is always 443)
    int port = kRelayPort;
    if (in.contains(QLatin1String("port"))) {
        const double p = pv.toDouble();
        if (p != double(qint64(p)) || p < 1 || p > 65535) return QStringLiteral("A port is a number from 1 to 65535.");
        port = int(p);
    }

    // The relay's key in full: what zirah-relay key prints
    const QString key = kv.toString().trimmed().toLower();
    if (!hexOf(key, 32) || weakKey(QByteArray::fromHex(key.toLatin1())))
        return QStringLiteral("The relay’s key is 64 digits and letters a to f: zirah-relay key prints it on the relay.");
    // (numbers work either way: nothing is looked up, so nothing to hold them to)
    if (out) *out = byNumbers ? Relay{host, port, key} : Relay{host, port, key, wv.toString(), gv.toBool() && !wv.toString().isEmpty()};
    return {};
}

QString RemoteAccess::relayKeeps(const QHostAddress &found, const QString &key, const QString &where)
{
    // (KEY: the relay it's for, as W9's rules will name relays; each is held
    // to its own WHERE alike for now)
    Q_UNUSED(key)
    const QHostAddress a = plainAddress(found);
    if (a.isNull() || ownAddresses().contains(a)) return QStringLiteral("no");
    const QString kind = linerules::addressKind(a);
    if (kind.isEmpty()) return QStringLiteral("no");
    return kind == where ? QString() : kind;
}

QList<QHostAddress> RemoteAccess::usable(const QList<QHostAddress> &found, const QString &where, const QList<QHostAddress> &keep, const QString &key,
                                         QString *keptOut)
{
    QList<QHostAddress> all;
    for (const QHostAddress &f : found) {
        const QString kept = relayKeeps(f, key, where);
        if (!kept.isEmpty()) {
            if (keptOut && kept != QLatin1String("no")) *keptOut = kept;
            continue;
        }
        const QHostAddress a = plainAddress(f);
        if (!all.contains(a)) all << a;
    }
    QList<QHostAddress> out;
    for (const QHostAddress &a : keep)
        if (all.contains(a) && !out.contains(a)) out << a;
    for (const QHostAddress &a : all)
        if (!out.contains(a)) out << a;
    return out.mid(0, kRelayAddresses);
}

QString RemoteAccess::withPort(const QHostAddress &a, int port)
{
    return a.protocol() == QAbstractSocket::IPv6Protocol ? QStringLiteral("[%1]:%2").arg(a.toString()).arg(port)
                                                         : QStringLiteral("%1:%2").arg(a.toString()).arg(port);
}

QStringList RemoteAccess::relayAddresses() const
{
    QStringList out;
    const QList<QHostAddress> own = ownAddresses();
    for (const QHostAddress &a : m_relayIps) if (!own.contains(a)) out << withPort(a, m_relay.port);
    return out;
}

QStringList RemoteAccess::relayIps() const
{
    QStringList out;
    const QList<QHostAddress> own = ownAddresses();
    for (const QHostAddress &a : m_relayIps) if (!own.contains(a)) out << a.toString();
    return out;
}

bool RemoteAccess::relayUsed(const QString &networkId) const
{
    if (!m_desktop.on || !hasRelay()) return false;
    // (on any network: with "none" too, as a network with IPv6 alone is
    // "none"; on trusted ones only: where it may be reached)
    if (m_desktop.where == QLatin1String("any")) return true;
    return reachable(m_desktop, networkId);
}

QJsonObject RemoteAccess::relayForLine() const
{
    if (!hasRelay()) return {};
    return QJsonObject{{"name", m_relay.host}, {"addresses", QJsonArray::fromStringList(relayAddresses())}, {"key", m_relay.key}};
}

QString RemoteAccess::relayShown() const { return hostWithPort(m_relay.host, m_relay.port); }

void RemoteAccess::relayGone()
{
    // What was found and said for the relay before: gone (an address is
    // found at once; a name is looked up when remote desktop is on)
    m_relayIps.clear();
    m_relayFound.clear();
    m_relayAsk = 0;
    m_relayNext = 0;
    m_relayToldFailed = m_relayToldUnreachable = false;
    m_relayKeptOut.clear();
    m_relayLine = {};
    const QHostAddress a = hasRelay() ? literal(m_relay.host) : QHostAddress();
    if (!a.isNull()) {
        // (checkRelay let it through; were it this computer's own now, it's
        // left out each time it's used, not dropped for good)
        const QHostAddress p = plainAddress(a);
        if (!p.isNull() && !odd(p)) m_relayIps << p;
        m_relayFound = m_relayIps.isEmpty() ? QStringLiteral("no") : QStringLiteral("yes");
    }
}

QString RemoteAccess::setRelay(const QJsonObject &in, uint uid)
{
    if (in.isEmpty()) {
        if (!hasRelay()) return {};
        const QString was = relayShown();
        m_relay = {};
        relayGone();
        emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote no longer goes through the relay %1: removed by %2").arg(was, userName(uid)));
        emit changed();
        return {};
    }
    Relay r;
    const QString why = checkRelay(in, &r);
    if (!why.isEmpty()) return why;
    // (the easiest mix-up: this computer's own key, shown on the same page)
    const QString own = ownKey(m_desktop.owner), mine = ownKey(uid);
    if ((!own.isEmpty() && r.key == own) || (!mine.isEmpty() && r.key == mine))
        return QStringLiteral("That’s this computer’s own key. The relay’s is the one zirah-relay key prints on the relay.");
    // (one of this computer's own addresses now: checked here, not when it's
    // loaded, as addresses come and go with networks)
    if (const QHostAddress a = literal(r.host); !a.isNull() && ownAddresses().contains(a))
        return QStringLiteral("That address is this computer itself, or not one another computer can have.");
    // A name's: inside the office or on the internet, said by the one who
    // sets it (and so no longer a guess)
    if (literal(r.host).isNull() && r.where.isEmpty()) return QStringLiteral("Say whether the relay is inside the office or on the internet.");
    r.guessed = false;
    r.mixed = false;
    if (r == m_relay) return {};
    // (the same name held to the other kind: looked up again)
    const bool other = r.host != m_relay.host || r.key != m_relay.key || r.where != m_relay.where;
    const bool had = hasRelay();
    m_relay = r;
    if (other) relayGone();   // (only the port: the same addresses, at the new port)
    else m_relayLine = {};
    // (its key and addresses only for the one who set it, and remote
    // desktop's owner: as in the status)
    const QString said = (had ? QStringLiteral("Zirah Remote’s relay is %1 now (%2; its key begins %3), changed by %4")
                              : QStringLiteral("Zirah Remote goes through the relay %1 now (%2; its key begins %3), set by %4"))
                             .arg(relayShown(), whereWords(m_relay.where), m_relay.key.left(16), userName(uid));
    emit logged(QStringLiteral("remote"), said, qint64(uid));
    if (m_desktop.on && m_desktop.owner != uid) emit logged(QStringLiteral("remote"), said, qint64(m_desktop.owner));
    if (m_relayIps.isEmpty() && m_relayNet != QLatin1String("none") && relayUsed(m_relayNet) && literal(m_relay.host).isNull()) askRelay();
    emit changed();
    return {};
}

void RemoteAccess::askRelay()
{
    m_relayAsk = ++m_relayAsks;
    m_relayAskedAt = now();
    emit lookUp(m_relayAsk, m_relay.host);
}

void RemoteAccess::relayTick(const QString &networkId)
{
    const bool moved = networkId != m_relayNet;
    m_relayNet = networkId;
    // Remote desktop on for trusted networks only, on one that isn't (or none,
    // or the other way round): the line is told it has no relay, or has it
    // again (a relay message: the line isn't started again, so kept sessions
    // stay kept), and the firewall follows (changed: Service::lineRules, the
    // shell's apply)
    const bool here = relayUsed(networkId), cameHere = here && !m_relayHere;
    bool told = false;
    if (here != m_relayHere) {
        m_relayHere = here;
        if (hasRelay()) {
            if (!here && m_desktop.on && networkId != QLatin1String("none"))
                emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote doesn’t go through the relay %1 on this network: remote desktop is on only on the networks it was turned on for")
                                                          .arg(relayShown()));
            emit changed();
            told = true;
        }
    }
    // (an address of the relay's that has become this computer's own, or no
    // longer is: the firewall and the line follow)
    if (hasRelay()) {
        QStringList own;
        const QList<QHostAddress> mine = ownAddresses();
        for (const QHostAddress &a : m_relayIps) if (mine.contains(a)) own << a.toString();
        if (own != m_relayOwn) {
            m_relayOwn = own;
            if (!told) emit changed();
        }
    }
    if (!hasRelay() || !literal(m_relay.host).isNull()) return;
    if (!m_desktop.on) {
        // (off: what was found goes, and it's looked up afresh when it's on)
        if (!m_relayIps.isEmpty() || !m_relayFound.isEmpty() || m_relayAsk) {
            relayGone();
            emit changed();
        }
        return;
    }
    // (where it can't be reached, its name isn't asked of that network's name servers)
    if (!here) return;
    const qint64 t = now();
    // (an answer that never came: asked again after 30 seconds)
    if (m_relayAsk && t - m_relayAskedAt < 30 && !moved && !cameHere) return;
    if (moved || cameHere || t >= m_relayNext || (m_relayAsk && t - m_relayAskedAt >= 30)) askRelay();
}

void RemoteAccess::lookedUp(quint64 ask, const QList<QHostAddress> &found, const QString &error)
{
    if (ask == 0 || ask != m_relayAsk || !hasRelay()) return;   // (an older question's answer)
    m_relayAsk = 0;
    const QList<QHostAddress> before = m_relayIps;
    const QString foundBefore = m_relayFound;
    // The name has no addresses (or none a relay can have), or there's no
    // such name: what was found goes. No answer (no name server, no network):
    // the addresses found last stay, and it's asked again in a minute
    const bool none = error == QLatin1String("org.freedesktop.resolve1.NoSuchRR")
                      || error.startsWith(QLatin1String("org.freedesktop.resolve1.DnsError.NXDOMAIN"));
    const Relay relayBefore = m_relay;
    const QString keptOutBefore = m_relayKeptOut;
    if (error.isEmpty() && m_relay.where.isEmpty()) guessWhere(found);
    if (error.isEmpty() || none) {
        // (the ones it had first, as name servers turn them round: the same
        // addresses in another order change nothing for the line); those of
        // the other kind than the relay's kept out, and said
        m_relayKeptOut.clear();
        m_relayIps = error.isEmpty() ? usable(found, m_relay.where, before, m_relay.key, &m_relayKeptOut) : QList<QHostAddress>();
        m_relayFound = m_relayIps.isEmpty() ? QStringLiteral("no") : QStringLiteral("yes");
    } else if (m_relayIps.isEmpty()) {
        m_relayFound = QStringLiteral("failed");
    }
    m_relayNext = now() + (m_relayIps.isEmpty() || !error.isEmpty() ? kRelayLookAgain : kRelayLookEvery);
    if (m_relayFound == QLatin1String("yes")) {
        m_relayToldFailed = false;
        QStringList a = relayIps(), b;
        for (const QHostAddress &x : before) b << x.toString();
        a.sort();
        b.sort();
        if (a != b) emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote: the relay %1 is at %2").arg(relayShown(), relayIps().join(QStringLiteral(", "))),
                                qint64(m_desktop.owner));
    } else if (!m_relayToldFailed && m_relayKeptOut.isEmpty()) {
        // (answers all of the other kind: said below, as that)
        m_relayToldFailed = true;
        emit logged(QStringLiteral("remote"), m_relayFound == QLatin1String("no")
                                                  ? QStringLiteral("Zirah Remote: the relay’s name %1 has no address; it’s looked up again each minute").arg(m_relay.host)
                                                  : QStringLiteral("Zirah Remote: couldn’t look up the relay %1 (no answer from the network’s name servers); it’s tried again each minute").arg(m_relay.host));
    }
    if (!m_relayKeptOut.isEmpty() && m_relayKeptOut != keptOutBefore)
        emit logged(QStringLiteral("remote"),
                    (m_relayKeptOut == QLatin1String("office")
                         ? QStringLiteral("Zirah Remote: the relay’s name %1 now points inside the office, but the relay is set as on the internet: those answers aren’t used")
                         : QStringLiteral("Zirah Remote: the relay’s name %1 now points to the internet, but the relay is set as inside the office: those answers aren’t used"))
                        .arg(m_relay.host),
                    qint64(m_desktop.owner));
    if (m_relayIps != before || m_relayFound != foundBefore || m_relayKeptOut != keptOutBefore || !(m_relay == relayBefore)) emit changed();
}

void RemoteAccess::guessWhere(const QList<QHostAddress> &found)
{
    // A relay's name set before Zirah asked where it is (0.9.13): taken
    // from its first lookup, once, only when all its answers are one kind,
    // and kept (saved) until an administrator says; this computer's own
    // addresses aside. Answers of both kinds decide nothing (one false
    // answer could take the line inside the office): only its internet
    // ones are used till an administrator says
    QList<QHostAddress> others;
    const QList<QHostAddress> own = ownAddresses();
    for (const QHostAddress &f : found) if (!own.contains(plainAddress(f))) others << plainAddress(f);
    const bool mixed = linerules::bothKinds(others);
    const QString where = mixed ? QStringLiteral("internet") : linerules::whereOf(others);
    if (where.isEmpty()) return;
    m_relay.where = where;
    m_relay.guessed = true;
    m_relay.mixed = mixed;
    emit logged(QStringLiteral("remote"),
                mixed ? QStringLiteral("Zirah Remote: the relay %1 was set up before Zirah asked where it is, and its first lookup points both inside the office "
                                       "and to the internet, so only its answers on the internet are used until an administrator says (Control Panel › Remote access › Relay)")
                            .arg(relayShown())
                      : QStringLiteral("Zirah Remote: the relay %1 was set up before Zirah asked where it is; its first lookup points %2, so it’s taken to be %3 "
                                       "until an administrator says (Control Panel › Remote access › Relay)")
                            .arg(relayShown(), where == QLatin1String("office") ? QStringLiteral("inside the office") : QStringLiteral("to the internet"), whereWords(where)),
                qint64(m_desktop.owner));
}

bool RemoteAccess::relayFromDoor(const QJsonObject &said)
{
    RelayLine next;
    // Only for the relay set now (the line's word on one it had before is old)
    if (hasRelay() && said.value(QLatin1String("name")).toString() == m_relay.host && said.value(QLatin1String("key")).toString() == m_relay.key) {
        static const QStringList states{QStringLiteral("linking"), QStringLiteral("linked"), QStringLiteral("refused"), QStringLiteral("unreachable")};
        static const QStringList whys{QStringLiteral("not-allowed"), QStringLiteral("key-changed"), QStringLiteral("other-version"), QStringLiteral("full")};
        const QString state = said.value(QLatin1String("state")).toString(), why = said.value(QLatin1String("why")).toString(),
                      via = said.value(QLatin1String("via")).toString();
        if (states.contains(state)) {
            next.state = state;
            next.why = state == QLatin1String("refused") && whys.contains(why) ? why : QString();
            next.via = via == QLatin1String("udp") || via == QLatin1String("tcp") ? via : QString();
            next.address = socketAddress(said.value(QLatin1String("address")).toString().left(64));
        }
    }
    const RelayLine was = m_relayLine;
    next.since = next.state == was.state && next.via == was.via ? was.since : now();
    if (next.state.isEmpty()) next.since = 0;
    const bool same = next.state == was.state && next.why == was.why && next.via == was.via && next.address == was.address;
    m_relayLine = next;
    if (same) return false;
    // Security Center's lines: linked, lost, refused and why, can't reach
    // (the line tries again by itself: each only once until it changes)
    const QString relay = relayShown();
    const QString over = next.via == QLatin1String("tcp") ? QStringLiteral("TCP 443") : QStringLiteral("UDP");
    if (next.state == QLatin1String("linked") && (was.state != next.state || was.via != next.via)) {
        m_relayToldUnreachable = false;
        if (relayMaySay(relay, 0))
            emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote: linked to the relay %1 over %2; apps can reach this computer through it").arg(relay, over));
    } else if (was.state == QLatin1String("linked") && (next.state == QLatin1String("linking") || next.state == QLatin1String("unreachable"))) {
        if (relayMaySay(relay, 0))
            emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote: the line to the relay %1 was lost; it tries again by itself").arg(relay));
    } else if (next.state == QLatin1String("refused") && (was.state != next.state || was.why != next.why)) {
        const QString why = next.why == QLatin1String("not-allowed") ? QStringLiteral("this computer’s key isn’t on its list (zirah-relay allow adds it)")
                          : next.why == QLatin1String("key-changed") ? QStringLiteral("its key isn’t the one given here, so it isn’t the relay set up")
                          : next.why == QLatin1String("other-version") ? QStringLiteral("it runs another version")
                          : next.why == QLatin1String("full") ? QStringLiteral("it carries as many computers as it may")
                                                              : QStringLiteral("it didn’t say why");
        if (relayMaySay(relay, next.why == QLatin1String("key-changed") ? 2 : 1))
            emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote: the relay %1 refused this computer: %2").arg(relay, why));
    } else if (next.state == QLatin1String("unreachable") && !m_relayToldUnreachable && was.state != QLatin1String("linked")) {
        m_relayToldUnreachable = true;
        if (relayMaySay(relay, 0))
            emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote: can’t reach the relay %1 (UDP port %2, or TCP 443); it tries again by itself")
                                                      .arg(relay).arg(m_relay.port));
    }
    return true;
}

bool RemoteAccess::relayMaySay(const QString &relay, int kind)
{
    // A line that keeps linking and losing it (or says so) mustn't push the
    // rest out of Security Center (it keeps the last 200): kRelayLines an
    // hour, then a word that it keeps changing, then nothing more that hour;
    // refusals, and the warning that the relay's key isn't the one given,
    // each counted apart (so neither is ever pushed out by the others)
    const qint64 t = now();
    kind = qBound(0, kind, 2);
    qint64 &from = m_relayLinesFrom[kind];
    int &lines = m_relayLines[kind];
    if (from == 0 || t - from >= 3600) {
        from = t;
        lines = 0;
    }
    if (lines > kRelayLines) return false;
    if (++lines <= kRelayLines) return true;
    emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote: the line to the relay %1 keeps changing; what it does next isn’t written here for an hour").arg(relay));
    return false;
}

QString RemoteAccess::ownKey(uint uid) const
{
    const QFileInfo fi(kKeys + u'/' + QString::number(uid) + QStringLiteral(".json"));
    if (!fi.isFile()) return {};
    OwnKey &k = m_ownKeys[uid];
    const qint64 mtime = fi.lastModified().toMSecsSinceEpoch();
    if (k.size == fi.size() && k.mtime == mtime) return k.key;
    QByteArray json = keys(uid);
    QJsonObject o = QJsonDocument::fromJson(json).object();
    wipeBytes(json);
    QString text = o.value(QLatin1String("ed25519_pkcs8")).toString(), mtext = o.value(QLatin1String("mldsa_private")).toString();
    o = QJsonObject();
    QByteArray hex = text.toLatin1(), mhex = mtext.toLatin1();
    wipeText(text);
    wipeText(mtext);
    QByteArray pkcs8 = QByteArray::fromHex(hex), mldsa = QByteArray::fromHex(mhex);
    wipeBytes(hex);
    wipeBytes(mhex);
    const QString pub = publicOf(pkcs8);
    k = OwnKey{fi.size(), mtime, pub, pub.isEmpty() ? QString() : printOf(pub, mldsa)};
    wipeBytes(pkcs8);
    wipeBytes(mldsa);
    return k.key;
}

QString RemoteAccess::ownPrint(uint uid) const
{
    if (ownKey(uid).isEmpty()) return {};
    return m_ownKeys.value(uid).print;
}
