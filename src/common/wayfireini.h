#pragma once
// Zirah's Wayfire settings as shipped (/etc/zirah/wayfire.ini): what a
// person's own setting goes back to when they reset it. Read as
// "section/option" → value; continuation lines (a trailing backslash) are
// joined, comments are left out.
#include <QFile>
#include <QHash>
#include <QString>

namespace WayfireIni {

inline QHash<QString, QString> read(const QString &path = QStringLiteral("/etc/zirah/wayfire.ini"))
{
    QHash<QString, QString> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return out;
    QString section, pending;
    for (QString line : QString::fromUtf8(f.readAll()).split(u'\n')) {
        if (!pending.isEmpty()) { line = pending + u' ' + line.trimmed(); pending.clear(); }
        const QString t = line.trimmed();
        if (t.isEmpty() || t.startsWith(u'#')) continue;
        if (t.endsWith(u'\\')) { pending = t.chopped(1).trimmed(); continue; }
        if (t.startsWith(u'[') && t.endsWith(u']')) { section = t.mid(1, t.size() - 2).trimmed(); continue; }
        const int eq = t.indexOf(u'=');
        if (eq <= 0 || section.isEmpty()) continue;
        out.insert(section + u'/' + t.left(eq).trimmed(), t.mid(eq + 1).trimmed());
    }
    return out;
}

// Wayfire's own defaults for the input options Zirah doesn't set itself
// (from /usr/share/wayfire/metadata/input.xml)
inline QString builtinDefault(const QString &key)
{
    static const QHash<QString, QString> d{
        {QStringLiteral("input/mouse_cursor_speed"), QStringLiteral("0")},
        {QStringLiteral("input/touchpad_cursor_speed"), QStringLiteral("0")},
        {QStringLiteral("input/mouse_natural_scroll"), QStringLiteral("false")},
        {QStringLiteral("input/left_handed_mode"), QStringLiteral("false")},
        {QStringLiteral("input/kb_numlock_default_state"), QStringLiteral("false")},
        {QStringLiteral("input/cursor_size"), QStringLiteral("24")},
        {QStringLiteral("input/click_method"), QStringLiteral("default")},
        {QStringLiteral("input/xkb_options"), QString()},
        {QStringLiteral("input/xkb_variant"), QString()},
        {QStringLiteral("input/xkb_layout"), QStringLiteral("us")},
        {QStringLiteral("input/kb_repeat_delay"), QStringLiteral("400")},
        {QStringLiteral("input/kb_repeat_rate"), QStringLiteral("40")},
        {QStringLiteral("idle/dpms_timeout"), QStringLiteral("-1")},
        // Zirah's input plugin (Mac keyboards, trackpad gestures), until wayfire.ini ships them
        {QStringLiteral("zirah-input/mac_keys"), QStringLiteral("true")},
        {QStringLiteral("zirah-input/fkeys_first"), QStringLiteral("false")},
        {QStringLiteral("zirah-input/mac_keyboards"), QString()},
        {QStringLiteral("zirah-input/gestures"), QStringLiteral("true")},
        {QStringLiteral("zirah-input/three_finger_drag"), QStringLiteral("false")},
        {QStringLiteral("zirah-input/hold_delay"), QStringLiteral("0")},
    };
    return d.value(key);
}

// The shipped value, else Wayfire's own default
inline QString shipped(const QString &key)
{
    static const QHash<QString, QString> ini = read();
    return ini.contains(key) ? ini.value(key) : builtinDefault(key);
}

}   // namespace WayfireIni
