// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// What can be on the top bar and in which order (TopBar.qml, BarZones.qml;
// the canvas board "TopBarYourWay", 21 Dec 2026): three zones from where
// reading starts (start, middle, end), each a list of item ids. Zirah's own
// order is the bar as it was before 0.9.6. Start stays first and Power last;
// Security, the network (it opens Quick settings) and the lights that come
// and go (recording, the camera, Cast and the screen reader are among them)
// can move but never leave. QML has the same rules (src/ui/BarItems.qml);
// tests/tst_barlayout.cpp checks that both agree.
#include <QStringList>
#include <QVariantMap>

namespace zirah::barlayout {

// Zirah's own start and end zones, in order
const QStringList &startOwn();
const QStringList &endOwn();
// Off the bar unless the person puts them on: buttons for what has a
// shortcut, and the app's menus on the bar (AppMenuBar.qml, commands work)
const QStringList &extras();
const QStringList &staysOn();
// The lights that come and go which may be switched off; the others always show
const QStringList &lightsOff();
// Every item of Zirah's that can be on the bar
QStringList items();
// A plugin's item ("plugin:" and the plugin's id, src/widgets/CONTRACT.md): kept
// in the layout even while its plugin isn't running, so it comes back where it was
bool isPlugin(const QString &id);

QVariantMap layoutOf(const QStringList &start, const QStringList &middle, const QStringList &end);
QStringList zoneOf(const QVariantMap &layout, const QString &zone);
bool onBar(const QVariantMap &layout, const QString &id);

/** One of the ready-made bars of "Start from": own, clock (in the middle), basics. */
QVariantMap preset(const QString &name);
/** Zirah's own bar without these (settings from before 0.9.6, which hid items another way). */
QVariantMap firstLayout(const QStringList &without);
/** Known items once each; Start first, Power last; what can't leave put back where Zirah's order has it. */
QVariantMap clean(const QVariantMap &layout);
/** An item put on the bar where Zirah's order has it, or taken off (unless it can't leave). */
QVariantMap withItem(const QVariantMap &layout, const QString &id, bool on);

}   // namespace zirah::barlayout
