#include "protectedcaller.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QVariantMap>

namespace zirah
{
bool callerIsProtected(const QDBusConnection &bus, const QDBusMessage &call, zirah_trust::protected_program program)
{
    const QString sender = call.service();
    if (sender.isEmpty() || !bus.isConnected()) return false;
    QDBusMessage ask = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                      QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetConnectionCredentials"));
    ask << sender;
    const QDBusMessage reply = bus.call(ask, QDBus::Block, 5000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return false;
    const QVariantMap creds = qdbus_cast<QVariantMap>(reply.arguments().constFirst());
    bool okUid = false, okPid = false;
    const uint uid = creds.value(QStringLiteral("UnixUserID")).toUInt(&okUid);
    const uint pid = creds.value(QStringLiteral("ProcessID")).toUInt(&okPid);
    if (!okUid || !okPid || pid == 0) return false;
    // Held (and closed) by desc until the check is done
    QDBusUnixFileDescriptor desc;
    const QVariant fd = creds.value(QStringLiteral("ProcessFD"));
    if (fd.isValid()) desc = qdbus_cast<QDBusUnixFileDescriptor>(fd);
    const int pidfd = desc.isValid() ? desc.fileDescriptor() : -1;
    return zirah_trust::is_protected(pid_t(pid), pidfd, program, uid_t(uid));
}
}
