#pragma once
// Known debug probes, JTAG cables, programmers and development boards, as
// USB control (USBGuard) sees them plugged in. At the Standard level, while
// hardware access for Linux boxes is on (/etc/zirah/devboards), such a
// device is allowed without the question: a board that re-plugs itself in
// its loader mode halfway through flashing isn't stopped (user decision,
// 8 Dec 2026). The shell decides (security.cpp, as for other harmless kinds);
// the security service names it in its activity log (service.cpp).
//
// Which devices: the ones 70-zirah-devboards.rules lists by their USB IDs
// (udev marks them ZIRAH_BOX_LISTED=1), so the list has one home and the two
// can't drift; and only if every interface is a serial port (CDC-ACM and its
// data interface), the maker's own (vendor-specific) or a firmware loader
// (DFU). Anything that types or points (HID, also CMSIS-DAP v1 probes), a
// drive, sound, a camera, a network adapter (CDC-ECM/NCM, RNDIS), wireless
// or a hub still asks.
#include <QFile>
#include <QMap>
#include <QRegularExpression>
#include <QString>

namespace zirah::devboard
{
inline const QString &flagFile()
{
    static const QString f = QStringLiteral("/etc/zirah/devboards");
    return f;
}
inline bool hardwareOn() { return QFile::exists(flagFile()); }

// Every interface (USBGuard's "with-interface": class:subclass:protocol) is
// a serial port, the maker's own or a firmware loader
inline bool quietInterfaces(const QString &withInterface)
{
    static const QRegularExpression triple(QStringLiteral("\\b([0-9a-f]{2}):([0-9a-f]{2}):([0-9a-f]{2})\\b"));
    bool any = false;
    for (auto m = triple.globalMatch(withInterface.toLower()); m.hasNext();) {
        const auto x = m.next();
        const QString cls = x.captured(1), sub = x.captured(2);
        any = true;
        if (cls == QLatin1String("02") && sub == QLatin1String("02")) continue;   // CDC-ACM: a serial port
        if (cls == QLatin1String("0a")) continue;                                 // CDC data (the port's data half)
        if (cls == QLatin1String("ff")) continue;                                 // the maker's own (JTAG, SWD, bulk)
        if (cls == QLatin1String("fe") && sub == QLatin1String("01")) continue;   // DFU: the firmware loader
        return false;
    }
    return any;
}

// A value of USBGuard's device attributes, or else from its rule text
inline QString attribute(const QString &rule, const QMap<QString, QString> &attributes, const QString &key)
{
    QString v = attributes.value(key).trimmed();
    if (!v.isEmpty()) return v;
    const int at = rule.indexOf(key + QLatin1String(" \""));
    return at >= 0 ? rule.mid(at + key.size() + 2).section(u'"', 0, 0) : QString();
}

enum class Listed { No, Yes, NotYet };

// Whether the device at USB port viaPort (USBGuard's "via-port", like "1-4")
// is on Zirah's list, by its udev record; its kind (probe, cable,
// programmer, analyser, instrument, board) in *kind. NotYet while udev hasn't
// finished with it (USBGuard and udev see a new device at the same moment).
inline Listed listed(const QString &viaPort, const QString &usbId, QString *kind)
{
    static const QRegularExpression portRe(QStringLiteral("^[0-9]+-[0-9.]+$"));
    if (!portRe.match(viaPort).hasMatch()) return Listed::No;
    const QString sys = QStringLiteral("/sys/bus/usb/devices/") + viaPort;
    QFile vid(sys + QStringLiteral("/idVendor")), pid(sys + QStringLiteral("/idProduct")), dev(sys + QStringLiteral("/dev"));
    if (!vid.open(QIODevice::ReadOnly) || !pid.open(QIODevice::ReadOnly) || !dev.open(QIODevice::ReadOnly)) return Listed::No;
    // The same device USBGuard named (not one plugged in since at that port)
    const QString id = QString::fromLatin1(vid.read(16).trimmed() + ':' + pid.read(16).trimmed());
    if (!usbId.isEmpty() && id.compare(usbId, Qt::CaseInsensitive) != 0) return Listed::No;
    QFile db(QStringLiteral("/run/udev/data/c") + QString::fromLatin1(dev.read(32).trimmed()));
    if (!db.open(QIODevice::ReadOnly)) return Listed::NotYet;
    bool initialized = false, isListed = false;
    for (const QByteArray &l : db.read(65536).split('\n')) {
        if (l.startsWith("I:")) initialized = true;
        else if (l == "E:ZIRAH_BOX_LISTED=1") isListed = true;
        else if (const QByteArrayView pre("E:ZIRAH_BOX_DEVICE="); l.startsWith(pre) && kind) *kind = QString::fromUtf8(l.mid(pre.size()));
    }
    if (!initialized) return Listed::NotYet;
    return isListed ? Listed::Yes : Listed::No;
}

// "debug probe", "JTAG cable"… for the notices
inline QString kindWords(const QString &kind)
{
    if (kind == QLatin1String("probe")) return QStringLiteral("debug probe");
    if (kind == QLatin1String("cable")) return QStringLiteral("JTAG cable");
    if (kind == QLatin1String("programmer")) return QStringLiteral("programmer");
    if (kind == QLatin1String("analyser")) return QStringLiteral("logic analyser");
    if (kind == QLatin1String("instrument")) return QStringLiteral("instrument");
    return QStringLiteral("development board");
}
}
