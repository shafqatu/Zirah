#include "network.h"
#include "netmounts.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QUrl>
#include <unistd.h>

namespace
{
const QString kAvahi = QStringLiteral("org.freedesktop.Avahi");

QString recentFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/ferrix/network";
}

/** A folder name for a share: letters, digits, dots and dashes */
QString safeName(const QString &text)
{
    QString s = text;
    s.replace(QRegularExpression("[^A-Za-z0-9._-]+"), "-");
    while (s.startsWith('-') || s.startsWith('.')) s.remove(0, 1);
    return s.left(64).isEmpty() ? QStringLiteral("share") : s.left(64);
}

/** Why sshfs or mount.cifs said no, in words for the person */
QString whyNot(const QString &out, const QString &host)
{
    const QString o = out.toLower();
    if (o.contains("permission denied") || o.contains("authentication") || o.contains("logon failure") || o.contains("error(13)"))
        return QCoreApplication::translate("NetPlaces", "The user name or password isn’t right for %1.").arg(host);
    if (o.contains("could not resolve") || o.contains("name or service not known") || o.contains("unable to find suitable address"))
        return QCoreApplication::translate("NetPlaces", "There’s no computer called %1 here.").arg(host);
    if (o.contains("connection refused") || o.contains("host is down") || o.contains("no route") || o.contains("timed out") || o.contains("error(112)") || o.contains("error(113)"))
        return QCoreApplication::translate("NetPlaces", "%1 isn’t answering.").arg(host);
    if (o.contains("error(2)") || o.contains("no such file"))
        return QCoreApplication::translate("NetPlaces", "%1 has no shared folder by that name.").arg(host);
    if (o.contains("host key verification failed") || o.contains("remote host identification has changed"))
        return QCoreApplication::translate("NetPlaces", "%1’s key isn’t the one it had. It may not be the same computer, so Files won’t connect.").arg(host);
    if (o.contains("protocol negotiation") || o.contains("error(95)"))
        return QCoreApplication::translate("NetPlaces", "%1 only speaks an old, unsafe kind of sharing (SMB 1), which Ferrix doesn’t use.").arg(host);
    const QString last = out.trimmed().section('\n', -1);
    return last.isEmpty() ? QCoreApplication::translate("NetPlaces", "Couldn’t connect to %1.").arg(host) : last;
}
}

NetPlaces::NetPlaces(QObject *parent) : QObject(parent)
{
}

// ---- finding computers (Avahi) ----

void NetPlaces::browse()
{
    if (m_browsing) return;
    m_browsing = true;
    for (const char *type : {"_smb._tcp", "_sftp-ssh._tcp", "_ssh._tcp"}) browseType(QString::fromLatin1(type));
}

void NetPlaces::browseType(const QString &type)
{
    // Prepare, listen, then start (so nothing is missed in between)
    QDBusMessage m = QDBusMessage::createMethodCall(kAvahi, "/", "org.freedesktop.Avahi.Server2", "ServiceBrowserPrepare");
    m << -1 << -1 << type << QString() << 0u;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return;
        const QString path = r.arguments().at(0).value<QDBusObjectPath>().path();
        QDBusConnection bus = QDBusConnection::systemBus();
        bus.connect(kAvahi, path, "org.freedesktop.Avahi.ServiceBrowser", "ItemNew", this,
                    SLOT(itemNew(int, int, QString, QString, QString, uint)));
        bus.connect(kAvahi, path, "org.freedesktop.Avahi.ServiceBrowser", "ItemRemove", this,
                    SLOT(itemRemove(int, int, QString, QString, QString, uint)));
        bus.asyncCall(QDBusMessage::createMethodCall(kAvahi, path, "org.freedesktop.Avahi.ServiceBrowser", "Start"));
    });
}

void NetPlaces::itemNew(int interface, int protocol, const QString &name, const QString &type, const QString &domain, uint)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kAvahi, "/", "org.freedesktop.Avahi.Server", "ResolveService");
    m << interface << protocol << name << type << domain << -1 << 0u;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, name, type] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().size() < 9) return;
        const QString host = r.arguments().at(5).toString();
        const QString address = r.arguments().at(7).toString();
        const int port = r.arguments().at(8).toInt();
        const QString kind = type == QLatin1String("_smb._tcp") ? "smb" : "sftp";
        for (const QVariant &v : std::as_const(m_found)) {
            const QVariantMap f = v.toMap();
            if (f.value("host") == host && f.value("kind") == kind) return;   // (seen, e.g. over IPv4 and IPv6)
        }
        m_found << QVariantMap{{"name", name}, {"kind", kind}, {"host", host}, {"port", port}, {"address", address}};
        emit foundChanged();
    });
}

void NetPlaces::itemRemove(int, int, const QString &name, const QString &type, const QString &, uint)
{
    const QString kind = type == QLatin1String("_smb._tcp") ? "smb" : "sftp";
    for (int i = 0; i < m_found.size(); ++i) {
        const QVariantMap f = m_found.at(i).toMap();
        if (f.value("name") == name && f.value("kind") == kind) { m_found.removeAt(i); emit foundChanged(); return; }
    }
}

// ---- addresses ----

QVariantMap NetPlaces::parse(const QString &text) const
{
    QString address = text.trimmed();
    if (address.startsWith(QLatin1String("\\\\"))) address = "smb:" + QString(address).replace('\\', '/');   // \\server\share
    const QUrl url(address);
    const QString scheme = url.scheme().toLower();
    QVariantMap out{{"kind", scheme == "sftp" || scheme == "ssh" ? "sftp" : scheme == "smb" || scheme == "cifs" ? "smb" : ""},
                    {"host", url.host()}, {"port", url.port(scheme == "smb" ? 445 : 22)}, {"user", url.userName()}};
    if (out.value("kind").toString().isEmpty()) { out.insert("error", tr("Start with smb:// (Windows, Samba) or sftp:// (SSH).")); return out; }
    if (url.host().isEmpty()) { out.insert("error", tr("Put the computer’s name after %1://.").arg(scheme)); return out; }
    const QStringList parts = url.path().split('/', Qt::SkipEmptyParts);
    if (out.value("kind") == "smb") {
        if (parts.isEmpty()) { out.insert("error", tr("Add the shared folder’s name: smb://%1/photos").arg(url.host())); return out; }
        out.insert("share", parts.first());
        out.insert("path", parts.mid(1).join('/'));
    } else {
        out.insert("path", url.path().isEmpty() ? QString() : url.path());
    }
    return out;
}

// ---- connecting ----

void NetPlaces::setBusy(bool busy)
{
    if (busy == m_busy) return;
    m_busy = busy;
    emit busyChanged();
}

void NetPlaces::connectTo(const QString &address, const QString &user, const QString &password)
{
    if (m_busy) return;
    const QVariantMap where = parse(address);
    if (where.contains("error")) { emit failed(where.value("error").toString()); return; }
    m_pendingAddress = address.trimmed();
    const QString who = !user.trimmed().isEmpty() ? user.trimmed() : where.value("user").toString();
    if (where.value("kind") == "smb") connectSmb(where, who, password);
    else connectSftp(where, who, password);
}

void NetPlaces::connectSftp(const QVariantMap &where, const QString &user, const QString &password)
{
    const QString host = where.value("host").toString();
    const int port = where.value("port").toInt();
    const QString hostKey = port == 22 ? host : QString("[%1]:%2").arg(host).arg(port);
    setBusy(true);
    // Known already? (ssh-keygen -F looks in ~/.ssh/known_hosts)
    QProcess known;
    known.start("ssh-keygen", {"-F", hostKey});
    known.waitForFinished(5000);
    if (known.exitCode() != 0 || known.readAllStandardOutput().trimmed().isEmpty()) {
        // First time: its keys (in the background, it may take a few
        // seconds), and what they look like, for the person to check
        auto *scan = new QProcess(this);
        connect(scan, &QProcess::finished, this, [this, scan, where, user, password, host] {
            scan->deleteLater();
            const QByteArray keys = scan->readAllStandardOutput();
            if (keys.trimmed().isEmpty()) { setBusy(false); emit failed(tr("%1 isn’t answering.").arg(host)); return; }
            QTemporaryFile tmp;
            QString fingerprint;
            if (tmp.open()) {
                tmp.write(keys);
                tmp.flush();
                QProcess fp;
                fp.start("ssh-keygen", {"-lf", tmp.fileName()});
                fp.waitForFinished(5000);
                const QStringList lines = QString::fromUtf8(fp.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts);
                for (const QString &l : lines) if (l.contains("ED25519")) fingerprint = l.section(' ', 1, 1);
                if (fingerprint.isEmpty() && !lines.isEmpty()) fingerprint = lines.first().section(' ', 1, 1);
            }
            m_pendingWhere = where;
            m_pendingUser = user;
            m_pendingPassword = password;
            m_pendingKeys = keys;
            setBusy(false);
            emit needsTrust(host, fingerprint);
        });
        scan->start("ssh-keyscan", {"-T", "6", "-p", QString::number(port), host});
        return;
    }
    const QString name = safeName(host + (where.value("path").toString().isEmpty() ? QString() : "-" + QFileInfo(where.value("path").toString()).fileName()));
    const QString point = netmounts::sftpRoot() + "/" + name;
    QDir().mkpath(point);
    QFile::setPermissions(netmounts::sftpRoot(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    const QString who = user.isEmpty() ? qEnvironmentVariable("USER") : user;
    QStringList args{who + "@" + host + ":" + where.value("path").toString(), point, "-p", QString::number(port),
                     "-o", "reconnect,ServerAliveInterval=15,ServerAliveCountMax=3,StrictHostKeyChecking=yes"};
    if (!password.isEmpty()) args << "-o" << "password_stdin";
    else args << "-o" << "BatchMode=yes";
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, point, host](int code, QProcess::ExitStatus status) {
        p->deleteLater();
        setBusy(false);
        if (status == QProcess::NormalExit && code == 0) {
            remember(m_pendingAddress);
            emit connectedChanged();
            emit connectedTo(point);
        } else {
            QDir().rmdir(point);
            emit failed(whyNot(QString::fromUtf8(p->readAllStandardError() + p->readAllStandardOutput()), host));
        }
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        setBusy(false);
        emit failed(tr("sshfs isn’t installed."));
    });
    p->start("sshfs", args);
    if (!password.isEmpty()) p->write((password + "\n").toUtf8());
    p->closeWriteChannel();
}

void NetPlaces::trustAndConnect()
{
    if (m_pendingKeys.isEmpty()) return;
    // Its keys go in ~/.ssh/known_hosts; next time they must match
    const QString ssh = QDir::homePath() + "/.ssh";
    QDir().mkpath(ssh);
    QFile::setPermissions(ssh, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QFile known(ssh + "/known_hosts");
    if (known.open(QIODevice::Append)) {
        for (const QByteArray &line : m_pendingKeys.split('\n'))
            if (!line.trimmed().isEmpty() && !line.startsWith('#')) known.write(line.trimmed() + '\n');
        known.close();
        known.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
    m_pendingKeys.clear();
    const QVariantMap where = m_pendingWhere;
    const QString user = m_pendingUser, password = m_pendingPassword;
    m_pendingPassword.clear();
    connectSftp(where, user, password);
}

void NetPlaces::connectSmb(const QVariantMap &where, const QString &user, const QString &password)
{
    const QString host = where.value("host").toString(), share = where.value("share").toString();
    const QString name = safeName(host + "-" + share);
    setBusy(true);
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, host, where](int code, QProcess::ExitStatus status) {
        p->deleteLater();
        setBusy(false);
        const QString out = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
        if (status == QProcess::NormalExit && code == 0 && out.startsWith('/')) {
            remember(m_pendingAddress);
            emit connectedChanged();
            const QString sub = where.value("path").toString();
            emit connectedTo(sub.isEmpty() ? out : out + "/" + sub);
        } else {
            emit failed(code == 126 || code == 127 ? tr("Opening the shared folder wasn’t allowed.") : whyNot(QString::fromUtf8(p->readAllStandardError()) + out, host));
        }
    });
    p->start("pkexec", {"/usr/libexec/ferrix/ferrix-netmount-helper", "mount", host, share, name});
    // A line each: user, password, domain ("DOMAIN\\user" splits)
    QString domain, who = user;
    if (who.contains('\\')) { domain = who.section('\\', 0, 0); who = who.section('\\', 1); }
    p->write((who + "\n" + password + "\n" + domain + "\n").toUtf8());
    p->closeWriteChannel();
}

QVariantList NetPlaces::connected() const
{
    QVariantList out;
    for (const NetMount &m : netmounts::all())
        out << QVariantMap{{"name", m.point.section('/', -1)}, {"kind", m.kind}, {"address", m.source}, {"path", m.point}, {"host", m.host}, {"remote", m.remote}};
    return out;
}

QString NetPlaces::disconnect(const QString &path)
{
    QProcess p;
    if (path.startsWith(netmounts::sftpRoot() + "/")) {
        p.start("fusermount3", {"-u", path});
        p.waitForFinished(10000);
        if (p.exitCode() != 0) return QString::fromUtf8(p.readAllStandardError()).contains("busy") ? tr("An app is still using it.") : tr("It couldn’t be closed.");
        QDir().rmdir(path);
    } else {
        p.start("pkexec", {"/usr/libexec/ferrix/ferrix-netmount-helper", "unmount", QFileInfo(path).fileName()});
        p.waitForFinished(20000);
        if (p.exitCode() != 0) return QString::fromUtf8(p.readAllStandardError()).trimmed().section('\n', -1);
    }
    emit connectedChanged();
    return {};
}

// ---- the addresses used before (never passwords) ----

QStringList NetPlaces::recent() const
{
    QFile f(recentFile());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromUtf8(f.readAll()).split('\n', Qt::SkipEmptyParts);
}

void NetPlaces::remember(const QString &address)
{
    QStringList list = recent();
    list.removeAll(address);
    list.prepend(address);
    while (list.size() > 10) list.removeLast();
    QDir().mkpath(QFileInfo(recentFile()).path());
    QSaveFile f(recentFile());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    f.write((list.join('\n') + '\n').toUtf8());
    f.commit();
    emit recentChanged();
}

void NetPlaces::forget(const QString &address)
{
    QStringList list = recent();
    list.removeAll(address);
    QSaveFile f(recentFile());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    f.write((list.join('\n') + (list.isEmpty() ? "" : "\n")).toUtf8());
    f.commit();
    emit recentChanged();
}
