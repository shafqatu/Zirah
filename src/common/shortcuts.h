#pragma once
// The desktop's shortcuts, by what they do (Control Panel › Keyboard & Mouse ›
// Shortcuts). Two kinds:
//   - Wayfire options ("section/option"): the window shortcuts. The shell sets
//     a person's own keys over Wayfire's IPC, which takes them at once.
//   - App shortcuts ("app"): the shell registers them itself over IPC
//     (command/register-binding), because Wayfire's command plugin reads its
//     own bindings only when it starts.
// A shortcut with several keys at once ("Left or right half") is shown but
// not changed here.
#include <QList>
#include <QString>

namespace Shortcuts {

struct Entry {
    const char *id;       // stable name, saved in shell.json
    const char *group;    // apps | switching | windows | mouse
    const char *what;     // what it does, in words
    const char *option;   // "section/option", or "" for an app shortcut
    const char *keys;     // Zirah's own keys (for app shortcuts; options read theirs from wayfire.ini)
    const char *command;  // what an app shortcut runs
    bool editable;
};

inline const QList<Entry> &all()
{
    static const QList<Entry> list{
        {"launcher", "apps", "Open Apps", "", "<super>", "zirah-shell --toggle-launcher", true},
        // Search everything: the launcher straight into search (Super+S as on
        // Windows). "All windows side by side" moved to Super+W for it.
        {"search", "apps", "Search", "", "<super> KEY_SPACE | <super> KEY_S", "zirah-shell --search", true},
        // Clipboard history and the emoji picker (src/shell/clipboard.h, emoji.h)
        {"clipboard", "apps", "Clipboard history", "", "<super> KEY_V", "zirah-shell --clipboard", true},
        {"emoji", "apps", "Emoji and symbols", "", "<super> KEY_DOT", "zirah-shell --emoji", true},
        {"terminal", "apps", "Terminal", "", "<super> KEY_T", "zirah-terminal", true},
        {"files", "apps", "Files", "", "<super> KEY_F", "zirah-files", true},
        // Calculator: Super+C, or the Calculator key many keyboards have (⌃⌘C on a Mac
        // keyboard, as Zirah's other Super keys). The shell opens it, or brings the one
        // that's open to the front, as the dock does (ShellController::inputAction)
        {"calculator", "apps", "Calculator", "", "<super> KEY_C | KEY_CALC", "zirah-shell --input-action calculator", true},
        {"lock", "apps", "Lock the screen", "", "<super> KEY_L", "loginctl lock-session", true},
        // Screenshot (zirah-screenshot). Print Screen is KEY_SYSRQ; Super+Shift+S
        // is there for keyboards without it. Ctrl as well copies the picture
        // without saving it. The shell answers these keys itself and calls
        // Screenshot over D-Bus (sessionsettings.cpp): a picture taken at once
        // goes straight through only for the shell. The command says which call.
        {"screenshot", "apps", "Screenshot", "", "KEY_SYSRQ | <super> <shift> KEY_S", "systemd-cat -t zirah-screenshot zirah-screenshot --bar", true},
        {"screenshot-area", "apps", "Screenshot of an area", "", "<shift> KEY_SYSRQ", "systemd-cat -t zirah-screenshot zirah-screenshot --area", true},
        {"screenshot-window", "apps", "Screenshot of the window", "", "<alt> KEY_SYSRQ", "systemd-cat -t zirah-screenshot zirah-screenshot --window", true},
        {"screenshot-copy", "apps", "Screenshot, copied without saving", "", "<ctrl> KEY_SYSRQ | <super> <ctrl> <shift> KEY_S", "systemd-cat -t zirah-screenshot zirah-screenshot --bar --copy", true},
        {"screenshot-area-copy", "apps", "Area, copied without saving", "", "<ctrl> <shift> KEY_SYSRQ", "systemd-cat -t zirah-screenshot zirah-screenshot --area --copy", true},
        {"screenshot-window-copy", "apps", "Window, copied without saving", "", "<ctrl> <alt> KEY_SYSRQ", "systemd-cat -t zirah-screenshot zirah-screenshot --window --copy", true},
        {"record", "apps", "Record the screen", "", "<super> <shift> KEY_R", "systemd-cat -t zirah-screenshot zirah-screenshot --record", true},
        {"colour", "apps", "Pick a colour from the screen", "", "<super> <shift> KEY_C", "systemd-cat -t zirah-screenshot zirah-screenshot --colour", true},
        // Ask Professor about the selected text (the built-in assistant). Ask Professor
        // reads the selection once its window has the keyboard (or what was
        // copied, when nothing is selected): Wayland gives it to the window in front
        {"ask", "apps", "Ask Professor about the selected text", "", "<super> <shift> KEY_SPACE", "zirah-ask --selection", true},
        // His card under the top bar; with the tour's or Show me's card on the screen, the
        // keyboard goes to that card (GuideHost.qml)
        {"professor", "apps", "Ask Professor", "", "<super> KEY_F1", "zirah-shell --professor", true},
        // The shortcut sheet (keysheet.h): hold Super and a drawn keyboard shows what each
        // key does; this keeps it open without holding
        {"sheet", "apps", "Keep the shortcut sheet open", "", "<super> KEY_SLASH", "zirah-shell --input-action shortcuts", true},
        // Zirah Dictionary's Look up card for the selected word (src/shell/lookup.h).
        // Super+D is Show desktop, so Shift is added
        {"lookup", "apps", "Look up the selected word", "", "<super> <shift> KEY_D", "zirah-shell --look-up", true},
        // Voice typing into the text box in use (src/shell/voicetyping.h): Ctrl twice is
        // the compositor's own (zirah-a11y taps); this is for those who turn that off
        {"voice-typing", "apps", "Voice typing", "", "<super> KEY_Y", "zirah-shell --input-action voice-typing", true},
        // Read the selected text aloud (src/shell/readaloud.h); in Zirah's apps, from the cursor
        {"read-aloud", "apps", "Read the selected text aloud", "", "<super> KEY_R", "zirah-shell --input-action read-aloud", true},
        // Accessibility › Invert colours, at any time
        {"invert", "apps", "Invert colours", "", "<super> <ctrl> KEY_I", "zirah-shell --invert", true},
        // Widgets on the desktop: the widget host's "Add widgets" (src/widgets). Super+W shows
        // all windows side by side (Wayfire's scale), so Shift is added
        {"widgets", "apps", "Add widgets", "", "<super> <shift> KEY_W", "zirah-shell --input-action widgets", true},
        // Accessibility › Screen reader, at any time (the shell's reader, reader.cpp)
        {"reader", "apps", "Screen reader on or off", "", "<super> <alt> KEY_S", "busctl --user call org.zirah.Shell /org/zirah/Shell/Reader org.zirah.Shell.Reader Toggle", true},
        // The keyboard's media keys, to the player in use over MPRIS (Zirah Video,
        // Firefox …): mkosi.extra/usr/bin/zirah-media
        {"media-play", "apps", "Play or pause", "", "KEY_PLAYPAUSE", "zirah-media play-pause", true},
        {"media-next", "apps", "Next track or video", "", "KEY_NEXTSONG", "zirah-media next", true},
        {"media-previous", "apps", "Previous track or video", "", "KEY_PREVIOUSSONG", "zirah-media previous", true},
        {"media-stop", "apps", "Stop playing", "", "KEY_STOPCD", "zirah-media stop", true},
        // The keyboard's sound and brightness keys, and the keys printed with
        // an overview, apps or search (Mac keyboards' top row: src/input-plugin),
        // done by the shell itself (ShellController::inputAction)
        {"volume-up", "apps", "Volume up", "", "KEY_VOLUMEUP", "zirah-shell --input-action volume-up", true},
        {"volume-down", "apps", "Volume down", "", "KEY_VOLUMEDOWN", "zirah-shell --input-action volume-down", true},
        {"mute", "apps", "Sound off or on", "", "KEY_MUTE", "zirah-shell --input-action mute", true},
        {"mic-mute", "apps", "Microphone off or on", "", "KEY_MICMUTE", "zirah-shell --input-action mic-mute", true},
        {"brightness-up", "apps", "Brighter screen", "", "KEY_BRIGHTNESSUP", "zirah-shell --input-action brightness-up", true},
        {"brightness-down", "apps", "Dimmer screen", "", "KEY_BRIGHTNESSDOWN", "zirah-shell --input-action brightness-down", true},
        {"overview-key", "apps", "All desktops (the overview key)", "", "KEY_SCALE", "zirah-shell --input-action desktops", true},
        {"apps-key", "apps", "Apps (the apps key)", "", "KEY_DASHBOARD", "zirah-shell --input-action apps", true},
        {"search-key", "apps", "Search (the search key)", "", "KEY_SEARCH", "zirah-shell --input-action search", true},
        {"close", "apps", "Close the window", "core/close_top_view", "", "", true},
        {"switcher", "switching", "Next window", "switcher/next_view", "", "", true},
        {"scale", "switching", "All windows side by side", "scale/toggle", "", "", true},
        {"expo", "switching", "All desktops", "expo/toggle", "", "", true},
        {"desktop-right", "switching", "Next desktop", "vswitch/binding_right", "", "", true},
        {"desktop-left", "switching", "Previous desktop", "vswitch/binding_left", "", "", true},
        {"take-right", "switching", "Take the window to the next desktop", "vswitch/with_win_right", "", "", true},
        {"maximize", "windows", "Maximize", "wm-actions/toggle_maximize", "", "", true},
        {"minimize", "windows", "Minimize", "wm-actions/minimize", "", "", true},
        {"showdesktop", "windows", "Show the desktop", "wm-actions/toggle_showdesktop", "", "", true},
        {"fullscreen", "windows", "Full screen", "wm-actions/toggle_fullscreen", "", "", true},
        // The window's menu (the shell's Window card: Pin on Top, Arrange's little screens…),
        // for any window; its frame's Window word and a right click on its row open it too
        {"window-menu", "windows", "The window's menu", "", "<alt> KEY_SPACE", "zirah-shell --input-action window-menu", true},
        // The Arrange card of the window in front, as under its maximize button (ShellController::openArrange)
        {"arrange", "windows", "Arrange the window", "", "<super> <shift> KEY_M", "zirah-shell --input-action arrange", true},
        // The shell's own, not Wayfire's toggle: the window menu shows which windows are pinned
        {"pin-on-top", "windows", "Pin the window on top, or unpin it", "", "<super> <ctrl> KEY_T", "zirah-shell --pin-on-top", true},
        {"half-left", "windows", "Left half", "grid/slot_l", "", "", true},
        {"half-right", "windows", "Right half", "grid/slot_r", "", "", true},
        {"fill", "windows", "Fill the screen", "grid/slot_c", "", "", true},
        {"restore", "windows", "Back to its size", "grid/restore", "", "", true},
        {"move", "mouse", "Move a window from anywhere in it", "move/activate", "", "", false},
        {"resize", "mouse", "Resize it", "resize/activate", "", "", false},
    };
    return list;
}

inline const Entry *byId(const QString &id)
{
    for (const Entry &e : all())
        if (id == QLatin1String(e.id)) return &e;
    return nullptr;
}

}   // namespace Shortcuts
