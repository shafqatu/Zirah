#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// The game controllers this computer has now, as the kernel shows them in
// /sys: Xbox (xpad, hid-microsoft), PlayStation (hid-playstation, hid-sony),
// Switch (hid-nintendo) and others, over USB or Bluetooth, with the battery
// the pad itself reports (its power_supply). There is no UPower in Zirah.
// Made-up pads (uinput's, Steam's remapping) are listed apart: they are
// marked `made`, never counted as a person's, and never get a battery.
#include <QList>
#include <QString>
#include <QVariantList>

namespace zirah::games
{
struct Pad
{
    QString id;        // stable while plugged in: the input device's syspath
    QString name;      // as the pad says ("Xbox Wireless Controller")
    QString kind;      // xbox, playstation, switch, valve, other
    QString bus;       // usb, bluetooth, other
    QString event;     // /dev/input/eventN (for the button test), may be empty
    QString uniq;      // the Bluetooth address when it has one
    int battery = -1;  // 0–100, -1 when the pad doesn't say
    QString charge;    // charging, full, discharging, empty when unknown
    bool made = false; // uinput's (/sys/devices/virtual/input)
    bool rumble = false;
};

// root: a made-up /sys for the tests ("" = the real one)
QList<Pad> listPads(const QString &root = {});
QVariantList padsToList(const QList<Pad> &pads);
QString kindOf(quint16 vendor, const QString &name);
} // namespace zirah::games
