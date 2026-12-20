#pragma once
// Uninstalling an app in a person's own Linux box (Lockers), for the shell's
// Uninstall card (src/shell/uninstall.cpp): which software package the app came
// in, what goes with it, and taking it out, with the box's own package
// manager. The Installer's two boxes keep a record of what they put in, so
// appsbox.cpp takes those apart by itself; here only the box knows.
// 20 December 2026.
//
// uninstallScript() runs in the box as its root (the person, outside):
//
//   sh -c SCRIPT uninstall look   APP            what would happen, nothing is changed
//   sh -c SCRIPT uninstall remove APP NAMES      does it, unless something goes that isn't in NAMES
//                                                (packages with commas between, "" for none)
//
// APP is its .desktop file's name in the box, without ".desktop". The same
// lines of the script answer both, so what goes is what was shown.
//
//   - Packages that need the app's package go with it: no package manager
//     leaves them. The card names them.
//   - The parts only it needed go too. But taking the Calculator out of a box
//     with the "gnome" package takes that package along, and then every app of
//     GNOME looks like a part nobody needs. When something else goes along,
//     the apps among the parts are marked as wanted first, and stay.
//   - What lay around unneeded before stays as it was: it isn't this app's.
//   - Nothing the box itself runs on is taken out.
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace lockers
{
struct BoxAppLook
{
    // "package": the box's software manager put it there and can take it out
    // "gone":    the app isn't in the box any more (apt in its terminal, say)
    // "hand":    it's in the box, but not from its software manager
    // "vital":   the box itself needs it, or the package manager refuses
    // "stuck":   the package manager couldn't say; `why` has its words
    // "changed": (remove) something else would go now than was shown
    // "busy":    (remove) something else is being installed or taken out in the box
    QString state, package, version, why;
    QStringList needs;      // packages that need it, so they go too
    QStringList parts;      // packages only it needed
    bool someParts = false; // there are such parts, but how many shows only when it's done
    QStringList apps;       // other apps with an entry that go with all that, by name
    qint64 bytes = 0;       // what all of it takes
    QStringList still;      // after "remove": the apps that are in the box now (.desktop names)
    QJsonObject json() const;
};

QString uninstallScript();
BoxAppLook readLook(const QString &output);

/** A box's name, or an app's, as Lockers writes them in an entry (X-Ferrix-Box, X-Ferrix-Box-App). */
bool plainName(const QString &name);
}
