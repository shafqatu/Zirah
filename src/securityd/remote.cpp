// SPDX-License-Identifier: GPL-3.0-or-later
#include "remote.h"

#include "secondstep.h"

#include <openssl/crypto.h>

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

#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>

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
    static const QRegularExpression other(QStringLiteral("[^\\p{L}\\p{M}\\p{N} .,;:!?'’()\\-–…/+%·]"));
    QString s = text.left(400);
    s.replace(space, QStringLiteral(" "));
    s.remove(other);
    return s.left(200).trimmed();
}

bool hexOf(const QString &s, int bytes)
{
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]+$"));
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
}   // namespace

RemoteAccess::RemoteAccess(QObject *parent) : QObject(parent) {}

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

void RemoteAccess::load(const QJsonObject &saved)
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
    m_comeBack = std::clamp(saved.value(QLatin1String("comeBack")).toInt(kComeBackDefault), kComeBackLeast, kComeBackMost);
    m_second = saved.value(QLatin1String("second")).toObject();
}

QJsonObject RemoteAccess::saved() const
{
    return QJsonObject{
        {"login", partJson(m_login.on, m_login.owner, m_login.until, m_login.hours, m_login.where, m_login.networks, m_login.choices)},
        {"desktop", partJson(m_desktop.on, m_desktop.owner, m_desktop.until, m_desktop.hours, m_desktop.where, m_desktop.networks, m_desktop.choices)},
        {"trusted", m_trusted}, {"held", m_held}, {"apps", m_apps}, {"comeBack", m_comeBack}, {"second", m_second}};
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
            {"port", kDesktopPort}, {"proto", "udp"}, {"apps", publicApps(appsOf(m_desktop.owner))}, {"comeBack", m_comeBack},
            {"pairing", QJsonObject{{"open", m_pairUntil > now()}, {"until", m_pairUntil}, {"may", m_pairMay}}},
            {"print", m_door.value(QLatin1String("print"))}, {"sessions", m_door.value(QLatin1String("sessions")).toArray()},
            {"away", m_door.value(QLatin1String("away")).toArray()}}}};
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
    s += p.where == QLatin1String("any") ? QStringLiteral(", on any network") : QStringLiteral(", only on %1").arg(networkName);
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
            emit logged(QStringLiteral("remote"), QStringLiteral("Remote desktop turned off by %1").arg(userName(uid)));
            emit changed();
        }
        return {};
    }
    if (strict) return QStringLiteral("Strict keeps remote access off. Choose Standard in Security Center first.");
    m_desktop = partFrom(choices, uid, networkId);
    if (m_desktop.where == QLatin1String("trusted")) setTrusted(networkId, networkName, true);
    // (Zirah Remote: only paired apps, each with the password; no question on the screen)
    emit logged(QStringLiteral("remote"), QStringLiteral("Remote desktop turned on by %1").arg(userName(uid)) + describe(m_desktop, networkName)
                                              + (m_desktop.choices.value(QLatin1String("can")).toString() == QLatin1String("see") ? QStringLiteral(", for paired apps to see the screen")
                                                                                       : QStringLiteral(", for paired apps to see and use the screen")));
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
        emit logged(QStringLiteral("remote"), QStringLiteral("Remote desktop turned off by itself"));
        emit changed();
    }
    if (m_pairUntil > 0 && t >= m_pairUntil) closePairing(QStringLiteral("time"));
    forgetUnused(t);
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
            emit logged(QStringLiteral("remote"), QStringLiteral("Forgot %1: unused for 6 months, it can't connect with Zirah Remote any more")
                                                      .arg(a.value(QLatin1String("name")).toString()));
        }
        *it = apps;
    }
    if (any) emit changed();
}

// ---- Zirah Remote ------------------------------------------------------------------

QJsonArray RemoteAccess::publicApps(const QJsonArray &apps)
{
    // For Control Panel: who, not their ML-DSA keys (long, and only the door needs them)
    QJsonArray out;
    for (const QJsonValue &v : apps) {
        const QJsonObject a = v.toObject();
        out.append(QJsonObject{{"key", a.value(QLatin1String("ed25519"))}, {"name", a.value(QLatin1String("name"))},
                               {"system", a.value(QLatin1String("system"))}, {"may", a.value(QLatin1String("may"))},
                               {"since", a.value(QLatin1String("since"))}, {"used", a.value(QLatin1String("used"))}});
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
    const QString name = plain(app.value(QLatin1String("name")).toString()), system = plain(app.value(QLatin1String("system")).toString());
    QJsonArray apps = appsOf(uid);
    for (qsizetype i = apps.size() - 1; i >= 0; --i)
        if (apps.at(i).toObject().value(QLatin1String("ed25519")).toString() == ed) apps.removeAt(i);
    apps.append(QJsonObject{{"ed25519", ed}, {"mldsa", mldsa}, {"name", name.isEmpty() ? QStringLiteral("An app") : name}, {"system", system},
                            {"may", m_pairMay}, {"since", now()}});
    m_apps.insert(QString::number(uid), apps);
    m_pairUntil = 0;
    emit logged(QStringLiteral("remote"), QStringLiteral("Paired %1%2 with Zirah Remote; %3")
                                              .arg(name.isEmpty() ? QStringLiteral("an app") : name,
                                                   system.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(system),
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
            emit logged(QStringLiteral("remote"), QStringLiteral("Forgot %1: it can't connect with Zirah Remote any more").arg(a.value(QLatin1String("name")).toString()));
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
            emit logged(QStringLiteral("remote"), m == QLatin1String("see") ? QStringLiteral("%1 may now only see the screen").arg(a.value(QLatin1String("name")).toString())
                                                                            : QStringLiteral("%1 may now see and use the screen").arg(a.value(QLatin1String("name")).toString()));
            emit changed();
            return true;
        }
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
    const QJsonObject door{{"print", print.match(p).hasMatch() ? p : QString()}, {"sessions", sessions}, {"away", away}};
    if (door == m_door && !used) return;
    m_door = door;
    emit changed();
}

void RemoteAccess::doorLog(uint uid, const QString &text)
{
    if (uid != m_desktop.owner || text.isEmpty()) return;
    const QString line = logLine(text);
    if (!line.isEmpty()) emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote: ") + line);
}
