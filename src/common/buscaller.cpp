#include "buscaller.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QFile>
#include <QVariantMap>

namespace zirah
{
bool BusCaller::stillThere() const
{
    if (!known() || !pidfd.isValid()) return false;
    // "Pid:" is the pid the pidfd's process has now, -1 once it ended.
    // (readAll: a /proc file says its size is 0)
    QFile info(QStringLiteral("/proc/self/fdinfo/%1").arg(pidfd.fileDescriptor()));
    if (!info.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &line : info.readAll().split('\n')) {
        if (!line.startsWith("Pid:")) continue;
        bool ok = false;
        const long now = line.mid(4).trimmed().toLong(&ok);
        return ok && now == long(pid);
    }
    return false;
}

BusCaller busCallerOf(const QDBusConnection &bus, const QString &name, int timeoutMs)
{
    BusCaller c;
    if (name.isEmpty() || !bus.isConnected()) return c;
    QDBusMessage ask = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                      QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetConnectionCredentials"));
    ask << name;
    const QDBusMessage reply = bus.call(ask, QDBus::Block, timeoutMs);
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

BusCaller busCaller(const QDBusConnection &bus, const QDBusMessage &call, int timeoutMs)
{
    if (call.type() != QDBusMessage::MethodCallMessage && call.type() != QDBusMessage::SignalMessage) return {};
    return busCallerOf(bus, call.service(), timeoutMs);
}
}
