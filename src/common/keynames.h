#pragma once
// Keys by evdev's code and by the names Wayfire writes them with (KEY_T), and
// how each shows on a key cap: Control Panel's Shortcuts and the shell's
// shortcut sheet (src/shell/sheetkeys.h).
#include <QHash>
#include <QString>

#include <linux/input-event-codes.h>

namespace KeyNames {

// evdev key codes and Wayfire's names for them
inline const QHash<int, QString> &all()
{
    static const QHash<int, QString> names = [] {
        QHash<int, QString> n;
#define K(x) n.insert(KEY_##x, QStringLiteral("KEY_" #x));
        K(A) K(B) K(C) K(D) K(E) K(F) K(G) K(H) K(I) K(J) K(K) K(L) K(M) K(N) K(O) K(P) K(Q) K(R) K(S) K(T) K(U) K(V) K(W) K(X) K(Y) K(Z)
        K(1) K(2) K(3) K(4) K(5) K(6) K(7) K(8) K(9) K(0)
        K(F1) K(F2) K(F3) K(F4) K(F5) K(F6) K(F7) K(F8) K(F9) K(F10) K(F11) K(F12)
        K(LEFT) K(RIGHT) K(UP) K(DOWN) K(HOME) K(END) K(PAGEUP) K(PAGEDOWN) K(INSERT) K(DELETE)
        K(SPACE) K(TAB) K(ENTER) K(BACKSPACE) K(MINUS) K(EQUAL) K(LEFTBRACE) K(RIGHTBRACE) K(SEMICOLON)
        K(APOSTROPHE) K(GRAVE) K(BACKSLASH) K(COMMA) K(DOT) K(SLASH) K(SYSRQ) K(PAUSE)
        K(KP0) K(KP1) K(KP2) K(KP3) K(KP4) K(KP5) K(KP6) K(KP7) K(KP8) K(KP9) K(KPPLUS) K(KPMINUS) K(KPENTER)
        // The media and special keys (a Mac keyboard's top row, a laptop's fn keys)
        K(VOLUMEUP) K(VOLUMEDOWN) K(MUTE) K(MICMUTE) K(BRIGHTNESSUP) K(BRIGHTNESSDOWN) K(SCALE) K(DASHBOARD) K(SEARCH)
        K(CALC)
        K(PLAYPAUSE) K(NEXTSONG) K(PREVIOUSSONG) K(STOPCD)
#undef K
        return n;
    }();
    return names;
}

// How a key shows on a key cap
inline QString capFor(const QString &token)
{
    static const QHash<QString, QString> special{
        {"<super>", "Super"}, {"<ctrl>", "Ctrl"}, {"<alt>", "Alt"}, {"<shift>", "Shift"},
        {"KEY_LEFT", "←"}, {"KEY_RIGHT", "→"}, {"KEY_UP", "↑"}, {"KEY_DOWN", "↓"}, {"KEY_SPACE", "Space"}, {"KEY_TAB", "Tab"},
        {"KEY_ENTER", "Enter"}, {"KEY_BACKSPACE", "Backspace"}, {"KEY_DELETE", "Delete"}, {"KEY_INSERT", "Insert"}, {"KEY_HOME", "Home"}, {"KEY_END", "End"}, {"KEY_PAUSE", "Pause"},
        {"KEY_PAGEUP", "Page Up"}, {"KEY_PAGEDOWN", "Page Down"}, {"KEY_GRAVE", "`"}, {"KEY_MINUS", "-"}, {"KEY_EQUAL", "="},
        {"KEY_LEFTBRACE", "["}, {"KEY_RIGHTBRACE", "]"}, {"KEY_SEMICOLON", ";"}, {"KEY_APOSTROPHE", "'"}, {"KEY_BACKSLASH", "\\"},
        {"KEY_COMMA", ","}, {"KEY_DOT", "."}, {"KEY_SLASH", "/"}, {"KEY_SYSRQ", "Print"}, {"BTN_LEFT", "drag"}, {"BTN_RIGHT", "right-drag"},
        {"KEY_POWER", "Power"},
        {"KEY_VOLUMEUP", "Volume +"}, {"KEY_VOLUMEDOWN", "Volume −"}, {"KEY_MUTE", "Mute"}, {"KEY_MICMUTE", "Mic off"},
        {"KEY_BRIGHTNESSUP", "Brighter"}, {"KEY_BRIGHTNESSDOWN", "Dimmer"}, {"KEY_SCALE", "Overview key"}, {"KEY_DASHBOARD", "Apps key"},
        {"KEY_SEARCH", "Search key"}, {"KEY_PLAYPAUSE", "Play/Pause"}, {"KEY_NEXTSONG", "Next track"}, {"KEY_PREVIOUSSONG", "Previous track"},
        {"KEY_STOPCD", "Stop"}, {"KEY_CALC", "Calculator key"}};
    if (special.contains(token)) return special.value(token);
    if (token.startsWith(QLatin1String("KEY_KP"))) return QStringLiteral("Num ") + token.mid(6);
    if (token.startsWith(QLatin1String("KEY_"))) return token.mid(4);
    return token;
}

}   // namespace KeyNames
