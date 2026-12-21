#pragma once
// fwupd on the system bus (org.freedesktop.fwupd, fwupd 2.0): what Zirah's
// firmware helper (zirah-firmware-helper) and Control Panel read from it.
// fwupd answers its "Get…" calls to anyone, without polkit; what changes
// firmware is checked by polkit (fwupd's own actions, which Zirah's rule
// 10-zirah-fwupd.rules turns into an administrator's password every time).
//
// fwupd's dictionaries (a{sv}) keep their nested lists (a device's
// "Releases", a history entry's "Release") as D-Bus arguments; mapList()
// turns those into plain maps.
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace fwupd
{
inline const QString kService = QStringLiteral("org.freedesktop.fwupd");
inline const QString kPath = QStringLiteral("/");
inline const QString kInterface = QStringLiteral("org.freedesktop.fwupd");

// From libfwupd's fwupd-enums.h (2.0)
enum DeviceFlag : quint64 {
    Internal = 1ull << 0,
    Updatable = 1ull << 1,
    RequireAc = 1ull << 3,
    Locked = 1ull << 4,
    NeedsReboot = 1ull << 8,
    NeedsShutdown = 1ull << 17,
    UsableDuringUpdate = 1ull << 29,
    UpdatableHidden = 1ull << 37,
    AffectsFde = 1ull << 45,
    SignedPayload = 1ull << 47,
    Emulated = 1ull << 49,
};
enum UpdateState : uint { StateUnknown = 0, StatePending = 1, StateSuccess = 2, StateFailed = 3, StateNeedsReboot = 4, StateFailedTransient = 5 };
enum Status : uint {
    Unknown = 0, Idle = 1, Loading = 2, Decompressing = 3, DeviceRestart = 4, DeviceWrite = 5, DeviceVerify = 6,
    Scheduling = 7, Downloading = 8, DeviceRead = 9, DeviceErase = 10, WaitingForAuth = 11, DeviceBusy = 12,
    Shutdown = 13, WaitingForUser = 14,
};
// FWUPD_SECURITY_ATTR_FLAG_SUCCESS
inline constexpr quint64 kAttrSuccess = 1;

inline QList<QVariantMap> mapList(const QVariant &v)
{
    QList<QVariantMap> out;
    if (v.userType() == qMetaTypeId<QDBusArgument>()) {
        const QDBusArgument arg = v.value<QDBusArgument>();
        if (arg.currentType() != QDBusArgument::ArrayType) return out;
        arg.beginArray();
        while (!arg.atEnd()) {
            QVariantMap m;
            arg >> m;
            out << m;
        }
        arg.endArray();
    } else if (v.canConvert<QVariantList>()) {
        for (const QVariant &e : v.toList()) out << e.toMap();
    }
    return out;
}

inline QStringList strings(const QVariant &v)
{
    if (v.userType() == qMetaTypeId<QDBusArgument>()) {
        QStringList l;
        v.value<QDBusArgument>() >> l;
        return l;
    }
    return v.toStringList();
}

// A method that answers aa{sv}; `error` gets fwupd's words when it fails
inline QList<QVariantMap> callList(const QString &method, const QVariantList &args = {}, QString *error = nullptr, int timeoutMs = 25000)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, timeoutMs);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) {
        if (error) *error = r.errorMessage();
        return {};
    }
    return mapList(r.arguments().at(0));
}

inline QVariant property(const QString &name)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    m.setArguments({kInterface, name});
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 10000);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return {};
    return r.arguments().at(0).value<QDBusVariant>().variant();
}

inline quint64 flags(const QVariantMap &d) { return d.value(QStringLiteral("Flags")).toULongLong(); }

// A release's checksums (SHA-1 and SHA-256 of the cabinet file), lower case. On the bus it's one
// string, the checksums joined by commas
inline QStringList checksums(const QVariantMap &release)
{
    QStringList out;
    const QVariant v = release.value(QStringLiteral("Checksum"));
    const QStringList parts = v.typeId() == QMetaType::QString ? v.toString().split(QLatin1Char(','), Qt::SkipEmptyParts) : strings(v);
    for (const QString &c : parts) out << c.trimmed().toLower();
    return out;
}
}   // namespace fwupd
