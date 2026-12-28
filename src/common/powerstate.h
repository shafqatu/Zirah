#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Is the computer running on its battery, and how full is it: read from the
// battery itself (/sys/class/power_supply). Zirah has no UPower, so nothing
// may ask org.freedesktop.UPower: nobody answers, and "on battery" is then
// never true (Search read on at 5% until 18 Dec 2026 for that reason).
//
// The same rule as the shell's battery in the top bar (shell.cpp,
// readBattery): on battery means nothing powers it, no battery is charging
// and they aren't all full. A mouse's or headphones' battery isn't the
// computer's (its scope is "Device"). Each read of a battery can wake its
// controller, so ask when something is about to start, not on a quick timer.
//
// ZIRAH_POWER_TEST_ROOT: a folder with a made-up /sys, as in Control Panel's
// powersettings.cpp (tests, and pictures of a laptop in a virtual machine).
#include <QDir>
#include <QFile>
#include <QString>

namespace zirah::power
{
struct Now
{
    bool hasBattery = false;
    bool onBattery = false;
    int percent = 100;      // several batteries: their average
};

inline Now read()
{
    const auto line = [](const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.read(256)).trimmed() : QString();
    };
    Now out;
    bool plugged = false;
    int count = 0, sum = 0, charging = 0, full = 0;
    const QDir dir(qEnvironmentVariable("ZIRAH_POWER_TEST_ROOT") + QStringLiteral("/sys/class/power_supply"));
    for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString d = dir.filePath(name) + u'/';
        if (line(d + QStringLiteral("scope")) == QLatin1String("Device")) continue;
        if (line(d + QStringLiteral("type")) != QLatin1String("Battery")) {
            if (line(d + QStringLiteral("online")).toInt() > 0) plugged = true;   // mains, or a USB-C charger
            continue;
        }
        if (line(d + QStringLiteral("present")) == QLatin1String("0")) continue;  // a bay with no battery in it
        ++count;
        sum += line(d + QStringLiteral("capacity")).toInt();
        const QString status = line(d + QStringLiteral("status"));
        if (status == QLatin1String("Charging")) ++charging;
        if (status == QLatin1String("Full")) ++full;
    }
    if (!count) return out;
    out.hasBattery = true;
    out.percent = sum / count;
    out.onBattery = !plugged && !charging && full < count;
    return out;
}

// Control Panel › Power & Battery › "Backups and app updates wait for the
// charger" (power.conf, kept by zirah-power-helper): on unless switched off
inline bool backgroundWaits()
{
    QFile f(QStringLiteral("/var/lib/zirah/power.conf"));
    return !f.open(QIODevice::ReadOnly) || !f.readAll().contains("\nbackground=go\n");
}

// A game plays and Control Panel › Games › "Updates and backups wait" is on
// (the shell's game mode, through zirah-power-helper game on wait)
inline bool gameWaits()
{
    QFile f(QStringLiteral("/run/zirah/game-playing"));
    return f.open(QIODevice::ReadOnly) && f.read(256).contains("\nwait=1\n");
}
}
