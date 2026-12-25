#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// The only keyboard (0.9.9, the user's answer "If it's the only one"). A USB
// device plugged in while nobody's desktop is in front and unlocked (the
// sign-in screen; the lock screen, the shell says so) stays blocked until
// someone answers its card. If it's a keyboard and no other keyboard is
// there, nobody could type the password to get to that card: so such a
// device is let in at once, for now, and its card still asks after signing
// in or unlocking (it keeps working while the card is up, so it can answer;
// Block blocks it). service.cpp decides (usbPresence, UsbOnlyKeyboard).
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QString>

namespace zirah::onlykeyboard
{
// Nothing but a keyboard: every interface (USBGuard's "with-interface",
// class:subclass:protocol) is HID (03), and one of them is a keyboard
// (03:01:01, the boot keyboard every USB keyboard has, so a computer's
// firmware can use it). The others may be its pointer (03:01:02) or its
// extra keys and a receiver's other parts (03:00:00: HID, whose reports say
// what they are, which USBGuard can't see before the device is let in). HID
// can only type and point. A keyboard with a drive, a network adapter,
// sound, a serial port or the maker's own part (anything but HID) isn't one,
// and neither is HID without a keyboard (a mouse, a security key).
inline bool keyboardOnly(const QString &withInterface)
{
    static const QRegularExpression triple(QStringLiteral("\\b([0-9a-f]{2}):([0-9a-f]{2}):([0-9a-f]{2})\\b"));
    bool keyboard = false, any = false;
    for (auto m = triple.globalMatch(withInterface.toLower()); m.hasNext();) {
        const auto x = m.next();
        any = true;
        if (x.captured(1) != QLatin1String("03")) return false;
        if (x.captured(2) == QLatin1String("01") && x.captured(3) == QLatin1String("01")) keyboard = true;
    }
    return any && keyboard;
}

// How many keyboards this computer has now: input devices with all of the
// first keys, Esc to D, as udev tells a keyboard (ID_INPUT_KEYBOARD). That is
// a laptop's own, USB ones already let in (a blocked one has no input device),
// Bluetooth ones connected. Not uinput's made-up ones (/sys/devices/virtual/
// input): nobody can type on those. root: a made-up /sys, for the tests.
inline int keyboards(const QString &root = {})
{
    const QDir dir(root + QStringLiteral("/sys/class/input"));
    const QString virtualInput = QFileInfo(root + QStringLiteral("/sys/devices/virtual/input")).canonicalFilePath();
    int n = 0;
    for (const QString &e : dir.entryList({QStringLiteral("input*")}, QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString path = dir.filePath(e);
        if (!virtualInput.isEmpty() && QFileInfo(path).canonicalFilePath().startsWith(virtualInput + u'/')) continue;
        QFile f(path + QStringLiteral("/capabilities/key"));
        if (!f.open(QIODevice::ReadOnly)) continue;
        // Words of the machine's size, highest first: the last holds keys 0–63
        const QList<QByteArray> words = f.read(4096).trimmed().split(' ');
        bool ok = false;
        const quint64 low = words.last().toULongLong(&ok, 16);
        if (ok && (low & 0xFFFFFFFEull) == 0xFFFFFFFEull) ++n;
    }
    return n;
}

// Nobody's desktop is in front: seat0's session is the sign-in screen's
// (logind's class "greeter"), or there is none (a text console's login).
// The lock screen can't be told from here (Zirah's doesn't set logind's
// LockedHint): the shell says so (UsbOnlyKeyboard).
inline bool signInInFront(const QString &root = {})
{
    auto value = [](const QString &file, const QByteArray &key) {
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly)) return QByteArray();
        for (const QByteArray &line : f.read(16384).split('\n'))
            if (line.startsWith(key + '=')) return line.mid(key.size() + 1).trimmed();
        return QByteArray();
    };
    const QByteArray active = value(root + QStringLiteral("/run/systemd/seats/seat0"), "ACTIVE");
    if (active.isEmpty()) return true;
    if (active.contains('/')) return false;
    return value(root + QStringLiteral("/run/systemd/sessions/") + QString::fromLatin1(active), "CLASS") == "greeter";
}
}   // namespace zirah::onlykeyboard
