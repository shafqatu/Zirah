// SPDX-License-Identifier: GPL-3.0-or-later
#include "fingerbroker.h"
#include "fingers.h"
#include "../capture/trust.hpp"
#include "../common/buscaller.h"

#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QSaveFile>
#include <QThread>
#include <QUuid>

#include <openssl/evp.h>
#include <openssl/rand.h>
#include <security/pam_appl.h>

#include <cstring>
#include <ctime>
#include <grp.h>
#include <pwd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
#ifdef ZIRAH_FINGER_TESTS
// (tests/tst_fingerbroker.cpp only: folders of its own)
QString kSocketDir = QStringLiteral("/run/zirah-finger");
QString kSocket = QStringLiteral("/run/zirah-finger/pam.sock");
QString kState = QStringLiteral("/var/lib/zirah-security");
QString kPeople = QStringLiteral("/var/lib/zirah-security/fingers");
QString kSwitch = QStringLiteral("/var/lib/zirah-security/fingers.json");
QString kLogFile = QStringLiteral("/var/lib/zirah-security/fingers-log.json");
#else
const QString kSocketDir = QStringLiteral("/run/zirah-finger");
const QString kSocket = QStringLiteral("/run/zirah-finger/pam.sock");
const QString kState = QStringLiteral("/var/lib/zirah-security");
const QString kPeople = QStringLiteral("/var/lib/zirah-security/fingers");
const QString kSwitch = QStringLiteral("/var/lib/zirah-security/fingers.json");
const QString kLogFile = QStringLiteral("/var/lib/zirah-security/fingers-log.json");
#endif

const char kGreetd[] = "/usr/sbin/greetd";
const char kPolkitHelper[] = "/usr/lib/polkit-1/polkit-agent-helper-1";
const char kLockAuth[] = "/usr/libexec/zirah/zirah-lock-auth";
const char kKeyring[] = "/usr/libexec/zirah/zirah-keyring";

const QStringList kPlaces{QStringLiteral("lock"), QStringLiteral("login"), QStringLiteral("admin"), QStringLiteral("passwords")};
constexpr int kKeySize = 32;
constexpr qint64 kTicketSeconds = 120;     // a matched login's keys go to its session within this
constexpr qint64 kKeepSeconds = 600;       // the keyring hands its copy over within this of a password login
constexpr qint64 kLogDays = 30;

qint64 bootSeconds()
{
    timespec ts{};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return qint64(ts.tv_sec);
}
qint64 wallNow() { return QDateTime::currentSecsSinceEpoch(); }

// The process runs exactly this file (the same inode; /proc/PID/exe can't be faked)
bool runs(pid_t pid, const char *path)
{
    struct stat a{}, b{};
    if (pid <= 0 || ::stat(QByteArray("/proc/" + QByteArray::number(pid) + "/exe").constData(), &a) != 0) return false;
    if (::stat(path, &b) != 0) return false;
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

pid_t parentOf(pid_t pid)
{
    QFile f(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!f.open(QIODevice::ReadOnly)) return 0;
    const QByteArray s = f.readAll();          // /proc: readAll, never atEnd() loops
    const int close = s.lastIndexOf(')');
    if (close < 0) return 0;
    const QList<QByteArray> rest = s.mid(close + 2).split(' ');
    return rest.size() > 1 ? pid_t(rest.at(1).toInt()) : 0;
}

// Whose a process is (its real user); -1 when it's gone
uid_t realUidOf(pid_t pid)
{
    QFile f(QStringLiteral("/proc/%1/status").arg(pid));
    if (pid <= 0 || !f.open(QIODevice::ReadOnly)) return uid_t(-1);
    for (const QByteArray &line : f.read(16384).split('\n'))
        if (line.startsWith("Uid:")) {
            bool ok = false;
            const uint uid = line.mid(4).simplified().split(' ').value(0).toUInt(&ok);
            return ok ? uid_t(uid) : uid_t(-1);
        }
    return uid_t(-1);
}

QString userName(uid_t uid)
{
    const passwd *pw = getpwuid(uid);
    return pw ? QString::fromLocal8Bit(pw->pw_name) : QString();
}

uid_t uidOf(const QString &user)
{
    const passwd *pw = getpwnam(user.toLocal8Bit().constData());
    return pw ? pw->pw_uid : uid_t(-1);
}

// A person with a home, not a system account
bool person(const QString &user)
{
    const passwd *pw = getpwnam(user.toLocal8Bit().constData());
    return pw && pw->pw_uid >= 1000 && pw->pw_uid < 60000;
}

QString fullName(const QString &user)
{
    const passwd *pw = getpwnam(user.toLocal8Bit().constData());
    if (!pw) return user;
    const QString g = QString::fromLocal8Bit(pw->pw_gecos).section(u',', 0, 0).trimmed();
    return g.isEmpty() ? user : g;
}

QByteArray randomHex(int bytes)
{
    QByteArray b(bytes, '\0');
    RAND_bytes(reinterpret_cast<unsigned char *>(b.data()), bytes);
    return b.toHex();
}

void wipeBytes(QByteArray &b)
{
    if (!b.isEmpty()) explicit_bzero(b.data(), size_t(b.size()));
    b.clear();
}

bool writeJson(const QString &path, const QJsonDocument &doc)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(doc.toJson(QJsonDocument::Compact));
    if (!f.commit()) return false;
    ::chmod(QFile::encodeName(path).constData(), 0600);
    return true;
}

QJsonObject readJsonObject(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

// ---- checking a password for the lock screen, as root (PAM service "zirah-password-check")
struct ConvData { const char *password; };
int passwordConv(int n, const pam_message **msg, pam_response **resp, void *data)
{
    auto *r = static_cast<pam_response *>(calloc(size_t(n), sizeof(pam_response)));
    if (!r) return PAM_BUF_ERR;
    for (int i = 0; i < n; ++i)
        if (msg[i]->msg_style == PAM_PROMPT_ECHO_OFF || msg[i]->msg_style == PAM_PROMPT_ECHO_ON)
            r[i].resp = strdup(static_cast<ConvData *>(data)->password);
    *resp = r;
    return PAM_SUCCESS;
}
bool checkPassword(const QByteArray &user, QByteArray password)
{
    password.append('\0');
    ConvData d{password.constData()};
    const pam_conv conv{passwordConv, &d};
    pam_handle_t *h = nullptr;
    bool ok = false;
    if (pam_start("zirah-password-check", user.constData(), &conv, &h) == PAM_SUCCESS) {
        ok = pam_authenticate(h, PAM_SILENT | PAM_DISALLOW_NULL_AUTHTOK) == PAM_SUCCESS
             && pam_acct_mgmt(h, PAM_SILENT) == PAM_SUCCESS;
        pam_end(h, ok ? PAM_SUCCESS : PAM_AUTH_ERR);
    }
    wipeBytes(password);
    return ok;
}

QString placeName(const QString &place)
{
    if (place == QLatin1String("lock")) return QStringLiteral("Lock screen");
    if (place == QLatin1String("login")) return QStringLiteral("Login screen");
    if (place == QLatin1String("admin")) return QStringLiteral("Administrator card");
    if (place == QLatin1String("passwords")) return QStringLiteral("Passwords’ question");
    return QStringLiteral("Fingerprint reader");
}
}   // namespace

#ifdef ZIRAH_FINGER_TESTS
namespace fingertests {
QString socketPath() { return kSocket; }
void setFolder(const QString &dir)
{
    kSocketDir = dir + QStringLiteral("/run");
    kSocket = kSocketDir + QStringLiteral("/pam.sock");
    kState = dir + QStringLiteral("/state");
    kPeople = kState + QStringLiteral("/fingers");
    kSwitch = kState + QStringLiteral("/fingers.json");
    kLogFile = kState + QStringLiteral("/fingers-log.json");
}
}
#endif

FingerBroker::FingerBroker(LevelFn level, RemoteFn remote, QObject *parent) : QObject(parent), m_level(std::move(level)), m_remote(std::move(remote))
{
    m_finger = new FingerMethod(this);
    m_method = m_finger;
}

FingerBroker::~FingerBroker()
{
    // The connections and the method go first, while what their handlers use
    // is still here. C++ takes the members away before Qt deletes the child
    // objects, and a connection still open then said "disconnected" into a
    // freed m_conns: the security service's SIGSEGV when it stopped (found
    // with the memory checker, 31 Dec 2026). Nothing of theirs is answered now.
    m_server.close();
    QSet<QLocalSocket *> sockets;
    for (QLocalSocket *s : findChildren<QLocalSocket *>()) sockets.insert(s);
    for (QLocalSocket *s : m_server.findChildren<QLocalSocket *>()) sockets.insert(s);
    for (auto it = m_conns.cbegin(); it != m_conns.cend(); ++it) sockets.insert(it.key());
    for (QLocalSocket *s : std::as_const(sockets)) s->disconnect(this);
    qDeleteAll(sockets);
    m_conns.clear();
    if (m_finger) {
        m_finger->disconnect(this);
        delete m_finger;
        m_finger = nullptr;
        m_method = nullptr;
    }
    for (auto it = m_people.begin(); it != m_people.end(); ++it) wipe(it.value());
    if (m_key) {
        explicit_bzero(m_key, 4096);
        munmap(m_key, 4096);
    }
}

bool FingerBroker::start()
{
    // The sealing key: made now, in a locked page that's never in a core dump
    void *page = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (page != MAP_FAILED) {
        mlock(page, 4096);
        madvise(page, 4096, MADV_DONTDUMP);
        m_key = static_cast<unsigned char *>(page);
        RAND_bytes(m_key, kKeySize);
    }

    QDir().mkpath(kPeople);
    ::chmod(QFile::encodeName(kPeople).constData(), 0700);
    m_on = readJsonObject(kSwitch).value(QLatin1String("on")).toBool(true);
    checkShadow();

    connect(m_method, &QuickMethod::progress, this, [this](const QString &state) {
        if (Check *c = find(m_running)) emitState(*c, state);
    });
    connect(m_method, &QuickMethod::matched, this, [this](const QString &) {
        Check *c = find(m_running);
        m_running.clear();
        if (!c) return;
        Person &p = m_people[c->user];
        if (c->place != QLatin1String("test")) {
            p.misses = 0;
            c->ticket = QString::fromLatin1(randomHex(16));
            c->matchedAt = bootSeconds();
            log(c->user, c->place, QStringLiteral("finger"));
            QJsonObject r = record(c->user);
            r.insert(QStringLiteral("used"), wallNow());
            saveRecord(c->user, r);
        }
        c->state = QStringLiteral("matched");
        emitState(*c, QStringLiteral("matched"), QJsonObject{{"seconds", double(QDateTime::currentMSecsSinceEpoch() - c->startedMs) / 1000.0}});
        if (c->socket) send(c->socket, "STATE matched " + QByteArray::number(c->tries));
        runNext();
    });
    connect(m_method, &QuickMethod::missed, this, [this] {
        Check *c = find(m_running);
        m_running.clear();
        if (!c) return;
        ++c->tries;
        if (c->place == QLatin1String("test")) {
            c->state = QStringLiteral("missed");
            emitState(*c, QStringLiteral("missed"), QJsonObject{{"tries", c->tries}});
            endCheck(*c, QStringLiteral("stopped"));
            return;
        }
        Person &p = m_people[c->user];
        ++p.misses;
        if (p.misses >= kMissesInRow) {
            // Five in a row anywhere: fingers rest until the password, and the
            // keyring's copy goes
            p.resting = true;
            wipe(p);
            log(c->user, c->place, QStringLiteral("rest"), QString::number(c->tries));
            const QString user = c->user;
            for (Check &other : m_checks)
                if (other.user == user && !other.ended) endCheck(other, QStringLiteral("password"), QStringLiteral("misses"));
            emit Changed();
            return;
        }
        if (c->tries >= kTries) {
            log(c->user, c->place, QStringLiteral("misses"), QString::number(c->tries));
            endCheck(*c, QStringLiteral("password"), QStringLiteral("tries"));
            return;
        }
        c->state = QStringLiteral("missed");
        emitState(*c, QStringLiteral("missed"), QJsonObject{{"tries", c->tries}});
        if (c->socket) send(c->socket, "STATE missed " + QByteArray::number(c->tries));
        // The next touch, after a moment to read "Not a match"
        const QString token = c->token;
        QTimer::singleShot(700, this, [this, token] {
            Check *again = find(token);
            if (!again || again->ended || again->state != QLatin1String("missed")) return;
            again->state = QStringLiteral("waiting");
            runNext();
        });
    });
    connect(m_method, &QuickMethod::failed, this, [this](const QString &why) {
        Check *c = find(m_running);
        m_running.clear();
        if (c) endCheck(*c, QStringLiteral("password"), why);
        runNext();
    });
    connect(m_method, &QuickMethod::changed, this, [this](const QString &user) {
        if (user.isEmpty()) {
            const QString now = m_method->hardware();
            // The first look at the reader after a start is only the baseline
            if (!m_hardwareSeen) {
                m_hardwareSeen = true;
                m_lastHardware = now;
            } else if (now != m_lastHardware) {
                // The reader changed (another one, or gone): fingers pause until
                // each person's password, and every keyring copy goes
                m_lastHardware = now;
                log({}, QStringLiteral("reader"), QStringLiteral("paused"), now.isEmpty() ? QStringLiteral("gone") : QStringLiteral("different"));
                forgetAll(QStringLiteral("reader"));
            }
        }
        emit Changed();
    });

    // The PAM step's and the keyring's socket: anyone may connect, the place
    // comes from who connected
    QDir().mkpath(kSocketDir);
    ::chmod(QFile::encodeName(kSocketDir).constData(), 0755);
    QLocalServer::removeServer(kSocket);
    m_server.setSocketOptions(QLocalServer::WorldAccessOption);
    if (!m_server.listen(kSocket)) {
        qWarning("zirah-securityd: can't listen on %s: %s", qPrintable(kSocket), qPrintable(m_server.errorString()));
        return false;
    }
    connect(&m_server, &QLocalServer::newConnection, this, &FingerBroker::accept);

    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.registerObject(QStringLiteral("/org/zirah/Security/Fingers"), this, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals))
        qWarning("zirah-securityd: can't put the finger broker on the bus");

    // Every minute: 48 hours, a changed password, the log
    m_tick.setInterval(60 * 1000);
    connect(&m_tick, &QTimer::timeout, this, &FingerBroker::tick);
    m_tick.start();
    m_finger->refresh([this] {
        // Who has fingers (fprintd's own list), so the screens know at once
        setpwent();
        QStringList users;
        while (const passwd *pw = getpwent())
            if (pw->pw_uid >= 1000 && pw->pw_uid < 60000) users << QString::fromLocal8Bit(pw->pw_name);
        endpwent();
        for (const QString &u : users) m_finger->readEnrolled(u);
    });
    return true;
}

void FingerBroker::tick()
{
    checkShadow();
    const qint64 now = bootSeconds();
    for (auto it = m_people.begin(); it != m_people.end(); ++it) {
        Person &p = it.value();
        if (p.lastPassword && now - p.lastPassword > kPasswordHours * 3600) {
            // 48 hours without the password: it comes first again
            p.lastPassword = 0;
            p.why = QStringLiteral("hours");
            wipe(p);
            emit Changed();
        }
    }
    // (The reader is looked at again when a check starts and when Control
    // Panel asks: waking fprintd every minute would start it, probe USB and
    // let it quit again, for nothing.)
    // The log keeps 30 days
    QJsonArray kept;
    const qint64 since = wallNow() - kLogDays * 86400;
    const QJsonArray all = readLog();
    for (const QJsonValue &v : all)
        if (v.toObject().value(QLatin1String("t")).toInteger() >= since) kept.append(v);
    if (kept.size() != all.size()) writeJson(kLogFile, QJsonDocument(kept));
}

void FingerBroker::levelChanged()
{
    forgetAll(QStringLiteral("level"));
    emit Changed();
}

// ---------------------------------------------------------------------------------------------
// The rules

QString FingerBroker::why(const QString &user, uid_t uid, const QString &place)
{
    if (!m_on) return QStringLiteral("off");
    if (!person(user) || uidOf(user) != uid) return QStringLiteral("off");
    if (const QString u = m_method->unavailable(user); !u.isEmpty()) return u;
    if (place != QLatin1String("test")) {
        if (!placeOn(user, place)) return QStringLiteral("place");
        if (rests && rests(uid)) return QStringLiteral("travel");
        if (m_level() == QLatin1String("strict") && place != QLatin1String("lock")) return QStringLiteral("strict");
        checkShadow();
        const Person &p = m_people[user];
        if (p.lastPassword == 0) return p.why.isEmpty() ? QStringLiteral("restart") : p.why;
        if (bootSeconds() - p.lastPassword > kPasswordHours * 3600) return QStringLiteral("hours");
        if (p.resting) return QStringLiteral("misses");
        if (p.hardware != m_method->hardware()) return QStringLiteral("reader");
        if (place == QLatin1String("admin") && m_passwordOnly > 0) return QStringLiteral("password-only");
    }
    if (lidClosed()) return QStringLiteral("lid");
    if (place != QLatin1String("login") && remoteViewing()) return QStringLiteral("remote");
    return {};
}

QString FingerBroker::startCheck(const QString &user, uid_t uid, const QString &place, QLocalSocket *socket, pid_t pid)
{
    Check c;
    c.token = QString::fromLatin1(randomHex(16));
    c.user = user;
    c.uid = uid;
    c.place = place;
    c.pid = pid;
    c.socket = socket;
    c.state = QStringLiteral("waiting");
    c.created = bootSeconds();
    // The newest question gets the reader; an older one waits for it
    if (!m_running.isEmpty()) {
        m_method->stop();
        if (Check *old = find(m_running)) old->state = QStringLiteral("waiting");
        m_running.clear();
    }
    m_checks.append(c);
    while (m_checks.size() > 32) m_checks.removeFirst();
    runNext();
    return c.token;
}

void FingerBroker::runNext()
{
    if (!m_running.isEmpty()) return;
    for (int i = m_checks.size() - 1; i >= 0; --i) {
        Check &c = m_checks[i];
        if (c.ended || c.state != QLatin1String("waiting")) continue;
        // The rules again: something may have changed while it waited
        if (const QString w = why(c.user, c.uid, c.place); !w.isEmpty()) {
            endCheck(c, QStringLiteral("password"), w);
            continue;
        }
        m_running = c.token;
        c.startedMs = QDateTime::currentMSecsSinceEpoch();
        emitState(c, QStringLiteral("waiting"), QJsonObject{{"tries", c.tries}});
        if (c.socket) send(c.socket, "STATE waiting " + QByteArray::number(c.tries));
        m_method->start(c.user);
        return;
    }
}

void FingerBroker::endCheck(Check &c, const QString &state, const QString &reason)
{
    if (c.ended) return;
    c.ended = true;
    c.state = state;
    if (m_running == c.token) {
        m_method->stop();
        m_running.clear();
    }
    emitState(c, state, QJsonObject{{"reason", reason}, {"tries", c.tries}});
    if (c.socket) send(c.socket, "STATE " + state.toLatin1() + ' ' + QByteArray::number(c.tries) + ' ' + reason.toLatin1());
    QTimer::singleShot(0, this, &FingerBroker::runNext);
}

FingerBroker::Check *FingerBroker::find(const QString &token)
{
    if (token.isEmpty()) return nullptr;
    for (Check &c : m_checks)
        if (c.token == token) return &c;
    return nullptr;
}

void FingerBroker::emitState(const Check &c, const QString &state, const QJsonObject &extra)
{
    QJsonObject o = extra;
    o.insert(QStringLiteral("place"), c.place);
    o.insert(QStringLiteral("kind"), m_method->kind());
    emit State(c.token, state, QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
}

void FingerBroker::passwordUsed(const QString &user, uid_t uid, const QString &place)
{
    if (!person(user) || uidOf(user) != uid) return;
    checkShadow();
    Person &p = m_people[user];
    QString note;
    if (p.lastPassword == 0) note = QStringLiteral("first");
    else if (p.resting) note = QStringLiteral("misses");
    else if (p.hardware != m_method->hardware()) note = QStringLiteral("reader");
    p.lastPassword = bootSeconds();
    p.why.clear();
    p.misses = 0;
    p.resting = false;
    p.hardware = m_method->hardware();
    if (place == QLatin1String("login")) p.passwordLoginAt = p.lastPassword;
    // Only someone with fingers has a story to tell in the log
    if (!m_finger->enrolled(user).isEmpty()) log(user, place, QStringLiteral("password"), note);
    emit Changed();
}

void FingerBroker::forget(const QString &user, const QString &why)
{
    Person &p = m_people[user];
    p.lastPassword = 0;
    p.why = why;
    wipe(p);
    for (Check &c : m_checks)
        if (c.user == user && !c.ended) endCheck(c, QStringLiteral("password"), why);
}

void FingerBroker::forgetAll(const QString &why)
{
    for (auto it = m_people.begin(); it != m_people.end(); ++it) {
        if (it.value().lastPassword) it.value().why = why;
        it.value().lastPassword = 0;
        wipe(it.value());
    }
    for (Check &c : m_checks)
        if (!c.ended) endCheck(c, QStringLiteral("password"), why);
}

void FingerBroker::wipe(Person &p)
{
    wipeBytes(p.copy);
}

// A changed password (passwd, Control Panel, root): that person's password comes first again
void FingerBroker::checkShadow()
{
    QFile f(QStringLiteral("/etc/shadow"));
    if (!f.open(QIODevice::ReadOnly)) return;
    QByteArray all = f.readAll();
    for (const QByteArray &line : all.split('\n')) {
        const QList<QByteArray> fields = line.split(':');
        if (fields.size() < 2) continue;
        const QString user = QString::fromLocal8Bit(fields.at(0));
        if (!person(user)) continue;
        const QByteArray h = QCryptographicHash::hash(fields.at(1), QCryptographicHash::Sha256);
        Person &p = m_people[user];
        if (!p.shadow.isEmpty() && p.shadow != h) {
            forget(user, QStringLiteral("password-changed"));
            emit Changed();
        }
        p.shadow = h;
    }
    wipeBytes(all);
}

// Someone watches or controls this screen from another computer (Control
// Panel › Remote access: Zirah Remote, whose sessions the shell's door reports to
// the security service): a finger at the desk must never say yes for them
bool FingerBroker::remoteViewing() const
{
    return m_remote && m_remote();
}

bool FingerBroker::lidClosed() const
{
    QDBusInterface login(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                         QStringLiteral("org.freedesktop.login1.Manager"), QDBusConnection::systemBus());
    return login.property("LidClosed").toBool();
}

bool FingerBroker::admin(uid_t uid) const
{
    if (uid == 0) return true;
    const passwd *pw = getpwuid(uid);
    const group *g = getgrnam("sudo");
    if (!pw || !g) return false;
    if (g->gr_gid == pw->pw_gid) return true;
    for (char **m = g->gr_mem; m && *m; ++m)
        if (!strcmp(*m, pw->pw_name)) return true;
    return false;
}

// ---------------------------------------------------------------------------------------------
// Sealing the keyring's copy: AES-256-GCM under the key made at start

QByteArray FingerBroker::seal(const QByteArray &plain)
{
    if (!m_key || plain.isEmpty()) return {};
    QByteArray out(12 + plain.size() + 16, '\0');
    auto *o = reinterpret_cast<unsigned char *>(out.data());
    RAND_bytes(o, 12);
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    int len = 0, total = 0;
    bool ok = ctx && EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, m_key, o)
              && EVP_EncryptUpdate(ctx, o + 12, &len, reinterpret_cast<const unsigned char *>(plain.constData()), int(plain.size()));
    total = len;
    ok = ok && EVP_EncryptFinal_ex(ctx, o + 12 + total, &len) && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, o + 12 + plain.size());
    EVP_CIPHER_CTX_free(ctx);
    return ok ? out : QByteArray();
}

QByteArray FingerBroker::unseal(const QByteArray &sealed)
{
    if (!m_key || sealed.size() <= 28) return {};
    const int n = int(sealed.size()) - 28;
    QByteArray out(n, '\0');
    const auto *s = reinterpret_cast<const unsigned char *>(sealed.constData());
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    int len = 0;
    bool ok = ctx && EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, m_key, s)
              && EVP_DecryptUpdate(ctx, reinterpret_cast<unsigned char *>(out.data()), &len, s + 12, n)
              && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16, const_cast<unsigned char *>(s + 12 + n))
              && EVP_DecryptFinal_ex(ctx, reinterpret_cast<unsigned char *>(out.data()) + len, &len);
    EVP_CIPHER_CTX_free(ctx);
    if (!ok) wipeBytes(out);
    return out;
}

// ---------------------------------------------------------------------------------------------
// Files

QJsonObject FingerBroker::record(const QString &user) const
{
    if (!person(user)) return {};
    return readJsonObject(kPeople + u'/' + user + QStringLiteral(".json"));
}

void FingerBroker::saveRecord(const QString &user, const QJsonObject &r)
{
    if (!person(user)) return;
    writeJson(kPeople + u'/' + user + QStringLiteral(".json"), QJsonDocument(r));
}

bool FingerBroker::placeOn(const QString &user, const QString &place) const
{
    return record(user).value(QLatin1String("places")).toObject().value(place).toBool(true);
}

void FingerBroker::log(const QString &user, const QString &place, const QString &how, const QString &note)
{
    QJsonArray all = readLog();
    all.append(QJsonObject{{"t", wallNow()}, {"user", user}, {"place", place}, {"how", how}, {"note", note}});
    while (all.size() > 5000) all.removeFirst();
    writeJson(kLogFile, QJsonDocument(all));
}

QJsonArray FingerBroker::readLog() const
{
    QFile f(kLogFile);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).array() : QJsonArray();
}

// ---------------------------------------------------------------------------------------------
// The socket: one line per request, binary payloads after a length
//   OFFER <user>            → TOKEN <token> | NO <reason>
//   STOP                    → OK
//   RESULT                  → MATCH <ticket> | NOMATCH
//   PASSED <user>           → OK | NO           (greetd, polkit's helper: pam_unix took the password)
//   CHECK <user> <n>\n<pw>  → OK | FAIL | ERR   (the lock screen's password, checked here as root)
//   RELEASE <ticket>        → KEYS <n>\n<keys> | NONE   (greetd's session step, after a match)
//   WANTS                   → WANTS <login> <passwords>   (the keyring: which keys to derive)
//   KEEP <n>\n<keys>        → OK | NO           (the keyring, after a password login)
// and, unasked, STATE <state> <tries> [reason] lines while a check runs.

void FingerBroker::accept()
{
    while (QLocalSocket *s = m_server.nextPendingConnection()) {
        Conn c;
        c.peer = identify(s);
        m_conns.insert(s, c);
        connect(s, &QLocalSocket::readyRead, this, [this, s] { readable(s); });
        connect(s, &QLocalSocket::disconnected, this, [this, s] {
            const Conn c = m_conns.take(s);
            if (Check *check = find(c.token); check && !check->ended && check->state != QLatin1String("matched"))
                endCheck(*check, QStringLiteral("stopped"));
            s->deleteLater();
        });
        // Nobody keeps a socket for nothing: an hour at most (the login screen waits long)
        QTimer::singleShot(3600 * 1000, s, [s] { s->disconnectFromServer(); });
    }
}

FingerBroker::Peer FingerBroker::identify(QLocalSocket *s) const
{
    Peer p;
    ucred cr{};
    socklen_t len = sizeof cr;
    if (getsockopt(int(s->socketDescriptor()), SOL_SOCKET, SO_PEERCRED, &cr, &len) != 0) return p;
    p.pid = cr.pid;
    p.uid = cr.uid;
    if (cr.uid == 0 && runs(cr.pid, kGreetd)) { p.exe = QStringLiteral("greetd"); p.place = QStringLiteral("login"); return p; }
    if (cr.uid == 0 && runs(cr.pid, kPolkitHelper)) {
        p.exe = QStringLiteral("polkit");
        // Only the card of the shell of a local session at the computer: the
        // helper's parent must be the kernel-protected shell (src/capture/
        // trust.hpp), not another program of the person's that runs polkit's
        // helper to fake a card. The helper is setuid root, so whose shell it
        // is comes from the shell itself. Its parent is read again afterwards:
        // a shell that quit and whose number came back to another process
        // doesn't count.
        const pid_t shell = parentOf(cr.pid);
        const uid_t person = realUidOf(shell);
        if (shell <= 1 || person < 1000 || person == uid_t(-1)
            || !zirah_trust::is_protected(shell, -1, zirah_trust::protected_program::shell, person) || parentOf(cr.pid) != shell)
            return p;
        QDBusInterface login(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                             QStringLiteral("org.freedesktop.login1.Manager"), QDBusConnection::systemBus());
        const QDBusReply<QDBusObjectPath> session = login.call(QStringLiteral("GetSessionByPID"), uint(shell));
        if (!session.isValid()) return p;
        QDBusInterface sess(QStringLiteral("org.freedesktop.login1"), session.value().path(),
                            QStringLiteral("org.freedesktop.login1.Session"), QDBusConnection::systemBus());
        if (sess.property("Remote").toBool() || !sess.property("Active").toBool()) return p;
        p.place = QStringLiteral("admin");
        return p;
    }
    // The lock screen's PAM step: zirah-lock-auth, which the lock screen
    // starts, so it doesn't hold the lock screen's group itself. Its parent
    // must be the kernel-protected lock screen of the same person: then only
    // that lock screen (or what started it) could attach to the helper. Its
    // parent is read again afterwards, as for polkit's helper above.
    if (cr.uid >= 1000 && runs(cr.pid, kLockAuth)) {
        const pid_t lock = parentOf(cr.pid);
        if (lock > 1 && zirah_trust::is_protected(lock, -1, zirah_trust::protected_program::lock, cr.uid) && parentOf(cr.pid) == lock) {
            p.exe = QStringLiteral("lock");
            p.place = QStringLiteral("lock");
        }
        return p;
    }
    if (cr.uid >= 1000 && runs(cr.pid, kKeyring)) {
        p.exe = QStringLiteral("keyring");
        p.place = QStringLiteral("passwords");
        return p;
    }
    return p;
}

void FingerBroker::send(QLocalSocket *s, const QByteArray &line, const QByteArray &payload)
{
    if (!s || s->state() != QLocalSocket::ConnectedState) return;
    s->write(line + '\n');
    if (!payload.isEmpty()) s->write(payload);
    s->flush();
}

void FingerBroker::readable(QLocalSocket *s)
{
    auto it = m_conns.find(s);
    if (it == m_conns.end()) return;
    it->buffer += s->readAll();
    if (it->buffer.size() > 64 * 1024) { wipeBytes(it->buffer); s->disconnectFromServer(); return; }
    while (true) {
        it = m_conns.find(s);
        if (it == m_conns.end()) return;
        const int nl = it->buffer.indexOf('\n');
        if (nl < 0) return;
        const QByteArray line = it->buffer.left(nl);
        // Lines with a payload wait for all of it
        const QList<QByteArray> w = line.split(' ');
        qsizetype need = 0;
        if (w.first() == "CHECK" && w.size() == 3) need = w.at(2).toInt();
        else if (w.first() == "KEEP" && w.size() == 2) need = w.at(1).toInt();
        if (need < 0 || need > 4096) { wipeBytes(it->buffer); s->disconnectFromServer(); return; }
        if (it->buffer.size() < nl + 1 + need) return;
        // Handled out of m_conns: answering may end other connections (a write
        // to a socket whose other end left emits disconnected at once, which
        // takes it out of m_conns), and a QHash moves its entries when one
        // goes, so a reference into it could point at another connection or
        // freed memory by the time the line is done. Moved, not copied: the
        // buffer may hold a password, and a copy would be left unwiped.
        Conn conn = std::move(*it);
        const bool ok = handleLine(s, conn, line);
        it = m_conns.find(s);
        if (it == m_conns.end()) {
            // This connection ended while its line was handled (its handler saw
            // only the moved-out shell): end its check as that handler would
            wipeBytes(conn.buffer);
            if (Check *check = find(conn.token); check && !check->ended && check->state != QLatin1String("matched"))
                endCheck(*check, QStringLiteral("stopped"));
            return;
        }
        *it = std::move(conn);
        if (!ok) { wipeBytes(it->buffer); s->disconnectFromServer(); return; }
    }
}

bool FingerBroker::handleLine(QLocalSocket *s, Conn &c, const QByteArray &line)
{
    const QList<QByteArray> w = line.split(' ');
    const QByteArray op = w.first();
    const Peer &peer = c.peer;
    auto consume = [&c, &line](qsizetype payload) {
        QByteArray data = c.buffer.mid(line.size() + 1, payload);
        explicit_bzero(c.buffer.data(), size_t(line.size() + 1 + payload));
        c.buffer.remove(0, line.size() + 1 + payload);
        return data;
    };

    if (op == "OFFER" && w.size() == 2) {
        consume(0);
        const QString user = QString::fromUtf8(w.at(1));
        // As the person: only for themselves
        if (peer.place.isEmpty() || (peer.uid != 0 && userName(peer.uid) != user)) { send(s, "NO other"); return true; }
        if (!c.token.isEmpty()) { if (Check *old = find(c.token)) endCheck(*old, QStringLiteral("stopped")); }
        if (const QString w2 = why(user, uidOf(user), peer.place); !w2.isEmpty()) { send(s, "NO " + w2.toLatin1()); return true; }
        c.token = startCheck(user, uidOf(user), peer.place, s, peer.pid);
        send(s, "TOKEN " + c.token.toLatin1());
        return true;
    }
    if (op == "STOP") {
        consume(0);
        if (Check *check = find(c.token); check && check->state != QLatin1String("matched")) endCheck(*check, QStringLiteral("stopped"));
        send(s, "OK");
        return true;
    }
    if (op == "RESULT") {
        consume(0);
        Check *check = find(c.token);
        if (check && check->pid == peer.pid && check->state == QLatin1String("matched")) send(s, "MATCH " + check->ticket.toLatin1());
        else send(s, "NOMATCH");
        return true;
    }
    if (op == "PASSED" && w.size() == 2) {
        consume(0);
        // pam_unix took the password in greetd's or polkit's stack (the line
        // after it in zirah-finger-auth runs only then). Root's word only.
        if (peer.uid != 0 || (peer.exe != QLatin1String("greetd") && peer.exe != QLatin1String("polkit"))) { send(s, "NO"); return true; }
        const QString user = QString::fromUtf8(w.at(1));
        passwordUsed(user, uidOf(user), peer.exe == QLatin1String("greetd") ? QStringLiteral("login") : QStringLiteral("admin"));
        send(s, "OK");
        return true;
    }
    if (op == "CHECK" && w.size() == 3) {
        QByteArray password = consume(w.at(2).toInt());
        const QString user = QString::fromUtf8(w.at(1));
        if (peer.exe != QLatin1String("lock") || userName(peer.uid) != user) { wipeBytes(password); send(s, "ERR"); return true; }
        if (Check *check = find(c.token); check && check->state != QLatin1String("matched")) endCheck(*check, QStringLiteral("stopped"));
        // pam_unix in a thread (it waits after a wrong password); one at a
        // time per person, so many connections can't guess faster
        const uid_t uid = peer.uid;
        if (m_checkingPassword.contains(uid)) { wipeBytes(password); send(s, "ERR"); return true; }
        m_checkingPassword.insert(uid);
        QPointer<QLocalSocket> guard(s);
        QThread *t = QThread::create([this, guard, user, uid, password = std::move(password)]() mutable {
            const bool ok = checkPassword(user.toLocal8Bit(), password);
            wipeBytes(password);
            QMetaObject::invokeMethod(this, [this, guard, user, uid, ok] {
                m_checkingPassword.remove(uid);
                if (ok) passwordUsed(user, uid, QStringLiteral("lock"));
                send(guard, ok ? "OK" : "FAIL");
            }, Qt::QueuedConnection);
        });
        connect(t, &QThread::finished, t, &QObject::deleteLater);
        t->start();
        return true;
    }
    if (op == "RELEASE" && w.size() == 2) {
        consume(0);
        const QString ticket = QString::fromLatin1(w.at(1));
        for (Check &check : m_checks) {
            if (check.ticket.isEmpty() || check.ticket != ticket) continue;
            Person &p = m_people[check.user];
            const bool fresh = bootSeconds() - check.matchedAt <= kTicketSeconds;
            if (peer.exe != QLatin1String("greetd") || check.place != QLatin1String("login") || check.pid != peer.pid
                || check.released || !fresh || p.copy.isEmpty()) break;
            check.released = true;
            QByteArray keys = unseal(p.copy);
            if (keys.isEmpty()) break;
            send(s, "KEYS " + QByteArray::number(keys.size()), keys);
            wipeBytes(keys);
            return true;
        }
        send(s, "NONE");
        return true;
    }
    if (op == "WANTS") {
        consume(0);
        // The keyring, after a password: should it derive its keys for a
        // finger login (KEEP) and for Passwords' question (kept in itself)?
        const QString user = userName(peer.uid);
        if (peer.exe != QLatin1String("keyring") || !person(user)) { send(s, "WANTS 0 0"); return true; }
        const Person &p = m_people[user];
        const bool base = m_on && !m_finger->enrolled(user).isEmpty() && m_level() != QLatin1String("strict") && !(rests && rests(peer.uid));
        const bool login = base && placeOn(user, QStringLiteral("login")) && p.passwordLoginAt
                           && bootSeconds() - p.passwordLoginAt <= kKeepSeconds;
        const bool passwords = base && placeOn(user, QStringLiteral("passwords"));
        send(s, QByteArray("WANTS ") + (login ? "1" : "0") + ' ' + (passwords ? "1" : "0"));
        return true;
    }
    if (op == "KEEP" && w.size() == 2) {
        QByteArray keys = consume(w.at(1).toInt());
        const QString user = userName(peer.uid);
        if (!person(user)) { wipeBytes(keys); send(s, "NO"); return true; }
        Person &p = m_people[user];
        // The keyring, right after a password login, and only when a finger
        // could log this person in
        const bool fresh = p.passwordLoginAt && bootSeconds() - p.passwordLoginAt <= kKeepSeconds;
        const bool wanted = m_on && !m_finger->enrolled(user).isEmpty() && placeOn(user, QStringLiteral("login"))
                            && m_level() != QLatin1String("strict") && !(rests && rests(peer.uid));
        if (peer.exe != QLatin1String("keyring") || !fresh || !wanted || keys.isEmpty()) {
            wipeBytes(keys);
            send(s, "NO");
            return true;
        }
        wipe(p);
        p.copy = seal(keys);
        p.passwordLoginAt = 0;    // once per password login
        wipeBytes(keys);
        send(s, p.copy.isEmpty() ? "NO" : "OK");
        return true;
    }
    consume(0);
    return false;
}

// ---------------------------------------------------------------------------------------------
// The bus (Control Panel)

uid_t FingerBroker::callerUid() const
{
    // A caller the bus can't name any more (it sent the call and left at
    // once) is nobody, kNoCaller, never root (src/common/buscaller.h)
    static_assert(kNoCaller == zirah::BusCaller::kNobody);
    if (!calledFromDBus()) return 0;
    return uid_t(zirah::busCaller(connection(), message()).uid);
}

QString FingerBroker::callerUser() const { return userName(callerUid()); }

void FingerBroker::authorize(const QString &action, bool passwordOnly, std::function<void()> then, const QVariantList &replyArgs)
{
    if (!calledFromDBus() || callerUid() == 0) { then(); return; }
    setDelayedReply(true);
    const QDBusMessage msg = message();
    QDBusConnection conn = connection();
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"), QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                                       QStringLiteral("org.freedesktop.PolicyKit1.Authority"), QStringLiteral("CheckAuthorization"));
    QDBusArgument subject;
    subject.beginStructure();
    subject << QStringLiteral("system-bus-name");
    subject.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QDBusVariant>());
    subject.beginMapEntry();
    subject << QStringLiteral("name") << QDBusVariant(msg.service());
    subject.endMapEntry();
    subject.endMap();
    subject.endStructure();
    QDBusArgument details;
    details.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QString>());
    details.endMap();
    call << QVariant::fromValue(subject) << action << QVariant::fromValue(details) << uint(1) << QString();
    // While this question is up, no finger answers an administrator's card:
    // changing fingers takes the password
    if (passwordOnly) ++m_passwordOnly;
    auto *w = new QDBusPendingCallWatcher(conn.asyncCall(call, 5 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, msg, conn, then, passwordOnly, replyArgs](QDBusPendingCallWatcher *w) mutable {
        w->deleteLater();
        if (passwordOnly) --m_passwordOnly;
        bool ok = false;
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const QDBusArgument arg = reply.arguments().first().value<QDBusArgument>();
            arg.beginStructure();
            arg >> ok;
            arg.endStructure();
        }
        if (!ok) { conn.send(msg.createErrorReply(QDBusError::AccessDenied, QStringLiteral("Not allowed."))); return; }
        then();
        conn.send(msg.createReply(replyArgs));
    });
}

QString FingerBroker::Status()
{
    // Look at the reader again; a change comes back as Changed
    m_finger->refresh();
    const uid_t uid = callerUid();
    const QString user = userName(uid);
    const FingerMethod::Reader rd = m_finger->reader();
    const QJsonObject r = record(user);
    const QJsonObject names = r.value(QLatin1String("names")).toObject();
    QJsonArray fingers;
    for (const QString &f : m_finger->enrolled(user)) {
        const QJsonObject n = names.value(f).toObject();
        fingers.append(QJsonObject{{"finger", f}, {"name", n.value(QLatin1String("name"))}, {"added", n.value(QLatin1String("added"))}});
    }
    QJsonObject places, now;
    for (const QString &p : kPlaces) {
        places.insert(p, placeOn(user, p));
        now.insert(p, why(user, uid, p));
    }
    // This week, by day: fingers, passwords and misses (the person's own)
    QJsonArray week;
    const QDate today = QDate::currentDate();
    QHash<qint64, QJsonObject> days;
    for (const QJsonValue &v : readLog()) {
        const QJsonObject e = v.toObject();
        if (e.value(QLatin1String("user")).toString() != user) continue;
        const QDate d = QDateTime::fromSecsSinceEpoch(e.value(QLatin1String("t")).toInteger()).date();
        const qint64 ago = d.daysTo(today);
        if (ago < 0 || ago > 6) continue;
        QJsonObject &day = days[ago];
        const QString how = e.value(QLatin1String("how")).toString();
        const QString key = how == QLatin1String("finger") ? QStringLiteral("finger") : how == QLatin1String("password") ? QStringLiteral("password") : QStringLiteral("missed");
        const int add = (how == QLatin1String("misses") || how == QLatin1String("rest")) ? e.value(QLatin1String("note")).toString().toInt() : 1;
        day.insert(key, day.value(key).toInt() + qMax(1, add));
    }
    for (int ago = 6; ago >= 0; --ago) {
        QJsonObject d = days.value(ago);
        d.insert(QStringLiteral("day"), today.addDays(-ago).toString(QStringLiteral("ddd")));
        week.append(d);
    }
    const Person &p = m_people[user];
    return QString::fromUtf8(QJsonDocument(QJsonObject{
        {"on", m_on}, {"admin", admin(uid)}, {"level", m_level()}, {"user", user}, {"fullName", fullName(user)},
        {"reader", QJsonObject{{"present", rd.present}, {"name", rd.name}, {"ids", rd.ids}, {"onChip", rd.onChip},
                               {"stages", rd.stages}, {"scanType", rd.scanType}}},
        {"fingers", fingers}, {"max", kMaxFingers}, {"places", places}, {"now", now},
        {"used", r.value(QLatin1String("used"))}, {"week", week},
        {"passwordSince", p.lastPassword ? double(bootSeconds() - p.lastPassword) : -1.0},
        {"misses", p.misses}, {"resting", p.resting}, {"lid", lidClosed()}, {"remote", remoteViewing()},
        {"enrolling", m_finger->enrolling()}}).toJson(QJsonDocument::Compact));
}

QString FingerBroker::People()
{
    const uid_t uid = callerUid();
    if (!admin(uid)) return QStringLiteral("[]");
    QJsonArray out;
    setpwent();
    QStringList users;
    while (const passwd *pw = getpwent())
        if (pw->pw_uid >= 1000 && pw->pw_uid < 60000) users << QString::fromLocal8Bit(pw->pw_name);
    endpwent();
    for (const QString &u : users) {
        const QJsonObject r = record(u);
        out.append(QJsonObject{{"user", u}, {"fullName", fullName(u)}, {"admin", admin(uidOf(u))}, {"you", u == userName(uid)},
                               {"fingers", m_finger->enrolled(u).size()}, {"used", r.value(QLatin1String("used"))}});
    }
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

QString FingerBroker::Log()
{
    const uid_t uid = callerUid();
    const bool all = admin(uid);
    const QString user = userName(uid);
    QJsonArray out;
    const QJsonArray log = readLog();
    for (int i = log.size() - 1; i >= 0 && out.size() < 200; --i) {
        QJsonObject e = log.at(i).toObject();
        const QString who = e.value(QLatin1String("user")).toString();
        if (!all && who != user && !who.isEmpty()) continue;
        e.insert(QStringLiteral("fullName"), who.isEmpty() ? QString() : fullName(who));
        e.insert(QStringLiteral("where"), placeName(e.value(QLatin1String("place")).toString()));
        out.append(e);
    }
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

void FingerBroker::SetPlace(const QString &place, bool on)
{
    if (!kPlaces.contains(place)) { sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("No such place.")); return; }
    const QString user = callerUser();
    if (!person(user)) { sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Not allowed.")); return; }
    auto apply = [this, user, place, on] {
        QJsonObject r = record(user);
        QJsonObject places = r.value(QLatin1String("places")).toObject();
        places.insert(place, on);
        r.insert(QStringLiteral("places"), places);
        saveRecord(user, r);
        if (!on && place == QLatin1String("login")) wipe(m_people[user]);
        if (!on)
            for (Check &c : m_checks)
                if (c.user == user && c.place == place && !c.ended) endCheck(c, QStringLiteral("password"), QStringLiteral("place"));
        emit Changed();
    };
    // Turning a place off is always fine; on takes the password, never a finger
    if (!on) { apply(); return; }
    authorize(QStringLiteral("org.zirah.finger.change"), true, apply);
}

void FingerBroker::SetComputer(bool on)
{
    authorize(QStringLiteral("org.zirah.finger.manage"), true, [this, on] {
        m_on = on;
        writeJson(kSwitch, QJsonDocument(QJsonObject{{"on", on}}));
        if (!on) forgetAll(QStringLiteral("off"));
        log({}, QStringLiteral("reader"), on ? QStringLiteral("on") : QStringLiteral("off"));
        emit Changed();
    });
}

QString FingerBroker::FingerEnroll(const QString &finger, const QString &name)
{
    const QString user = callerUser();
    if (!person(user) || !FingerMethod::fingerNames().contains(finger)) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("No such finger."));
        return {};
    }
    if (!m_on) { sendErrorReply(QDBusError::Failed, QStringLiteral("Fingerprints are off on this computer.")); return {}; }
    const QStringList have = m_finger->enrolled(user);
    if (!have.contains(finger) && have.size() >= kMaxFingers) {
        sendErrorReply(QDBusError::LimitsExceeded, QStringLiteral("Up to 5 fingers each."));
        return {};
    }
    const QString token = QString::fromLatin1(randomHex(16));
    const QString cleanName = name.left(40).simplified();
    authorize(QStringLiteral("org.zirah.finger.change"), true, [this, token, user, finger, cleanName] {
        // A check that runs now would have the reader: it goes to the password
        for (Check &c : m_checks)
            if (!c.ended) endCheck(c, QStringLiteral("password"), QStringLiteral("busy"));
        m_enrollToken = token;
        m_enrollUser = user;
        m_enrollFinger = finger;
        m_enrollName = cleanName;
        int stage = 0;
        m_finger->enroll(user, finger, [this, token, user, finger, cleanName, stage](const QString &result, bool done) mutable {
            const int stages = m_finger->reader().stages;
            if (result == QLatin1String("enroll-stage-passed")) ++stage;
            QJsonObject o{{"result", result}, {"stage", stage}, {"stages", stages}, {"finger", finger}};
            if (!done) { emit Enroll(token, result == QLatin1String("enroll-stage-passed") ? QStringLiteral("touch") : QStringLiteral("retry"), QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact))); return; }
            if (m_enrollToken == token) m_enrollToken.clear();
            if (result == QLatin1String("enroll-completed")) {
                QJsonObject r = record(user);
                QJsonObject names = r.value(QLatin1String("names")).toObject();
                names.insert(finger, QJsonObject{{"name", cleanName}, {"added", wallNow()}});
                r.insert(QStringLiteral("names"), names);
                saveRecord(user, r);
                // A finger added: this person's password comes first again
                forget(user, QStringLiteral("fingers-changed"));
                log(user, QStringLiteral("reader"), QStringLiteral("added"));
                emit Enroll(token, QStringLiteral("done"), QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
            } else {
                emit Enroll(token, QStringLiteral("failed"), QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
            }
            emit Changed();
        });
    }, {token});
    return token;
}

void FingerBroker::FingerEnrollStop(const QString &token)
{
    if (token != m_enrollToken || callerUser() != m_enrollUser) return;
    m_enrollToken.clear();
    m_finger->enrollStop();
    emit Enroll(token, QStringLiteral("failed"), QStringLiteral("{\"result\":\"cancelled\"}"));
}

void FingerBroker::FingerRename(const QString &finger, const QString &name)
{
    const QString user = callerUser();
    if (!person(user) || !m_finger->enrolled(user).contains(finger)) { sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("No such finger.")); return; }
    // Names are only for the person: no password
    QJsonObject r = record(user);
    QJsonObject names = r.value(QLatin1String("names")).toObject();
    QJsonObject n = names.value(finger).toObject();
    n.insert(QStringLiteral("name"), name.left(40).simplified());
    names.insert(finger, n);
    r.insert(QStringLiteral("names"), names);
    saveRecord(user, r);
    emit Changed();
}

void FingerBroker::FingerRemove(const QString &finger)
{
    const QString user = callerUser();
    if (!person(user) || (!finger.isEmpty() && !m_finger->enrolled(user).contains(finger))) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("No such finger."));
        return;
    }
    authorize(QStringLiteral("org.zirah.finger.change"), true, [this, user, finger] {
        forget(user, QStringLiteral("fingers-changed"));
        m_finger->remove(user, finger, [this, user, finger](bool) {
            QJsonObject r = record(user);
            QJsonObject names = r.value(QLatin1String("names")).toObject();
            if (finger.isEmpty()) names = {};
            else names.remove(finger);
            r.insert(QStringLiteral("names"), names);
            saveRecord(user, r);
            log(user, QStringLiteral("reader"), QStringLiteral("removed"), finger.isEmpty() ? QStringLiteral("all") : QString());
            emit Changed();
        });
    });
}

void FingerBroker::FingerRemoveOf(const QString &user)
{
    if (!person(user)) { sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("No such person.")); return; }
    authorize(QStringLiteral("org.zirah.finger.manage"), true, [this, user] {
        forget(user, QStringLiteral("fingers-changed"));
        m_finger->remove(user, {}, [this, user](bool) {
            saveRecord(user, QJsonObject{{"places", record(user).value(QLatin1String("places"))}});
            log(user, QStringLiteral("reader"), QStringLiteral("removed"), QStringLiteral("admin"));
            emit Changed();
        });
    });
}

QString FingerBroker::Test()
{
    const uid_t uid = callerUid();
    const QString user = userName(uid);
    if (const QString w = why(user, uid, QStringLiteral("test")); !w.isEmpty()) {
        sendErrorReply(QDBusError::Failed, w);
        return {};
    }
    return startCheck(user, uid, QStringLiteral("test"), nullptr, 0);
}

void FingerBroker::UsePassword()
{
    // polkit's helper reports the password to this broker (PASSED), which
    // records it with today's reader: nothing more to do here
    authorize(QStringLiteral("org.zirah.finger.change"), true, [] {});
}

void FingerBroker::TestStop(const QString &token)
{
    Check *c = find(token);
    if (c && c->place == QLatin1String("test") && c->uid == callerUid()) endCheck(*c, QStringLiteral("stopped"));
}
