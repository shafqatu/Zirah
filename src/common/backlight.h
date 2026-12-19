#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// The built-in screen's lamp: which one to turn, how bright it is, and
// turning it. Quick settings, the keyboard's brightness keys, Control Panel ›
// Displays and the battery's card all go through here, so they mean the same
// lamp. The kernel lists them in /sys/class/backlight; a laptop with two
// graphics cards, or an old firmware beside its graphics driver, can have
// several, and only one of them does anything. The kernel's own advice on
// which (Documentation/ABI/stable/sysfs-class-backlight): the firmware's,
// then the platform's, then a graphics card's ("raw"), and of those the one
// whose screen is in use. Turned through logind, which lets the person at
// the computer, and nobody else.
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDir>
#include <QFile>
#include <QString>

namespace ferrix::backlight
{
struct Lamp {
    QString device;                              // "intel_backlight", "" when there is none
    int max = 0, now = 0;
    bool present() const { return max > 0; }
    int percent() const { return max > 0 ? qBound(0, qRound(100.0 * now / max), 100) : -1; }
    // What to write for `percent`: never quite off, a dark screen can't be found again
    int valueFor(int percent) const { return max > 0 ? qMax(1, qRound(max * qBound(1, percent, 100) / 100.0)) : 0; }
};

inline QString word(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.read(256)).trimmed() : QString();
}

// root: a made-up /sys for tests and pictures
inline Lamp read(const QString &root = {})
{
    const QDir dir(root + QStringLiteral("/sys/class/backlight"));
    Lamp best;
    int rank = 99;
    for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString at = dir.filePath(name);
        const int max = word(at + QStringLiteral("/max_brightness")).toInt();
        if (max <= 0) continue;
        const QString type = word(at + QStringLiteral("/type"));
        // A graphics card's lamp hangs on its connector ("card1-eDP-1"), which says whether it's in use
        const bool used = word(at + QStringLiteral("/device/enabled")) == QLatin1String("enabled");
        const int r = type == QLatin1String("firmware") ? 0 : type == QLatin1String("platform") ? 1 : used ? 2 : 3;
        if (r >= rank) continue;
        rank = r;
        best = {name, max, word(at + QStringLiteral("/brightness")).toInt()};
    }
    return best;
}

inline void set(const Lamp &lamp, int percent)
{
    if (!lamp.present()) return;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1/session/auto"),
                                                    QStringLiteral("org.freedesktop.login1.Session"), QStringLiteral("SetBrightness"));
    m << QStringLiteral("backlight") << lamp.device << uint(lamp.valueFor(percent));
    QDBusConnection::systemBus().asyncCall(m);
}
}
