#include "service.h"
#include "accountsfile.h"
#include "cloudswire.h"
#include "secrets.h"

#include <QCoreApplication>
#include <QDate>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QNetworkReply>
#include <QProcess>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStorageInfo>
#include <QTcpSocket>
#include <QUrl>

#include <algorithm>
#include <cerrno>
#include <memory>

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace
{
qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

bool writeJson(const QString &path, const QJsonObject &o)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}

QString drivesPath() { return clouds::configDir() + QStringLiteral("/drives.json"); }

QString randomId()
{
    static const char *abc = "abcdefghijklmnopqrstuvwxyz0123456789";
    QString s;
    for (int i = 0; i < 10; ++i) s += QLatin1Char(abc[QRandomGenerator::system()->bounded(36)]);
    return s;
}

// The person's first name, for "Budget (Alex's copy).xlsx"
QString firstName()
{
    QFile f(QStringLiteral("/etc/passwd"));
    if (f.open(QIODevice::ReadOnly)) {
        const QByteArray me = QByteArray::number(::getuid());
        for (const QByteArray &line : f.readAll().split('\n')) {
            const QList<QByteArray> p = line.split(':');
            if (p.size() > 4 && p.at(2) == me) {
                const QString gecos = QString::fromUtf8(p.at(4)).section(u',', 0, 0).trimmed();
                if (!gecos.isEmpty()) return gecos.section(u' ', 0, 0);
                return QString::fromUtf8(p.at(0));
            }
        }
    }
    return QString();
}

// A FUSE mount whose program went away: "Transport endpoint is not connected"
bool staleMount(const QString &path)
{
    struct stat st{};
    return ::stat(QFile::encodeName(path).constData(), &st) != 0 && errno == ENOTCONN;
}

bool isMountPoint(const QString &path)
{
    struct stat a{}, b{};
    if (::stat(QFile::encodeName(path).constData(), &a) != 0) return false;
    if (::stat(QFile::encodeName(path + QStringLiteral("/..")).constData(), &b) != 0) return false;
    return a.st_dev != b.st_dev;
}

QString kindLabel(const QString &kind)
{
    if (kind == QLatin1String("google")) return QStringLiteral("Google Drive");
    if (kind == QLatin1String("microsoft")) return QStringLiteral("OneDrive");
    if (kind == QLatin1String("dropbox")) return QStringLiteral("Dropbox");
    if (kind == QLatin1String("nextcloud")) return QStringLiteral("Nextcloud");
    if (kind == QLatin1String("icloud")) return QStringLiteral("iCloud Drive");
    return QStringLiteral("WebDAV");
}
}

QString Drive::mountPoint() const { return clouds::mountRoot() + u'/' + name; }
QString Drive::keptRoot() const { return clouds::dataDir() + u'/' + id + QStringLiteral("/kept"); }

CloudsService::CloudsService(QObject *parent) : QObject(parent)
{
    m_pushSoon.setSingleShot(true);
    m_pushSoon.setInterval(250);
    connect(&m_pushSoon, &QTimer::timeout, this, [this] { push({{"push", "state"}, {"state", stateJson()}}); });
    m_keptSoon.setSingleShot(true);
    m_keptSoon.setInterval(3000);
    connect(&m_keptSoon, &QTimer::timeout, this, [this] {
        // Changed here: sync those kept folders now (not wait for the 5 minutes)
        const QSet<QString> dirty = m_keptDirty;
        m_keptDirty.clear();
        for (const QString &k : dirty) {
            Drive *d = drive(k.section(u'\n', 0, 0));
            if (!d) continue;
            const QString path = k.section(u'\n', 1);
            for (int i = 0; i < d->kept.size(); ++i)
                if (d->kept.at(i).path == path) m_syncQueue << qMakePair(d->id, i);
        }
        runNextSync();
    });
    connect(&m_rclone, &Rclone::ready, this, [this] {
        m_engineProblem.clear();
        for (Drive &d : m_drives)
            if (d.on) mount(d);
        pushState();
    });
    connect(&m_rclone, &Rclone::stopped, this, [this](const QString &why) {
        for (Drive &d : m_drives) d.mounted = false;
        if (!why.isEmpty()) {
            m_engineProblem = why;
            // Again in a while (rclone unmounted its drives as it stopped)
            QTimer::singleShot(10000, this, &CloudsService::ensureEngine);
        }
        pushState();
    });
}

CloudsService::~CloudsService()
{
    m_rclone.stop();
    // Our own socket is closed (and its file removed); systemd's is left as it is
    if (!m_activated) delete m_server;
}

bool CloudsService::start(QString *error)
{
    load();
    m_version = Rclone::version();

    // systemd's socket (zirah-clouds.socket), else our own
    const QByteArray pidText = qgetenv("LISTEN_PID"), fdsText = qgetenv("LISTEN_FDS");
    bool listening = false;
    m_server = new QLocalServer;
    if (!pidText.isEmpty() && pidText.toLongLong() == qint64(::getpid()) && fdsText.toInt() >= 1) {
        listening = m_activated = m_server->listen(qintptr(3));
        ::unsetenv("LISTEN_PID");
        ::unsetenv("LISTEN_FDS");
        ::unsetenv("LISTEN_FDNAMES");
    }
    if (!listening) {
        const QString path = clouds::socketPath();
        const QString dir = QFileInfo(path).absolutePath();
        QDir().mkpath(dir);
        QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        QLocalSocket probe;
        probe.connectToServer(path);
        if (probe.waitForConnected(300)) {
            if (error) *error = QStringLiteral("already running (%1)").arg(path);
            return false;
        }
        QLocalServer::removeServer(path);
        m_server->setSocketOptions(QLocalServer::UserAccessOption);
        if (!m_server->listen(path)) {
            if (error) *error = m_server->errorString() + QStringLiteral(" (") + path + u')';
            return false;
        }
    }
    connect(m_server, &QLocalServer::newConnection, this, &CloudsService::accept);

    watchAccounts();
    connect(&m_keptWatch, &QFileSystemWatcher::directoryChanged, this, [this](const QString &dir) {
        for (const Drive &d : m_drives)
            for (const KeptFolder &k : d.kept)
                if ((dir + u'/').startsWith(d.keptRoot() + u'/' + k.path + u'/') && k.state != QLatin1String("fetching") && k.state != QLatin1String("syncing")) {
                    m_keptDirty.insert(d.id + u'\n' + k.path);
                    m_keptSoon.start();
                }
    });

    m_pollTimer.setInterval(3000);
    connect(&m_pollTimer, &QTimer::timeout, this, &CloudsService::poll);
    m_pollTimer.start();
    m_syncTimer.setInterval(5 * 60 * 1000);
    connect(&m_syncTimer, &QTimer::timeout, this, &CloudsService::syncAll);
    m_syncTimer.start();
    m_netTimer.setInterval(10000);
    connect(&m_netTimer, &QTimer::timeout, this, &CloudsService::checkNetwork);
    m_netTimer.start();
    checkNetwork();
    m_refreshTimer.setInterval(60000);
    connect(&m_refreshTimer, &QTimer::timeout, this, [this] {
        if (!m_online) return;
        const qint64 t = now();
        for (auto it = m_looked.begin(); it != m_looked.end();) {
            if (t - it.value() > 600) { it = m_looked.erase(it); continue; }
            if (Drive *d = drive(it.key().section(u'\n', 0, 0))) refresh(*d, it.key().section(u'\n', 1));
            ++it;
        }
        for (Drive &d : m_drives)
            if (d.mounted) refresh(d, QString());
    });
    m_refreshTimer.start();
    // Nothing to do and no one asking: leave (the socket starts us again)
    m_idleTimer.setInterval(120000);
    connect(&m_idleTimer, &QTimer::timeout, this, [this] {
        if (m_drives.isEmpty() && m_clients.isEmpty() && m_flows.isEmpty()) qApp->quit();
    });
    m_idleTimer.start();

    writeKeptList();
    watchKeptFolders();
    updateFirewall();
    if (std::any_of(m_drives.cbegin(), m_drives.cend(), [](const Drive &d) { return d.on; })) ensureEngine();
    return true;
}

// ---- connections ----------------------------------------------------------------------------------

void CloudsService::accept()
{
    while (QLocalSocket *s = m_server->nextPendingConnection()) {
        if (m_clients.size() > 64) {
            s->disconnectFromServer();
            s->deleteLater();
            continue;
        }
        auto *c = new Client;
        c->socket = s;
        m_clients << c;
        connect(s, &QLocalSocket::readyRead, this, [this, c] {
            if (!c->socket) return;
            c->buffer += c->socket->readAll();
            if (c->buffer.size() > clouds::kMaxFrame + 4) { c->socket->abort(); return; }
            const bool ok = clouds::takeFrames(c->buffer, [this, c](const QJsonObject &req) { onFrame(c, req); });
            if (!ok && c->socket) c->socket->abort();
        });
        connect(s, &QLocalSocket::disconnected, this, [this, c] {
            m_clients.removeAll(c);
            if (c->socket) c->socket->deleteLater();
            c->socket = nullptr;
            delete c;
        });
    }
}

void CloudsService::onFrame(Client *c, const QJsonObject &req)
{
    const QJsonValue id = req.value(QLatin1String("id"));
    const QString op = req.value(QLatin1String("op")).toString();
    QPointer<QLocalSocket> socket = c->socket;
    if (op == QLatin1String("watch")) c->watch = true;
    handle(op, req, [socket, id](const QJsonObject &answer) {
        if (!socket) return;
        QJsonObject o = answer;
        o.insert(QStringLiteral("id"), id);
        socket->write(clouds::frame(o));
    });
}

void CloudsService::push(const QJsonObject &o)
{
    const QByteArray f = clouds::frame(o);
    for (Client *c : std::as_const(m_clients))
        if (c->watch && c->socket) c->socket->write(f);
}

void CloudsService::pushState()
{
    if (!m_pushSoon.isActive()) m_pushSoon.start();
}

QJsonObject CloudsService::stateJson() const
{
    QJsonArray drives;
    for (const Drive &d : m_drives) {
        QJsonArray kept;
        for (const KeptFolder &k : d.kept)
            kept.append(QJsonObject{{"path", k.path}, {"local", d.keptRoot() + u'/' + k.path}, {"shown", d.mountPoint() + u'/' + k.path},
                                    {"state", k.state}, {"problem", k.problem}, {"bytes", k.bytes}, {"files", k.files},
                                    {"done", k.done}, {"total", k.total}, {"lastSync", k.lastSync}});
        qint64 queuedBytes = 0;
        for (const QJsonValue &q : d.queue) queuedBytes += q.toObject().value(QLatin1String("size")).toInteger();
        drives.append(QJsonObject{
            {"id", d.id}, {"account", d.account}, {"kind", d.kind}, {"label", kindLabel(d.kind)}, {"name", d.name},
            {"email", d.email}, {"server", d.server}, {"user", d.user}, {"on", d.on}, {"experimental", d.experimental},
            {"sharedDrives", d.sharedDrives}, {"mount", d.mountPoint()}, {"mounted", d.mounted},
            {"cache", clouds::cacheDir() + QStringLiteral("/vfs/") + d.view()},
            {"status", d.status}, {"problem", d.problem}, {"quota", d.quota}, {"kept", kept}, {"queue", d.queue},
            {"queuedBytes", queuedBytes}, {"cacheBytes", d.cacheBytes}, {"erroredFiles", d.erroredFiles},
            {"conflicts", d.conflicts}, {"lastSync", d.lastSync}, {"upToday", d.upToday}, {"downToday", d.downToday},
            {"canShare", d.kind != QLatin1String("webdav") && d.kind != QLatin1String("icloud")},
            {"bin", d.kind == QLatin1String("webdav") ? "none" : (d.kind == QLatin1String("nextcloud") || d.kind == QLatin1String("google") ? "list" : "web")},
        });
    }
    // This week's traffic, per day (Files' All drives page)
    const QJsonObject traffic = readJson(clouds::stateDir() + QStringLiteral("/traffic.json"));
    return QJsonObject{
        {"drives", drives}, {"online", m_online}, {"metered", m_metered}, {"network", m_networkName}, {"paused", m_paused},
        {"engine", QJsonObject{{"present", Rclone::present()}, {"running", m_rclone.running()}, {"version", m_version}, {"problem", m_engineProblem}}},
        {"settings", QJsonObject{{"cacheGB", m_cacheGB}, {"cacheDays", m_cacheDays}, {"metered", m_meteredMode}}},
        {"cacheDir", clouds::cacheDir()}, {"mountRoot", clouds::mountRoot()}, {"traffic", traffic},
        {"registrations", QJsonObject{{"google", registrationProblem("google")}, {"microsoft", registrationProblem("microsoft")},
                                      {"dropbox", registrationProblem("dropbox")}}},
        {"syncing", m_syncing},
    };
}

void CloudsService::handle(const QString &op, const QJsonObject &req, Reply reply)
{
    if (op == QLatin1String("state") || op == QLatin1String("watch")) { reply({{"state", stateJson()}}); return; }
    if (op == QLatin1String("addWebdav")) { addWebdav(req, reply); return; }
    if (op == QLatin1String("nextcloudStart")) { nextcloudStart(req, reply); return; }
    if (op == QLatin1String("cancelSignIn")) {
        m_flows.remove(req.value(QLatin1String("flow")).toString());
        reply({});
        return;
    }
    if (op == QLatin1String("icloudStart")) { icloudStart(req, reply); return; }
    if (op == QLatin1String("icloudCode")) { icloudCode(req, reply); return; }
    if (op == QLatin1String("oauthStart")) { oauthStart(req, reply); return; }
    if (op == QLatin1String("remove")) { removeDrive(req.value(QLatin1String("drive")).toString(), reply); return; }
    if (op == QLatin1String("setOn")) {
        Drive *d = drive(req.value(QLatin1String("drive")).toString());
        if (!d) { reply({{"error", tr("There’s no such drive.")}}); return; }
        d->on = req.value(QLatin1String("on")).toBool();
        save();
        if (d->on) {
            d->status = QStringLiteral("starting");
            ensureEngine();
            mount(*d);
        } else {
            unmount(*d);
            d->status = QStringLiteral("off");
        }
        linkAccount(*d);
        pushState();
        reply({});
        return;
    }
    if (op == QLatin1String("keepInfo")) {
        QString rel;
        Drive *d = driveForPath(req.value(QLatin1String("path")).toString(), &rel);
        if (!d || rel.isEmpty()) { reply({{"error", tr("Only folders in a cloud drive can be kept.")}}); return; }
        const QStorageInfo disk(clouds::dataDir().section(u'/', 0, 3));
        m_rclone.call(QStringLiteral("operations/size"), {{"fs", d->remote() + u':' + rel}},
                      [reply, disk](const QJsonObject &o, const QString &error) {
                          if (!error.isEmpty()) { reply({{"error", error}}); return; }
                          reply({{"bytes", o.value(QLatin1String("bytes"))}, {"files", o.value(QLatin1String("count"))},
                                 {"free", qint64(disk.bytesAvailable())}});
                      }, 300000);
        return;
    }
    if (op == QLatin1String("keep")) { keep(req.value(QLatin1String("path")).toString(), reply); return; }
    if (op == QLatin1String("unkeep")) { unkeep(req.value(QLatin1String("path")).toString(), reply); return; }
    if (op == QLatin1String("resolve")) { resolve(req.value(QLatin1String("path")).toString(), req.value(QLatin1String("how")).toString(), reply); return; }
    if (op == QLatin1String("share")) { shareLink(req, reply); return; }
    if (op == QLatin1String("unshare")) { stopSharing(req, reply); return; }
    if (op == QLatin1String("shares")) { listShares(req, reply); return; }
    if (op == QLatin1String("bin")) { listBin(req, reply); return; }
    if (op == QLatin1String("restore")) { restoreFromBin(req, reply); return; }
    if (op == QLatin1String("emptyBin")) { emptyBin(req, reply); return; }
    if (op == QLatin1String("web")) { webAddress(req, reply); return; }
    if (op == QLatin1String("pause")) {
        m_paused = req.value(QLatin1String("on")).toBool();
        applyHolds();
        if (!m_paused) syncAll();
        pushState();
        reply({});
        return;
    }
    if (op == QLatin1String("settings")) {
        if (req.contains(QLatin1String("cacheGB"))) m_cacheGB = qBound(1, req.value(QLatin1String("cacheGB")).toInt(), 500);
        if (req.contains(QLatin1String("metered"))) {
            const QString m = req.value(QLatin1String("metered")).toString();
            if (m == QLatin1String("open") || m == QLatin1String("wait") || m == QLatin1String("normal")) m_meteredMode = m;
        }
        save();
        applyHolds();
        // The cache's size takes effect when the drives are mounted again
        if (req.contains(QLatin1String("cacheGB")))
            for (Drive &d : m_drives)
                if (d.mounted) unmount(d, [this, id = d.id] { if (Drive *x = drive(id)) mount(*x); });
        pushState();
        reply({});
        return;
    }
    if (op == QLatin1String("refresh")) {
        QString rel;
        Drive *d = driveForPath(req.value(QLatin1String("path")).toString(), &rel);
        if (d && d->mounted) {
            m_looked.insert(d->id + u'\n' + rel, now());
            if (m_online) refresh(*d, rel);
        }
        reply({});
        return;
    }
    if (op == QLatin1String("syncFolder")) {
        // "Go ahead": a kept folder's sync that stopped at bisync's safety check
        QString rel;
        Drive *d = driveForPath(req.value(QLatin1String("path")).toString(), &rel);
        if (!d) { reply({{"error", tr("This isn’t in a cloud drive.")}}); return; }
        for (int i = 0; i < d->kept.size(); ++i)
            if (rel == d->kept.at(i).path || rel.startsWith(d->kept.at(i).path + u'/')) {
                d->kept[i].force = req.value(QLatin1String("force")).toBool();
                m_syncQueue << qMakePair(d->id, i);
            }
        runNextSync();
        reply({});
        return;
    }
    if (op == QLatin1String("syncNow")) {
        syncAll();
        for (Drive &d : m_drives)
            if (d.mounted) { refresh(d, QString()); pollQuota(d); }
        reply({});
        return;
    }
    reply({{"error", QStringLiteral("unknown op ") + op}});
}

// ---- drives ----------------------------------------------------------------------------------------

void CloudsService::load()
{
    const QJsonObject o = readJson(drivesPath());
    m_drives.clear();
    for (const QJsonValue &v : o.value(QLatin1String("drives")).toArray()) {
        const QJsonObject j = v.toObject();
        Drive d;
        d.id = j.value(QLatin1String("id")).toString();
        if (d.id.isEmpty()) continue;
        d.account = j.value(QLatin1String("account")).toString();
        d.kind = j.value(QLatin1String("kind")).toString();
        d.name = j.value(QLatin1String("name")).toString();
        d.email = j.value(QLatin1String("email")).toString();
        d.server = j.value(QLatin1String("server")).toString();
        d.user = j.value(QLatin1String("user")).toString();
        d.on = j.value(QLatin1String("on")).toBool(true);
        d.experimental = j.value(QLatin1String("experimental")).toBool();
        d.sharedDrives = j.value(QLatin1String("sharedDrives")).toBool();
        d.created = j.value(QLatin1String("created")).toInteger();
        if (d.name.isEmpty() || d.name.contains(u'/') || d.name.startsWith(u'.')) d.name = kindLabel(d.kind) + u' ' + d.id;
        for (const QJsonValue &k : j.value(QLatin1String("kept")).toArray()) {
            KeptFolder f;
            f.path = k.toObject().value(QLatin1String("path")).toString();
            f.bytes = k.toObject().value(QLatin1String("bytes")).toInteger();
            f.files = k.toObject().value(QLatin1String("files")).toInteger();
            f.lastSync = k.toObject().value(QLatin1String("lastSync")).toInteger();
            f.resync = k.toObject().value(QLatin1String("resync")).toBool();
            f.state = f.resync ? QStringLiteral("fetching") : QStringLiteral("ok");
            if (!f.path.isEmpty() && !f.path.contains(QLatin1String(".."))) d.kept << f;
        }
        d.status = d.on ? QStringLiteral("starting") : QStringLiteral("off");
        m_drives << d;
    }
    const QJsonObject s = o.value(QLatin1String("settings")).toObject();
    m_cacheGB = s.value(QLatin1String("cacheGB")).toInt(10);
    m_cacheDays = s.value(QLatin1String("cacheDays")).toInt(30);
    m_meteredMode = s.value(QLatin1String("metered")).toString(QStringLiteral("open"));
}

void CloudsService::save() const
{
    QJsonArray drives;
    for (const Drive &d : m_drives) {
        QJsonArray kept;
        for (const KeptFolder &k : d.kept)
            kept.append(QJsonObject{{"path", k.path}, {"bytes", k.bytes}, {"files", k.files}, {"lastSync", k.lastSync}, {"resync", k.resync}});
        drives.append(QJsonObject{{"id", d.id}, {"account", d.account}, {"kind", d.kind}, {"name", d.name}, {"email", d.email},
                                  {"server", d.server}, {"user", d.user}, {"on", d.on}, {"experimental", d.experimental},
                                  {"sharedDrives", d.sharedDrives}, {"created", d.created}, {"kept", kept}});
    }
    QDir().mkpath(clouds::configDir());
    QFile::setPermissions(clouds::configDir(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    writeJson(drivesPath(), {{"version", 1}, {"drives", drives},
                             {"settings", QJsonObject{{"cacheGB", m_cacheGB}, {"cacheDays", m_cacheDays}, {"metered", m_meteredMode}}}});
    writeKeptList();
    const_cast<CloudsService *>(this)->updateFirewall();
}

// For Search (src/search): the kept folders' real local copies and where they show
void CloudsService::writeKeptList() const
{
    QJsonArray list;
    for (const Drive &d : m_drives)
        for (const KeptFolder &k : d.kept)
            list.append(QJsonObject{{"drive", d.id}, {"name", d.name}, {"local", d.keptRoot() + u'/' + k.path}, {"shown", d.mountPoint() + u'/' + k.path}});
    const QJsonObject o{{"version", 1}, {"kept", list}};
    if (readJson(clouds::keptListPath()) != o) writeJson(clouds::keptListPath(), o);
}

Drive *CloudsService::drive(const QString &id)
{
    for (Drive &d : m_drives)
        if (d.id == id) return &d;
    return nullptr;
}

Drive *CloudsService::driveForPath(const QString &path, QString *rel)
{
    const QString clean = QDir::cleanPath(path);
    for (Drive &d : m_drives) {
        const QString mp = d.mountPoint();
        if (clean == mp || clean.startsWith(mp + u'/')) {
            if (rel) *rel = clean.mid(mp.size() + 1);
            return &d;
        }
    }
    return nullptr;
}

void CloudsService::ensureEngine()
{
    if (m_rclone.running()) return;
    if (!Rclone::present()) {
        m_engineProblem = tr("Cloud drives’ engine isn’t on this computer (zirah-rclone).");
        for (Drive &d : m_drives) { d.status = QStringLiteral("error"); d.problem = m_engineProblem; }
        pushState();
        return;
    }
    // The settings file's key, made once and kept in the keyring
    auto &store = mail::SecretStore::instance();
    QByteArray key = store.read(QStringLiteral("engine"), QStringLiteral("config-key"));
    QFile conf(Rclone::configPath());
    const bool encrypted = conf.open(QIODevice::ReadOnly) && conf.read(200).contains("RCLONE_ENCRYPT_V0");
    conf.close();
    if (key.isEmpty() || !encrypted) {
        if (encrypted) {
            // The key is gone (keyring reset): the sign-ins can't be read; start afresh
            m_engineProblem = tr("The cloud drives’ sign-ins couldn’t be opened (their key isn’t in your keyring). Sign in again.");
            QFile::rename(Rclone::configPath(), Rclone::configPath() + QStringLiteral(".unreadable"));
            for (Drive &d : m_drives) { d.status = QStringLiteral("needs"); d.problem = m_engineProblem; }
        }
        QByteArray raw(32, Qt::Uninitialized);
        for (char &c : raw) c = char(QRandomGenerator::system()->bounded(256));
        key = raw.toBase64();
        QString why;
        if (!Rclone::makeEncryptedConfig(key, &why)) {
            m_engineProblem = why;
            pushState();
            return;
        }
        if (!store.write(QStringLiteral("engine"), QStringLiteral("config-key"), key)) {
            m_engineProblem = tr("The keyring didn’t take the cloud drives’ key.");
            pushState();
            return;
        }
    }
    m_rclone.start(key);
}

void CloudsService::mount(Drive &d)
{
    if (!m_rclone.running() || d.mounted || d.busy || !d.on) return;
    const QString mp = d.mountPoint();
    if (staleMount(mp)) QProcess::execute(QStringLiteral("fusermount3"), {QStringLiteral("-uz"), mp});
    QDir().mkpath(mp);
    QDir().mkpath(d.keptRoot());
    for (const KeptFolder &k : d.kept) QDir().mkpath(d.keptRoot() + u'/' + k.path);
    if (isMountPoint(mp)) {
        // Mounted by an earlier engine that's still there: take it as it is
        d.mounted = true;
    } else if (!QDir(mp).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden)) {
        d.status = QStringLiteral("error");
        d.problem = tr("~/Clouds/%1 has files in it, so the drive can’t open there. Move them out and turn the drive on again.").arg(d.name);
        pushState();
        return;
    }
    if (d.mounted) { d.status = QStringLiteral("ok"); pushState(); return; }
    d.busy = true;
    const QString id = d.id;
    const QJsonObject params{
        {"fs", d.view() + u':'}, {"mountPoint", mp}, {"mountType", "mount"},
        {"vfs_cache_mode", "full"}, {"vfs_cache_max_age", QString::number(m_cacheDays * 24) + u'h'},
        {"vfs_cache_max_size", QString::number(m_cacheGB) + u'G'}, {"vfs_cache_min_free_space", "1G"},
        {"vfs_write_back", "5s"}, {"vfs_cache_poll_interval", "1m"},
        // Listings stay while offline; zirah-clouds refreshes what Files shows
        {"dir_cache_time", "8760h"}, {"poll_interval", "1m"},
        {"attr_timeout", "1s"}, {"volname", d.name}, {"devname", "zirah-clouds:" + d.id},
    };
    m_rclone.call(QStringLiteral("mount/mount"), params, [this, id](const QJsonObject &, const QString &error) {
        Drive *d = drive(id);
        if (!d) return;
        d->busy = false;
        if (!error.isEmpty()) {
            d->status = QStringLiteral("error");
            d->problem = tr("The drive couldn’t open: %1").arg(error);
            pushState();
            return;
        }
        d->mounted = true;
        d->status = QStringLiteral("ok");
        d->problem.clear();
        pollQuota(*d);
        scanConflicts(*d);
        // Kept folders still fetching (or never synced) go first
        for (int i = 0; i < d->kept.size(); ++i)
            if (d->kept.at(i).resync) m_syncQueue << qMakePair(id, i);
        runNextSync();
        pushState();
    }, 60000);
}

void CloudsService::unmount(Drive &d, std::function<void()> then)
{
    const QString mp = d.mountPoint();
    d.mounted = false;
    if (!m_rclone.running()) {
        if (isMountPoint(mp) || staleMount(mp)) QProcess::execute(QStringLiteral("fusermount3"), {QStringLiteral("-uz"), mp});
        if (then) then();
        return;
    }
    m_rclone.call(QStringLiteral("mount/unmount"), {{"mountPoint", mp}}, [mp, then](const QJsonObject &, const QString &error) {
        if (!error.isEmpty() && (isMountPoint(mp) || staleMount(mp)))
            QProcess::execute(QStringLiteral("fusermount3"), {QStringLiteral("-uz"), mp});
        if (then) then();
    }, 30000);
}

QString CloudsService::uniqueName(const QString &wanted) const
{
    QString base = wanted;
    base.replace(u'/', u'-');
    if (base.startsWith(u'.')) base.remove(0, 1);
    if (base.isEmpty()) base = QStringLiteral("Cloud drive");
    QString name = base;
    for (int n = 2;; ++n) {
        const bool taken = std::any_of(m_drives.cbegin(), m_drives.cend(), [&](const Drive &d) { return d.name == name; })
                           || QFileInfo::exists(clouds::mountRoot() + u'/' + name);
        if (!taken) return name;
        name = base + QStringLiteral(" %1").arg(n);
    }
}

// A new drive: its rclone remotes (the service, then the union the mount
// shows), checked by asking how full it is, then remembered and opened
void CloudsService::createDrive(Drive d, const QJsonObject &params, const QString &secret, Reply reply)
{
    if (!m_rclone.running()) {
        ensureEngine();
        if (!m_rclone.running()) {
            // Starting takes a moment; try again when it's up
            QPointer<CloudsService> self(this);
            auto once = std::make_shared<QMetaObject::Connection>();
            *once = connect(&m_rclone, &Rclone::ready, this, [self, once, d, params, secret, reply] {
                QObject::disconnect(*once);
                if (self) self->createDrive(d, params, secret, reply);
            });
            QTimer::singleShot(20000, this, [this, once, reply] {
                if (!*once) return;
                if (QObject::disconnect(*once)) reply({{"error", m_engineProblem.isEmpty() ? tr("The cloud engine didn’t start.") : m_engineProblem}});
            });
            return;
        }
    }
    if (d.id.isEmpty()) d.id = randomId();
    // Does it answer? Then the union the mount shows, and the drive is added
    auto finish = [this, d, secret, reply]() mutable {
        m_rclone.call(QStringLiteral("operations/about"), {{"fs", d.remote() + u':'}}, [this, d, secret, reply](const QJsonObject &about, const QString &error) mutable {
            const bool noQuota = error.contains(QLatin1String("about"), Qt::CaseInsensitive) && error.contains(QLatin1String("support"), Qt::CaseInsensitive);
            if (!error.isEmpty() && !noQuota) {
                m_rclone.call(QStringLiteral("config/delete"), {{"name", d.remote()}}, [](const QJsonObject &, const QString &) {});
                QString why = error;
                if (why.contains(QLatin1String("401")) || why.contains(QLatin1String("Unauthorized"), Qt::CaseInsensitive))
                    why = tr("The name or password wasn’t accepted.");
                else if (why.contains(u'<'))   // a web page instead of WebDAV's answer
                    why = tr("it isn’t a WebDAV server, or that isn’t its WebDAV address (%1)").arg(why.section(QStringLiteral(": "), -1).left(80));
                reply({{"error", tr("The drive didn’t answer: %1").arg(why)}});
                return;
            }
            d.quota = about;
            d.lastAbout = now();
            QDir().mkpath(d.keptRoot());
            const QString upstreams = u'"' + d.keptRoot() + QStringLiteral(":nc\" ") + d.remote() + u':';
            QJsonObject u{{"name", d.view()}, {"type", "union"},
                          {"parameters", QJsonObject{{"upstreams", upstreams}, {"action_policy", "epff"}, {"create_policy", "epff"},
                                                     {"search_policy", "ff"}, {"cache_time", "120"}}},
                          {"opt", QJsonObject{{"nonInteractive", true}}}};
            m_rclone.call(QStringLiteral("config/create"), u, [this, d, secret, reply](const QJsonObject &, const QString &error) mutable {
                if (!error.isEmpty()) {
                    reply({{"error", tr("The drive couldn’t be set up: %1").arg(error)}});
                    return;
                }
                if (!secret.isEmpty()) mail::SecretStore::instance().write(d.id, QStringLiteral("password"), secret.toUtf8());
                d.name = uniqueName(d.name.isEmpty() ? kindLabel(d.kind) : d.name);
                d.created = now();
                d.on = true;
                d.status = QStringLiteral("starting");
                m_drives << d;
                Drive &added = m_drives.last();
                linkAccount(added);
                save();
                mount(added);
                pushState();
                reply({{"drive", added.id}, {"name", added.name}, {"mount", added.mountPoint()}});
            });
        }, 60000);
    };
    // iCloud's remote is made while signing in (its two-factor questions)
    if (params.value(QLatin1String("existing")).toBool()) { finish(); return; }
    const QString type = params.value(QLatin1String("type")).toString();
    QJsonObject create{{"name", d.remote()}, {"type", type}, {"parameters", params.value(QLatin1String("parameters"))},
                       {"opt", QJsonObject{{"obscure", true}, {"nonInteractive", true}}}};
    m_rclone.call(QStringLiteral("config/create"), create, [this, d, reply, finish](const QJsonObject &out, const QString &error) mutable {
        const QString err = !error.isEmpty() ? error : out.value(QLatin1String("Error")).toString();
        if (!err.isEmpty()) {
            m_rclone.call(QStringLiteral("config/delete"), {{"name", d.remote()}}, [](const QJsonObject &, const QString &) {});
            reply({{"error", tr("The service didn’t take the sign-in: %1").arg(err)}});
            return;
        }
        finish();
    }, 120000);
}

void CloudsService::removeDrive(const QString &id, Reply reply)
{
    Drive *d = drive(id);
    if (!d) { reply({{"error", tr("There’s no such drive.")}}); return; }
    const Drive copy = *d;
    // Nextcloud: hand the app password back (the server forgets it)
    if (copy.kind == QLatin1String("nextcloud") && m_online) {
        QNetworkRequest r = serverRequest(copy, QStringLiteral("/ocs/v2.php/core/apppassword"));
        QNetworkReply *nr = m_net.deleteResource(r);
        connect(nr, &QNetworkReply::finished, nr, &QObject::deleteLater);
    }
    unmount(*d, [this, copy, reply] {
        m_rclone.call(QStringLiteral("config/delete"), {{"name", copy.view()}}, [](const QJsonObject &, const QString &) {});
        m_rclone.call(QStringLiteral("config/delete"), {{"name", copy.remote()}}, [](const QJsonObject &, const QString &) {});
        mail::SecretStore::instance().removeAccount(copy.id);
        // The kept copies (the service has them), this drive's cache and sync state
        QDir(clouds::dataDir() + u'/' + copy.id).removeRecursively();
        QDir(clouds::cacheDir() + QStringLiteral("/vfs/") + copy.view()).removeRecursively();
        QDir(clouds::cacheDir() + QStringLiteral("/vfsMeta/") + copy.view()).removeRecursively();
        QDir(clouds::stateDir() + u'/' + copy.id).removeRecursively();
        QDir().rmdir(copy.mountPoint());
        for (int i = 0; i < m_drives.size(); ++i)
            if (m_drives.at(i).id == copy.id) { m_drives.removeAt(i); break; }
        m_syncQueue.erase(std::remove_if(m_syncQueue.begin(), m_syncQueue.end(), [&](const auto &p) { return p.first == copy.id; }), m_syncQueue.end());
        unlinkAccount(copy);
        save();
        watchKeptFolders();
        pushState();
        reply({});
    });
}

// The Accounts page's list (src/pim/core/accountsfile.h): the drive's
// account gets a "files" part; Dropbox and plain WebDAV are accounts of
// their own (files only)
void CloudsService::linkAccount(Drive &d)
{
    QString accountId = d.account;
    pim::changeAccounts([&](QJsonArray &accounts) {
        int at = -1;
        for (int i = 0; i < accounts.size(); ++i) {
            const QJsonObject a = accounts.at(i).toObject();
            if (!accountId.isEmpty() && a.value(QLatin1String("id")).toString() == accountId) { at = i; break; }
        }
        if (at < 0 && accountId.isEmpty()) {
            // The same address and kind already there (Mail, Calendar): join it
            for (int i = 0; i < accounts.size(); ++i) {
                const QJsonObject a = accounts.at(i).toObject();
                const QString kind = a.value(QLatin1String("kind")).toString();
                const bool sameKind = kind == d.kind || (d.kind == QLatin1String("nextcloud") && kind == QLatin1String("caldav"));
                const QString server = a.value(QLatin1String("dav")).toObject().value(QLatin1String("server")).toString();
                const bool sameWho = (!d.email.isEmpty() && a.value(QLatin1String("email")).toString().compare(d.email, Qt::CaseInsensitive) == 0)
                                     || (!d.server.isEmpty() && !server.isEmpty() && QUrl(server).host() == QUrl(d.server).host()
                                         && a.value(QLatin1String("dav")).toObject().value(QLatin1String("username")).toString() == d.user);
                if (sameKind && sameWho) { at = i; break; }
            }
        }
        QJsonObject a = at >= 0 ? accounts.at(at).toObject() : QJsonObject{};
        if (at < 0) {
            a.insert(QStringLiteral("id"), accountId.isEmpty() ? pim::newAccountId() : accountId);
            a.insert(QStringLiteral("kind"), d.kind == QLatin1String("microsoft") ? QStringLiteral("microsoft") : d.kind);
            a.insert(QStringLiteral("email"), d.email.isEmpty() ? (d.user.isEmpty() ? QUrl(d.server).host() : d.user + u'@' + QUrl(d.server).host()) : d.email);
            a.insert(QStringLiteral("label"), kindLabel(d.kind));
            if (!d.server.isEmpty()) a.insert(QStringLiteral("dav"), QJsonObject{{"server", d.server}, {"username", d.user}});
        }
        QJsonObject files{{"on", d.on}, {"drive", d.id}, {"name", d.name}};
        if (d.experimental) files.insert(QStringLiteral("experimental"), true);
        a.insert(QStringLiteral("files"), files);
        accountId = a.value(QLatin1String("id")).toString();
        if (at >= 0) accounts.replace(at, a);
        else accounts.append(a);
        return true;
    });
    if (d.account != accountId) {
        d.account = accountId;
        save();
    }
}

void CloudsService::unlinkAccount(const Drive &d)
{
    pim::changeAccounts([&](QJsonArray &accounts) {
        for (int i = 0; i < accounts.size(); ++i) {
            QJsonObject a = accounts.at(i).toObject();
            if (a.value(QLatin1String("id")).toString() != d.account) continue;
            const QString kind = a.value(QLatin1String("kind")).toString();
            const bool filesOnly = kind == QLatin1String("dropbox") || kind == QLatin1String("webdav")
                                   || (!a.value(QLatin1String("mail")).toObject().value(QLatin1String("present")).toBool()
                                       && !a.value(QLatin1String("calendar")).toObject().value(QLatin1String("on")).toBool()
                                       && !a.value(QLatin1String("contacts")).toObject().value(QLatin1String("on")).toBool()
                                       && !a.contains(QLatin1String("mail")));
            if (filesOnly) accounts.removeAt(i);
            else {
                a.remove(QStringLiteral("files"));
                accounts.replace(i, a);
            }
            return true;
        }
        return false;
    });
}

void CloudsService::watchAccounts()
{
    const QString dir = QFileInfo(pim::accountsPath()).absolutePath();
    QDir().mkpath(dir);
    m_accountsWatch.addPath(dir);
    if (QFile::exists(pim::accountsPath())) m_accountsWatch.addPath(pim::accountsPath());
    auto changed = [this] {
        if (QFile::exists(pim::accountsPath()) && !m_accountsWatch.files().contains(pim::accountsPath())) m_accountsWatch.addPath(pim::accountsPath());
        accountsChanged();
    };
    connect(&m_accountsWatch, &QFileSystemWatcher::fileChanged, this, changed);
    connect(&m_accountsWatch, &QFileSystemWatcher::directoryChanged, this, changed);
}

// An account removed on the Accounts page takes its drive with it; its
// Files switch turned off unmounts the drive
void CloudsService::accountsChanged()
{
    const QJsonArray accounts = pim::readAccounts();
    QStringList gone;
    for (Drive &d : m_drives) {
        if (d.account.isEmpty()) continue;
        const QJsonObject a = pim::findAccount(accounts, d.account);
        if (a.isEmpty()) { gone << d.id; continue; }
        const QJsonObject files = a.value(QLatin1String("files")).toObject();
        if (files.isEmpty()) continue;   // (another program saved over it; leave it)
        const bool on = files.value(QLatin1String("on")).toBool(true);
        if (on != d.on) {
            d.on = on;
            save();
            if (on) { d.status = QStringLiteral("starting"); ensureEngine(); mount(d); }
            else { unmount(d); d.status = QStringLiteral("off"); }
            pushState();
        }
    }
    for (const QString &id : gone) removeDrive(id, [](const QJsonObject &) {});
}

// ---- keeping folders ------------------------------------------------------------------------------

void CloudsService::keep(const QString &path, Reply reply)
{
    QString rel;
    Drive *d = driveForPath(path, &rel);
    if (!d || rel.isEmpty()) { reply({{"error", tr("Only folders in a cloud drive can be kept.")}}); return; }
    if (!QFileInfo(path).isDir()) { reply({{"error", tr("Only folders can be kept; a file is kept with its folder.")}}); return; }
    for (const KeptFolder &k : d->kept) {
        if (rel == k.path || rel.startsWith(k.path + u'/')) { reply({{"error", tr("This folder is already kept on this computer.")}}); return; }
    }
    // A folder inside it that's kept already: that one joins this one
    QList<KeptFolder> kept;
    for (const KeptFolder &k : d->kept)
        if (!k.path.startsWith(rel + u'/')) kept << k;
    KeptFolder f;
    f.path = rel;
    f.state = QStringLiteral("fetching");
    f.resync = true;
    kept << f;
    d->kept = kept;
    QDir().mkpath(d->keptRoot() + u'/' + rel);
    save();
    watchKeptFolders();
    m_syncQueue << qMakePair(d->id, int(d->kept.size() - 1));
    runNextSync();
    pushState();
    reply({});
}

void CloudsService::unkeep(const QString &path, Reply reply)
{
    QString rel;
    Drive *d = driveForPath(path, &rel);
    if (!d) { reply({{"error", tr("This isn’t in a cloud drive.")}}); return; }
    int at = -1;
    for (int i = 0; i < d->kept.size(); ++i)
        if (d->kept.at(i).path == rel) at = i;
    if (at < 0) { reply({{"error", tr("This folder isn’t kept on this computer.")}}); return; }
    const QString id = d->id;
    const bool first = d->kept.at(at).resync;
    auto drop = [this, id, rel, reply] {
        Drive *d = drive(id);
        if (!d) { reply({}); return; }
        for (int i = 0; i < d->kept.size(); ++i)
            if (d->kept.at(i).path == rel) { d->kept.removeAt(i); break; }
        // The local copy goes; the files stay at the service (and in the cache while used)
        QDir(d->keptRoot() + u'/' + rel).removeRecursively();
        QDir dir(d->keptRoot());
        for (QString p = QFileInfo(d->keptRoot() + u'/' + rel).path(); p.startsWith(d->keptRoot() + u'/'); p = QFileInfo(p).path())
            if (!dir.rmdir(p)) break;
        m_syncQueue.erase(std::remove_if(m_syncQueue.begin(), m_syncQueue.end(), [&](const auto &q) { return q.first == id; }), m_syncQueue.end());
        save();
        watchKeptFolders();
        if (d->mounted) refresh(*d, rel);
        scanConflicts(*d);
        pushState();
        reply({});
    };
    // Changes made here go up first (nothing to send if it never finished fetching)
    if (first || !d->mounted || !m_online) { drop(); return; }
    syncKept(*d, at, drop);
}

void CloudsService::syncAll()
{
    if (m_paused || !m_online) return;
    if (m_metered && m_meteredMode != QLatin1String("normal")) return;
    for (const Drive &d : m_drives) {
        if (!d.mounted) continue;
        for (int i = 0; i < d.kept.size(); ++i) m_syncQueue << qMakePair(d.id, i);
    }
    runNextSync();
}

void CloudsService::runNextSync()
{
    if (m_syncing) return;
    while (!m_syncQueue.isEmpty()) {
        const auto [id, index] = m_syncQueue.takeFirst();
        Drive *d = drive(id);
        if (!d || !d->mounted || index >= d->kept.size()) continue;
        if (m_paused || !m_online || (m_metered && m_meteredMode != QLatin1String("normal"))) {
            m_syncQueue.clear();
            return;
        }
        m_syncing = true;   // (held while the probe answers)
        probe(*d, [this, id, index](bool ok) {
            m_syncing = false;
            Drive *d = drive(id);
            if (!d || index >= d->kept.size()) { runNextSync(); return; }
            if (!ok) {
                // Unreachable: this drive's folders wait until it's back (setReachable queues them)
                m_syncQueue.erase(std::remove_if(m_syncQueue.begin(), m_syncQueue.end(), [&](const auto &q) { return q.first == id; }), m_syncQueue.end());
                runNextSync();
                return;
            }
            syncKept(*d, index, [this] { QTimer::singleShot(0, this, &CloudsService::runNextSync); });
        });
        return;
    }
}

// One kept folder, both ways (rclone bisync). The first time compares both
// sides afresh (--resync, the newer copy of each file wins: the local folder
// is empty then, so everything comes down).
void CloudsService::syncKept(Drive &d, int index, std::function<void()> then)
{
    KeptFolder &k = d.kept[index];
    if (m_syncing && !then) return;
    m_syncing = true;
    const QString id = d.id, path = k.path;
    const bool resync = k.resync;
    k.state = resync ? QStringLiteral("fetching") : QStringLiteral("syncing");
    k.done = 0;
    k.total = 0;
    d.status = QStringLiteral("syncing");
    pushState();
    const QString work = clouds::stateDir() + u'/' + d.id + QStringLiteral("/bisync");
    QDir().mkpath(work);
    QJsonObject params{
        {"path1", d.keptRoot() + u'/' + path}, {"path2", d.remote() + u':' + path},
        {"workdir", work}, {"createEmptySrcDirs", true}, {"resilient", true}, {"recover", true},
        {"compare", "size,modtime"}, {"conflictResolve", "none"}, {"conflictLoser", "num"}, {"conflictSuffix", "conflict"},
        {"maxLock", "2m"}, {"_async", true},
        {"_config", QJsonObject{{"SuffixKeepExtension", true}}},
    };
    if (resync) {
        params.insert(QStringLiteral("resync"), true);
        params.insert(QStringLiteral("resyncMode"), QStringLiteral("newer"));
    }
    // bisync stops when over half the files would be deleted; a small
    // folder (a few files) or a change Zirah made itself goes ahead
    if (k.force || (k.files > 0 && k.files < 20)) params.insert(QStringLiteral("force"), true);
    m_rclone.call(QStringLiteral("sync/bisync"), params, [this, id, path, then](const QJsonObject &out, const QString &error) {
        auto finish = [this, id, path, then](const QString &problem, bool needResync) {
            m_syncing = false;
            if (Drive *d = drive(id)) {
                for (KeptFolder &k : d->kept) {
                    if (k.path != path) continue;
                    k.job = 0;
                    if (problem.isEmpty()) {
                        k.state = QStringLiteral("ok");
                        k.problem.clear();
                        k.resync = false;
                        k.force = false;
                        k.lastSync = now();
                        d->lastSync = k.lastSync;
                        // How much the local copy holds now
                        qint64 bytes = 0, files = 0;
                        QDirIterator it(d->keptRoot() + u'/' + k.path, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
                        while (it.hasNext()) { it.next(); bytes += it.fileInfo().size(); ++files; }
                        k.bytes = bytes;
                        k.files = files;
                    } else if (problem.contains(QLatin1String("too many deletes"))) {
                        k.state = QStringLiteral("error");
                        k.problem = tr("Many files were deleted on one side at once, so Files hasn’t deleted them on the other side yet.");
                        k.force = false;
                    } else {
                        k.state = QStringLiteral("error");
                        k.problem = problem;
                        if (needResync) k.resync = true;
                    }
                }
                if (d->status == QLatin1String("syncing")) d->status = QStringLiteral("ok");
                scanConflicts(*d);
                if (d->mounted) refresh(*d, path);
                save();
                pollQuota(*d);
            }
            pushState();
            if (then) then();
        };
        if (!error.isEmpty()) { finish(error, false); return; }
        const int job = out.value(QLatin1String("jobid")).toInt();
        if (Drive *d = drive(id))
            for (KeptFolder &k : d->kept)
                if (k.path == path) k.job = job;
        // Follow the job: its progress (bytes) and its end
        auto *timer = new QTimer(this);
        timer->setInterval(1500);
        connect(timer, &QTimer::timeout, this, [this, timer, job, id, path, finish] {
            m_rclone.call(QStringLiteral("core/stats"), {{"group", QStringLiteral("job/%1").arg(job)}}, [this, id, path](const QJsonObject &s, const QString &) {
                if (Drive *d = drive(id))
                    for (KeptFolder &k : d->kept)
                        if (k.path == path) {
                            k.done = s.value(QLatin1String("bytes")).toInteger();
                            k.total = qMax(k.done, s.value(QLatin1String("totalBytes")).toInteger());
                        }
                pushState();
            });
            m_rclone.call(QStringLiteral("job/status"), {{"jobid", job}}, [this, timer, id, path, finish](const QJsonObject &j, const QString &error) {
                if (!error.isEmpty() || !j.value(QLatin1String("finished")).toBool()) return;
                timer->stop();
                timer->deleteLater();
                if (Drive *d = drive(id))
                    for (const KeptFolder &k : std::as_const(d->kept))
                        if (k.path == path) countTraffic(*d, 0, k.done);
                const QString err = j.value(QLatin1String("error")).toString();
                const bool needResync = err.contains(QLatin1String("--resync")) || err.contains(QLatin1String("cannot find prior"));
                if (j.value(QLatin1String("success")).toBool()) { finish(QString(), false); return; }
                // Failed because the service went away? Then the folder only waits (not "needs you")
                Drive *d = drive(id);
                if (!d) { finish(err, needResync); return; }
                probe(*d, [this, id, path, err, needResync, finish](bool ok) {
                    if (ok) { finish(err.isEmpty() ? tr("The sync didn’t finish.") : err, needResync); return; }
                    m_syncing = false;
                    if (Drive *x = drive(id))
                        for (KeptFolder &k : x->kept)
                            if (k.path == path) { k.state = QStringLiteral("ok"); k.job = 0; k.problem.clear(); }
                    pushState();
                    QTimer::singleShot(0, this, &CloudsService::runNextSync);
                }, true);
            });
        });
        timer->start();
    }, 30000);
}

// "Changed in two places": bisync kept both, as <name>.conflict1<.ext> (this
// computer's) and <name>.conflict2<.ext> (the service's)
void CloudsService::scanConflicts(Drive &d)
{
    QJsonArray list;
    for (const KeptFolder &k : d.kept) {
        const QString root = d.keptRoot() + u'/' + k.path;
        QDirIterator it(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString p = it.next();
            const auto [original, n] = clouds::conflictOf(it.fileName());
            if (n != 1) continue;
            const QString dir = QFileInfo(p).path();
            const QFileInfo mine(p);
            QString theirsName = it.fileName();
            theirsName.replace(QStringLiteral(".conflict1"), QStringLiteral(".conflict2"));
            const QFileInfo theirs(dir + u'/' + theirsName);
            const QString rel = dir.mid(d.keptRoot().size() + 1);
            list.append(QJsonObject{
                {"path", d.mountPoint() + u'/' + rel + u'/' + original}, {"name", original},
                {"mine", d.mountPoint() + u'/' + rel + u'/' + it.fileName()},
                {"theirs", theirs.exists() ? d.mountPoint() + u'/' + rel + u'/' + theirsName : QString()},
                {"mineSize", mine.size()}, {"mineTime", mine.lastModified().toSecsSinceEpoch()},
                {"theirsSize", theirs.exists() ? theirs.size() : 0}, {"theirsTime", theirs.exists() ? theirs.lastModified().toSecsSinceEpoch() : 0},
            });
        }
    }
    d.conflicts = list;
}

void CloudsService::resolve(const QString &path, const QString &how, Reply reply)
{
    QString rel;
    Drive *d = driveForPath(path, &rel);
    if (!d) { reply({{"error", tr("This isn’t in a cloud drive.")}}); return; }
    QJsonObject c;
    for (const QJsonValue &v : std::as_const(d->conflicts))
        if (v.toObject().value(QLatin1String("path")).toString() == path || v.toObject().value(QLatin1String("mine")).toString() == path
            || v.toObject().value(QLatin1String("theirs")).toString() == path)
            c = v.toObject();
    if (c.isEmpty()) { reply({{"error", tr("This file isn’t changed in two places any more.")}}); return; }
    // The local copies (the mount shows these; changes go up with the next sync)
    auto local = [d](const QString &shown) { return d->keptRoot() + shown.mid(d->mountPoint().size()); };
    const QString original = local(c.value(QLatin1String("path")).toString());
    const QString mine = local(c.value(QLatin1String("mine")).toString());
    const QString theirs = c.value(QLatin1String("theirs")).toString().isEmpty() ? QString() : local(c.value(QLatin1String("theirs")).toString());
    bool ok = true;
    if (how == QLatin1String("both")) {
        // Theirs takes the name; mine becomes "<name> (Alex's copy).ext"
        const QFileInfo o(original);
        const QString who = firstName();
        const QString copy = o.path() + u'/' + o.completeBaseName()
                             + (who.isEmpty() ? tr(" (copy from this computer)") : tr(" (%1’s copy)").arg(who))
                             + (o.suffix().isEmpty() ? QString() : u'.' + o.suffix());
        ok = QFile::rename(mine, copy) && (theirs.isEmpty() || QFile::rename(theirs, original));
    } else if (how == QLatin1String("mine")) {
        ok = (theirs.isEmpty() || QFile::remove(theirs)) && QFile::rename(mine, original);
    } else if (how == QLatin1String("theirs")) {
        ok = QFile::remove(mine) && (theirs.isEmpty() || QFile::rename(theirs, original));
    } else {
        reply({{"error", QStringLiteral("how: both, mine or theirs")}});
        return;
    }
    if (!ok) { reply({{"error", tr("The files couldn’t be renamed.")}}); return; }
    scanConflicts(*d);
    for (int i = 0; i < d->kept.size(); ++i)
        if (rel == d->kept.at(i).path || rel.startsWith(d->kept.at(i).path + u'/')) {
            d->kept[i].force = true;
            m_syncQueue << qMakePair(d->id, i);
        }
    runNextSync();
    pushState();
    reply({});
}

void CloudsService::watchKeptFolders()
{
    if (!m_keptWatch.directories().isEmpty()) m_keptWatch.removePaths(m_keptWatch.directories());
    QStringList dirs;
    for (const Drive &d : m_drives)
        for (const KeptFolder &k : d.kept) {
            const QString root = d.keptRoot() + u'/' + k.path;
            dirs << root;
            QDirIterator it(root, QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden, QDirIterator::Subdirectories);
            while (it.hasNext() && dirs.size() < 2000) dirs << it.next();
        }
    if (!dirs.isEmpty()) m_keptWatch.addPaths(dirs);
}

// ---- what's moving ---------------------------------------------------------------------------------

void CloudsService::poll()
{
    if (!m_rclone.running()) return;
    for (Drive &d : m_drives) {
        if (!d.mounted) continue;
        const QString id = d.id;
        m_rclone.call(QStringLiteral("vfs/queue"), {{"fs", d.view() + u':'}}, [this, id](const QJsonObject &o, const QString &error) {
            Drive *d = drive(id);
            if (!d || !error.isEmpty()) return;
            const QJsonArray queue = o.value(QLatin1String("queue")).toArray();
            QHash<QString, qint64> now;
            for (const QJsonValue &v : queue) now.insert(v.toObject().value(QLatin1String("name")).toString(), v.toObject().value(QLatin1String("size")).toInteger());
            // What left the queue went up
            qint64 up = 0;
            bool keptTouched = false;
            for (auto it = d->queued.cbegin(); it != d->queued.cend(); ++it) {
                if (now.contains(it.key())) continue;
                up += it.value();
                for (const KeptFolder &k : d->kept)
                    if (it.key().startsWith(k.path + u'/')) { m_keptDirty.insert(d->id + u'\n' + k.path); keptTouched = true; }
            }
            if (up) countTraffic(*d, up, 0);
            if (keptTouched) m_keptSoon.start();   // a new file in a kept folder went up: bring it down there
            const bool changed = d->queue != queue;
            d->queued = now;
            d->queue = queue;
            // Every 3 s while something goes up; else a look now and then (a
            // file that's written waits 5 s before it goes up anyway)
            const bool moving = std::any_of(m_drives.cbegin(), m_drives.cend(), [](const Drive &x) { return x.mounted && !x.queue.isEmpty(); });
            if (const int every = moving ? 3000 : 12000; every != m_pollTimer.interval()) m_pollTimer.setInterval(every);
            if (changed) {
                applyHolds();
                pushState();
            }
        }, 10000);
        m_rclone.call(QStringLiteral("vfs/stats"), {{"fs", d.view() + u':'}}, [this, id](const QJsonObject &o, const QString &error) {
            Drive *d = drive(id);
            if (!d || !error.isEmpty()) return;
            const QJsonObject cache = o.value(QLatin1String("diskCache")).toObject();
            const qint64 bytes = cache.value(QLatin1String("bytesUsed")).toInteger();
            const int errored = cache.value(QLatin1String("erroredFiles")).toInt();
            if (bytes > d->cacheBytes) countTraffic(*d, 0, bytes - d->cacheBytes);
            if (bytes != d->cacheBytes || errored != d->erroredFiles) {
                d->cacheBytes = bytes;
                d->erroredFiles = errored;
                pushState();
            }
        }, 10000);
        if (now() - d.lastAbout > 600) pollQuota(d);
    }
}

void CloudsService::pollQuota(Drive &d)
{
    if (!m_rclone.running() || !m_online) return;
    d.lastAbout = now();
    const QString id = d.id;
    probe(d, [this, id](bool ok) { if (Drive *x = drive(id); ok && x) aboutNow(*x); });
}

void CloudsService::aboutNow(Drive &d)
{
    const QString id = d.id;
    m_rclone.call(QStringLiteral("operations/about"), {{"fs", d.remote() + u':'}, {"_config", QJsonObject{{"LowLevelRetries", 2}}}}, [this, id](const QJsonObject &o, const QString &error) {
        Drive *d = drive(id);
        if (!d) return;
        if (!error.isEmpty() && (error.contains(QLatin1String("not supported"), Qt::CaseInsensitive) || error.contains(QLatin1String("doesn't support"), Qt::CaseInsensitive))) {
            // A server that doesn't say how full it is (plain WebDAV): no bar, and that's all
            d->quota = QJsonObject();
            if (d->status == QLatin1String("starting")) d->status = QStringLiteral("ok");
            pushState();
            return;
        }
        if (!error.isEmpty()) {
            if (error.contains(QLatin1String("401")) || error.contains(QLatin1String("invalid_grant")) || error.contains(QLatin1String("Unauthorized"), Qt::CaseInsensitive)) {
                d->status = QStringLiteral("needs");
                d->problem = d->kind == QLatin1String("icloud") ? tr("Apple asks for your Apple ID password and approval again (every 30 days).")
                                                                : tr("The service asks you to sign in again.");
            } else if (d->status == QLatin1String("ok")) {
                d->status = QStringLiteral("offline");
                d->problem = tr("Can’t reach %1 right now. Kept and fetched files still open; changes wait.").arg(d->server.isEmpty() ? kindLabel(d->kind) : QUrl(d->server).host());
            }
            pushState();
            return;
        }
        d->quota = o;
        if (d->status == QLatin1String("offline") || d->status == QLatin1String("starting")) {
            d->status = QStringLiteral("ok");
            d->problem.clear();
        }
        pushState();
    }, 60000);
}

void CloudsService::refresh(Drive &d, const QString &rel)
{
    if (!m_rclone.running() || !d.mounted) return;
    const QString id = d.id;
    // Asked fresh: rclone's union lists what it can reach, so a listing read
    // while the service is away would show only the kept folders until the next one
    probe(d, [this, id, rel](bool ok) {
        Drive *x = drive(id);
        if (ok && x && x->mounted) refreshNow(*x, rel);
    }, true);
}

void CloudsService::refreshNow(Drive &d, const QString &rel)
{
    // One quick try: a listing that waits holds the folder for every app
    QJsonObject params{{"fs", d.view() + u':'}, {"recursive", "false"}, {"_config", QJsonObject{{"LowLevelRetries", 1}}}};
    if (!rel.isEmpty()) params.insert(QStringLiteral("dir"), rel);
    const QString id = d.id;
    m_rclone.call(QStringLiteral("vfs/refresh"), params, [this, id](const QJsonObject &o, const QString &error) {
        Drive *d = drive(id);
        if (!d) return;
        const QJsonObject result = o.value(QLatin1String("result")).toObject();
        bool failed = !error.isEmpty();
        for (auto it = result.begin(); it != result.end(); ++it)
            if (it.value().toString() != QLatin1String("OK") && !it.value().toString().contains(QLatin1String("not exist"))) failed = true;
        if (failed && d->status == QLatin1String("ok")) {
            d->status = QStringLiteral("offline");
            d->problem = tr("Can’t reach %1 right now. Kept and fetched files still open; changes wait.").arg(d->server.isEmpty() ? kindLabel(d->kind) : QUrl(d->server).host());
            pushState();
        } else if (!failed && d->status == QLatin1String("offline")) {
            d->status = QStringLiteral("ok");
            d->problem.clear();
            pushState();
        }
    }, 60000);
}

// Online: a default route (IPv4 or IPv6). Metered: Zirah's security service
// says so for the network in use (Control Panel › Network), as Downloads reads it
void CloudsService::checkNetwork()
{
    bool online = false;
    QFile r(QStringLiteral("/proc/net/route"));
    if (r.open(QIODevice::ReadOnly))
        for (const QByteArray &line : r.readAll().split('\n')) {
            const QList<QByteArray> f = line.simplified().split(' ');
            if (f.size() > 2 && f.at(1) == "00000000" && f.at(0) != "Iface") { online = true; break; }
        }
    if (!online) {
        QFile r6(QStringLiteral("/proc/net/ipv6_route"));
        if (r6.open(QIODevice::ReadOnly))
            for (const QByteArray &line : r6.readAll().split('\n')) {
                const QList<QByteArray> f = line.simplified().split(' ');
                if (f.size() > 9 && f.at(0) == "00000000000000000000000000000000" && f.at(1) == "00" && f.at(9) != "lo") { online = true; break; }
            }
    }
    if (qEnvironmentVariableIsSet("ZIRAH_CLOUDS_ALWAYS_ONLINE")) online = true;   // tests on a machine without a route
    bool metered = false;
    QString name;
    const QString mark = qEnvironmentVariable("XDG_RUNTIME_DIR") + QStringLiteral("/zirah/metered");
    if (QFileInfo::exists(mark)) metered = true;
    else {
        const QJsonObject n = readJson(QStringLiteral("/run/zirah-net/network.json"));
        metered = n.value(QLatin1String("metered")).toBool();
        name = n.value(QLatin1String("name")).toString();
    }
    const bool wasOnline = m_online;
    if (online != m_online || metered != m_metered || name != m_networkName) {
        m_online = online;
        m_metered = metered;
        m_networkName = name;
        applyHolds();
        if (!online)
            for (Drive &d : m_drives)
                if (d.status == QLatin1String("ok")) { d.status = QStringLiteral("offline"); d.problem = tr("No internet. Kept and fetched files still open; changes wait their turn."); }
        if (online && !wasOnline)
            for (Drive &d : m_drives) {
                if (d.status == QLatin1String("offline")) { d.status = QStringLiteral("ok"); d.problem.clear(); }
                refresh(d, QString());
                pollQuota(d);
            }
        if (online && !(metered && m_meteredMode != QLatin1String("normal"))) syncAll();
        pushState();
    }
}

// Uploads wait while paused, and on a metered network (unless set to
// "As usual"): each item in rclone's queue is set to wait an hour, and back
// to now when it may go
void CloudsService::applyHolds()
{
    if (!m_rclone.running()) return;
    const bool hold = m_paused || (m_metered && m_meteredMode != QLatin1String("normal"));
    for (const Drive &d : m_drives) {
        if (!d.mounted) continue;
        for (const QJsonValue &v : d.queue) {
            const QJsonObject q = v.toObject();
            if (q.value(QLatin1String("uploading")).toBool()) continue;
            const double expiry = q.value(QLatin1String("expiry")).toDouble();
            if (hold && expiry < 600) {
                m_rclone.call(QStringLiteral("vfs/queue-set-expiry"), {{"fs", d.view() + u':'}, {"id", q.value(QLatin1String("id"))}, {"expiry", 3600}, {"relative", false}},
                              [](const QJsonObject &, const QString &) {});
            } else if (!hold && expiry > 600) {
                m_rclone.call(QStringLiteral("vfs/queue-set-expiry"), {{"fs", d.view() + u':'}, {"id", q.value(QLatin1String("id"))}, {"expiry", 0}, {"relative", false}},
                              [](const QJsonObject &, const QString &) {});
            }
        }
    }
}

// Today's and this week's traffic per drive (Files' All drives page; Network
// Monitor counts the same bytes under "Cloud drives")
void CloudsService::countTraffic(Drive &d, qint64 up, qint64 down)
{
    if (!up && !down) return;
    const QString path = clouds::stateDir() + QStringLiteral("/traffic.json");
    QJsonObject all = readJson(path);
    const QString day = QDate::currentDate().toString(Qt::ISODate);
    QJsonObject today = all.value(day).toObject();
    QJsonObject mine = today.value(d.id).toObject();
    mine.insert(QStringLiteral("up"), mine.value(QLatin1String("up")).toInteger() + up);
    mine.insert(QStringLiteral("down"), mine.value(QLatin1String("down")).toInteger() + down);
    today.insert(d.id, mine);
    all.insert(day, today);
    // A week is kept
    const QString oldest = QDate::currentDate().addDays(-7).toString(Qt::ISODate);
    for (const QString &k : all.keys())
        if (k < oldest) all.remove(k);
    writeJson(path, all);
    d.upToday = mine.value(QLatin1String("up")).toInteger();
    d.downToday = mine.value(QLatin1String("down")).toInteger();
}

// The service's host, reached with a plain TCP connection (4 s at most; the
// answer kept 20 s): rclone waits a long time on a service that's gone, and
// a folder listing waiting on it would hang every app looking at the drive
void CloudsService::probe(Drive &d, std::function<void(bool)> then, bool fresh)
{
    const qint64 t = now();
    if (!fresh && t - d.probedAt < 20) { then(d.reachable && m_online); return; }
    if (!m_online) { setReachable(d, false); then(false); return; }
    QString host;
    quint16 port = 443;
    if (d.kind == QLatin1String("google")) host = QStringLiteral("www.googleapis.com");
    else if (d.kind == QLatin1String("microsoft")) host = QStringLiteral("graph.microsoft.com");
    else if (d.kind == QLatin1String("dropbox")) host = QStringLiteral("api.dropboxapi.com");
    else if (d.kind == QLatin1String("icloud")) host = QStringLiteral("www.icloud.com");
    else {
        const QUrl u(d.server);
        host = u.host();
        port = quint16(u.port(u.scheme() == QLatin1String("http") ? 80 : 443));
    }
    if (host.isEmpty()) { then(true); return; }
    auto *socket = new QTcpSocket(this);
    auto *timer = new QTimer(socket);
    timer->setSingleShot(true);
    const QString id = d.id;
    auto done = std::make_shared<bool>(false);
    auto finish = [this, socket, id, then, done](bool ok) {
        if (*done) return;
        *done = true;
        socket->abort();
        socket->deleteLater();
        if (Drive *x = drive(id)) { x->probedAt = now(); setReachable(*x, ok); }
        then(ok);
    };
    connect(socket, &QTcpSocket::connected, this, [finish] { finish(true); });
    connect(socket, &QTcpSocket::errorOccurred, this, [finish](QAbstractSocket::SocketError) { finish(false); });
    connect(timer, &QTimer::timeout, this, [finish] { finish(false); });
    timer->start(4000);
    socket->connectToHost(host, port);
}

void CloudsService::setReachable(Drive &d, bool ok)
{
    const bool was = d.reachable;
    d.reachable = ok;
    if (!ok && (d.status == QLatin1String("ok") || d.status == QLatin1String("starting") || d.status == QLatin1String("syncing"))) {
        d.status = QStringLiteral("offline");
        d.problem = !m_online ? tr("No internet. Kept and fetched files still open; changes wait their turn.")
                              : tr("Can’t reach %1 right now. Kept and fetched files still open; changes wait.").arg(d.server.isEmpty() ? kindLabel(d.kind) : QUrl(d.server).host());
        pushState();
    } else if (ok && !was && d.status == QLatin1String("offline")) {
        d.status = QStringLiteral("ok");
        d.problem.clear();
        pushState();
        // Back: what changed meanwhile, and what waited
        QTimer::singleShot(0, this, [this, id = d.id] {
            if (Drive *x = drive(id)) {
                refresh(*x, QString());
                pollQuota(*x);
                for (int i = 0; i < x->kept.size(); ++i) m_syncQueue << qMakePair(x->id, i);
                runNextSync();
            }
        });
    }
}

// The app firewall (zirah-securityd, OpenSnitch rules): the engine may reach
// its drives' hosts and those of the sign-ins under way, nothing else. Told
// before a sign-in talks to its server, and after every change of drives.
void CloudsService::updateFirewall()
{
    QStringList kinds, hosts;
    auto add = [&](const QString &kind, const QString &server) {
        if (kind == QLatin1String("google") || kind == QLatin1String("microsoft") || kind == QLatin1String("dropbox") || kind == QLatin1String("icloud")) {
            if (!kinds.contains(kind)) kinds << kind;
        } else if (const QString host = QUrl(server).host(); !host.isEmpty() && !hosts.contains(host)) {
            hosts << host;
        }
    };
    for (const Drive &d : std::as_const(m_drives)) add(d.kind, d.server);
    for (auto it = m_flows.cbegin(); it != m_flows.cend(); ++it) add(it->kind, it->server);
    kinds.sort();
    hosts.sort();
    const QByteArray json = QJsonDocument(QJsonObject{{"kinds", QJsonArray::fromStringList(kinds)}, {"hosts", QJsonArray::fromStringList(hosts)}})
                                .toJson(QJsonDocument::Compact);
    if (json == m_firewall) return;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"),
                                                    QStringLiteral("org.zirah.Security1"), QStringLiteral("CloudHosts"));
    m << QString::fromUtf8(json);
    // Waited for (briefly): a sign-in's first request comes right after
    const QDBusMessage reply = QDBusConnection::systemBus().call(m, QDBus::Block, 3000);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        qWarning("zirah-clouds: the firewall's hosts weren't set: %s", qPrintable(reply.errorMessage()));
        return;   // (asked again next time)
    }
    m_firewall = json;
}
