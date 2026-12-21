// SPDX-License-Identifier: GPL-3.0-or-later
#include "trustednet.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QSysInfo>

#include <pwd.h>
#include <unistd.h>

namespace trustednet {

QHostAddress addressOn(const QString &networkId)
{
    const QNetworkInterface nif = QNetworkInterface::interfaceFromName(networkId.section(u'/', 0, 0));
    const QList<QNetworkAddressEntry> entries = nif.addressEntries();
    for (const QNetworkAddressEntry &e : entries)
        if (e.ip().protocol() == QAbstractSocket::IPv4Protocol && !e.ip().isLoopback()) return e.ip();
    // An IPv6-only network: a global address (a link-local one needs its
    // interface named in the address, which a phone's browser can't take)
    for (const QNetworkAddressEntry &e : entries)
        if (e.ip().protocol() == QAbstractSocket::IPv6Protocol && e.ip().isGlobal() && !e.ip().isLinkLocal()) return e.ip();
    return {};
}

void ask(QObject *context, const std::function<void(const NetworkInfo &)> &then)
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        NetworkInfo info;
        info.error = QStringLiteral("Phone scanning needs Zirah’s security service, and it can’t be reached.");
        QMetaObject::invokeMethod(context, [then, info] { then(info); }, Qt::QueuedConnection);
        return;
    }
    const QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"),
                                                             QStringLiteral("org.zirah.Security1"), QStringLiteral("Network"));
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 8000), context);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, context, [then](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> reply = *w;
        NetworkInfo info;
        if (reply.isError()) {
            info.error = QStringLiteral("Phone scanning needs Zirah’s security service, and it isn’t answering.");
            then(info);
            return;
        }
        const QJsonObject net = QJsonDocument::fromJson(reply.value().toUtf8()).object();
        info.id = net.value(QLatin1String("id")).toString();
        info.name = net.value(QLatin1String("name")).toString();
        info.trusted = net.value(QLatin1String("trusted")).toBool();
        if (!info.id.isEmpty() && info.id != QLatin1String("none")) info.address = addressOn(info.id);
        then(info);
    });
}

QString computerName()
{
    char buf[4096];
    passwd pw{}, *res = nullptr;
    if (getpwuid_r(getuid(), &pw, buf, sizeof buf, &res) == 0 && res && res->pw_gecos) {
        // The full name is the first field of GECOS; the first word of it
        const QString first = QString::fromLocal8Bit(res->pw_gecos).section(u',', 0, 0).trimmed().section(u' ', 0, 0);
        if (!first.isEmpty()) return QStringLiteral("%1’s computer").arg(first);
    }
    QFile info(QStringLiteral("/etc/machine-info"));
    if (info.open(QIODevice::ReadOnly)) {
        for (const QByteArray &line : info.readAll().split('\n')) {
            if (!line.startsWith("PRETTY_HOSTNAME=")) continue;
            QString name = QString::fromUtf8(line.mid(16)).trimmed();
            if (name.size() >= 2 && (name.startsWith(u'"') || name.startsWith(u'\''))) name = name.mid(1, name.size() - 2);
            if (!name.isEmpty()) return name;
        }
    }
    return QSysInfo::machineHostName();
}

}   // namespace trustednet
