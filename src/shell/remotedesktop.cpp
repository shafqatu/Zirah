#include "remotedesktop.h"
#include "endswithus.h"
#include "security.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QCoreApplication>
#include <QQmlEngine>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTcpSocket>
#include <QTimer>

#include <pwd.h>
#include <unistd.h>

namespace {
RemoteDesktop *s_instance = nullptr;
constexpr quint16 kDoor = 5900, kUse = 5901, kSee = 5902;
constexpr int kAskSeconds = 30;

qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

QString plain(const QHostAddress &a)
{
    bool ok = false;
    const quint32 v4 = a.toIPv4Address(&ok);
    return ok ? QHostAddress(v4).toString() : a.toString();
}
}   // namespace

RemoteDesktop::RemoteDesktop(QObject *parent) : QObject(parent)
{
    s_instance = this;
    connect(&m_door, &QTcpServer::newConnection, this, &RemoteDesktop::incoming);
    for (QProcess *p : {&m_use, &m_see}) {
        p->setProcessChannelMode(QProcess::ForwardedChannels);   // wayvnc's messages go to the journal with the shell's
        zirah::endsWithUs(*p);
        connect(p, &QProcess::finished, this, [this, p] {
            // Stopped by itself while remote desktop is on: start it again
            if (m_on) QTimer::singleShot(3000, this, [this, p] { if (m_on && p->state() == QProcess::NotRunning) startServers(); });
        });
    }
}

RemoteDesktop::~RemoteDesktop() { shutdown(); }

RemoteDesktop *RemoteDesktop::instance() { return s_instance; }

RemoteDesktop *RemoteDesktop::create(QQmlEngine *, QJSEngine *)
{
    // The program's child, so its destructor still turns the door and the servers off at the end
    if (!s_instance) new RemoteDesktop(QCoreApplication::instance());
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

QVariantList RemoteDesktop::sessions() const
{
    QVariantList out;
    for (auto it = m_links.cbegin(); it != m_links.cend(); ++it)
        out.append(QVariantMap{{QStringLiteral("id"), it.key()}, {QStringLiteral("address"), it->address},
                               {QStringLiteral("since"), it->since}, {QStringLiteral("can"), it->can}});
    return out;
}

void RemoteDesktop::apply(const QVariantMap &remote)
{
    const QVariantMap d = remote.value(QStringLiteral("desktop")).toMap();
    const bool on = d.value(QStringLiteral("on")).toBool() && d.value(QStringLiteral("ownerUid")).toUInt() == getuid();
    m_ask = d.value(QStringLiteral("ask"), true).toBool();
    m_can = d.value(QStringLiteral("can")).toString() == QLatin1String("see") ? QStringLiteral("see") : QStringLiteral("use");
    m_network = remote.value(QStringLiteral("network")).toString();
    if (on && !m_on) start();
    else if (!on && m_on) shutdown();
}

// ---- on and off ------------------------------------------------------------

bool RemoteDesktop::prepareFiles()
{
    // ~/.config/zirah/remote-desktop: this computer's keys for remote desktop
    // (made the first time) and wayvnc's settings, yours alone
    m_dir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/zirah/remote-desktop");
    QDir().mkpath(m_dir);
    QFile::setPermissions(m_dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    const auto has = [this](const char *f) { return QFile::exists(m_dir + u'/' + QLatin1String(f)); };
    if (!has("rsa_key.pem"))
        QProcess::execute(QStringLiteral("ssh-keygen"), {QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("PEM"), QStringLiteral("-t"), QStringLiteral("rsa"),
                                                         QStringLiteral("-b"), QStringLiteral("3072"), QStringLiteral("-N"), QString(),
                                                         QStringLiteral("-f"), m_dir + QStringLiteral("/rsa_key.pem")});
    if (!has("tls_key.pem") || !has("tls_cert.pem"))
        QProcess::execute(QStringLiteral("openssl"), {QStringLiteral("req"), QStringLiteral("-x509"), QStringLiteral("-newkey"), QStringLiteral("ec"),
                                                      QStringLiteral("-pkeyopt"), QStringLiteral("ec_paramgen_curve:prime256v1"), QStringLiteral("-nodes"),
                                                      QStringLiteral("-days"), QStringLiteral("3650"), QStringLiteral("-subj"), u'/' + QStringLiteral("CN=") + QSysInfo::machineHostName(),
                                                      QStringLiteral("-keyout"), m_dir + QStringLiteral("/tls_key.pem"), QStringLiteral("-out"), m_dir + QStringLiteral("/tls_cert.pem")});
    for (const char *f : {"rsa_key.pem", "tls_key.pem", "tls_cert.pem"})
        QFile::setPermissions(m_dir + u'/' + QLatin1String(f), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!has("rsa_key.pem") || !has("tls_key.pem") || !has("tls_cert.pem")) {
        qWarning("zirah-shell: remote desktop: couldn't make its keys in %s", qPrintable(m_dir));
        return false;
    }
    const QByteArray conf = "# Written by Zirah's shell for remote desktop (Control Panel > Sharing).\n"
                            "# wayvnc listens only on this computer; the shell's door on port 5900\n"
                            "# passes it the connections someone here allowed. Whoever connects\n"
                            "# signs in with this account's password (PAM, /etc/pam.d/wayvnc),\n"
                            "# encrypted with RSA-AES or TLS.\n"
                            "use_relative_paths=true\n"
                            "enable_auth=true\n"
                            "enable_pam=true\n"
                            "username=" + QByteArray(getpwuid(getuid()) ? getpwuid(getuid())->pw_name : "") + "\n"
                            "rsa_private_key_file=rsa_key.pem\n"
                            "private_key_file=tls_key.pem\n"
                            "certificate_file=tls_cert.pem\n";
    QSaveFile f(m_dir + QStringLiteral("/wayvnc.conf"));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(conf);
    if (!f.commit()) return false;
    QFile::setPermissions(m_dir + QStringLiteral("/wayvnc.conf"), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

void RemoteDesktop::startServers()
{
    const QString run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QString conf = m_dir + QStringLiteral("/wayvnc.conf");
    if (m_use.state() == QProcess::NotRunning)
        m_use.start(QStringLiteral("wayvnc"), {QStringLiteral("-C"), conf, QStringLiteral("-S"), run + QStringLiteral("/wayvncctl-zirah-use"),
                                               QStringLiteral("-r"), QStringLiteral("-L"), QStringLiteral("warning"),
                                               QStringLiteral("127.0.0.1"), QString::number(kUse)});
    if (m_see.state() == QProcess::NotRunning)
        m_see.start(QStringLiteral("wayvnc"), {QStringLiteral("-C"), conf, QStringLiteral("-S"), run + QStringLiteral("/wayvncctl-zirah-see"),
                                               QStringLiteral("-r"), QStringLiteral("-d"), QStringLiteral("-L"), QStringLiteral("warning"),
                                               QStringLiteral("127.0.0.1"), QString::number(kSee)});
}

void RemoteDesktop::start()
{
    if (!prepareFiles()) return;
    if (!m_door.listen(QHostAddress::Any, kDoor)) {
        qWarning("zirah-shell: remote desktop: can't listen on port %d: %s", kDoor, qPrintable(m_door.errorString()));
        return;
    }
    m_on = true;
    startServers();
    qInfo("zirah-shell: remote desktop is on (%s)", m_ask ? "asks before each connection" : "lets in anyone with the password");
    emit changed();
}

void RemoteDesktop::shutdown()
{
    if (!m_on) return;
    m_on = false;
    m_door.close();
    for (const QString &id : m_pending.keys()) refuse(id, false);
    stopAll();
    for (QProcess *p : {&m_use, &m_see}) {
        if (p->state() == QProcess::NotRunning) continue;
        p->terminate();
        if (!p->waitForFinished(2000)) p->kill();
    }
    qInfo("zirah-shell: remote desktop is off");
    emit changed();
}

// ---- the door ----------------------------------------------------------------

bool RemoteDesktop::tooMany(const QString &address)
{
    // Turned away three times in ten minutes: ignored for the rest of them
    QList<qint64> &times = m_refused[address];
    times.erase(std::remove_if(times.begin(), times.end(), [](qint64 t) { return now() - t > 600; }), times.end());
    return times.size() >= 3;
}

void RemoteDesktop::incoming()
{
    while (QTcpSocket *c = m_door.nextPendingConnection()) {
        const QString address = plain(c->peerAddress());
        if (!m_ask) { link(c, address, m_can); continue; }
        bool waiting = false;
        for (const Pending &p : std::as_const(m_pending)) waiting |= p.address == address;
        if (waiting || tooMany(address)) { c->abort(); c->deleteLater(); continue; }
        const QString id = QStringLiteral("screen-%1").arg(++m_next);
        Pending p;
        p.client = c;
        p.address = address;
        p.timer = new QTimer(this);
        p.timer->setSingleShot(true);
        connect(p.timer, &QTimer::timeout, this, [this, id] { refuse(id, true); });
        p.timer->start(kAskSeconds * 1000);
        connect(c, &QTcpSocket::disconnected, this, [this, id] { if (m_pending.contains(id)) refuse(id, false); });
        m_pending.insert(id, p);
        qInfo("zirah-shell: remote desktop: %s wants to connect", qPrintable(address));
        if (SecurityAgent *s = SecurityAgent::instance())
            s->ask(QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("source"), QStringLiteral("screen")}, {QStringLiteral("kind"), QStringLiteral("screen")},
                               {QStringLiteral("address"), address}, {QStringLiteral("network"), m_network}, {QStringLiteral("can"), m_can},
                               {QStringLiteral("deadline"), now() + kAskSeconds}});
    }
}

void RemoteDesktop::refuse(const QString &id, bool counts)
{
    const Pending p = m_pending.take(id);
    if (SecurityAgent *s = SecurityAgent::instance()) s->forget(id);
    if (p.timer) p.timer->deleteLater();
    if (!p.client) return;
    if (counts) {
        m_refused[p.address].append(now());
        qInfo("zirah-shell: remote desktop: %s was turned away", qPrintable(p.address));
    }
    p.client->disconnect(this);
    p.client->abort();
    p.client->deleteLater();
}

void RemoteDesktop::answer(const QString &id, bool allow, const QString &can)
{
    if (!m_pending.contains(id)) return;
    if (!allow) { refuse(id, true); return; }
    Pending p = m_pending.take(id);
    if (SecurityAgent *s = SecurityAgent::instance()) s->forget(id);
    p.timer->deleteLater();
    p.client->disconnect(this);
    link(p.client, p.address, can == QLatin1String("see") ? QStringLiteral("see") : QStringLiteral("use"));
}

void RemoteDesktop::link(QTcpSocket *client, const QString &address, const QString &can)
{
    const QString id = QStringLiteral("link-%1").arg(++m_next);
    Link l;
    l.client = client;
    l.vnc = new QTcpSocket(this);
    l.address = address;
    l.can = can;
    l.since = now();
    m_links.insert(id, l);
    QTcpSocket *vnc = l.vnc;
    connect(vnc, &QTcpSocket::connected, this, [client, vnc] {
        // Both ways, from now on (anything the other computer sent already first)
        if (client->bytesAvailable()) vnc->write(client->readAll());
        QObject::connect(client, &QTcpSocket::readyRead, vnc, [client, vnc] { vnc->write(client->readAll()); });
        QObject::connect(vnc, &QTcpSocket::readyRead, client, [client, vnc] { client->write(vnc->readAll()); });
    });
    connect(vnc, &QTcpSocket::disconnected, this, [this, id] { unlink(id); });
    connect(vnc, &QTcpSocket::errorOccurred, this, [this, id] { unlink(id); });
    connect(client, &QTcpSocket::disconnected, this, [this, id] { unlink(id); });
    vnc->connectToHost(QHostAddress::LocalHost, can == QLatin1String("see") ? kSee : kUse);
    qInfo("zirah-shell: remote desktop: %s connected (%s)", qPrintable(address), can == QLatin1String("see") ? "can see the screen" : "can see and use the screen");
    emit changed();
}

void RemoteDesktop::unlink(const QString &id)
{
    if (!m_links.contains(id)) return;
    const Link l = m_links.take(id);
    for (QTcpSocket *s : {l.client, l.vnc}) {
        s->disconnect(this);
        s->abort();
        s->deleteLater();
    }
    qInfo("zirah-shell: remote desktop: %s disconnected", qPrintable(l.address));
    emit changed();
}

void RemoteDesktop::stop(const QString &id) { unlink(id); }

void RemoteDesktop::stopAll()
{
    for (const QString &id : m_links.keys()) unlink(id);
}
