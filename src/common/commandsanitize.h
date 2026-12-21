#pragma once
// What may be in a list of commands an app gives the top bar ("every command
// findable": src/ui/CommandList.qml → src/common/commandbridge.h → the
// shell's src/shell/appcommands.h). Checked the same way on both sides, the
// shell's being the one that counts: plain text only (no markup, no control
// or direction characters), with limits on lengths and counts; ids of a
// fixed form; nothing the app may not give (the shell's own Window menu, its
// headings and notes). Header only, Qt Core only.
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QVariant>

namespace zirah::commands
{
constexpr int kMaxMenus = 16;
constexpr int kMaxEntries = 400;     // a submenu's entries count too
constexpr int kMaxSubmenu = 60;
constexpr int kApp = 60, kTitle = 40, kLabel = 80, kShortcut = 32, kReason = 120, kWords = 200, kIcon = 600;
constexpr qsizetype kMaxMessage = 512 * 1024;   // one list, as JSON

/** A command's or a menu's id: letters, digits and . _ : - (1 to 64). */
inline bool validId(const QString &id)
{
    static const QRegularExpression form(QStringLiteral("^[A-Za-z0-9._:-]{1,64}$"));
    return form.match(id).hasMatch();
}

/** Plain text of at most `max` characters: control characters become spaces,
 *  direction overrides and the like go, runs of spaces are one. */
inline QString plain(const QString &in, int max)
{
    QString out;
    out.reserve(qMin<qsizetype>(in.size(), qsizetype(max) * 2));
    for (const QChar ch : in) {
        const char16_t u = ch.unicode();
        if (ch.category() == QChar::Other_Control) { out += u' '; continue; }
        if ((u >= 0x202A && u <= 0x202E) || (u >= 0x2066 && u <= 0x2069) || u == 0x2028 || u == 0x2029 || u == 0xFEFF
            || u == 0xFFF9 || u == 0xFFFA || u == 0xFFFB || u == 0xFFFC)
            continue;
        out += ch;
        if (out.size() > max * 2) break;
    }
    out = out.simplified();
    if (out.size() > max) {
        out.truncate(max);
        if (!out.isEmpty() && out.back().isHighSurrogate()) out.chop(1);
    }
    return out;
}

/** A line icon's drawing (an SVG path in a 24-unit box), or "" when it's anything else. */
inline QString iconPath(const QString &in)
{
    static const QRegularExpression form(QStringLiteral("^[MmLlHhVvCcSsQqTtAaZz0-9 .,eE-]{0,600}$"));
    return in.size() <= kIcon && form.match(in).hasMatch() ? in : QString();
}

/** { app, menus, entries } as the app gave it (or as the JSON said), checked:
 *  only menus with a good id and title (never "window"), only entries of those
 *  menus, plain text, the limits above. `runnable` gets every id that may be run. */
inline QJsonObject sanitize(const QVariantMap &in, QSet<QString> *runnable = nullptr)
{
    QJsonArray menus;
    QSet<QString> menuIds;
    for (const QVariant &v : in.value(QStringLiteral("menus")).toList()) {
        if (menus.size() >= kMaxMenus) break;
        const QVariantMap m = v.toMap();
        const QString id = m.value(QStringLiteral("id")).toString();
        const QString title = plain(m.value(QStringLiteral("title")).toString(), kTitle);
        // (the Window menu is the shell's own, always)
        if (!validId(id) || id == QLatin1String("window") || title.isEmpty() || menuIds.contains(id)) continue;
        QJsonObject o{{QStringLiteral("id"), id}, {QStringLiteral("title"), title}};
        if (const QString icon = iconPath(m.value(QStringLiteral("icon")).toString()); !icon.isEmpty()) o.insert(QStringLiteral("icon"), icon);
        // (its icon keeps its way in right-to-left: a play triangle)
        if (const QVariant u = m.value(QStringLiteral("upright")); u.metaType().id() == QMetaType::Bool && u.toBool()) o.insert(QStringLiteral("upright"), true);
        menus.append(o);
        menuIds.insert(id);
    }

    int count = 0;
    auto flag = [](const QVariantMap &e, const char *name, bool otherwise) {
        const QVariant v = e.value(QLatin1String(name));
        switch (v.metaType().id()) {
        case QMetaType::Bool: return v.toBool();
        case QMetaType::Int: case QMetaType::LongLong: case QMetaType::Double: return v.toDouble() != 0;
        default: return otherwise;
        }
    };
    // One command's own fields
    auto command = [&](const QVariantMap &e, const QString &menu) -> QJsonObject {
        const QString id = e.value(QStringLiteral("id")).toString();
        const QString label = plain(e.value(QStringLiteral("label")).toString(), kLabel);
        if (!validId(id) || label.isEmpty()) return {};
        QJsonObject o{{QStringLiteral("id"), id}, {QStringLiteral("label"), label}};
        if (!menu.isEmpty()) o.insert(QStringLiteral("menu"), menu);
        if (const QString s = plain(e.value(QStringLiteral("shortcut")).toString(), kShortcut); !s.isEmpty()) o.insert(QStringLiteral("shortcut"), s);
        if (const QString s = plain(e.value(QStringLiteral("reason")).toString(), kReason); !s.isEmpty()) o.insert(QStringLiteral("reason"), s);
        if (const QString s = plain(e.value(QStringLiteral("words")).toString(), kWords); !s.isEmpty()) o.insert(QStringLiteral("words"), s);
        if (const QString s = iconPath(e.value(QStringLiteral("icon")).toString()); !s.isEmpty()) o.insert(QStringLiteral("icon"), s);
        if (flag(e, "upright", false)) o.insert(QStringLiteral("upright"), true);
        if (!flag(e, "enabled", true)) o.insert(QStringLiteral("enabled"), false);
        if (e.contains(QStringLiteral("checked")) && e.value(QStringLiteral("checked")).isValid() && !e.value(QStringLiteral("checked")).isNull())
            o.insert(QStringLiteral("checked"), flag(e, "checked", false));
        return o;
    };
    QJsonArray entries;
    for (const QVariant &v : in.value(QStringLiteral("entries")).toList()) {
        if (count >= kMaxEntries) break;
        const QVariantMap e = v.toMap();
        const QString menu = e.value(QStringLiteral("menu")).toString();
        if (!menuIds.contains(menu)) continue;
        if (flag(e, "separator", false)) {
            entries.append(QJsonObject{{QStringLiteral("separator"), true}, {QStringLiteral("menu"), menu}});
            continue;
        }
        if (e.contains(QStringLiteral("heading"))) {
            if (const QString h = plain(e.value(QStringLiteral("heading")).toString(), kTitle); !h.isEmpty())
                entries.append(QJsonObject{{QStringLiteral("heading"), h}, {QStringLiteral("menu"), menu}});
            continue;
        }
        QJsonObject one = command(e, menu);
        if (one.isEmpty()) continue;
        ++count;
        // A submenu: one level, its entries counted too
        QJsonArray sub;
        for (const QVariant &sv : e.value(QStringLiteral("submenu")).toList()) {
            if (sub.size() >= kMaxSubmenu || count >= kMaxEntries) break;
            const QVariantMap s = sv.toMap();
            if (flag(s, "separator", false)) { sub.append(QJsonObject{{QStringLiteral("separator"), true}}); continue; }
            const QJsonObject item = command(s, QString());
            if (item.isEmpty()) continue;
            sub.append(item);
            ++count;
            if (runnable && item.value(QStringLiteral("enabled")).toBool(true)) runnable->insert(item.value(QStringLiteral("id")).toString());
        }
        if (!sub.isEmpty()) one.insert(QStringLiteral("submenu"), sub);
        else if (runnable && one.value(QStringLiteral("enabled")).toBool(true)) runnable->insert(one.value(QStringLiteral("id")).toString());
        entries.append(one);
    }
    return {{QStringLiteral("app"), plain(in.value(QStringLiteral("app")).toString(), kApp)},
            {QStringLiteral("menus"), menus}, {QStringLiteral("entries"), entries}};
}
}
