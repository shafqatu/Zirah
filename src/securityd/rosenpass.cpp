// SPDX-License-Identifier: GPL-3.0-or-later
#include "rosenpass.h"
#include "tools.h"

#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QProcess>
#include <QRandomGenerator>

#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
const QString kBin = QStringLiteral("/usr/bin/rosenpass");
const QString kLib = QStringLiteral("/var/lib/zirah-rosenpass");   // keys, per VPN
const QString kRunDir = QStringLiteral("/run/zirah-rosenpass");    // settings, keys made, what it said
const QString kKeys = QStringLiteral("/etc/zirah/vpn");            // WireGuard's keys (networkd reads them)
const QString kWgIf = QStringLiteral("wgfx0");
const char *kUser = "zirah-rosenpass";
constexpr int kMark = 0x5846;          // the tunnel's own packets (vpn.cpp)
constexpr int kFirstKey = 90;          // seconds to the first key before calling the server silent
constexpr int kStaleKey = 180;         // Rosenpass's own REJECT_AFTER_TIME
constexpr int kRekey = 120;            // about when the next key comes

struct Ids { uid_t uid = 0; gid_t gid = 0; bool ok = false; };
Ids rosenpassUser()
{
    const passwd *p = getpwnam(kUser);
    return p ? Ids{p->pw_uid, p->pw_gid, true} : Ids{};
}

void own(const QString &path, uid_t uid, gid_t gid, mode_t mode)
{
    const QByteArray p = QFile::encodeName(path);
    if (::chown(p.constData(), uid, gid) != 0) qWarning("zirah-securityd: rosenpass: chown %s failed", p.constData());
    ::chmod(p.constData(), mode);
}

gid_t networkGroup()
{
    const group *g = getgrnam("systemd-network");
    return g ? g->gr_gid : 0;
}

QString print(const QByteArray &key)
{
    const QByteArray h = QCryptographicHash::hash(key, QCryptographicHash::Sha256).left(8).toHex().toUpper();
    return QString::fromLatin1(h.left(4) + ' ' + h.mid(4, 4) + ' ' + h.mid(8, 4) + ' ' + h.mid(12, 4));
}

QByteArray randomKey()
{
    QByteArray k(32, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(k.data()), 8);
    return k.toBase64();
}

// 32 zero bytes: WireGuard without a pre-shared key
QByteArray noKey() { return QByteArray(32, '\0').toBase64(); }

bool isKey(const QByteArray &b64) { return b64.size() == 44 && QByteArray::fromBase64(b64, QByteArray::AbortOnBase64DecodingErrors).size() == 32; }

QString unitOf(const QString &vpn) { return QStringLiteral("zirah-rosenpass@%1.service").arg(vpn); }

QString systemdUnit(const QString &method, const QString &unit)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                    QStringLiteral("org.freedesktop.systemd1.Manager"), method);
    m << unit << QStringLiteral("replace");
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 15000);
    return r.type() == QDBusMessage::ErrorMessage ? r.errorMessage() : QString();
}

qint64 midnight() { return QDateTime(QDate::currentDate(), QTime(0, 0)).toSecsSinceEpoch(); }

// A quoted TOML string (paths and addresses Zirah made: no quotes in them)
QByteArray tomlString(const QString &s) { return '"' + s.toUtf8().replace('\\', "\\\\").replace('"', "\\\"") + '"'; }
}   // namespace

Rosenpass::Rosenpass(QObject *parent) : QObject(parent) {}

bool Rosenpass::installed() { return QFileInfo(kBin).isExecutable(); }

QString Rosenpass::pskFile(const QString &vpn) const { return kKeys + u'/' + vpn + QStringLiteral(".pq-psk"); }

// ---- Keys --------------------------------------------------------------------------

QString Rosenpass::makeKeys(const QString &vpn, bool again)
{
    if (!installed()) return tr("Rosenpass isn’t on this computer.");
    const Ids ids = rosenpassUser();
    if (!ids.ok) return tr("Rosenpass’s account is missing (zirah-rosenpass).");
    const QString dir = kLib + u'/' + vpn;
    if (!again && QFileInfo(dir + QStringLiteral("/pqpk")).size() == kPublicKeySize && QFileInfo::exists(dir + QStringLiteral("/pqsk"))) return {};
    QDir().mkpath(dir);
    own(kLib, 0, ids.gid, 0750);
    own(dir, 0, ids.gid, 0750);
    QFile::remove(dir + QStringLiteral("/pqpk.new"));
    QFile::remove(dir + QStringLiteral("/pqsk.new"));
    const tools::Ran r = tools::run(kBin, {QStringLiteral("gen-keys"), QStringLiteral("--force"), QStringLiteral("--public-key"), dir + QStringLiteral("/pqpk.new"),
                                           QStringLiteral("--secret-key"), dir + QStringLiteral("/pqsk.new")}, {}, 60000);
    if (!r.ok || QFileInfo(dir + QStringLiteral("/pqpk.new")).size() != kPublicKeySize) {
        qWarning("zirah-securityd: rosenpass gen-keys: %s", r.err.constData());
        return tr("Couldn’t make this computer’s Rosenpass key.");
    }
    own(dir + QStringLiteral("/pqsk.new"), 0, ids.gid, 0640);
    own(dir + QStringLiteral("/pqpk.new"), 0, 0, 0644);
    QFile::remove(dir + QStringLiteral("/pqsk"));
    QFile::remove(dir + QStringLiteral("/pqpk"));
    QFile::rename(dir + QStringLiteral("/pqsk.new"), dir + QStringLiteral("/pqsk"));
    QFile::rename(dir + QStringLiteral("/pqpk.new"), dir + QStringLiteral("/pqpk"));
    emit logged(QStringLiteral("vpn"), again ? tr("New post-quantum key made for a VPN: the server needs it again") : tr("Post-quantum key made for a VPN"));
    if (m_vpn == vpn) retry();
    emit changed();
    return {};
}

QByteArray Rosenpass::publicKey(const QString &vpn) const
{
    const QByteArray key = tools::readFile(kLib + u'/' + vpn + QStringLiteral("/pqpk"), kPublicKeySize + 1);
    return key.size() == kPublicKeySize ? key : QByteArray();
}

QString Rosenpass::setPeer(const QString &vpn, const QByteArray &key)
{
    if (key.size() != kPublicKeySize) return tr("That isn’t a Rosenpass public key (they are exactly 524,160 bytes).");
    if (key == publicKey(vpn)) return tr("That’s this computer’s own key. Open the server’s key instead.");
    const Ids ids = rosenpassUser();
    if (!ids.ok) return tr("Rosenpass’s account is missing (zirah-rosenpass).");
    const QString dir = kLib + u'/' + vpn;
    QDir().mkpath(dir);
    own(kLib, 0, ids.gid, 0750);
    own(dir, 0, ids.gid, 0750);
    if (!tools::writeFile(dir + QStringLiteral("/server.pqpk"), key, 0644)) return tr("Couldn’t keep the server’s key.");
    own(dir + QStringLiteral("/server.pqpk"), 0, 0, 0644);
    emit logged(QStringLiteral("vpn"), tr("A VPN server’s post-quantum key was added (%1)").arg(print(key)));
    if (m_vpn == vpn) retry();
    emit changed();
    return {};
}

void Rosenpass::forget(const QString &vpn)
{
    if (m_vpn == vpn) stop();
    QDir(kLib + u'/' + vpn).removeRecursively();
    QFile::remove(pskFile(vpn));
}

bool Rosenpass::ready(const QString &vpn) const
{
    const QString dir = kLib + u'/' + vpn;
    return QFileInfo(dir + QStringLiteral("/pqpk")).size() == kPublicKeySize && QFileInfo::exists(dir + QStringLiteral("/pqsk"))
           && QFileInfo(dir + QStringLiteral("/server.pqpk")).size() == kPublicKeySize;
}

QJsonObject Rosenpass::describe(const QString &vpn, const Choice &c, const QString &vpnServer) const
{
    const QString dir = kLib + u'/' + vpn;
    const QFileInfo mine(dir + QStringLiteral("/pqpk")), theirs(dir + QStringLiteral("/server.pqpk"));
    const bool made = mine.size() == kPublicKeySize, added = theirs.size() == kPublicKeySize;
    return QJsonObject{{"on", c.on}, {"mode", c.mode}, {"server", c.server.isEmpty() ? vpnServer : c.server}, {"port", c.port},
                       {"installed", installed()},
                       {"own", QJsonObject{{"made", made}, {"print", made ? print(publicKey(vpn)) : QString()}, {"size", made ? mine.size() : 0},
                                           {"madeAt", made ? mine.lastModified().toSecsSinceEpoch() : 0}}},
                       {"peer", QJsonObject{{"added", added ? theirs.lastModified().toSecsSinceEpoch() : 0},
                                            {"print", added ? print(tools::readFile(theirs.filePath(), kPublicKeySize + 1)) : QString()},
                                            {"size", added ? theirs.size() : 0}}},
                       {"ready", installed() && ready(vpn)}};
}

// ---- Running it -------------------------------------------------------------------

void Rosenpass::writePsk(const QByteArray &b64)
{
    if (m_vpn.isEmpty()) return;
    const QString path = pskFile(m_vpn);
    if (!tools::writeFile(path, b64 + '\n', 0640)) return;
    own(path, 0, networkGroup(), 0640);
    // The tunnel takes it at once (networkd reads the file when it makes the tunnel again)
    if (QFileInfo::exists(QStringLiteral("/sys/class/net/") + kWgIf) && !m_wgPeer.isEmpty())
        tools::run(QStringLiteral("/usr/bin/wg"), {QStringLiteral("set"), kWgIf, QStringLiteral("peer"), m_wgPeer, QStringLiteral("preshared-key"), path}, {}, 5000);
}

void Rosenpass::prepare(const QString &vpn, const Choice &c, const QByteArray &fallback)
{
    if (m_vpn != vpn) m_keys.clear();
    m_vpn = vpn;
    m_mode = c.mode == QLatin1String("wait") ? QStringLiteral("wait") : QStringLiteral("plain");
    m_fallback = isKey(fallback) ? fallback : QByteArray();
    m_wgPeer.clear();   // no tunnel yet: the file only
    writePsk(m_mode == QLatin1String("wait") ? randomKey() : (m_fallback.isEmpty() ? noKey() : m_fallback));
}

QString Rosenpass::start(const QString &vpn, const QString &name, const Choice &c, const QString &serverIp, const QString &wgPeer)
{
    if (!installed()) return tr("Rosenpass isn’t on this computer.");
    if (!ready(vpn)) return tr("Post-quantum needs this computer’s key and the server’s.");
    if (serverIp.isEmpty()) return tr("Couldn’t find the server’s Rosenpass.");
    const Ids ids = rosenpassUser();
    if (!ids.ok) return tr("Rosenpass’s account is missing (zirah-rosenpass).");
    if (m_vpn != vpn) m_keys.clear();
    m_vpn = vpn;
    m_name = name;
    m_mode = c.mode == QLatin1String("wait") ? QStringLiteral("wait") : QStringLiteral("plain");
    m_wgPeer = wgPeer;
    m_error.clear();

    QDir().mkpath(kRunDir + u'/' + vpn);
    own(kRunDir, 0, ids.gid, 0750);
    own(kRunDir + u'/' + vpn, ids.uid, ids.gid, 0700);
    QFile::remove(kRunDir + u'/' + vpn + QStringLiteral("/osk"));
    const QString dir = kLib + u'/' + vpn;
    const QString host = serverIp.contains(u':') ? u'[' + serverIp + u']' : serverIp;
    QByteArray conf = "# Zirah VPN " + tomlString(name).replace('\n', ' ') + " (zirah-securityd): Rosenpass with its server\n"
                      "public_key = " + tomlString(dir + QStringLiteral("/pqpk")) + "\nsecret_key = " + tomlString(dir + QStringLiteral("/pqsk"))
                      + "\nlisten = []\nverbosity = \"Quiet\"\n\n[[peers]]\npublic_key = " + tomlString(dir + QStringLiteral("/server.pqpk"))
                      + "\nendpoint = " + tomlString(QStringLiteral("%1:%2").arg(host).arg(c.port > 0 ? c.port : 9999))
                      + "\nkey_out = " + tomlString(kRunDir + u'/' + vpn + QStringLiteral("/osk")) + "\n";
    const QString toml = kRunDir + u'/' + vpn + QStringLiteral(".toml");
    if (!tools::writeFile(toml, conf, 0640)) return tr("Couldn’t write Rosenpass’s settings.");
    own(toml, 0, ids.gid, 0640);
    // Its name for the app firewall and Network Monitor (identity.cpp)
    tools::writeFile(kRunDir + u'/' + vpn + QStringLiteral(".name"), name.toUtf8(), 0644);
    own(kRunDir + u'/' + vpn + QStringLiteral(".name"), 0, 0, 0644);
    QFile::remove(kRunDir + u'/' + vpn + QStringLiteral(".events"));
    m_eventsAt = 0;
    markTable(true);
    systemdUnit(QStringLiteral("StopUnit"), unitOf(vpn));
    const QString why = systemdUnit(QStringLiteral("StartUnit"), unitOf(vpn));
    if (!why.isEmpty()) {
        m_error = why;
        fallBack(tr("Rosenpass didn’t start: %1").arg(why));
        return {};
    }
    m_started = tools::now();
    m_lastKey = 0;
    m_state = QStringLiteral("off");
    setState(QStringLiteral("starting"));
    emit logged(QStringLiteral("vpn"), tr("Post-quantum keys starting for %1").arg(name));
    return {};
}

void Rosenpass::stop()
{
    if (m_vpn.isEmpty()) return;
    // The VPN is off (or post-quantum is): its "stopped" note has nothing more to say
    if (m_told) {
        m_told = false;
        emit note(QStringLiteral("vpn-pq-back"), QJsonObject{{"name", m_name}, {"off", true}});
    }
    systemdUnit(QStringLiteral("StopUnit"), unitOf(m_vpn));
    markTable(false);
    QFile::remove(kRunDir + u'/' + m_vpn + QStringLiteral("/osk"));
    m_vpn.clear();
    m_wgPeer.clear();
    m_error.clear();
    setState(QStringLiteral("off"));
}

void Rosenpass::retry()
{
    if (m_vpn.isEmpty()) return;
    m_error.clear();
    systemdUnit(QStringLiteral("RestartUnit"), unitOf(m_vpn));
    m_started = tools::now();
    if (m_state == QLatin1String("on") || m_state == QLatin1String("off")) setState(QStringLiteral("starting"));
    emit changed();
}

void Rosenpass::tick()
{
    if (m_vpn.isEmpty()) return;
    ++m_ticks;
    readEvents();
    const qint64 now = tools::now();
    if (m_state == QLatin1String("starting") && now - m_started > kFirstKey)
        fallBack(tr("The server’s Rosenpass didn’t answer."));
    else if (m_state == QLatin1String("on") && m_lastKey > 0 && now - m_lastKey > kStaleKey)
        fallBack(tr("No new key for 3 minutes."));
    // Rosenpass itself stopped (systemd tries again by itself)
    if (m_ticks % 5 == 0) {
        const QByteArray st = tools::run(QStringLiteral("/usr/bin/systemctl"), {QStringLiteral("is-active"), unitOf(m_vpn)}, {}, 3000).out.trimmed();
        const QString err = st == "failed" ? tr("Rosenpass stopped on this computer.") : QString();
        if (err != m_error) { m_error = err; emit changed(); }
    }
}

void Rosenpass::readEvents()
{
    QFile f(kRunDir + u'/' + m_vpn + QStringLiteral(".events"));
    if (!f.open(QIODevice::ReadOnly)) return;
    if (f.size() < m_eventsAt) m_eventsAt = 0;
    if (f.size() == m_eventsAt) return;
    f.seek(m_eventsAt);
    const QByteArray data = f.read(64 * 1024);
    const int end = data.lastIndexOf('\n');
    if (end < 0) return;
    m_eventsAt += end + 1;
    for (const QByteArray &line : data.left(end).split('\n')) {
        // output-key peer <id> key-file "/run/zirah-rosenpass/ID/osk" exchanged|stale
        if (!line.startsWith("output-key ")) continue;
        if (line.endsWith(" exchanged")) {
            const QByteArray key = tools::readFile(kRunDir + u'/' + m_vpn + QStringLiteral("/osk"), 128).trimmed();
            if (isKey(key)) useKey(key);
        } else if (line.endsWith(" stale")) {
            fallBack(tr("Its last key went stale: the server stopped answering."));
        }
    }
}

void Rosenpass::useKey(const QByteArray &b64)
{
    writePsk(b64);
    const qint64 now = tools::now();
    m_lastKey = now;
    const qint64 today = midnight();
    m_keys.removeIf([today](qint64 t) { return t < today; });
    m_keys << now;
    while (m_keys.size() > 1000) m_keys.removeFirst();
    const QString was = m_state;
    m_error.clear();
    setState(QStringLiteral("on"));
    if (m_told || was == QLatin1String("plain") || was == QLatin1String("waiting")) {
        // (also after the tunnel was made again meanwhile: the note goes)
        m_told = false;
        emit note(QStringLiteral("vpn-pq-back"), QJsonObject{{"name", m_name}});
        emit logged(QStringLiteral("vpn"), tr("%1 is post-quantum again").arg(m_name));
    } else if (was == QLatin1String("starting")) {
        emit logged(QStringLiteral("vpn"), tr("%1 is post-quantum (Rosenpass)").arg(m_name));
    }
    emit changed();
}

void Rosenpass::fallBack(const QString &why)
{
    if (m_state == QLatin1String("plain") || m_state == QLatin1String("waiting")) return;
    const bool wait = m_mode == QLatin1String("wait");
    writePsk(wait ? randomKey() : (m_fallback.isEmpty() ? noKey() : m_fallback));
    setState(wait ? QStringLiteral("waiting") : QStringLiteral("plain"));
    m_told = true;
    emit note(QStringLiteral("vpn-pq-stopped"), QJsonObject{{"name", m_name}, {"mode", m_mode}, {"why", why}});
    emit logged(QStringLiteral("vpn"), wait ? tr("%1 waits for its post-quantum key: %2").arg(m_name, why)
                                            : tr("%1 goes on without its post-quantum key: %2").arg(m_name, why));
}

void Rosenpass::setState(const QString &state)
{
    if (state == m_state) return;
    m_state = state;
    m_since = tools::now();
    emit changed();
}

void Rosenpass::markTable(bool on)
{
    QByteArray script = "add table inet zirah_rosenpass\ndelete table inet zirah_rosenpass\n";
    const Ids ids = rosenpassUser();
    if (on && ids.ok) {
        // Before the kill switch (-160) looks: a route chain, so the packet
        // is routed again with the mark (beside the tunnel, as WireGuard's own)
        script += "table inet zirah_rosenpass {\n  chain out {\n    type route hook output priority -170; policy accept;\n    meta skuid "
                  + QByteArray::number(ids.uid) + " meta mark set " + QByteArray::number(kMark) + "\n  }\n}\n";
    }
    QProcess p;
    p.start(QStringLiteral("/usr/sbin/nft"), {QStringLiteral("-f"), QStringLiteral("-")});
    if (!p.waitForStarted(3000)) return;
    p.write(script);
    p.closeWriteChannel();
    p.waitForFinished(10000);
    if (p.exitCode() != 0) qWarning("zirah-securityd: rosenpass mark: %s", p.readAllStandardError().constData());
}

QJsonObject Rosenpass::live() const
{
    if (m_vpn.isEmpty()) return QJsonObject{{"state", "off"}};
    QJsonArray keys;
    const qint64 today = midnight();
    for (qint64 t : m_keys) if (t >= today) keys << t;
    return QJsonObject{{"state", m_state}, {"lastKey", m_lastKey}, {"next", m_lastKey > 0 && m_state == QLatin1String("on") ? m_lastKey + kRekey : 0},
                       {"keys", keys}, {"since", m_since}, {"error", m_error}};
}
