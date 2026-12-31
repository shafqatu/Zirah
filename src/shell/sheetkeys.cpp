#include "sheetkeys.h"

#include "keynames.h"
#include "shortcuts.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <algorithm>

namespace sheet {

namespace {

// What each of the desktop's shortcuts is called here. The words on a key are
// short enough for it; the pictures are SheetPic.qml's. A shortcut missing here
// still shows, with shortcuts.h's own words.
struct Words {
    const char *id, *word, *full, *pic, *group, *also;
    const char *option = "";   // for what Control Panel's list doesn't have
};
const QList<Words> &words()
{
    static const QList<Words> list{
        {"search", QT_TRANSLATE_NOOP("KeySheet", "Search"), QT_TRANSLATE_NOOP("KeySheet", "Search everything"), "pic:find", "open", "find start look for apps"},
        {"files", QT_TRANSLATE_NOOP("KeySheet", "Files"), QT_TRANSLATE_NOOP("KeySheet", "Files"), "app:org.zirah.Files", "open", "folder folders documents"},
        {"terminal", QT_TRANSLATE_NOOP("KeySheet", "Terminal"), QT_TRANSLATE_NOOP("KeySheet", "Terminal"), "app:org.zirah.Terminal", "open", "shell command console"},
        {"calculator", QT_TRANSLATE_NOOP("KeySheet", "Calculator"), QT_TRANSLATE_NOOP("KeySheet", "Calculator"), "app:org.zirah.Calculator", "open", "calc sums maths math numbers"},
        {"clipboard", QT_TRANSLATE_NOOP("KeySheet", "Clipboard"), QT_TRANSLATE_NOOP("KeySheet", "Clipboard history"), "pic:clip", "open", "copied copies paste"},
        {"widgets", QT_TRANSLATE_NOOP("KeySheet", "Widgets"), QT_TRANSLATE_NOOP("KeySheet", "Add widgets"), "pic:widgets", "open", "widget desktop clock weather plugin"},
        {"emoji", QT_TRANSLATE_NOOP("KeySheet", "Emoji"), QT_TRANSLATE_NOOP("KeySheet", "Emoji and symbols"), "pic:smile", "open", "smiley signs"},
        {"lock", QT_TRANSLATE_NOOP("KeySheet", "Lock"), QT_TRANSLATE_NOOP("KeySheet", "Lock the screen"), "pic:lock", "open", "away secure"},
        {"professor", QT_TRANSLATE_NOOP("KeySheet", "Professor"), QT_TRANSLATE_NOOP("KeySheet", "Ask Professor"), "face", "open", "help question ai assistant"},
        {"lookup", QT_TRANSLATE_NOOP("KeySheet", "Look up"), QT_TRANSLATE_NOOP("KeySheet", "Look up a word"), "app:org.zirah.Dictionary", "open", "dictionary meaning"},
        {"voice-typing", QT_TRANSLATE_NOOP("KeySheet", "Voice typing"), QT_TRANSLATE_NOOP("KeySheet", "Voice typing"), "pic:mic", "open", "dictate dictation speak talk microphone"},
        {"read-aloud", QT_TRANSLATE_NOOP("KeySheet", "Read aloud"), QT_TRANSLATE_NOOP("KeySheet", "Read the text aloud"), "pic:speak", "open", "speak speech voice listen tts"},
        {"ask", QT_TRANSLATE_NOOP("KeySheet", "Ask about this text"), QT_TRANSLATE_NOOP("KeySheet", "Ask about this text"), "face", "open", "professor selected ai"},
        {"taskmanager", QT_TRANSLATE_NOOP("KeySheet", "Tasks"), QT_TRANSLATE_NOOP("KeySheet", "Task Manager"), "app:org.zirah.TaskManager", "open", "force quit end app stuck"},

        {"half-left", QT_TRANSLATE_NOOP("KeySheet", "Left half"), QT_TRANSLATE_NOOP("KeySheet", "Left half"), "pic:left", "win", "side snap tile"},
        {"half-right", QT_TRANSLATE_NOOP("KeySheet", "Right half"), QT_TRANSLATE_NOOP("KeySheet", "Right half"), "pic:right", "win", "side snap tile"},
        {"fill", QT_TRANSLATE_NOOP("KeySheet", "Fill the screen"), QT_TRANSLATE_NOOP("KeySheet", "Fill the screen"), "pic:fill", "win", "bigger"},
        {"restore", QT_TRANSLATE_NOOP("KeySheet", "Back to its size"), QT_TRANSLATE_NOOP("KeySheet", "Back to its size"), "pic:back", "win", "smaller restore"},
        {"arrange", QT_TRANSLATE_NOOP("KeySheet", "Arrange"), QT_TRANSLATE_NOOP("KeySheet", "Arrange the window"), "pic:arrange", "win", "snap layout side by side thirds"},
        {"quarter-tl", QT_TRANSLATE_NOOP("KeySheet", "Top left"), QT_TRANSLATE_NOOP("KeySheet", "A quarter"), "pic:tl", "win", "corner snap tile", "grid/slot_tl"},
        {"quarter-tr", QT_TRANSLATE_NOOP("KeySheet", "Top right"), QT_TRANSLATE_NOOP("KeySheet", "Top right"), "pic:tr", "", "quarter corner", "grid/slot_tr"},
        {"quarter-bl", QT_TRANSLATE_NOOP("KeySheet", "Bottom left"), QT_TRANSLATE_NOOP("KeySheet", "Bottom left"), "pic:bl", "", "quarter corner", "grid/slot_bl"},
        {"quarter-br", QT_TRANSLATE_NOOP("KeySheet", "Bottom right"), QT_TRANSLATE_NOOP("KeySheet", "Bottom right"), "pic:br", "", "quarter corner", "grid/slot_br"},
        {"maximize", QT_TRANSLATE_NOOP("KeySheet", "Maximize"), QT_TRANSLATE_NOOP("KeySheet", "Maximize"), "pic:max", "win", "bigger maximise"},
        {"minimize", QT_TRANSLATE_NOOP("KeySheet", "Minimize"), QT_TRANSLATE_NOOP("KeySheet", "Minimize"), "pic:min", "win", "hide minimise"},
        {"fullscreen", QT_TRANSLATE_NOOP("KeySheet", "Full screen"), QT_TRANSLATE_NOOP("KeySheet", "Full screen"), "pic:full", "win", "fullscreen"},
        {"pin-on-top", QT_TRANSLATE_NOOP("KeySheet", "Keep on top"), QT_TRANSLATE_NOOP("KeySheet", "Keep it on top"), "pic:top", "win", "pin above"},
        {"close", QT_TRANSLATE_NOOP("KeySheet", "Close window"), QT_TRANSLATE_NOOP("KeySheet", "Close the window"), "pic:close", "win", "quit exit"},

        {"next-window", QT_TRANSLATE_NOOP("KeySheet", "Next window"), QT_TRANSLATE_NOOP("KeySheet", "Next window"), "pic:windows", "all", "switch"},
        {"scale", QT_TRANSLATE_NOOP("KeySheet", "All windows"), QT_TRANSLATE_NOOP("KeySheet", "All windows"), "pic:windows", "all", "overview switch"},
        {"expo", QT_TRANSLATE_NOOP("KeySheet", "All desktops"), QT_TRANSLATE_NOOP("KeySheet", "All desktops"), "pic:desktops", "all", "workspace workspaces overview"},
        {"showdesktop", QT_TRANSLATE_NOOP("KeySheet", "Show desktop"), QT_TRANSLATE_NOOP("KeySheet", "Show the desktop"), "pic:bare", "all", "hide everything"},
        {"desktop-left", QT_TRANSLATE_NOOP("KeySheet", "Desktop before"), QT_TRANSLATE_NOOP("KeySheet", "Desktop before"), "pic:prev", "all", "previous workspace"},
        {"desktop-right", QT_TRANSLATE_NOOP("KeySheet", "Next desktop"), QT_TRANSLATE_NOOP("KeySheet", "Next desktop"), "pic:next", "all", "workspace"},
        {"take-right", QT_TRANSLATE_NOOP("KeySheet", "Take it along"), QT_TRANSLATE_NOOP("KeySheet", "Take the window along"), "pic:take", "all", "move to the next desktop workspace"},
        {"take-left", QT_TRANSLATE_NOOP("KeySheet", "Take it along"), QT_TRANSLATE_NOOP("KeySheet", "Take the window along"), "pic:takeback", "", "move to the desktop before workspace", "vswitch/with_win_left"},

        {"screenshot", QT_TRANSLATE_NOOP("KeySheet", "Screenshot"), QT_TRANSLATE_NOOP("KeySheet", "Screenshot"), "app:org.zirah.Screenshot", "screen", "picture print capture snip"},
        {"shot-screen", QT_TRANSLATE_NOOP("KeySheet", "Screen"), QT_TRANSLATE_NOOP("KeySheet", "Screenshot of the screen"), "app:org.zirah.Screenshot", "screen", "picture print capture"},
        {"shot-area", QT_TRANSLATE_NOOP("KeySheet", "Area"), QT_TRANSLATE_NOOP("KeySheet", "Screenshot of an area"), "app:org.zirah.Screenshot", "screen", "picture print capture snip"},
        {"shot-choose", QT_TRANSLATE_NOOP("KeySheet", "Choose"), QT_TRANSLATE_NOOP("KeySheet", "Screenshot, you choose"), "app:org.zirah.Screenshot", "screen", "picture print capture window"},
        {"screenshot-copy", QT_TRANSLATE_NOOP("KeySheet", "Shot, copied"), QT_TRANSLATE_NOOP("KeySheet", "Screenshot, copied"), "app:org.zirah.Screenshot", "screen", "picture capture snip clipboard"},
        {"shot-screen-copy", QT_TRANSLATE_NOOP("KeySheet", "Screen, copied"), QT_TRANSLATE_NOOP("KeySheet", "The screen, copied"), "app:org.zirah.Screenshot", "screen", "screenshot picture clipboard"},
        {"shot-area-copy", QT_TRANSLATE_NOOP("KeySheet", "Area, copied"), QT_TRANSLATE_NOOP("KeySheet", "An area, copied"), "app:org.zirah.Screenshot", "screen", "screenshot picture clipboard"},
        {"record", QT_TRANSLATE_NOOP("KeySheet", "Record"), QT_TRANSLATE_NOOP("KeySheet", "Record the screen"), "pic:record", "screen", "video film"},
        {"colour", QT_TRANSLATE_NOOP("KeySheet", "Pick a colour"), QT_TRANSLATE_NOOP("KeySheet", "Pick a colour"), "pic:pick", "screen", "color picker pipette"},
        {"invert", QT_TRANSLATE_NOOP("KeySheet", "Invert colours"), QT_TRANSLATE_NOOP("KeySheet", "Invert colours"), "pic:invert", "screen", "colors dark light"},
        {"reader", QT_TRANSLATE_NOOP("KeySheet", "Screen reader"), QT_TRANSLATE_NOOP("KeySheet", "Screen reader"), "pic:ear", "screen", "orca speak aloud blind"},

        {"sheet", QT_TRANSLATE_NOOP("KeySheet", "Keep this open"), QT_TRANSLATE_NOOP("KeySheet", "Keep this sheet open"), "pic:stay", "", "shortcuts keys stay"},
        // Found by nobody's search and shown on no key: opens by a tap, not with a key
        {"launcher", "", "", "", "", ""},
    };
    return list;
}

QString tr(const char *s) { return QCoreApplication::translate("KeySheet", s); }

// "<super> <shift> KEY_S"
struct Keys { bool super = false; int mods = 0; QString key; };
QList<Keys> parse(const QString &binding)
{
    QList<Keys> out;
    for (const QString &alt : binding.split(u'|', Qt::SkipEmptyParts)) {
        Keys k;
        for (const QString &tok : alt.split(u' ', Qt::SkipEmptyParts)) {
            if (tok == QLatin1String("<super>")) k.super = true;
            else if (tok == QLatin1String("<ctrl>")) k.mods |= Ctrl;
            else if (tok == QLatin1String("<alt>")) k.mods |= Alt;
            else if (tok == QLatin1String("<shift>")) k.mods |= Shift;
            else if (tok.startsWith(QLatin1String("KEY_"))) k.key = tok;
        }
        if (!k.key.isEmpty()) out << k;
    }
    return out;
}

QString write(int mods, const QString &key)
{
    QStringList out{QStringLiteral("<super>")};
    if (mods & Ctrl) out << QStringLiteral("<ctrl>");
    if (mods & Alt) out << QStringLiteral("<alt>");
    if (mods & Shift) out << QStringLiteral("<shift>");
    return (out << key).join(u' ');
}

Item itemOf(const Words &w, int order)
{
    Item i;
    i.id = QString::fromLatin1(w.id);
    i.word = tr(w.word);
    i.full = tr(w.full);
    i.pic = QString::fromLatin1(w.pic);
    i.group = QString::fromLatin1(w.group);
    i.also = QString::fromLatin1(w.also);
    i.rank = order * 10;
    return i;
}

Item known(const char *id)
{
    const QList<Words> &l = words();
    for (int n = 0; n < l.size(); ++n)
        if (qstrcmp(l[n].id, id) == 0) return itemOf(l[n], n);
    return {};
}

// Everything on Super, as on a PC keyboard
Layers superLayers(const QHash<QString, QString> &bindings)
{
    Layers out;
    auto put = [&](Item item, const QString &binding) {
        int nth = 0;
        for (const Keys &k : parse(binding)) {
            ++nth;
            if (!k.super || out.value(k.mods).contains(k.key)) continue;
            Item i = item;
            i.rank += nth;
            i.does = item.id == QLatin1String("sheet") ? QStringLiteral("keep") : QStringLiteral("keys:") + write(k.mods, k.key);
            out[k.mods].insert(k.key, i);
        }
    };
    const QList<Words> &l = words();
    QStringList had;
    for (int n = 0; n < l.size(); ++n) {
        const QString id = QString::fromLatin1(l[n].id);
        had << id;
        if (*l[n].full) put(itemOf(l[n], n), bindings.value(id));
    }
    // One added to shortcuts.h later and not named above yet
    int order = l.size();
    for (const Shortcuts::Entry &e : Shortcuts::all()) {
        const QString id = QString::fromLatin1(e.id);
        if (had.contains(id)) continue;
        Item i;
        i.id = id;
        i.word = i.full = QCoreApplication::translate("InputSettings", e.what);
        i.group = QStringLiteral("open");
        i.rank = order++ * 10;
        put(i, bindings.value(id));
    }
    return out;
}

// "Ctrl+Shift+N" → its modifiers, and the key's name here or what it types
struct Combo { int mods = 0; QString name; };
Combo combo(const QString &text)
{
    Combo c;
    QString rest = text;
    for (;;) {
        if (rest.startsWith(QLatin1String("Ctrl+"))) { c.mods |= Ctrl; rest.remove(0, 5); }
        else if (rest.startsWith(QLatin1String("Alt+"))) { c.mods |= Alt; rest.remove(0, 4); }
        else if (rest.startsWith(QLatin1String("Shift+"))) { c.mods |= Shift; rest.remove(0, 6); }
        else break;
    }
    c.name = rest;
    return c;
}

const QHash<QString, QString> &namedKeys()
{
    static const QHash<QString, QString> n{
        {"Space", "KEY_SPACE"}, {"Enter", "KEY_ENTER"}, {"Escape", "KEY_ESC"}, {"Tab", "KEY_TAB"}, {"Backspace", "KEY_BACKSPACE"},
        {"Delete", "KEY_DELETE"}, {"Insert", "KEY_INSERT"}, {"Home", "KEY_HOME"}, {"End", "KEY_END"}, {"PageUp", "KEY_PAGEUP"},
        {"PageDown", "KEY_PAGEDOWN"}, {"Left", "KEY_LEFT"}, {"Right", "KEY_RIGHT"}, {"Up", "KEY_UP"}, {"Down", "KEY_DOWN"}};
    return n;
}

QString keyOf(const Keyboard &kb, const QString &name)
{
    if (namedKeys().contains(name)) return namedKeys().value(name);
    static const QRegularExpression f(QStringLiteral("^F([1-9]|1[0-2])$"));
    if (f.match(name).hasMatch()) return QStringLiteral("KEY_") + name;
    return kb.keyFor(name);
}

// A Mac keyboard (src/input-plugin's plan_for): ⌘ is the app's Ctrl, ⌃⌘ is Super
Layers macLayers(const Keyboard &kb, const QHash<QString, QString> &bindings, const App &app, bool terminal)
{
    const Layers super = superLayers(bindings);
    Layers out;
    out.insert(0, {});
    out.insert(Shift, {});
    out.insert(Alt, {});

    // The app's own
    for (int n = 0; n < app.keys.size(); ++n) {
        const AppKey &a = app.keys[n];
        Combo c = combo(a.combo);
        if (!(c.mods & Ctrl)) continue;
        c.mods &= ~Ctrl;
        // In a terminal ⌘ and a letter is Ctrl+Shift and it; the letter's Ctrl alone stays Control's
        const bool letter = c.name.size() == 1 && c.name.at(0).isLetter();
        if (terminal && letter) {
            if (c.mods != Shift) continue;
            c.mods = 0;
        }
        const QString key = keyOf(kb, c.name);
        if (key.isEmpty()) continue;
        QString at = key;
        int mods = c.mods;
        if (mods == 0 && (key == QLatin1String("KEY_PAGEUP") || key == QLatin1String("KEY_PAGEDOWN"))) {
            // ⌥⌘← and ⌥⌘→
            at = key == QLatin1String("KEY_PAGEUP") ? QStringLiteral("KEY_LEFT") : QStringLiteral("KEY_RIGHT");
            mods = Alt;
        } else if (mods == Alt && QStringList{"KEY_I", "KEY_J", "KEY_C", "KEY_K"}.contains(key)) {
            continue;   // there Ctrl+Shift, a browser's developer tools
        }
        if (out.value(mods).contains(at)) continue;
        Item i;
        i.id = QStringLiteral("app/%1").arg(n);
        i.word = a.word;
        i.full = a.full;
        i.also = a.also;
        i.group = QStringLiteral("app");
        i.does = QStringLiteral("type:") + typed(a.combo);
        i.rank = 10000 + n;
        out[mods].insert(at, i);
    }

    auto set = [&](int mods, const char *key, const char *id, const QString &does) {
        Item i = known(id);
        i.does = does;
        out[mods].insert(QString::fromLatin1(key), i);
    };
    auto first = [&](const char *id) {
        for (const Keys &k : parse(bindings.value(QString::fromLatin1(id))))
            if (k.super) return QStringLiteral("keys:") + write(k.mods, k.key);
        return QString();
    };
    auto move = [&](const char *key, const char *what, const char *keys) {
        Item i;
        i.id = QStringLiteral("text/") + QString::fromLatin1(key);
        i.word = i.full = tr(what);
        i.does = QStringLiteral("type:") + QString::fromLatin1(keys);
        out[0].insert(QString::fromLatin1(key), i);
    };
    set(0, "KEY_SPACE", "search", QStringLiteral("action:search"));
    set(0, "KEY_TAB", "next-window", QStringLiteral("action:windows"));
    set(0, "KEY_Q", "close", first("close"));
    set(0, "KEY_H", "minimize", first("minimize"));
    set(0, "KEY_M", "minimize", first("minimize"));
    out[0].remove(QStringLiteral("KEY_GRAVE"));
    move("KEY_LEFT", QT_TRANSLATE_NOOP("KeySheet", "Line start"), "Home");
    move("KEY_RIGHT", QT_TRANSLATE_NOOP("KeySheet", "Line end"), "End");
    move("KEY_UP", QT_TRANSLATE_NOOP("KeySheet", "Top"), "ctrl+Home");
    move("KEY_DOWN", QT_TRANSLATE_NOOP("KeySheet", "Bottom"), "ctrl+End");
    move("KEY_LEFTBRACE", QT_TRANSLATE_NOOP("KeySheet", "Back"), "alt+Left");
    move("KEY_RIGHTBRACE", QT_TRANSLATE_NOOP("KeySheet", "Forward"), "alt+Right");
    set(Shift, "KEY_3", "shot-screen", QStringLiteral("action:screenshot-screen"));
    set(Shift, "KEY_4", "shot-area", QStringLiteral("action:screenshot-area"));
    set(Shift, "KEY_5", "shot-choose", QStringLiteral("action:screenshot-bar"));
    set(Alt, "KEY_ESC", "taskmanager", QStringLiteral("action:taskmanager"));

    // Zirah's own, with ⌃ as well. (Super+Ctrl can't be had there: ⌃ is what
    // makes ⌘ Super.)
    out.insert(Ctrl, super.value(0));
    set(Ctrl, "KEY_F", "fullscreen", first("fullscreen"));
    set(Ctrl, "KEY_Q", "lock", QStringLiteral("action:lock"));
    set(Ctrl, "KEY_SPACE", "emoji", QStringLiteral("action:emoji"));
    out.insert(Ctrl | Shift, super.value(Shift));
    set(Ctrl | Shift, "KEY_3", "shot-screen-copy", QStringLiteral("action:screenshot-screen-copy"));
    set(Ctrl | Shift, "KEY_4", "shot-area-copy", QStringLiteral("action:screenshot-area-copy"));
    out.insert(Ctrl | Alt, super.value(Alt));
    return out;
}

Key k(const char *key, double width = 1) { Key x; x.key = QString::fromLatin1(key); x.width = width; return x; }
Key role(const char *r, double width) { Key x; x.role = QString::fromLatin1(r); x.width = width; return x; }

}   // namespace

// ---- the keyboard ----

Keyboard Keyboard::fromJson(const QJsonObject &o)
{
    Keyboard kb;
    kb.mac = o.value(QLatin1String("mac")).toBool();
    kb.iso = o.value(QLatin1String("iso")).toBool();
    const QJsonObject l = o.value(QLatin1String("letters")).toObject();
    for (auto it = l.begin(); it != l.end(); ++it) {
        const int code = it.key().toInt();
        const QString name = code == KEY_102ND ? QStringLiteral("KEY_102ND") : KeyNames::all().value(code);
        const QString letter = it.value().toString().left(2);
        if (!name.isEmpty() && !letter.isEmpty()) kb.letters.insert(name, letter);
    }
    return kb;
}

bool Keyboard::german() const
{
    return letters.value(QStringLiteral("KEY_SEMICOLON")) == QStringLiteral("ö") && letters.value(QStringLiteral("KEY_LEFTBRACE")) == QStringLiteral("ü")
        && letters.value(QStringLiteral("KEY_MINUS")) == QStringLiteral("ß");
}

bool Keyboard::french() const
{
    return letters.value(QStringLiteral("KEY_Q")) == QLatin1String("a") && letters.value(QStringLiteral("KEY_2")) == QStringLiteral("é");
}

QString Keyboard::cap(const QString &key) const
{
    if (letters.contains(key)) {
        const QString l = letters.value(key);
        return l == QStringLiteral("ß") ? l : l.toUpper();
    }
    if (mac) {
        static const QHash<QString, QString> m{{"super", "⌘"}, {"ctrl", "⌃"}, {"alt", "⌥"}, {"shift", "⇧"}, {"KEY_ESC", "esc"}, {"KEY_TAB", "⇥"},
                                               {"KEY_BACKSPACE", "⌫"}, {"KEY_ENTER", "⏎"}, {"KEY_DELETE", "⌦"}};
        if (m.contains(key)) return m.value(key);
    }
    if (german() && !mac) {
        static const QHash<QString, QString> d{{"ctrl", "Strg"}, {"KEY_SYSRQ", "Druck"}, {"KEY_DELETE", "Entf"}, {"KEY_SPACE", "Leertaste"}};
        if (d.contains(key)) return d.value(key);
    }
    if (french() && !mac) {
        static const QHash<QString, QString> f{{"KEY_SYSRQ", "Impr"}, {"KEY_DELETE", "Suppr"}, {"KEY_SPACE", "Espace"}, {"KEY_ESC", "Échap"}};
        if (f.contains(key)) return f.value(key);
    }
    static const QHash<QString, QString> w{{"super", "Super"}, {"ctrl", "Ctrl"}, {"alt", "Alt"}, {"shift", "Shift"}, {"KEY_ESC", "Esc"}, {"KEY_102ND", "<"}, {"KEY_DELETE", "Del"}};
    return w.contains(key) ? w.value(key) : KeyNames::capFor(key);
}

QString Keyboard::keyFor(const QString &letter) const
{
    const QString l = letter.toLower();
    for (auto it = letters.begin(); it != letters.end(); ++it)
        if (it.value() == l) return it.key();
    // (a Russian keyboard's keys still do Ctrl+C where C is on a US one, and
    // digits are behind Shift on a French one)
    static const QHash<QString, QString> us = [] {
        QHash<QString, QString> m;
        for (const QString &name : KeyNames::all()) {
            const QString c = KeyNames::capFor(name);
            if (c.size() == 1 && !name.startsWith(QLatin1String("KEY_KP"))) m.insert(c.toLower(), name);
        }
        return m;
    }();
    return us.value(l);
}

QList<QList<Key>> rowsFor(const Keyboard &kb)
{
    QList<QList<Key>> rows;
    QList<Key> r{k("KEY_ESC")};
    for (int n = 1; n <= 12; ++n) r << k(qPrintable(QStringLiteral("KEY_F%1").arg(n)));
    if (kb.mac) { Key power; power.cap = QStringLiteral("⏻"); power.width = 2; r << power; }
    else r << k("KEY_SYSRQ") << k("KEY_DELETE");
    rows << r;
    r = {k("KEY_GRAVE")};
    for (char c : {'1', '2', '3', '4', '5', '6', '7', '8', '9', '0'}) r << k(qPrintable(QStringLiteral("KEY_") + QLatin1Char(c)));
    r << k("KEY_MINUS") << k("KEY_EQUAL") << k("KEY_BACKSPACE", 2);
    rows << r;
    auto letters = [&](const char *s) { for (; *s; ++s) r << k(qPrintable(QStringLiteral("KEY_") + QLatin1Char(*s))); };
    r = {k("KEY_TAB", 1.5)};
    letters("QWERTYUIOP");
    r << k("KEY_LEFTBRACE") << k("KEY_RIGHTBRACE") << (kb.iso ? k("KEY_ENTER", 1.5) : k("KEY_BACKSLASH", 1.5));
    rows << r;
    Key caps;
    caps.cap = kb.mac ? QStringLiteral("⇪") : QStringLiteral("Caps");
    caps.width = 1.75;
    r = {caps};
    letters("ASDFGHJKL");
    r << k("KEY_SEMICOLON") << k("KEY_APOSTROPHE");
    // (Enter is tall there: its lower half)
    if (kb.iso) { Key half; half.width = 1.25; r << k("KEY_BACKSLASH") << half; }
    else r << k("KEY_ENTER", 2.25);
    rows << r;
    r = {role("shift", kb.iso ? 1 : 2)};
    if (kb.iso) r << k("KEY_102ND");
    letters("ZXCVBNM");
    r << k("KEY_COMMA") << k("KEY_DOT") << k("KEY_SLASH") << role("shift2", 1) << k("KEY_UP") << k("KEY_END");
    if (kb.mac) r.last() = Key();
    rows << r;
    if (kb.mac) {
        Key fn;
        fn.cap = QStringLiteral("fn");
        r = {fn, role("ctrl", 1.25), role("alt", 1.25), role("super", 1.5), k("KEY_SPACE", 4.5), role("super2", 1.25), role("alt2", 1.25)};
    } else {
        // Right Alt is for more letters nearly everywhere outside the US
        Key right = role("alt2", 1.25);
        if (kb.iso) { right.role.clear(); right.cap = QStringLiteral("AltGr"); }
        r = {role("ctrl", 1.5), role("super", 1.5), role("alt", 1.5), k("KEY_SPACE", 5), right, role("ctrl2", 1.25)};
    }
    r << k("KEY_LEFT") << k("KEY_DOWN") << k("KEY_RIGHT");
    rows << r;

    for (QList<Key> &row : rows) {
        for (Key &x : row) {
            if (!x.cap.isEmpty()) continue;
            if (!x.role.isEmpty()) {
                QString base = x.role;
                base.remove(u'2');
                x.cap = kb.cap(base);
                if (base == QLatin1String("shift") && x.width <= 1) x.cap = QStringLiteral("⇧");
            } else if (x.key == QLatin1String("KEY_SPACE")) {
                // a wide key with nothing written on it
            } else if (!x.key.isEmpty()) {
                x.cap = x.key == QLatin1String("KEY_BACKSPACE") && !kb.mac ? QStringLiteral("←") : kb.cap(x.key);
            }
        }
    }
    return rows;
}

// ---- the apps ----

QHash<QString, App> readApps(const QByteArray &json, QString *error)
{
    QHash<QString, App> out;
    QJsonParseError e;
    const QJsonObject o = QJsonDocument::fromJson(json, &e).object();
    if (error) *error = e.error == QJsonParseError::NoError ? QString() : e.errorString();
    for (auto it = o.begin(); it != o.end(); ++it) {
        const QJsonObject a = it.value().toObject();
        App app;
        app.title = a.value(QLatin1String("in")).toString();
        // The same app under another id
        const QJsonObject from = a.contains(QLatin1String("same")) ? o.value(a.value(QLatin1String("same")).toString()).toObject() : a;
        if (app.title.isEmpty()) app.title = from.value(QLatin1String("in")).toString();
        for (const QJsonValue &v : from.value(QLatin1String("keys")).toArray()) {
            const QJsonArray k = v.toArray();
            AppKey key{k.at(0).toString(), k.at(1).toString(), k.at(2).toString(), k.at(3).toString()};
            if (key.combo.isEmpty() || key.full.isEmpty()) continue;
            if (key.word.isEmpty()) key.word = key.full;
            app.keys << key;
        }
        out.insert(it.key(), app);
    }
    return out;
}

App appFor(const QHash<QString, App> &apps, const QString &appId)
{
    QString id = appId;
    if (id.endsWith(QLatin1String(".desktop"))) id.chop(8);
    // The same apps by their other names: from Flathub, or in a Linux box
    static const QString office = QStringLiteral("org.libreoffice.LibreOffice.");
    if (id.startsWith(office, Qt::CaseInsensitive)) id = QStringLiteral("libreoffice-") + id.mid(office.size()).toLower();
    else if (id.compare(QLatin1String("org.mozilla.firefox"), Qt::CaseInsensitive) == 0 || id == QLatin1String("firefox")) id = QStringLiteral("firefox-esr");
    return apps.contains(id) ? apps.value(id) : apps.value(QStringLiteral("other"));
}

bool isTerminal(const QString &appId)
{
    // As zirah-input's "terminals"
    static const QStringList names{"org.zirah.terminal", "foot", "kitty", "alacritty", "wezterm", "ghostty", "konsole", "xterm", "terminal", "console"};
    const QString id = appId.toLower();
    return std::any_of(names.begin(), names.end(), [&](const QString &n) { return id.contains(n); });
}

// ---- what each key does ----

QStringList ids()
{
    QStringList out;
    for (const Words &w : words()) if (Shortcuts::byId(QString::fromLatin1(w.id)) || *w.option) out << QString::fromLatin1(w.id);
    for (const Shortcuts::Entry &e : Shortcuts::all()) if (!out.contains(QString::fromLatin1(e.id))) out << QString::fromLatin1(e.id);
    return out;
}

QString optionOf(const QString &id)
{
    if (const Shortcuts::Entry *e = Shortcuts::byId(id)) return QString::fromLatin1(e->option);
    for (const Words &w : words()) if (id == QLatin1String(w.id)) return QString::fromLatin1(w.option);
    return {};
}

Layers layersFor(const Keyboard &kb, const QHash<QString, QString> &bindings, const App &app, bool terminal)
{
    return kb.mac ? macLayers(kb, bindings, app, terminal) : superLayers(bindings);
}

QStringList capsFor(const Keyboard &kb, int mods, const QString &key)
{
    QStringList out;
    if (mods & Ctrl) out << kb.cap(QStringLiteral("ctrl"));
    if (mods & Alt) out << kb.cap(QStringLiteral("alt"));
    if (mods & Shift) out << QStringLiteral("⇧");
    return out << kb.cap(key);
}

QStringList capsForCombo(const Keyboard &kb, const QString &text)
{
    const Combo c = combo(text);
    QStringList out;
    // On a Mac keyboard the app's Ctrl is ⌘
    if (c.mods & Ctrl) out << (kb.mac ? QStringLiteral("⌘") : kb.cap(QStringLiteral("ctrl")));
    if (c.mods & Alt) out << kb.cap(QStringLiteral("alt"));
    if (c.mods & Shift) out << QStringLiteral("⇧");
    // A letter as it is, wherever the keyboard has it
    const QString key = namedKeys().value(c.name);
    return out << (key.isEmpty() ? c.name : kb.cap(key));
}

QStringList withoutSuper(const Keyboard &kb, const QString &binding)
{
    for (const Keys &k : parse(binding)) if (!k.super) return capsFor(kb, k.mods, k.key);
    return {};
}

QList<Row> listOf(const Layers &layers)
{
    QHash<QString, Row> best;
    for (auto l = layers.begin(); l != layers.end(); ++l) {
        for (auto it = l->begin(); it != l->end(); ++it) {
            if (it->group.isEmpty()) continue;
            auto old = best.constFind(it->id);
            if (old == best.constEnd() || it->rank < old->item.rank) best.insert(it->id, Row{it.value(), l.key(), it.key()});
        }
    }
    QList<Row> out = best.values();
    std::sort(out.begin(), out.end(), [](const Row &a, const Row &b) { return a.item.rank < b.item.rank; });
    return out;
}

// ---- doing one ----

QString typed(const QString &text)
{
    static const QHash<QString, QString> x{
        {"Space", "space"}, {"Enter", "Return"}, {"Escape", "Escape"}, {"Tab", "Tab"}, {"Backspace", "BackSpace"}, {"PageUp", "Page_Up"},
        {"PageDown", "Page_Down"}, {",", "comma"}, {".", "period"}, {"/", "slash"}, {"-", "minus"}, {"=", "equal"}, {"[", "bracketleft"},
        {"]", "bracketright"}, {"\\", "backslash"}, {"'", "apostrophe"}, {";", "semicolon"}, {"`", "grave"}};
    const Combo c = combo(text);
    QStringList out;
    if (c.mods & Ctrl) out << QStringLiteral("ctrl");
    if (c.mods & Alt) out << QStringLiteral("alt");
    if (c.mods & Shift) out << QStringLiteral("shift");
    out << (x.contains(c.name) ? x.value(c.name) : c.name.size() == 1 ? c.name.toLower() : c.name);
    return out.join(u'+');
}

// ---- finding one ----

bool fits(const QString &query, const QString &text)
{
    static const QRegularExpression gap(QStringLiteral("[\\s,./+-]+"));
    const QStringList have = text.toLower().split(gap, Qt::SkipEmptyParts);
    const QStringList want = query.toLower().split(gap, Qt::SkipEmptyParts);
    return !want.isEmpty() && std::all_of(want.begin(), want.end(), [&](const QString &w) {
        return std::any_of(have.begin(), have.end(), [&](const QString &h) { return h.startsWith(w); });
    });
}

bool fits(const QString &query, const Item &i) { return fits(query, i.word + u' ' + i.full + u' ' + i.also); }

}   // namespace sheet
