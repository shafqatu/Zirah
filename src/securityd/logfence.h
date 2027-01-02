// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Zirah Remote's log sender held to its log server in the kernel
// (linerules.h's logRules say the same to the app firewall, whose engine lets
// everything through when it stops): its unit has IPAddressDeny=any, and the
// security service sets IPAddressAllow (systemd's SetUnitProperties, runtime:
// gone at the next start) to the addresses it found, each a /32 or /128.
// Empty: nothing. An IPAddressAllow of none first, then the list, as systemctl
// set-property does it ("IPAddressAllow=" empties the list).
#include <QByteArray>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QHostAddress>
#include <QList>
#include <QString>
#include <QStringList>

#include <sys/socket.h>

#include <functional>

namespace logfence {

struct Prefix {
    qint32 family = 0;
    QByteArray address;
    quint32 length = 0;
};

struct Property {
    QString name;
    QDBusVariant value;
};

}   // namespace logfence

Q_DECLARE_METATYPE(logfence::Prefix)
Q_DECLARE_METATYPE(logfence::Property)

inline QDBusArgument &operator<<(QDBusArgument &a, const logfence::Prefix &p)
{
    a.beginStructure();
    a << p.family << p.address << p.length;
    a.endStructure();
    return a;
}
inline const QDBusArgument &operator>>(const QDBusArgument &a, logfence::Prefix &p)
{
    a.beginStructure();
    a >> p.family >> p.address >> p.length;
    a.endStructure();
    return a;
}
inline QDBusArgument &operator<<(QDBusArgument &a, const logfence::Property &p)
{
    a.beginStructure();
    a << p.name << p.value;
    a.endStructure();
    return a;
}
inline const QDBusArgument &operator>>(const QDBusArgument &a, logfence::Property &p)
{
    a.beginStructure();
    a >> p.name >> p.value;
    a.endStructure();
    return a;
}

namespace logfence {

constexpr const char *kUnit = "zirah-remote-logsend.service";

// Each address as one prefix of its own
inline QList<Prefix> prefixes(const QStringList &ips)
{
    QList<Prefix> out;
    for (const QString &ip : ips) {
        QHostAddress a(ip);
        bool v4 = false;
        const quint32 four = a.toIPv4Address(&v4);
        if (a.isNull()) continue;
        if (v4) {
            const char b[4] = {char(four >> 24), char(four >> 16), char(four >> 8), char(four)};
            out.append({AF_INET, QByteArray(b, 4), 32});
        } else {
            const Q_IPV6ADDR six = a.toIPv6Address();
            out.append({AF_INET6, QByteArray(reinterpret_cast<const char *>(six.c), 16), 128});
        }
    }
    return out;
}

// Sets it, without waiting (review L9: a systemd that's slow to answer
// doesn't hold the service up); `done` hears whether systemd took it, on
// `context`'s thread, unless `context` went first. Refused, it's tried again
// at the next change
inline void set(const QStringList &ips, QObject *context, std::function<void(bool)> done)
{
    static const bool registered = [] {
        qDBusRegisterMetaType<Prefix>();
        qDBusRegisterMetaType<QList<Prefix>>();
        qDBusRegisterMetaType<Property>();
        qDBusRegisterMetaType<QList<Property>>();
        return true;
    }();
    Q_UNUSED(registered)
    QList<Property> props{{QStringLiteral("IPAddressAllow"), QDBusVariant(QVariant::fromValue(QList<Prefix>()))}};
    const QList<Prefix> list = prefixes(ips);
    if (!list.isEmpty()) props.append({QStringLiteral("IPAddressAllow"), QDBusVariant(QVariant::fromValue(list))});
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                    QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("SetUnitProperties"));
    m << QString::fromLatin1(kUnit) << true << QVariant::fromValue(props);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 10000), context);
    QObject::connect(w, &QDBusPendingCallWatcher::finished, context, [w, done](QDBusPendingCallWatcher *) {
        const bool ok = !w->isError();
        w->deleteLater();
        done(ok);
    });
}

}   // namespace logfence
