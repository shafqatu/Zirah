#pragma once
// Chromium-based and Electron apps on Zirah (docs/design.md "Typing"):
// Zirah has no X11 and types through Fcitx on input-method-v2, which apps
// reach with text-input-v3. Chromium and Electron need switches for both:
//
//   --ozone-platform-hint=auto          Wayland (default only since Chromium
//                                       140 / Electron 38)
//   --enable-wayland-ime                Wayland's input method instead of GTK's
//   --wayland-text-input-version=3      text-input-v3 (default since ~M137,
//                                       needed before)
//
// Zirah adds them, never takes the person's own away:
//   - Flatpak apps (Zirah Store after an install or update, and each login
//     for apps already there): Chromium-family browsers get the switches
//     added to their wrapper's flags file (~/.var/app/ID/config/NAME-flags.conf,
//     Flathub's "cobalt" wrappers); every Chromium or Electron app also gets
//     a desktop entry of the person's own (~/.local/share/applications, same
//     name as the exported one, so it takes its place) whose Exec passes the
//     switches after the app id. A person's own entry is added to, not
//     replaced. Zirah's copy goes when its app does (storeentry.h). Electron apps that ask only for X11 get the Wayland socket
//     (less than X11 would give them; without it they can't open at all),
//     and every Flatpak gets ELECTRON_OZONE_PLATFORM_HINT=auto.
//   - Apps in the Debian or Fedora box (Lockers, the installer): the
//     exported entry's command gets the switches (boxes already set
//     ELECTRON_OZONE_PLATFORM_HINT=wayland).
#include <QString>
#include <QStringList>

namespace zirah::chromium {

/** The switches, in the order they're added. */
QStringList switches();

/** @p exec (a desktop entry's Exec value) with the missing switches put right
    after @p anchor (the program, or a Flatpak app's id); unchanged when every
    switch is there already or @p anchor isn't found. */
QString withSwitches(const QString &exec, const QString &anchor);

/** Adds the missing switches to a Chromium flags file, one per line, keeping
    every line the person wrote. Returns true if the file changed. */
bool addToFlagsFile(const QString &path);

/** A folder holds a Chromium or Electron program (chrome-sandbox, app.asar,
    libcef.so, the crash handler), looking @p depth levels down. */
bool folderLooksChromium(const QString &dir, int depth = 5);

/** A box app's command looks like a Chromium-based browser or Electron app
    (by its program's name), for entries exported before Zirah knew. */
bool commandLooksChromium(const QString &exec);

/** A Flatpak app (installed system-wide or for the person) was installed or
    updated: give it the switches if it's Chromium or Electron. */
void applyToFlatpak(const QString &appId);

/** Deletes the entries Zirah made for Flatpak apps that are no longer
    installed: after one was removed, and at each sweep. */
void forgetGone();

/** Every installed Flatpak app, and every app exported from a box, once at
    login; quick when nothing changed. Also the per-person override that
    sets ELECTRON_OZONE_PLATFORM_HINT for all Flatpaks. */
void sweep();

}   // namespace zirah::chromium
