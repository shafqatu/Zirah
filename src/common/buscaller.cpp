#include "buscaller.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QVariantMap>

namespace zirah
{
BusCaller busCallerOf(const QDBusConnection &bus, const QString &name)
{
    BusCaller c;
    if (name.isEmpty() || !bus.isConnected()) return c;
    QDBusMessage ask = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                      QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetConnectionCredentials"));
    ask << name;
    const QDBusMessage reply = bus.call(ask, QDBus::Block, 5000);
    // (gone from the bus: an error, NameHasNoOwner)
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return c;
    const QVariantMap creds = qdbus_cast<QVariantMap>(reply.arguments().constFirst());
    bool okUid = false, okPid = false;
    const uint uid = creds.value(QStringLiteral("UnixUserID")).toUInt(&okUid);
    const uint pid = creds.value(QStringLiteral("ProcessID")).toUInt(&okPid);
    if (!okUid || !okPid || pid == 0 || uid == BusCaller::kNobody) return c;
    c.uid = uid;
    c.pid = pid;
    const QVariant fd = creds.value(QStringLiteral("ProcessFD"));
    if (fd.isValid()) c.pidfd = qdbus_cast<QDBusUnixFileDescriptor>(fd);
    return c;
}

BusCaller busCaller(const QDBusConnection &bus, const QDBusMessage &call)
{
    if (call.type() != QDBusMessage::MethodCallMessage && call.type() != QDBusMessage::SignalMessage) return {};
    return busCallerOf(bus, call.service());
}
}
