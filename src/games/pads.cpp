// SPDX-License-Identifier: GPL-3.0-or-later
#include "pads.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QVariantMap>

#include <algorithm>

namespace zirah::games
{
namespace
{
QString readLine(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.read(512)).trimmed();
}

// The bit `bit` of a /sys capabilities file: words of the machine's size,
// highest first
bool hasBit(const QString &path, int bit)
{
    const QStringList words = readLine(path).split(u' ', Qt::SkipEmptyParts);
    if (words.isEmpty()) return false;
    const int bitsPerWord = sizeof(long) * 8;
    const int w = bit / bitsPerWord;
    if (w >= words.size()) return false;
    bool ok = false;
    const quint64 v = words.at(words.size() - 1 - w).toULongLong(&ok, 16);
    return ok && (v >> (bit % bitsPerWord)) & 1u;
}

constexpr int BTN_GAMEPAD_ = 0x130, BTN_JOYSTICK_ = 0x120, BTN_SOUTH_ = 0x130;
constexpr int FF_RUMBLE_ = 0x50;
} // namespace

QString kindOf(quint16 vendor, const QString &name)
{
    const QString n = name.toLower();
    if (vendor == 0x045e || n.contains(u"xbox")) return QStringLiteral("xbox");
    if (vendor == 0x054c || n.contains(u"dualsense") || n.contains(u"dualshock") || n.contains(u"playstation"))
        return QStringLiteral("playstation");
    if (vendor == 0x057e || n.contains(u"pro controller") || n.contains(u"joy-con")) return QStringLiteral("switch");
    if (vendor == 0x28de) return QStringLiteral("valve");
    return QStringLiteral("other");
}

QList<Pad> listPads(const QString &root)
{
    QList<Pad> pads;
    const QDir inputs(root + QStringLiteral("/sys/class/input"));
    const QString virtualInput = QFileInfo(root + QStringLiteral("/sys/devices/virtual/input")).canonicalFilePath();

    // Batteries of devices (not the computer's own): where they sit in /sys
    struct Battery { QString dir, real; };
    QList<Battery> batteries;
    const QDir supplies(root + QStringLiteral("/sys/class/power_supply"));
    for (const QString &s : supplies.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString dir = supplies.filePath(s);
        if (readLine(dir + QStringLiteral("/scope")) != QLatin1String("Device")) continue;
        const QString real = QFileInfo(dir).canonicalFilePath();
        if (!real.isEmpty()) batteries.append({dir, real});
    }

    for (const QString &e : inputs.entryList({QStringLiteral("input*")}, QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString dir = inputs.filePath(e);
        const QString caps = dir + QStringLiteral("/capabilities/key");
        // A pad has the gamepad buttons (BTN_SOUTH…) or a joystick's
        if (!hasBit(caps, BTN_GAMEPAD_) && !hasBit(caps, BTN_SOUTH_) && !hasBit(caps, BTN_JOYSTICK_)) continue;
        // and sticks (EV_ABS)
        if (!hasBit(dir + QStringLiteral("/capabilities/ev"), 3)) continue;
        Pad p;
        const QString real = QFileInfo(dir).canonicalFilePath();
        p.id = real.isEmpty() ? dir : real;
        p.name = readLine(dir + QStringLiteral("/name"));
        p.uniq = readLine(dir + QStringLiteral("/uniq"));
        p.made = !virtualInput.isEmpty() && real.startsWith(virtualInput + u'/');
        bool ok = false;
        const quint16 vendor = quint16(readLine(dir + QStringLiteral("/id/vendor")).toUInt(&ok, 16));
        const QString bustype = readLine(dir + QStringLiteral("/id/bustype"));
        p.bus = bustype == QLatin1String("0003") ? QStringLiteral("usb")
              : bustype == QLatin1String("0005") ? QStringLiteral("bluetooth") : QStringLiteral("other");
        p.kind = kindOf(ok ? vendor : 0, p.name);
        p.rumble = hasBit(dir + QStringLiteral("/capabilities/ff"), FF_RUMBLE_);
        const QStringList events = QDir(dir).entryList({QStringLiteral("event*")}, QDir::Dirs | QDir::NoDotAndDotDot | QDir::System);
        if (!events.isEmpty()) p.event = QStringLiteral("/dev/input/") + events.first();

        // Its battery: the power_supply that sits under the same HID device
        // (hid-playstation, hid-nintendo, xpad and hid-input's own battery
        // all hang it there). The closest parent wins.
        if (!p.made) {
            int best = -1;
            QString bestDir;
            for (const Battery &b : batteries) {
                // the device the battery belongs to: power_supply/<name> → ../..
                const QString owner = b.real.section(u'/', 0, -3);
                if (owner.isEmpty() || !real.startsWith(owner + u'/')) continue;
                if (owner.size() > best) { best = int(owner.size()); bestDir = b.dir; }
            }
            if (!bestDir.isEmpty()) {
                bool okc = false;
                const int c = readLine(bestDir + QStringLiteral("/capacity")).toInt(&okc);
                if (okc) p.battery = qBound(0, c, 100);
                else {
                    // Some pads only give a level
                    const QString level = readLine(bestDir + QStringLiteral("/capacity_level"));
                    p.battery = level == QLatin1String("Full") ? 100 : level == QLatin1String("High") ? 80
                              : level == QLatin1String("Normal") ? 55 : level == QLatin1String("Low") ? 20
                              : level == QLatin1String("Critical") ? 5 : -1;
                }
                const QString status = readLine(bestDir + QStringLiteral("/status")).toLower();
                p.charge = status == QLatin1String("charging") ? QStringLiteral("charging")
                         : status == QLatin1String("full") ? QStringLiteral("full")
                         : status == QLatin1String("discharging") ? QStringLiteral("discharging") : QString();
            }
        }
        pads << p;
    }
    // The person's own first, in the order they came
    std::stable_sort(pads.begin(), pads.end(), [](const Pad &a, const Pad &b) { return !a.made && b.made; });
    return pads;
}

QVariantList padsToList(const QList<Pad> &pads)
{
    QVariantList out;
    for (const Pad &p : pads)
        out << QVariantMap{
            {QStringLiteral("id"), p.id}, {QStringLiteral("name"), p.name}, {QStringLiteral("kind"), p.kind},
            {QStringLiteral("bus"), p.bus}, {QStringLiteral("event"), p.event}, {QStringLiteral("uniq"), p.uniq},
            {QStringLiteral("battery"), p.battery}, {QStringLiteral("charge"), p.charge},
            {QStringLiteral("made"), p.made}, {QStringLiteral("rumble"), p.rumble},
        };
    return out;
}
} // namespace zirah::games
