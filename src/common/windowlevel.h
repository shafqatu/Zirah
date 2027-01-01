#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// How see-through windows are, each look its own (0.9.14, the person's pick
// "Each look its own"): shell.json prefs "look.window.frosted", ".glass",
// ".gel", ".unix", ".gray" and ".mono", 0 solid to 100, -1 the look's own
// (30% in Frosted and Glass, Solid in the others; Theme.winOwn). Switching
// looks brings back that look's level; Control Panel › Appearance › See-through
// windows and its "Back to Zirah's own" change the current look's only.
//
// Until 0.9.13 there was one "look.window" for all. It could be set only in
// Frosted and Glass (the card had no slider in the other looks) and which of
// the two wasn't noted, so it goes to both; the other looks start at their own.
//
// The shell (its prefs, the compositor's blur) and every app (Theme.winSee,
// common/zirahapp.cpp) read it through here; QML writes it with Theme.t.style,
// whose names these are (tests/tst_windowlevel.cpp holds them to Theme.qml).
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>

namespace zirah::windowlevel
{
// Theme.qml's style for a look's name ("Unix Classic" → "unix"); a name it
// doesn't know is drawn as Frosted there, so it is Frosted here too
inline QString lookId(const QString &theme)
{
    if (theme == QLatin1String("Glass")) return QStringLiteral("glass");
    if (theme == QLatin1String("Gel")) return QStringLiteral("gel");
    if (theme == QLatin1String("Unix Classic")) return QStringLiteral("unix");
    if (theme == QLatin1String("Gray Classic")) return QStringLiteral("gray");
    if (theme == QLatin1String("Mono")) return QStringLiteral("mono");
    return QStringLiteral("frosted");
}

inline QString keyFor(const QString &theme) { return QStringLiteral("look.window.") + lookId(theme); }

inline const QStringList &keys()
{
    static const QStringList k{QStringLiteral("look.window.frosted"), QStringLiteral("look.window.glass"),
                               QStringLiteral("look.window.gel"), QStringLiteral("look.window.unix"),
                               QStringLiteral("look.window.gray"), QStringLiteral("look.window.mono")};
    return k;
}

// 0.9.13's one "look.window" into the looks' own, once: true when it moved.
// A level that was chosen (0..100) goes to Frosted and Glass; "the look's own"
// (-1, or anything else) needs nothing. The old key goes either way.
inline bool migrate(QVariantMap &prefs)
{
    const QString old = QStringLiteral("look.window");
    if (!prefs.contains(old)) return false;
    bool ok = false;
    const double v = prefs.value(old).toDouble(&ok);
    prefs.remove(old);
    for (const QString &k : keys())
        if (prefs.contains(k)) return true;              // already moved: the looks' own win
    if (ok && v >= 0) {
        const int level = qBound(0, qRound(v), 100);
        prefs.insert(QStringLiteral("look.window.frosted"), level);
        prefs.insert(QStringLiteral("look.window.glass"), level);
    }
    return true;
}

// The level chosen for a look, in percent, or -1 for the look's own
inline double chosen(const QVariantMap &prefs, const QString &theme)
{
    bool ok = false;
    const double v = prefs.value(keyFor(theme)).toDouble(&ok);
    return ok && v >= 0 ? qMin(v, 100.0) : -1.0;
}

// What Theme.winSee gets: 0 (solid) to 1, or -1 for the look's own. Reduce
// transparency (Accessibility) makes every look's windows solid.
inline double see(const QVariantMap &prefs, const QString &theme)
{
    if (prefs.value(QStringLiteral("a11y.solid")).toBool()) return 0.0;
    const double v = chosen(prefs, theme);
    return v < 0 ? -1.0 : v / 100.0;
}

// Whether a look's windows let anything through at all (the compositor blurs
// Zirah's windows only then): the look's own is open in Frosted and Glass
inline bool open(const QVariantMap &prefs, const QString &theme)
{
    const double s = see(prefs, theme);
    const QString id = lookId(theme);
    return s < 0 ? (id == QLatin1String("frosted") || id == QLatin1String("glass")) : s > 0;
}
}
