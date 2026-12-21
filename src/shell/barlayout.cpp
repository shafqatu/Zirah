// SPDX-License-Identifier: GPL-3.0-or-later
#include "barlayout.h"

#include <QRegularExpression>
#include <QSet>

namespace zirah::barlayout {

const QStringList &startOwn() { static const QStringList l{"start", "over", "app"}; return l; }
const QStringList &endOwn()
{
    static const QStringList l{"lights", "flag", "professor", "sec", "upd", "act", "net", "sound", "bt", "bat", "alarm", "bell", "weather", "clock", "power"};
    return l;
}
const QStringList &extras() { static const QStringList l{"menus", "shot", "clip", "emoji", "search", "spaces", "desk", "dnd"}; return l; }
const QStringList &staysOn() { static const QStringList l{"start", "power", "sec", "net", "lights"}; return l; }
const QStringList &lightsOff() { static const QStringList l{"music", "timer", "event", "phone", "clouds", "travel", "once", "keys"}; return l; }
QStringList items() { return startOwn() + endOwn() + extras(); }

bool isPlugin(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^plugin:[a-z0-9][a-z0-9/#._-]{0,59}$"));
    return re.match(id).hasMatch() && !id.contains(QLatin1String(".."));
}

static bool known(const QString &id) { return items().contains(id) || isPlugin(id); }

QVariantMap layoutOf(const QStringList &start, const QStringList &middle, const QStringList &end)
{
    return {{"start", start}, {"middle", middle}, {"end", end}};
}

QStringList zoneOf(const QVariantMap &layout, const QString &zone)
{
    QStringList out;
    for (const QVariant &v : layout.value(zone).toList()) out << v.toString();
    return out;
}

bool onBar(const QVariantMap &layout, const QString &id)
{
    return zoneOf(layout, "start").contains(id) || zoneOf(layout, "middle").contains(id) || zoneOf(layout, "end").contains(id);
}

QVariantMap preset(const QString &name)
{
    if (name == "clock") {
        QStringList end = endOwn();
        end.removeAll("clock");
        return layoutOf(startOwn(), {"clock"}, end);
    }
    if (name == "basics")
        return layoutOf({"start", "app"}, {}, {"lights", "sec", "upd", "net", "sound", "bat", "bell", "clock", "power"});
    return layoutOf(startOwn(), {}, endOwn());
}

QVariantMap firstLayout(const QStringList &without)
{
    QStringList end = endOwn();
    for (const QString &k : without)
        if (!staysOn().contains(k)) end.removeAll(k);
    return layoutOf(startOwn(), {}, end);
}

// Put an item that comes back onto the bar where Zirah's order has it: before
// the first of those after it in that order that is there, in its own zone;
// the extras at the end of the start zone ("menus" after the app's name)
static void putBack(QStringList &start, QStringList &end, const QString &id)
{
    // A plugin's item: at the start of the end zone, after the lights, the keyboard and the professor
    if (isPlugin(id)) {
        int at = 0;
        for (const char *k : {"lights", "flag", "professor"})
            at = qMax(at, end.indexOf(QLatin1String(k)) + 1);
        end.insert(at, id);
        return;
    }
    if (extras().contains(id)) {
        const int app = start.indexOf("app");
        if (id == "menus" && app >= 0) start.insert(app + 1, id);
        else start.append(id);
        return;
    }
    const bool inStart = startOwn().contains(id);
    QStringList &zone = inStart ? start : end;
    const QStringList &own = inStart ? startOwn() : endOwn();
    for (int i = own.indexOf(id) + 1; i < own.size(); ++i) {
        const int at = zone.indexOf(own.at(i));
        if (at >= 0) { zone.insert(at, id); return; }
    }
    zone.append(id);
}

QVariantMap clean(const QVariantMap &in)
{
    QSet<QString> seen{"start", "power"};
    QStringList zones[3];
    const char *const names[3] = {"start", "middle", "end"};
    int plugins = 0;   // at most 20 of them
    for (int z = 0; z < 3; ++z)
        for (const QString &id : zoneOf(in, QString::fromLatin1(names[z]))) {
            if (!known(id) || seen.contains(id)) continue;
            if (isPlugin(id) && ++plugins > 20) continue;
            seen.insert(id);
            zones[z] << id;
        }
    zones[0].prepend("start");
    zones[2].append("power");
    for (const QString &id : staysOn())
        if (!seen.contains(id)) { seen.insert(id); putBack(zones[0], zones[2], id); }
    return layoutOf(zones[0], zones[1], zones[2]);
}

QVariantMap withItem(const QVariantMap &layout, const QString &id, bool on)
{
    QStringList start = zoneOf(layout, "start"), middle = zoneOf(layout, "middle"), end = zoneOf(layout, "end");
    if (!known(id)) return layout;
    if (on && !onBar(layout, id)) putBack(start, end, id);
    if (!on && !staysOn().contains(id)) { start.removeAll(id); middle.removeAll(id); end.removeAll(id); }
    return clean(layoutOf(start, middle, end));
}

}   // namespace zirah::barlayout
