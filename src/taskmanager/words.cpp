// SPDX-License-Identifier: GPL-3.0-or-later
// The services people meet most in Task Manager, in plain words: what each is
// called and what it does. Anything else is named by systemd's own
// description of it (Zirah's services have plain ones).
#include "monitorparts.h"

#include <QCoreApplication>

namespace
{
struct Words { const char *name, *what, *glyph; };

// System services
const QHash<QString, Words> &systemWords()
{
    static const QHash<QString, Words> w{
        {"zirah-versiond.service", {QT_TRANSLATE_NOOP("Monitor", "Older versions of people’s files"),
                                    QT_TRANSLATE_NOOP("Monitor", "Keeps the one before each time a file in your folders changes, so you can go back to it. Part of Zirah."), "versions"}},
        {"zirah-securityd.service", {QT_TRANSLATE_NOOP("Monitor", "Security"),
                                     QT_TRANSLATE_NOOP("Monitor", "Counts what each app sends and receives, keeps the app firewall’s rules and Zirah’s other safety checks. Part of Zirah."), "shield"}},
        {"opensnitchd.service", {QT_TRANSLATE_NOOP("Monitor", "Network guard"),
                                 QT_TRANSLATE_NOOP("Monitor", "Asks before a program goes online for the first time, and keeps the ones you blocked off the network."), "guard"}},
        // (Debian's package names it opensnitch.service; its program is opensnitchd)
        {"opensnitch.service", {QT_TRANSLATE_NOOP("Monitor", "Network guard"),
                                QT_TRANSLATE_NOOP("Monitor", "Asks before a program goes online for the first time, and keeps the ones you blocked off the network."), "guard"}},
        {"zirah-aid.service", {QT_TRANSLATE_NOOP("Monitor", "AI models"),
                               QT_TRANSLATE_NOOP("Monitor", "Fetches and keeps the AI models, and starts and stops the AI engine. It never runs a model itself."), "chip"}},
        {"zirah-diaryd.service", {QT_TRANSLATE_NOOP("Monitor", "Lockers diary"),
                                  QT_TRANSLATE_NOOP("Monitor", "Notes which files the apps in your lockers open, for their diary."), "list"}},
        {"zirah-flathub.service", {QT_TRANSLATE_NOOP("Monitor", "Store’s apps"),
                                   QT_TRANSLATE_NOOP("Monitor", "Keeps Zirah Store to Flathub’s checked publishers."), "shield"}},
        {"zirah-lend.service", {QT_TRANSLATE_NOOP("Monitor", "Lending"),
                                QT_TRANSLATE_NOOP("Monitor", "Keeps a borrower’s space and its walls in place while this computer is lent."), "lock"}},
        {"zirah-boot-check.service", {QT_TRANSLATE_NOOP("Monitor", "Start check"),
                                      QT_TRANSLATE_NOOP("Monitor", "Checks that the sign-in screen and the desktop came up, so a new version that breaks them isn’t kept."), "check"}},
        {"seatd.service", {QT_TRANSLATE_NOOP("Monitor", "Screen and keyboard"),
                           QT_TRANSLATE_NOOP("Monitor", "Hands the screen, keyboard and mouse to the desktop of whoever is signed in."), "desktop"}},
        {"systemd-nsresourced.service", {QT_TRANSLATE_NOOP("Monitor", "Accounts for boxes"),
                                         QT_TRANSLATE_NOOP("Monitor", "Hands out the accounts that walled boxes and apps use inside their walls."), "services"}},
        {"udisks2.service", {QT_TRANSLATE_NOOP("Monitor", "Drives"),
                             QT_TRANSLATE_NOOP("Monitor", "Finds drives and USB sticks, and opens, ejects and formats them for Files."), "chip"}},
        {"usbguard-dbus.service", {QT_TRANSLATE_NOOP("Monitor", "USB guard’s questions"),
                                   QT_TRANSLATE_NOOP("Monitor", "Lets Zirah ask you about a USB device that USB guard holds back."), "shield"}},
        {"zirah-ai-engine.service", {QT_TRANSLATE_NOOP("Monitor", "AI engine"),
                                     QT_TRANSLATE_NOOP("Monitor", "Runs the language model for Ask Professor, on this computer only."), "chip"}},
        {"zirah-ai-engine-gpu.service", {QT_TRANSLATE_NOOP("Monitor", "AI engine"),
                                         QT_TRANSLATE_NOOP("Monitor", "Runs the language model for Ask Professor, on this computer only."), "chip"}},
        {"zirah-ai-meaning.service", {QT_TRANSLATE_NOOP("Monitor", "Search by meaning"),
                                      QT_TRANSLATE_NOOP("Monitor", "Reads the words in your files so Search can find them by what they mean, on this computer only."), "meaning"}},
        {"zirah-ai-paint.service", {QT_TRANSLATE_NOOP("Monitor", "AI painter"),
                                    QT_TRANSLATE_NOOP("Monitor", "Makes pictures from words for Paint, on this computer only."), "chip"}},
        {"zirah-ai-paint-gpu.service", {QT_TRANSLATE_NOOP("Monitor", "AI painter"),
                                        QT_TRANSLATE_NOOP("Monitor", "Makes pictures from words for Paint, on this computer only."), "chip"}},
        {"zirah-updated.service", {QT_TRANSLATE_NOOP("Monitor", "Updates"),
                                   QT_TRANSLATE_NOOP("Monitor", "Looks for Zirah’s updates and puts them in."), "update"}},
        {"zirah-printbox.service", {QT_TRANSLATE_NOOP("Monitor", "Printer box"),
                                    QT_TRANSLATE_NOOP("Monitor", "Runs printer makers’ own drivers in a walled box, for printers that need them."), "printer"}},
        {"zirah-power.service", {QT_TRANSLATE_NOOP("Monitor", "Power settings"),
                                 QT_TRANSLATE_NOOP("Monitor", "Puts the power mode and the battery’s charge limit in place."), "battery"}},
        {"zirah-unplugged.service", {QT_TRANSLATE_NOOP("Monitor", "Battery notes"),
                                     QT_TRANSLATE_NOOP("Monitor", "Notes what each service and app had used when the charger came out, for Task Manager’s While on battery."), "battery"}},
        {"iwd.service", {QT_TRANSLATE_NOOP("Monitor", "Wi-Fi"), QT_TRANSLATE_NOOP("Monitor", "Connects to Wi-Fi networks."), "wifi"}},
        {"bluetooth.service", {QT_TRANSLATE_NOOP("Monitor", "Bluetooth"),
                               QT_TRANSLATE_NOOP("Monitor", "Connects Bluetooth devices: headphones, mice, keyboards."), "bluetooth"}},
        {"systemd-journald.service", {QT_TRANSLATE_NOOP("Monitor", "System messages"),
                                      QT_TRANSLATE_NOOP("Monitor", "Keeps the messages of every program and service, for Console."), "list"}},
        {"systemd-logind.service", {QT_TRANSLATE_NOOP("Monitor", "Sign-ins"),
                                    QT_TRANSLATE_NOOP("Monitor", "Knows who is signed in, and minds the lid and the power button."), "lock"}},
        {"systemd-udevd.service", {QT_TRANSLATE_NOOP("Monitor", "Devices"), QT_TRANSLATE_NOOP("Monitor", "Gets each device ready when it’s plugged in."), "chip"}},
        {"systemd-resolved.service", {QT_TRANSLATE_NOOP("Monitor", "Names on the internet"),
                                      QT_TRANSLATE_NOOP("Monitor", "Turns web addresses into the numbers computers use (DNS)."), "globe"}},
        {"systemd-networkd.service", {QT_TRANSLATE_NOOP("Monitor", "Network connections"),
                                      QT_TRANSLATE_NOOP("Monitor", "Sets up the network on each cable and Wi-Fi connection."), "wifi"}},
        {"systemd-timesyncd.service", {QT_TRANSLATE_NOOP("Monitor", "Clock"), QT_TRANSLATE_NOOP("Monitor", "Keeps the clock right, from time servers on the internet."), "clock"}},
        {"systemd-oomd.service", {QT_TRANSLATE_NOOP("Monitor", "Memory guard"),
                                  QT_TRANSLATE_NOOP("Monitor", "Ends what uses too much memory before the computer stops answering."), "mem"}},
        {"polkit.service", {QT_TRANSLATE_NOOP("Monitor", "Administrator checks"),
                            QT_TRANSLATE_NOOP("Monitor", "Asks for an administrator’s password when something needs one."), "lock"}},
        {"dbus.service", {QT_TRANSLATE_NOOP("Monitor", "Message bus"), QT_TRANSLATE_NOOP("Monitor", "Carries messages between programs and services."), "services"}},
        {"dbus-broker.service", {QT_TRANSLATE_NOOP("Monitor", "Message bus"), QT_TRANSLATE_NOOP("Monitor", "Carries messages between programs and services."), "services"}},
        {"greetd.service", {QT_TRANSLATE_NOOP("Monitor", "Sign-in"), QT_TRANSLATE_NOOP("Monitor", "Shows the sign-in screen and starts your desktop."), "lock"}},
        {"cups.service", {QT_TRANSLATE_NOOP("Monitor", "Printing"), QT_TRANSLATE_NOOP("Monitor", "Sends documents to printers."), "printer"}},
        {"avahi-daemon.service", {QT_TRANSLATE_NOOP("Monitor", "Devices nearby"),
                                  QT_TRANSLATE_NOOP("Monitor", "Finds printers and other devices on this network."), "wifi"}},
        {"tailscaled.service", {QT_TRANSLATE_NOOP("Monitor", "Tailscale"), QT_TRANSLATE_NOOP("Monitor", "Your tailnet: a private network between your devices."), "globe"}},
        {"usbguard.service", {QT_TRANSLATE_NOOP("Monitor", "USB guard"), QT_TRANSLATE_NOOP("Monitor", "Lets in only the USB devices you allowed."), "shield"}},
        {"rtkit-daemon.service", {QT_TRANSLATE_NOOP("Monitor", "Sound timing"),
                                  QT_TRANSLATE_NOOP("Monitor", "Gives sound programs the processor in time, so sound doesn’t stutter."), "sound"}},
        {"fwupd.service", {QT_TRANSLATE_NOOP("Monitor", "Firmware updates"), QT_TRANSLATE_NOOP("Monitor", "Looks for updates of the computer’s firmware."), "update"}},
        {"init.scope", {QT_TRANSLATE_NOOP("Monitor", "Service manager"), QT_TRANSLATE_NOOP("Monitor", "Starts and stops every service. Part of the system."), "services"}},
    };
    return w;
}
// The person's own services
const QHash<QString, Words> &userWords()
{
    static const QHash<QString, Words> w{
        {"pipewire.service", {QT_TRANSLATE_NOOP("Monitor", "Sound"), QT_TRANSLATE_NOOP("Monitor", "Plays and records sound for every app."), "sound"}},
        {"wireplumber.service", {QT_TRANSLATE_NOOP("Monitor", "Sound devices"),
                                 QT_TRANSLATE_NOOP("Monitor", "Picks the speakers, headphones and microphones as they come and go."), "sound"}},
        {"pipewire-pulse.service", {QT_TRANSLATE_NOOP("Monitor", "Sound for older apps"),
                                    QT_TRANSLATE_NOOP("Monitor", "Lets apps made for PulseAudio play and record sound."), "sound"}},
        {"xdg-desktop-portal.service", {QT_TRANSLATE_NOOP("Monitor", "Portals"),
                                        QT_TRANSLATE_NOOP("Monitor", "Lets walled-in apps open your files or share the screen, when you say so."), "shield"}},
        {"xdg-document-portal.service", {QT_TRANSLATE_NOOP("Monitor", "File portal"),
                                         QT_TRANSLATE_NOOP("Monitor", "Hands walled-in apps the files you chose for them."), "shield"}},
        {"xdg-permission-store.service", {QT_TRANSLATE_NOOP("Monitor", "Permission store"),
                                          QT_TRANSLATE_NOOP("Monitor", "Remembers what you allowed each walled-in app."), "shield"}},
        {"at-spi-dbus-bus.service", {QT_TRANSLATE_NOOP("Monitor", "Accessibility bus"),
                                     QT_TRANSLATE_NOOP("Monitor", "Lets screen readers and other helpers read the apps."), "services"}},
        {"dbus.service", {QT_TRANSLATE_NOOP("Monitor", "Message bus (yours)"), QT_TRANSLATE_NOOP("Monitor", "Carries messages between your apps."), "services"}},
        {"dbus-broker.service", {QT_TRANSLATE_NOOP("Monitor", "Message bus (yours)"), QT_TRANSLATE_NOOP("Monitor", "Carries messages between your apps."), "services"}},
        {"init.scope", {QT_TRANSLATE_NOOP("Monitor", "Service manager (yours)"), QT_TRANSLATE_NOOP("Monitor", "Starts and stops your own services."), "services"}},
        {"zirah-downloads.service", {QT_TRANSLATE_NOOP("Monitor", "Downloads"), QT_TRANSLATE_NOOP("Monitor", "Fetches the files you download, and keeps going when the browser closes."), "down"}},
        {"zirah-clouds.service", {QT_TRANSLATE_NOOP("Monitor", "Cloud drives"),
                                  QT_TRANSLATE_NOOP("Monitor", "Keeps your cloud drives in Files, and sends and fetches their files."), "cloud"}},
        {"zirah-clocks-agent.service", {QT_TRANSLATE_NOOP("Monitor", "Alarms and timers"),
                                        QT_TRANSLATE_NOOP("Monitor", "Rings Zirah Clocks’ alarms and timers, also while Clocks is closed."), "clock"}},
        {"zirah-games.service", {QT_TRANSLATE_NOOP("Monitor", "Games"),
                                 QT_TRANSLATE_NOOP("Monitor", "Turns game mode on while a game runs, and minds the controllers and their batteries."), "chip"}},
        {"zirah-keyring.service", {QT_TRANSLATE_NOOP("Monitor", "Keyring"),
                                   QT_TRANSLATE_NOOP("Monitor", "Keeps your passwords locked, and hands each app only its own."), "lock"}},
        {"zirah-nearby.service", {QT_TRANSLATE_NOOP("Monitor", "Nearby Share"),
                                  QT_TRANSLATE_NOOP("Monitor", "Sends and receives files with phones and computers nearby, when you let them."), "wifi"}},
        {"zirah-pim.service", {QT_TRANSLATE_NOOP("Monitor", "Calendars and contacts"),
                               QT_TRANSLATE_NOOP("Monitor", "Keeps your calendars and contacts with your accounts, and brings reminders while Calendar is closed."), "clock"}},
        {"zirah-search.service", {QT_TRANSLATE_NOOP("Monitor", "File search"),
                                  QT_TRANSLATE_NOOP("Monitor", "Keeps the list of your own files that Search looks in."), "search"}},
        {"filter-chain.service", {QT_TRANSLATE_NOOP("Monitor", "Sound filters"),
                                  QT_TRANSLATE_NOOP("Monitor", "Runs sound filters between the apps and the speakers or the microphone, when one is set up."), "sound"}},
        {"mpris-proxy.service", {QT_TRANSLATE_NOOP("Monitor", "Bluetooth play buttons"),
                                 QT_TRANSLATE_NOOP("Monitor", "Lets the play and pause buttons of Bluetooth headphones work."), "bluetooth"}},
        {"xdg-desktop-portal-zirah.service", {QT_TRANSLATE_NOOP("Monitor", "Screen portal"),
                                              QT_TRANSLATE_NOOP("Monitor", "Takes screenshots and shares the screen for walled-in apps, when you say so."), "shield"}},
        {"xdg-desktop-portal-zirah-apps.service", {QT_TRANSLATE_NOOP("Monitor", "Portal for apps"),
                                                   QT_TRANSLATE_NOOP("Monitor", "Gives walled-in apps Zirah’s Open and Save windows, Open with, notifications and the look."), "shield"}},
    };
    return w;
}
QString tr(const char *s) { return s ? QCoreApplication::translate("Monitor", s) : QString(); }
}

namespace tmwords
{
QString unitName(const QString &unit, bool user)
{
    const auto &w = user ? userWords() : systemWords();
    const auto it = w.constFind(unit);
    return it == w.constEnd() ? QString() : tr(it->name);
}
QString unitWhat(const QString &unit, bool user)
{
    const auto &w = user ? userWords() : systemWords();
    const auto it = w.constFind(unit);
    return it == w.constEnd() ? QString() : tr(it->what);
}
QString unitGlyph(const QString &unit)
{
    for (const auto *w : {&systemWords(), &userWords()})
        if (const auto it = w->constFind(unit); it != w->constEnd()) return QString::fromLatin1(it->glyph);
    if (unit.startsWith(QLatin1String("zirah-backup"))) return QStringLiteral("backup");
    if (unit.contains(QLatin1String("printbox"))) return QStringLiteral("printer");
    if (unit.contains(QLatin1String("pipewire"))) return QStringLiteral("sound");
    if (unit.contains(QLatin1String("getty"))) return QStringLiteral("list");
    return QString();
}
QString processName(const QString &comm)
{
    static const QHash<QString, const char *> names{
        {"wayfire", QT_TRANSLATE_NOOP("Monitor", "Window manager")}, {"zirah-shell", QT_TRANSLATE_NOOP("Monitor", "Top bar and dock")},
        {"swayidle", QT_TRANSLATE_NOOP("Monitor", "Screen lock timer")}, {"systemd-cat", QT_TRANSLATE_NOOP("Monitor", "Log helper")},
        {"zirah-session", QT_TRANSLATE_NOOP("Monitor", "Session")}, {"greetd", QT_TRANSLATE_NOOP("Monitor", "Sign-in")},
        {"wlsunset", QT_TRANSLATE_NOOP("Monitor", "Night light")}, {"zirah-lock", QT_TRANSLATE_NOOP("Monitor", "Lock screen")},
        {"zirah-greeter", QT_TRANSLATE_NOOP("Monitor", "Sign-in screen")}};
    const auto it = names.constFind(comm);
    return it == names.constEnd() ? comm : tr(*it);
}
bool kept(const QString &unit, bool user)
{
    static const QSet<QString> system{"dbus.service", "dbus-broker.service", "systemd-logind.service", "greetd.service", "systemd-journald.service",
                                      "polkit.service", "systemd-udevd.service", "init.scope", "systemd-userdbd.service", "zirah-unplugged.service"};
    static const QSet<QString> mine{"dbus.service", "dbus-broker.service", "init.scope"};
    if (unit.startsWith(QLatin1String("user@")) || unit.startsWith(QLatin1String("user-runtime-dir@"))) return true;
    return user ? mine.contains(unit) : system.contains(unit);
}
bool restartOnly(const QString &unit)
{
    return unit == QLatin1String("zirah-securityd.service") || unit == QLatin1String("opensnitchd.service")
           || unit == QLatin1String("opensnitch.service");
}
}
