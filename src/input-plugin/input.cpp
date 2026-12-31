// Zirah's input plugin for Wayfire ("zirah-input"): Mac keyboards, touchpad
// gestures (Control Panel › Keyboard & Mouse) and Super held down, which
// brings up the shortcut sheet (src/shell/keysheet.h). The shell switches
// each part on and off over IPC (wayfire/set-config-options, [zirah-input])
// and is the only program that can call the methods below
// (src/capture/ipc-server.cpp gives other programs none of them).
//
// MADE-UP DEVICES (the Gaming board, G5)
//   Keyboards and mice made up by a program (uinput: Steam turning a
//   controller into a mouse, and others; they sit under /devices/virtual)
//   work everywhere except where the person themself must answer: their keys,
//   clicks and moves are dropped while the screen is locked and while the
//   shell shows a password card or a security question (guard_made, set by
//   the shell). Wayland's virtual keyboards (help from a friend, remote desktop) are
//   not libinput's and keep their own rules.
//   zirah-input/idle says how long ago any key, click or move came (the
//   shell's game mode locks after so many minutes untouched, G7).
//
// MAC KEYBOARDS
//   Apple's keyboards are found by their maker's id (0x05ac over USB and on
//   older Bluetooth ones, 0x004c on newer Bluetooth ones); keyboards named in
//   mac_keyboards count too. Only those keyboards change: a PC keyboard
//   plugged in beside one keeps working as ever.
//
//   The top row (Apple keyboards only). Linux's hid-apple driver gives the
//   special features first (F1 is brightness down …) and F1–F12 with fn, or
//   the other way round (its fnmode). This turns its choice into the
//   person's (fkeys_first). Keyboards hid-apple doesn't know yet (Linux 6.12:
//   the 2024 USB-C keyboards with Touch ID, 0x0321 and 0x0322) send F1–F12
//   and their fn key can't be seen at all: their F-keys become the special
//   features unless fkeys_first. The moon key (Do Not Disturb on a Mac) comes
//   from hid-apple as KEY_SLEEP: it asks the shell for Do Not Disturb, and
//   Zirah's /etc/udev/rules.d/70-power-switch.rules keeps logind from
//   putting the computer to sleep on it. KEY_POWER from an Apple keyboard
//   (its lock key) locks the screen, as on a Mac.
//
//   Command (mac_keys). Command's own presses never reach xkb or apps.
//   What stands in for it is chosen at the next key (so Command alone does
//   nothing, as on a Mac) and held down for as long as Command is:
//     Ctrl, for nearly everything: ⌘C copies (the app's Ctrl+C), ⌘-click is
//       Ctrl+click. In a terminal (app ids in "terminals") ⌘ plus a letter is
//       Ctrl+Shift plus it, the terminal's own keys (⌘C, ⌘V copy and paste;
//       Control+C still stops a program).
//     Alt, for ⌘Tab and ⌘` (the window switchers, which end when that Alt is
//       let go with Command).
//     Super, for Control+Command plus a key: every Zirah shortcut ("Super+T")
//       is there on a Mac keyboard as ⌃⌘ plus the same key (Super+Alt+S is
//       ⌃⌥⌘S).
//   Some keys do what they do on a Mac instead (the action goes to the shell,
//   or happens here for windows): ⌘Space Search, ⌘Q close the window, ⌘H and
//   ⌘M minimize, ⇧⌘3 / ⇧⌘4 / ⇧⌘5 screenshot of the screen / an area / the
//   bar (⌃ with them: copied), ⌥⌘Esc Task Manager, ⌃⌘Q lock, ⌃⌘F full
//   screen, ⌃⌘Space emoji, ⌃↑ all desktops, ⌃↓ all windows, ⌃← ⌃→ the
//   desktops (here, with vswitch's animation), ⌘←/→ Home/End, ⌘↑/↓ Ctrl+Home/End, ⌘[ ⌘] back and forward
//   (Alt+←/→), ⌥←/→/↑/↓/⌫/⌦ the Ctrl versions (whole words), ⌥⌘I/J/C/K
//   Ctrl+Shift (developer tools), ⌥⌘←/→ the next tab (Ctrl+PgUp/PgDn),
//   fn+⌃+arrows (fn+arrows are Home/End/PgUp/PgDn from hid-apple) and
//   fn+⌃+F / R tile the window, fn+E emoji. Control+click is a right click.
//
//   Zirah Remote (src/remotedesktop): the keyboard of a connection from an
//   app on a Mac counts as a Mac keyboard (not Apple's: no top row, no fn),
//   once the shell says which program's it is (zirah-input/remote, by the
//   process the shell started). A virtual keyboard's keys don't change
//   xkb's state by themselves (its program sends the modifiers): this one's
//   do, as a real keyboard's, so Command's stand-ins work; the shell then
//   tells the program to leave the modifiers to the compositor.
//
//   How keys change. wlroots keeps the keys down in keyboard->keycodes and
//   drops a press of a key already in it and a release of one not in it, so:
//   a key that becomes another is changed in place on its way down (xkb and
//   apps get the new one) and, on its way up, its release is dropped and the
//   new key's release sent instead, followed by putting back whatever was
//   changed for it. Keys standing in for others (Command's stand-in, Ctrl
//   for Option+←) are sent with wlr_keyboard_notify_key on the same keyboard,
//   always on keycodes nobody holds. A modifier let go for a moment (Option
//   while Option+← is Ctrl+←) is released for xkb and put back in
//   keyboard->keycodes, so its real release still comes; it is pressed again
//   for xkb if still held. Repeats are the apps' own (Wayland).
//
// TOUCHPAD GESTURES (gestures, three_finger_drag; any touchpad)
//   Three fingers (four with three-finger drag) up or down, and the thumb
//   and three fingers pinched or spread, are the desktop's: apps don't get
//   them, and the shell does what Control Panel set for each (gesture.up,
//   gesture.down, gesture.pinch, gesture.spread in shell.json). Left and right
//   are Wayfire's vswipe plugin's (desktops follow the fingers); its
//   "fingers" is set to match by the shell. Three-finger drag is libinput's
//   own (1.27+), set here on every touchpad that has it.
//
// SUPER HELD DOWN (hold_delay ms; 0 is off)
//   Any real keyboard. Super (⌘ on a Mac keyboard with mac_keys) held that long
//   with no other key but Shift, Ctrl and Alt, no click and no scrolling tells
//   the shell, which shows the sheet. Nothing is kept from apps or Wayfire:
//   the same keys do what they always do. Let go in time, Super is a tap (the
//   launcher: Wayfire's modifier_binding_timeout, 400 ms). It stays quiet
//     while a window in front has the desktop's shortcuts switched off (a
//       virtual machine, a game: Wayland's shortcuts inhibitor). Wayfire's
//       table of bindings is off then, which a binding of our own on a key
//       that doesn't exist finds out (shortcuts_on),
//     while an overview, the window switcher or a window being moved or
//       resized has the keyboard or the mouse,
//     while the screen is locked (something in Wayfire's lock layer).
//   With sticky keys Super's presses never come here (src/a11y-plugin): the
//   shell sees it latched and shows the sheet itself.
//
// IPC
//   zirah-input/watch     events on this client: {"event":"zirah-input",
//                          "kind":"gesture","what":"up"|"down"|"pinch"|"spread",
//                          "open":"expo"|"scale"|""} (an overview open then),
//                          {"kind":"action","what":name} (the keys above:
//                          search, emoji, lock, taskmanager, dnd, desktops,
//                          windows, screenshot-screen, screenshot-area, screenshot-bar,
//                          screenshot-screen-copy, screenshot-area-copy),
//                          {"kind":"devices", "keyboards":[…]} when Mac
//                          keyboards come and go, and for Super held down
//                          {"kind":"hold","what":"on","mods":[…]} with the
//                          keyboard (as zirah-input/keyboard says it),
//                          "mods" (Shift, Ctrl or Alt changed; mods are "ctrl",
//                          "alt", "shift"), "key" (another key went down:
//                          "key":evdev code), "click" (on a window) and "off"
//                          (Super let go). Replies with the devices now.
//   zirah-input/devices   {"keyboards":[{"name","apple","mac","fn_key","product"}],
//                          "touchpads":[{"name","apple","three_finger_drag"}]}
//   zirah-input/keyboard  the keyboard used last: {"mac":bool (⌘ as on a Mac),
//                          "iso":bool (the extra key beside Shift),
//                          "letters":{evdev code: what the key types}}
//   zirah-input/press     {"binding":"<super> KEY_T"}: does what those keys do
//                          (Wayfire's bindings and the shell's own); no app
//                          gets a key. {"done":bool}
//   zirah-input/remote    {"pid":N,"mac":bool}: the virtual keyboards the
//                          program N has now (Zirah Remote's screen program,
//                          started by the shell) are a Mac keyboard, or no
//                          longer. {"found": how many are}
//   With nobody watching, an action runs "zirah-shell --input-action NAME".
//
//   Any keyboard, again. A key that opens a text box (Ctrl+L, Ctrl+F) goes
//   down in the app, and up once Fcitx holds the keyboard: Wayfire 0.9 gives
//   that release to Fcitx alone, so the app went on repeating the letter. The
//   app gets it too, through Fcitx's own keyboard, as if Fcitx had passed it on.
//
// THE SEAT'S KEYBOARD (always on)
//   An app learns the keyboard's layout (the keymap) from the seat's keyboard,
//   when it asks for the keyboard and whenever that keyboard changes. Wayfire
//   0.9 (and its master, Dec 2026) leaves the seat with none when any keyboard
//   but the current one goes away (seat.cpp's on_remove_device). Fcitx drops
//   its virtual keyboard and makes a new one at nearly every change of text
//   box (its PersistentVirtualKeyboard, off), so after typing somewhere the
//   seat often has no keyboard until the next real key. An app that starts
//   then gets no keymap, but still gets the keyboard's state when its window
//   comes forward; Chromium before 158 and every Electron app built on one
//   (VS Code 1.151 = Electron 43, Chromium 150; Slack, Discord, the AI apps)
//   then crash in xkb_state_update_mask (report R-3KFA9, 27 Dec 2026). Wine
//   had the same crash (mkosi/wine/patches/0002). So after Wayfire has dealt
//   with a keyboard that came or went, a seat left with no keyboard (or, to be
//   safe, one without a keymap) gets a real keyboard back: the one typed on
//   last, else one with letters, else any with a keymap. Wayfire's handlers run
//   first (signals reach their handlers in the order they were connected, and
//   the seat connects at start), and all of it happens while that one
//   keyboard's coming or going is dealt with, so no app sees the gap.
#include <wayfire/bindings-repository.hpp>
#include <wayfire/core.hpp>
#include <wayfire/input-device.hpp>
#include <wayfire/output.hpp>
#include <wayfire/output-layout.hpp>
#include <wayfire/plugin.hpp>
#include <wayfire/scene.hpp>
#include <wayfire/seat.hpp>
#include <wayfire/option-wrapper.hpp>
#include <wayfire/signal-definitions.hpp>
#include <wayfire/toplevel-view.hpp>
#include <wayfire/view.hpp>
#include <wayfire/window-manager.hpp>
#include <wayfire/workspace-set.hpp>
#include <wayfire/util.hpp>
#include <wayfire/util/log.hpp>
#include <wayfire/nonstd/wlroots-full.hpp>
#include <wayfire/plugins/common/shared-core-data.hpp>
#include <wayfire/plugins/ipc/ipc-method-repository.hpp>

#include <libinput.h>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace zirah_input
{
namespace
{
constexpr uint32_t VENDOR_APPLE_USB = 0x05ac;
constexpr uint32_t VENDOR_APPLE_BT  = 0x004c;

uint32_t now_ms()
{
    return static_cast<uint32_t>(wf::get_current_time());
}

std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [] (unsigned char c) { return std::tolower(c); });
    return s;
}

std::vector<std::string> split(const std::string& s, const std::string& seps)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : s)
    {
        if (seps.find(c) != std::string::npos)
        {
            if (!cur.empty())
            {
                out.push_back(cur);
            }

            cur.clear();
        } else
        {
            cur += c;
        }
    }

    if (!cur.empty())
    {
        out.push_back(cur);
    }

    for (auto& w : out)
    {
        while (!w.empty() && std::isspace((unsigned char)w.front()))
        {
            w.erase(w.begin());
        }

        while (!w.empty() && std::isspace((unsigned char)w.back()))
        {
            w.pop_back();
        }
    }

    out.erase(std::remove(out.begin(), out.end(), std::string()), out.end());
    return out;
}

// ---- wlroots' list of keys down ---------------------------------------------

bool in_set(wlr_keyboard *kbd, uint32_t code)
{
    return std::find(kbd->keycodes, kbd->keycodes + kbd->num_keycodes, code) != kbd->keycodes + kbd->num_keycodes;
}

void remove_keycode(wlr_keyboard *kbd, uint32_t code)
{
    for (size_t i = 0; i < kbd->num_keycodes; i++)
    {
        if (kbd->keycodes[i] == code)
        {
            kbd->keycodes[i] = kbd->keycodes[kbd->num_keycodes - 1];
            kbd->num_keycodes--;
            return;
        }
    }
}

void add_keycode(wlr_keyboard *kbd, uint32_t code)
{
    if (!in_set(kbd, code) && (kbd->num_keycodes < WLR_KEYBOARD_KEYS_CAP))
    {
        kbd->keycodes[kbd->num_keycodes++] = code;
    }
}

// The modifier a key is for xkb (as Wayfire's keyboard_t::mod_from_key), or 0
uint32_t modifier_of(wlr_keyboard *kbd, uint32_t keycode)
{
    if (!kbd->xkb_state)
    {
        return 0;
    }

    const xkb_keysym_t *syms;
    const int n = xkb_state_key_get_syms(kbd->xkb_state, keycode + 8, &syms);
    for (int i = 0; i < n; i++)
    {
        switch (syms[i])
        {
          case XKB_KEY_Shift_L:
          case XKB_KEY_Shift_R:
            return WLR_MODIFIER_SHIFT;
          case XKB_KEY_Control_L:
          case XKB_KEY_Control_R:
            return WLR_MODIFIER_CTRL;
          case XKB_KEY_Alt_L:
          case XKB_KEY_Alt_R:
          case XKB_KEY_Meta_L:
          case XKB_KEY_Meta_R:
            return WLR_MODIFIER_ALT;
          case XKB_KEY_Super_L:
          case XKB_KEY_Super_R:
            return WLR_MODIFIER_LOGO;
          case XKB_KEY_ISO_Level3_Shift:
            return WLR_MODIFIER_MOD5;
          default:
            break;
        }
    }

    return 0;
}

bool is_command(uint32_t code)
{
    return code == KEY_LEFTMETA || code == KEY_RIGHTMETA;
}

bool is_modifier_key(uint32_t code)
{
    switch (code)
    {
      case KEY_LEFTCTRL:
      case KEY_RIGHTCTRL:
      case KEY_LEFTSHIFT:
      case KEY_RIGHTSHIFT:
      case KEY_LEFTALT:
      case KEY_RIGHTALT:
      case KEY_LEFTMETA:
      case KEY_RIGHTMETA:
        return true;
      default:
        return false;
    }
}

// What a key types on its own, for a drawn keyboard ("" nothing to write on it)
std::string letter_of(wlr_keyboard *kbd, uint32_t code)
{
    if (!kbd->keymap)
    {
        return "";
    }

    const xkb_keysym_t *syms = nullptr;
    const int n = xkb_keymap_key_get_syms_by_level(kbd->keymap, code + 8, kbd->modifiers.group, 0, &syms);
    if (n < 1)
    {
        return "";
    }

    // Dead keys wait for the next letter; on the key is the accent itself
    static const std::map<xkb_keysym_t, const char*> dead = {
        {XKB_KEY_dead_grave, "`"}, {XKB_KEY_dead_acute, "´"}, {XKB_KEY_dead_circumflex, "^"},
        {XKB_KEY_dead_tilde, "~"}, {XKB_KEY_dead_diaeresis, "¨"}, {XKB_KEY_dead_cedilla, "¸"},
        {XKB_KEY_dead_caron, "ˇ"}, {XKB_KEY_dead_breve, "˘"}, {XKB_KEY_dead_abovering, "°"},
        {XKB_KEY_dead_ogonek, "˛"}, {XKB_KEY_dead_macron, "¯"}, {XKB_KEY_dead_abovedot, "˙"},
        {XKB_KEY_dead_doubleacute, "˝"}, {XKB_KEY_dead_stroke, "/"}, {XKB_KEY_dead_greek, "µ"},
    };
    if (auto d = dead.find(syms[0]); d != dead.end())
    {
        return d->second;
    }

    char out[16] = "";
    if ((xkb_keysym_to_utf8(syms[0], out, sizeof(out)) <= 0) || ((unsigned char)out[0] <= 0x20))
    {
        return "";
    }

    return out;
}

// The keys that type something, where a keyboard's letters sit
const std::vector<uint32_t>& typing_keys()
{
    static const std::vector<uint32_t> keys = {
        KEY_GRAVE, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9, KEY_0, KEY_MINUS, KEY_EQUAL,
        KEY_Q, KEY_W, KEY_E, KEY_R, KEY_T, KEY_Y, KEY_U, KEY_I, KEY_O, KEY_P, KEY_LEFTBRACE, KEY_RIGHTBRACE,
        KEY_A, KEY_S, KEY_D, KEY_F, KEY_G, KEY_H, KEY_J, KEY_K, KEY_L, KEY_SEMICOLON, KEY_APOSTROPHE, KEY_BACKSLASH,
        KEY_102ND, KEY_Z, KEY_X, KEY_C, KEY_V, KEY_B, KEY_N, KEY_M, KEY_COMMA, KEY_DOT, KEY_SLASH};
    return keys;
}

bool is_letter(uint32_t code)
{
    switch (code)
    {
      case KEY_A: case KEY_B: case KEY_C: case KEY_D: case KEY_E: case KEY_F: case KEY_G:
      case KEY_H: case KEY_I: case KEY_J: case KEY_K: case KEY_L: case KEY_M: case KEY_N:
      case KEY_O: case KEY_P: case KEY_Q: case KEY_R: case KEY_S: case KEY_T: case KEY_U:
      case KEY_V: case KEY_W: case KEY_X: case KEY_Y: case KEY_Z:
        return true;
      default:
        return false;
    }
}

// ---- the top row -------------------------------------------------------------

// Which of hid-apple's top-row tables a keyboard has (drivers/hid/hid-apple.c)
enum family_t
{
    FAMILY_OLDER, // aluminium keyboards: apple_fn_keys
    FAMILY_2015,  // Magic Keyboard (2015): magic_keyboard_2015_fn_keys
    FAMILY_2021,  // Magic Keyboard 2021 and later: apple2021_fn_keys
};

family_t family_of(uint32_t product)
{
    switch (product)
    {
      case 0x0267:
      case 0x026c:
        return FAMILY_2015;
      case 0x029a:
      case 0x029c:
      case 0x029f:
      case 0x0320:
      case 0x0321:
      case 0x0322:
        return FAMILY_2021;
      default:
        return FAMILY_OLDER;
    }
}

// The special feature printed on a top-row key, as hid-apple sends it
uint32_t special_of(family_t f, uint32_t fkey)
{
    switch (fkey)
    {
      case KEY_F1:
        return KEY_BRIGHTNESSDOWN;
      case KEY_F2:
        return KEY_BRIGHTNESSUP;
      case KEY_F3:
        return KEY_SCALE;
      case KEY_F4:
        return f == FAMILY_2021 ? KEY_SEARCH : KEY_DASHBOARD;
      case KEY_F5:
        return f == FAMILY_2021 ? KEY_MICMUTE : f == FAMILY_OLDER ? KEY_KBDILLUMDOWN : 0;
      case KEY_F6:
        return f == FAMILY_2021 ? KEY_SLEEP : f == FAMILY_OLDER ? KEY_KBDILLUMUP : 0;
      case KEY_F7:
        return KEY_PREVIOUSSONG;
      case KEY_F8:
        return KEY_PLAYPAUSE;
      case KEY_F9:
        return KEY_NEXTSONG;
      case KEY_F10:
        return KEY_MUTE;
      case KEY_F11:
        return KEY_VOLUMEDOWN;
      case KEY_F12:
        return KEY_VOLUMEUP;
      default:
        return 0;
    }
}

uint32_t fkey_of(family_t f, uint32_t special)
{
    static const uint32_t fkeys[] = {KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9,
        KEY_F10, KEY_F11, KEY_F12};
    for (uint32_t k : fkeys)
    {
        if (special && (special_of(f, k) == special))
        {
            return k;
        }
    }

    return 0;
}

// hid-apple's fnmode: true when it gives the special features first
bool driver_special_first()
{
    std::ifstream f("/sys/module/hid_apple/parameters/fnmode");
    int mode = 3;
    if (f)
    {
        f >> mode;
    }

    // 3 is "auto": the special features first on Apple's own keyboards
    return (mode == 1) || (mode == 3);
}

enum window_op_t
{
    WIN_NONE,
    WIN_CLOSE,
    WIN_MINIMIZE,
    WIN_FULLSCREEN,
    DESKTOP_LEFT,   // the desktop beside this one (vswitch animates it)
    DESKTOP_RIGHT,
};

// What a key does on a Mac keyboard
struct plan_t
{
    std::string action;             // asked of the shell
    window_op_t window = WIN_NONE;  // done here
    int persona = -1;               // Command's stand-in from now: a WLR_MODIFIER_*, 0 none, -1 as it is
    bool switching = false;         // that stand-in stays until Command is let go
    uint32_t key = 0;               // the key that goes down instead (0: this one)
    std::vector<uint32_t> hide;     // modifier keys let go meanwhile
    std::vector<uint32_t> add;      // WLR_MODIFIER_* held down meanwhile
};
}

class plugin_t : public wf::plugin_interface_t
{
    wf::option_wrapper_t<bool> mac_keys{"zirah-input/mac_keys"};
    wf::option_wrapper_t<bool> fkeys_first{"zirah-input/fkeys_first"};
    wf::option_wrapper_t<std::string> mac_keyboards{"zirah-input/mac_keyboards"};
    wf::option_wrapper_t<std::string> terminals{"zirah-input/terminals"};
    wf::option_wrapper_t<bool> gestures{"zirah-input/gestures"};
    wf::option_wrapper_t<bool> three_finger_drag{"zirah-input/three_finger_drag"};
    wf::option_wrapper_t<double> swipe_threshold{"zirah-input/swipe_threshold"};
    wf::option_wrapper_t<bool> guard_made{"zirah-input/guard_made"};
    // Made up by a program (uinput's, under /devices/virtual), asked once each
    std::map<wlr_input_device*, bool> made_devices;
    std::chrono::steady_clock::time_point last_input = std::chrono::steady_clock::now();

    wf::shared_data::ref_ptr_t<wf::ipc::method_repository_t> ipc;
    std::set<wf::ipc::client_interface_t*> watchers;

    // ---- Mac keyboards
    struct held_t
    {
        uint32_t out = 0;               // what went down for it
        bool consumed = false;          // nothing did (an action)
        std::vector<uint32_t> added;    // keys held down for it
        std::vector<uint32_t> hidden;   // modifier keys let go for it
    };

    static held_t consumed_key()
    {
        held_t h;
        h.consumed = true;
        return h;
    }

    struct keyboard_t
    {
        wlr_keyboard *kbd = nullptr;
        std::string name;
        uint32_t product = 0;
        bool apple  = false;       // made by Apple
        bool mac    = false;       // Apple's, or named in mac_keyboards
        bool fn_key = false;       // its fn key reaches us (hid-apple drives it)
        family_t family = FAMILY_OLDER;

        bool fn = false;                  // fn down
        std::set<uint32_t> command;       // Command keys down
        std::set<uint32_t> mods;          // other modifier keys down
        uint32_t persona     = 0;         // the key standing in for Command
        uint32_t persona_mod = 0;         // and what it is (WLR_MODIFIER_*)
        bool switching = false;           // Alt for a window switcher: kept until Command is let go
        std::map<uint32_t, int> hidden;   // modifier keys let go for xkb, how many keys need that
        std::map<uint32_t, int> added;    // keys we hold down, how many need each
        std::map<uint32_t, held_t> held;  // keys changed on their way down
        std::map<uint32_t, std::vector<uint32_t>> clicks;   // buttons that became right clicks, and the Controls let go for them
        std::set<uint32_t> repressed;     // Alt keys pressed again for xkb, no key since
        bool remote = false;              // Zirah Remote's, for an app on a Mac (zirah-input/remote)
    };
    std::map<wlr_input_device*, keyboard_t> keyboards;
    int injecting = 0;
    std::map<wlr_input_device*, std::set<uint32_t>> with_app;   // keys down that an app knows about

    // ---- Super held down
    wf::option_wrapper_t<int> hold_delay{"zirah-input/hold_delay"};
    struct
    {
        wlr_keyboard *kbd = nullptr;     // the keyboard whose Super is down
        std::set<uint32_t> keys;         // its Super (or Command) keys
        bool up = false;                 // the shell was told
        wf::wl_timer<false> timer;
    } hold_state;
    std::map<wlr_keyboard*, std::set<uint32_t>> mods_down;   // Shift, Ctrl and Alt keys down
    wlr_keyboard *last_kbd = nullptr;                        // the keyboard used last
    // A binding on a key no keyboard has: it answers only while Wayfire's
    // bindings are on
    static constexpr uint32_t KEY_NOBODY = 0x2fd;
    std::shared_ptr<wf::config::option_t<wf::keybinding_t>> probe_key =
        std::make_shared<wf::config::option_t<wf::keybinding_t>>("zirah-input/probe", wf::keybinding_t{0, KEY_NOBODY});
    bool probed = false;
    wf::key_callback probe = [this] (const wf::keybinding_t&) { probed = true; return true; };

    // ---- gestures
    struct
    {
        bool on = false;
        double dx = 0, dy = 0;
    } swipe;
    struct
    {
        bool on = false;
        double scale = 1;
    } pinch;

  public:
    void init() override
    {
        for (auto& dev : wf::get_core().get_input_devices())
        {
            added(dev->get_wlr_handle());
        }

        wf::get_core().connect(&on_device_added);
        wf::get_core().connect(&on_device_removed);
        wf::get_core().connect(&on_key);
        wf::get_core().connect(&on_app_key);
        wf::get_core().connect(&on_key_done);
        wf::get_core().connect(&on_button);
        wf::get_core().connect(&on_axis);
        wf::get_core().connect(&on_swipe_begin);
        wf::get_core().connect(&on_swipe_update);
        wf::get_core().connect(&on_swipe_end);
        wf::get_core().connect(&on_pinch_begin);
        wf::get_core().connect(&on_pinch_update);
        wf::get_core().connect(&on_pinch_end);
        ipc->register_method("zirah-input/watch", ipc_watch);
        ipc->register_method("zirah-input/devices", ipc_devices);
        ipc->register_method("zirah-input/keyboard", ipc_keyboard);
        ipc->register_method("zirah-input/press", ipc_press);
        ipc->register_method("zirah-input/idle", ipc_idle);
        ipc->register_method("zirah-input/remote", ipc_remote);
        wf::get_core().connect(&on_motion);
        wf::get_core().connect(&on_motion_absolute);
        wf::get_core().bindings->add_key(probe_key, &probe);
        hold_delay.set_callback([this] { hold_end(); });
        ipc->connect(&on_client_disconnected);
        mac_keyboards.set_callback([this] { rescan(); });
        mac_keys.set_callback([this] { if (!mac_keys) { for (auto& [dev, kb] : keyboards) { reset(kb); } } });
        three_finger_drag.set_callback([this] { apply_touchpads(); });
        apply_touchpads();
        keep_seat_keyboard(nullptr);
    }

    void fini() override
    {
        ipc->unregister_method("zirah-input/watch");
        ipc->unregister_method("zirah-input/devices");
        ipc->unregister_method("zirah-input/keyboard");
        ipc->unregister_method("zirah-input/press");
        ipc->unregister_method("zirah-input/idle");
        ipc->unregister_method("zirah-input/remote");
        wf::get_core().bindings->rem_binding(&probe);
        hold_state.timer.disconnect();
        for (auto& [dev, kb] : keyboards)
        {
            reset(kb);
        }

        keyboards.clear();
    }

  private:
    // ---- devices -------------------------------------------------------------

    static libinput_device *libinput_of(wlr_input_device *dev)
    {
        return (dev && wlr_input_device_is_libinput(dev)) ? wlr_libinput_get_device_handle(dev) : nullptr;
    }

    // ---- made-up devices (G5) and the last touch (G7) ---------------------------

    bool made_up(wlr_input_device *dev)
    {
        auto it = made_devices.find(dev);
        if (it != made_devices.end())
        {
            return it->second;
        }

        bool made = false;
        if (auto li = libinput_of(dev))
        {
            if (const char *name = libinput_device_get_sysname(li))
            {
                std::error_code ec;
                const auto real = std::filesystem::canonical(std::string("/sys/class/input/") + name, ec);
                made = !ec && real.string().find("/devices/virtual/") != std::string::npos;
            }
        }

        made_devices[dev] = made;
        return made;
    }

    // Dropped: a made-up device's input while the person must answer themself
    bool keep_out(wlr_input_device *dev)
    {
        return dev && made_up(dev) && (guard_made || screen_locked());
    }

    void touched()
    {
        last_input = std::chrono::steady_clock::now();
    }

    wf::ipc::method_callback ipc_idle = [this] (nlohmann::json) -> nlohmann::json
    {
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - last_input).count();
        return {{"result", "ok"}, {"idle_ms", ms}};
    };

    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_motion_event>> on_motion =
        [this] (wf::input_event_signal<wlr_pointer_motion_event> *sig)
    {
        if (keep_out(sig->device))
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            return;
        }

        touched();
    };

    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_motion_absolute_event>> on_motion_absolute =
        [this] (wf::input_event_signal<wlr_pointer_motion_absolute_event> *sig)
    {
        if (keep_out(sig->device))
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            return;
        }

        touched();
    };

    static bool apple_vendor(libinput_device *ld)
    {
        const uint32_t v = libinput_device_get_id_vendor(ld);
        return v == VENDOR_APPLE_USB || v == VENDOR_APPLE_BT;
    }

    // The program a virtual keyboard belongs to (0: none)
    static pid_t client_pid(wlr_input_device *dev)
    {
        auto board = dev ? wlr_input_device_get_virtual_keyboard(dev) : nullptr;
        if (!board || !board->resource)
        {
            return 0;
        }

        pid_t pid = 0;
        wl_client_get_credentials(wl_resource_get_client(board->resource), &pid, nullptr, nullptr);
        return pid;
    }

    void added(wlr_input_device *dev)
    {
        if (!dev || (dev->type != WLR_INPUT_DEVICE_KEYBOARD) || wlr_input_device_get_virtual_keyboard(dev))
        {
            return;
        }

        libinput_device *ld = libinput_of(dev);
        if (!ld)
        {
            return;
        }

        keyboard_t kb;
        kb.kbd     = wlr_keyboard_from_input_device(dev);
        kb.name    = dev->name ? dev->name : "";
        kb.product = libinput_device_get_id_product(ld);
        kb.apple   = apple_vendor(ld);
        kb.fn_key  = libinput_device_keyboard_has_key(ld, KEY_FN) == 1;
        kb.family  = family_of(kb.product);
        kb.mac     = kb.apple || named_mac(kb.name);
        if (!kb.mac)
        {
            return;
        }

        char product[8];
        snprintf(product, sizeof(product), "%04x", kb.product);
        LOGI("zirah-input: Mac keyboard \"", kb.name, "\" (", kb.apple ? "Apple" : "named", ", product ",
            product, kb.fn_key ? ", fn key seen" : ", no fn key", ")");
        keyboards[dev] = std::move(kb);
        tell({{"kind", "devices"}, {"keyboards", keyboards_json()}});
    }

    bool named_mac(const std::string& name) const
    {
        const std::string n = lower(name);
        for (const auto& w : split(mac_keyboards, ","))
        {
            if (lower(w) == n)
            {
                return true;
            }
        }

        return false;
    }

    void rescan()
    {
        for (auto& [dev, kb] : keyboards)
        {
            reset(kb);
        }

        keyboards.clear();
        for (auto& dev : wf::get_core().get_input_devices())
        {
            added(dev->get_wlr_handle());
        }

        tell({{"kind", "devices"}, {"keyboards", keyboards_json()}});
    }

    wf::signal::connection_t<wf::input_device_added_signal> on_device_added =
        [this] (wf::input_device_added_signal *sig)
    {
        auto dev = sig->device->get_wlr_handle();
        added(dev);
        if (dev->type == WLR_INPUT_DEVICE_POINTER)
        {
            apply_touchpads();
        }

        if (dev->type == WLR_INPUT_DEVICE_KEYBOARD)
        {
            keep_seat_keyboard(nullptr);
        }
    };

    wf::signal::connection_t<wf::input_device_removed_signal> on_device_removed =
        [this] (wf::input_device_removed_signal *sig)
    {
        auto gone = sig->device->get_wlr_handle();
        with_app.erase(gone);
        made_devices.erase(gone);
        if (gone->type == WLR_INPUT_DEVICE_KEYBOARD)
        {
            auto kbd = wlr_keyboard_from_input_device(gone);
            if (hold_state.kbd == kbd)
            {
                hold_end();
            }

            mods_down.erase(kbd);
            if (last_kbd == kbd)
            {
                last_kbd = nullptr;
            }

            keep_seat_keyboard(gone);
        }

        if (keyboards.erase(gone))
        {
            tell({{"kind", "devices"}, {"keyboards", keyboards_json()}});
        }
    };

    // The seat never left without a keyboard ("THE SEAT'S KEYBOARD" above).
    // gone: a keyboard on its way out (still among the devices until Wayfire
    // is done with it)
    void keep_seat_keyboard(wlr_input_device *gone)
    {
        wlr_seat *seat   = wf::get_core().get_current_seat();
        wlr_keyboard *now = seat ? wlr_seat_get_keyboard(seat) : nullptr;
        if (!seat || (now && now->keymap && (&now->base != gone)))
        {
            return;
        }

        wlr_keyboard *letters = nullptr, *real = nullptr, *any = nullptr;
        for (auto& dev : wf::get_core().get_input_devices())
        {
            auto h = dev->get_wlr_handle();
            if (!h || (h == gone) || (h->type != WLR_INPUT_DEVICE_KEYBOARD))
            {
                continue;
            }

            wlr_keyboard *k = wlr_keyboard_from_input_device(h);
            if (!k->keymap)
            {
                continue;
            }

            any = any ? any : k;
            if (wlr_input_device_get_virtual_keyboard(h))
            {
                continue;
            }

            real = real ? real : k;
            libinput_device *ld = libinput_of(h);
            if (!letters && ld && (libinput_device_keyboard_has_key(ld, KEY_A) == 1))
            {
                letters = k;
            }
        }

        wlr_keyboard *best = (last_kbd && last_kbd->keymap && (&last_kbd->base != gone)) ? last_kbd :
            letters ? letters : real ? real : any;
        if (best && (best != now))
        {
            LOGI("zirah-input: the seat's keyboard is ", best->base.name ? best->base.name : "(no name)",
                now ? " (the one before had no keymap)" : " (it had none)");
            wlr_seat_set_keyboard(seat, best);
        }
    }

    nlohmann::json keyboards_json() const
    {
        auto out = nlohmann::json::array();
        for (const auto& [dev, kb] : keyboards)
        {
            if (kb.remote)
            {
                continue;
            }

            out.push_back({{"name", kb.name}, {"apple", kb.apple}, {"mac", kb.mac}, {"fn_key", kb.fn_key},
                {"product", kb.product}});
        }

        return out;
    }

    nlohmann::json touchpads_json() const
    {
        auto out = nlohmann::json::array();
        for (auto& dev : wf::get_core().get_input_devices())
        {
            auto h = dev->get_wlr_handle();
            libinput_device *ld = libinput_of(h);
            if (!ld || (h->type != WLR_INPUT_DEVICE_POINTER) || !libinput_device_config_tap_get_finger_count(ld))
            {
                continue;
            }

            out.push_back({{"name", h->name ? h->name : ""}, {"apple", apple_vendor(ld)},
                {"three_finger_drag", libinput_device_config_3fg_drag_get_finger_count(ld) >= 3}});
        }

        return out;
    }

    // ---- three-finger drag ---------------------------------------------------

    void apply_touchpads()
    {
        for (auto& dev : wf::get_core().get_input_devices())
        {
            libinput_device *ld = libinput_of(dev->get_wlr_handle());
            if (!ld || (libinput_device_config_3fg_drag_get_finger_count(ld) < 3))
            {
                continue;
            }

            libinput_device_config_3fg_drag_set_enabled(ld, three_finger_drag ?
                LIBINPUT_CONFIG_3FG_DRAG_ENABLED_3FG : LIBINPUT_CONFIG_3FG_DRAG_DISABLED);
        }
    }

    // ---- sending keys --------------------------------------------------------

    // A key down or up on this keyboard, for xkb, Wayfire and apps alike
    void send(keyboard_t& kb, uint32_t code, bool press)
    {
        if (press)
        {
            remove_keycode(kb.kbd, code);
        } else
        {
            add_keycode(kb.kbd, code);
        }

        wlr_keyboard_key_event ev{};
        ev.time_msec    = now_ms();
        ev.keycode      = code;
        ev.update_state = true;
        ev.state = press ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED;
        injecting++;
        wlr_keyboard_notify_key(kb.kbd, &ev);
        injecting--;
    }

    // A modifier key is held now (and not let go for a moment)
    bool holds(const keyboard_t& kb, uint32_t mod) const
    {
        for (uint32_t code : kb.mods)
        {
            if (!kb.hidden.count(code) && (modifier_of(kb.kbd, code) == mod))
            {
                return true;
            }
        }

        return false;
    }

    std::vector<uint32_t> held_keys(const keyboard_t& kb, uint32_t mod) const
    {
        std::vector<uint32_t> out;
        for (uint32_t code : kb.mods)
        {
            if (modifier_of(kb.kbd, code) == mod)
            {
                out.push_back(code);
            }
        }

        return out;
    }

    // Holds a key down for a modifier; returns it (0: none free)
    uint32_t hold(keyboard_t& kb, uint32_t mod)
    {
        std::vector<uint32_t> candidates;
        switch (mod)
        {
          case WLR_MODIFIER_CTRL:
            candidates = {KEY_RIGHTCTRL, KEY_LEFTCTRL};
            break;
          case WLR_MODIFIER_SHIFT:
            candidates = {KEY_RIGHTSHIFT, KEY_LEFTSHIFT};
            break;
          case WLR_MODIFIER_ALT:
            candidates = {KEY_LEFTALT, KEY_RIGHTALT};
            break;
          case WLR_MODIFIER_LOGO:
            candidates = {KEY_RIGHTMETA, KEY_LEFTMETA};
            break;
          default:
            return 0;
        }

        // One already held for another key does for this one too
        for (uint32_t code : candidates)
        {
            if (kb.added.count(code) && (modifier_of(kb.kbd, code) == mod))
            {
                kb.added[code]++;
                return code;
            }
        }

        for (uint32_t code : candidates)
        {
            if (!in_set(kb.kbd, code) && !kb.mods.count(code) && !kb.command.count(code) &&
                (modifier_of(kb.kbd, code) == mod))
            {
                kb.added[code] = 1;
                send(kb, code, true);
                return code;
            }
        }

        return 0;
    }

    void unhold(keyboard_t& kb, uint32_t code)
    {
        auto it = kb.added.find(code);
        if ((it == kb.added.end()) || (--it->second > 0))
        {
            return;
        }

        kb.added.erase(it);
        send(kb, code, false);
    }

    // A key with no meaning (KEY_UNKNOWN: no symbol in any layout) pressed and
    // let go: an Alt pressed and let go with no key between opens the menu
    // bar in Firefox and others, which an Alt let go for a moment isn't
    void spacer(keyboard_t& kb)
    {
        send(kb, KEY_UNKNOWN, true);
        send(kb, KEY_UNKNOWN, false);
    }

    // A modifier key held but let go for xkb while a key needs that
    void hide(keyboard_t& kb, uint32_t code)
    {
        if (kb.hidden[code]++ > 0)
        {
            return;
        }

        if (modifier_of(kb.kbd, code) == WLR_MODIFIER_ALT)
        {
            spacer(kb);
        }

        kb.repressed.erase(code);
        send(kb, code, false);
        // Still down: its own release must still come to us
        add_keycode(kb.kbd, code);
    }

    void unhide(keyboard_t& kb, uint32_t code)
    {
        auto it = kb.hidden.find(code);
        if ((it == kb.hidden.end()) || (--it->second > 0))
        {
            return;
        }

        kb.hidden.erase(it);
        if (kb.mods.count(code))
        {
            send(kb, code, true);
            if (modifier_of(kb.kbd, code) == WLR_MODIFIER_ALT)
            {
                kb.repressed.insert(code);
            }
        }
    }

    // What stands in for Command from now
    void set_persona(keyboard_t& kb, uint32_t mod)
    {
        if (kb.persona_mod == mod)
        {
            return;
        }

        if (kb.persona)
        {
            uint32_t old = kb.persona;
            kb.persona = 0;
            unhold(kb, old);
        }

        kb.persona_mod = mod;
        if (mod && !holds(kb, mod))
        {
            kb.persona = hold(kb, mod);
        }
    }

    // Everything let go (Mac keys turned off, the plugin unloaded)
    void reset(keyboard_t& kb)
    {
        set_persona(kb, 0);
        kb.switching = false;
        for (auto [code, n] : std::map<uint32_t, int>(kb.added))
        {
            kb.added.erase(code);
            send(kb, code, false);
        }

        for (auto [code, n] : std::map<uint32_t, int>(kb.hidden))
        {
            kb.hidden.erase(code);
            if (kb.mods.count(code))
            {
                send(kb, code, true);
            }
        }

        kb.held.clear();
        kb.command.clear();
    }

    // ---- what a key does on a Mac keyboard -------------------------------------

    bool terminal_in_front() const
    {
        auto view = wf::get_core().seat->get_active_view();
        if (!view)
        {
            return false;
        }

        const std::string id = lower(view->get_app_id());
        for (const auto& w : split(terminals, " ,"))
        {
            if (id.find(lower(w)) != std::string::npos)
            {
                return true;
            }
        }

        return false;
    }

    plan_t plan_for(keyboard_t& kb, uint32_t key) const
    {
        const bool M = !kb.command.empty();
        const bool C = holds(kb, WLR_MODIFIER_CTRL);
        const bool O = holds(kb, WLR_MODIFIER_ALT);
        const bool S = holds(kb, WLR_MODIFIER_SHIFT);
        const bool F = kb.fn;
        const auto ctrl_keys = held_keys(kb, WLR_MODIFIER_CTRL);
        const auto alt_keys  = held_keys(kb, WLR_MODIFIER_ALT);
        plan_t p;

        // fn+⌃ with the arrows (Home, End, PgUp, PgDn from hid-apple), F and R: the window's tiles
        if (F && C && !M && !O)
        {
            uint32_t to = 0;
            switch (key)
            {
              case KEY_HOME:
                to = KEY_LEFT;
                break;
              case KEY_END:
                to = KEY_RIGHT;
                break;
              case KEY_PAGEUP:
              case KEY_F:
                to = KEY_UP;
                break;
              case KEY_PAGEDOWN:
              case KEY_R:
                to = KEY_DOWN;
                break;
              default:
                break;
            }

            if (to)
            {
                p.key  = to;
                p.hide = ctrl_keys;
                p.add  = {WLR_MODIFIER_LOGO};
                return p;
            }
        }

        if (!M)
        {
            if (F && !C && !O && (key == KEY_E))
            {
                p.action = "emoji";
            } else if (C && !O && !S && !F)
            {
                switch (key)
                {
                  case KEY_UP:
                    p.action = "desktops";
                    break;
                  case KEY_DOWN:
                    p.action = "windows";
                    break;
                  case KEY_LEFT:
                    p.window = DESKTOP_LEFT;
                    break;
                  case KEY_RIGHT:
                    p.window = DESKTOP_RIGHT;
                    break;
                  default:
                    break;
                }
            } else if (O && !C)
            {
                switch (key)
                {
                  case KEY_LEFT:
                  case KEY_RIGHT:
                  case KEY_UP:
                  case KEY_DOWN:
                  case KEY_BACKSPACE:
                  case KEY_DELETE:
                    p.hide = alt_keys;
                    p.add  = {WLR_MODIFIER_CTRL};
                    break;
                  default:
                    break;
                }
            }

            return p;
        }

        // Command is down. While a window switcher runs, everything is Alt+key.
        if (kb.switching)
        {
            p.persona = WLR_MODIFIER_ALT;
            return p;
        }

        if (C && !O)
        {
            if (!S && (key == KEY_Q))
            {
                p.action = "lock";
            } else if (!S && (key == KEY_F))
            {
                p.window = WIN_FULLSCREEN;
            } else if (!S && (key == KEY_SPACE))
            {
                p.action = "emoji";
            } else if (S && (key == KEY_3))
            {
                p.action = "screenshot-screen-copy";
            } else if (S && (key == KEY_4))
            {
                p.action = "screenshot-area-copy";
            } else
            {
                // Zirah's Super shortcut for the key
                p.persona = WLR_MODIFIER_LOGO;
                p.hide    = ctrl_keys;
            }

            return p;
        }

        if (O && !C)
        {
            p.persona = WLR_MODIFIER_CTRL;
            if (key == KEY_ESC)
            {
                p = plan_t{};
                p.action = "taskmanager";
            } else if (!S && ((key == KEY_I) || (key == KEY_J) || (key == KEY_C) || (key == KEY_K)))
            {
                p.hide = alt_keys;
                p.add  = {WLR_MODIFIER_SHIFT};
            } else if ((key == KEY_LEFT) || (key == KEY_RIGHT))
            {
                p.hide = alt_keys;
                p.key  = key == KEY_LEFT ? KEY_PAGEUP : KEY_PAGEDOWN;
            }

            return p;
        }

        if (C && O)
        {
            // Super+Alt and the key
            p.persona = WLR_MODIFIER_LOGO;
            p.hide    = ctrl_keys;
            return p;
        }

        // ⌘ on its own (or with Shift)
        switch (key)
        {
          case KEY_SPACE:
            if (!S)
            {
                p.action = "search";
                return p;
            }

            break;
          case KEY_TAB:
          case KEY_GRAVE:
            p.persona   = WLR_MODIFIER_ALT;
            p.switching = true;
            return p;
          case KEY_3:
          case KEY_4:
          case KEY_5:
            if (S)
            {
                p.action = key == KEY_3 ? "screenshot-screen" : key == KEY_4 ? "screenshot-area" : "screenshot-bar";
                return p;
            }

            break;
          case KEY_Q:
            if (!S)
            {
                p.window = WIN_CLOSE;
                return p;
            }

            break;
          case KEY_H:
          case KEY_M:
            if (!S)
            {
                p.window = WIN_MINIMIZE;
                return p;
            }

            break;
          case KEY_LEFT:
          case KEY_RIGHT:
            p.persona = 0;
            p.key     = key == KEY_LEFT ? KEY_HOME : KEY_END;
            return p;
          case KEY_UP:
          case KEY_DOWN:
            p.persona = WLR_MODIFIER_CTRL;
            p.key     = key == KEY_UP ? KEY_HOME : KEY_END;
            return p;
          case KEY_LEFTBRACE:
          case KEY_RIGHTBRACE:
            if (!S)
            {
                p.persona = 0;
                p.add     = {WLR_MODIFIER_ALT};
                p.key     = key == KEY_LEFTBRACE ? KEY_LEFT : KEY_RIGHT;
                return p;
            }

            break;
          default:
            break;
        }

        p.persona = WLR_MODIFIER_CTRL;
        if (!S && is_letter(key) && terminal_in_front())
        {
            p.add = {WLR_MODIFIER_SHIFT};
        }

        return p;
    }

    // The top row's key as the person wants it (Apple keyboards)
    uint32_t top_row(const keyboard_t& kb, uint32_t code) const
    {
        if (!kb.apple)
        {
            return code;
        }

        const bool want_special = !fkeys_first;
        if (!kb.fn_key)
        {
            // The driver doesn't know this keyboard: F1–F12 always, fn unseen
            const uint32_t s = special_of(FAMILY_2021, code);
            return (want_special && s) ? s : code;
        }

        if (want_special == driver_special_first())
        {
            return code;
        }

        const uint32_t f = fkey_of(kb.family, code);
        if (f)
        {
            return f;
        }

        const uint32_t s = special_of(kb.family, code);
        return s ? s : code;
    }

    // ---- actions ---------------------------------------------------------------

    void action(const std::string& what)
    {
        if (watchers.empty())
        {
            wf::get_core().run("zirah-shell --input-action " + what);
            return;
        }

        tell({{"kind", "action"}, {"what", what}});
    }

    void window_op(window_op_t what)
    {
        if ((what == DESKTOP_LEFT) || (what == DESKTOP_RIGHT))
        {
            auto *output = wf::get_core().seat->get_active_output();
            if (!output)
            {
                return;
            }

            auto ws   = output->wset()->get_current_workspace();
            auto grid = output->wset()->get_workspace_grid_size();
            ws.x += what == DESKTOP_LEFT ? -1 : 1;
            if ((ws.x >= 0) && (ws.x < grid.width))
            {
                output->wset()->request_workspace(ws);
            }

            return;
        }

        auto view = wf::toplevel_cast(wf::get_core().seat->get_active_view());
        if (!view || !view->is_mapped())
        {
            return;
        }

        switch (what)
        {
          case WIN_CLOSE:
            view->close();
            break;
          case WIN_MINIMIZE:
            wf::get_core().default_wm->minimize_request(view, true);
            break;
          case WIN_FULLSCREEN:
            wf::get_core().default_wm->fullscreen_request(view, view->get_output(), !view->pending_fullscreen());
            break;
          default:
            break;
        }
    }

    // ---- Super held down -----------------------------------------------------------

    // Wayfire's bindings are on (not switched off by the window in front)
    bool shortcuts_on()
    {
        probed = false;
        wf::get_core().bindings->handle_key(wf::keybinding_t{0, KEY_NOBODY}, 0);
        return probed;
    }

    static bool screen_locked()
    {
        auto lock = wf::get_core().scene()->layers[(size_t)wf::scene::layer::LOCK];
        for (auto& child : lock->get_children())
        {
            // Each screen's own node in the layer is always there, and empty
            if (child->is_enabled() && (!child->get_children().empty() ||
                !std::dynamic_pointer_cast<wf::scene::floating_inner_node_t>(child)))
            {
                return true;
            }
        }

        return false;
    }

    // Something else has the keyboard or the mouse just now
    static bool desktop_busy()
    {
        for (auto& output : wf::get_core().output_layout->get_outputs())
        {
            for (const char *name : {"expo", "scale", "switcher", "fast-switcher", "move", "resize", "vswipe"})
            {
                if (output->is_plugin_active(name))
                {
                    return true;
                }
            }
        }

        return false;
    }

    // ⌘ on this keyboard is a Mac's, not Super
    bool mac_command(wlr_keyboard *kbd)
    {
        auto it = kbd ? keyboards.find(&kbd->base) : keyboards.end();
        return mac_keys && (it != keyboards.end()) && it->second.mac;
    }

    nlohmann::json mods_json()
    {
        bool c = false, a = false, s = false;
        for (uint32_t code : mods_down[hold_state.kbd])
        {
            switch (modifier_of(hold_state.kbd, code))
            {
              case WLR_MODIFIER_CTRL:
                c = true;
                break;
              case WLR_MODIFIER_ALT:
                a = true;
                break;
              case WLR_MODIFIER_SHIFT:
                s = true;
                break;
              default:
                break;
            }
        }

        auto out = nlohmann::json::array();
        if (c)
        {
            out.push_back("ctrl");
        }

        if (a)
        {
            out.push_back("alt");
        }

        if (s)
        {
            out.push_back("shift");
        }

        return out;
    }

    nlohmann::json keyboard_json(wlr_keyboard *kbd)
    {
        auto letters = nlohmann::json::object();
        bool iso = false;
        if (kbd && kbd->keymap)
        {
            for (uint32_t code : typing_keys())
            {
                const std::string l = letter_of(kbd, code);
                if (!l.empty())
                {
                    letters[std::to_string(code)] = l;
                }
            }

            // Keyboards made for US layouts have a long left Shift; the rest
            // have one more key beside it
            const char *name = xkb_keymap_layout_get_name(kbd->keymap, kbd->modifiers.group);
            iso = name && (std::string(name).find("(US") == std::string::npos);
        }

        return {{"mac", mac_command(kbd)}, {"iso", iso}, {"letters", letters}};
    }

    // Super was let go, or something else happened meanwhile
    void hold_end()
    {
        hold_state.timer.disconnect();
        hold_state.keys.clear();
        hold_state.kbd = nullptr;
        if (hold_state.up)
        {
            hold_state.up = false;
            tell({{"kind", "hold"}, {"what", "off"}});
        }
    }

    void hold_shown()
    {
        if (!hold_state.kbd || hold_state.keys.empty() || watchers.empty() || screen_locked() || desktop_busy() ||
            !shortcuts_on())
        {
            return;
        }

        hold_state.up = true;
        auto ev = keyboard_json(hold_state.kbd);
        ev["kind"] = "hold";
        ev["what"] = "on";
        ev["mods"] = mods_json();
        tell(ev);
    }

    // Every press and release as the keyboard sent it, before anything changes
    void watch_hold(wlr_keyboard *kbd, uint32_t code, bool press)
    {
        last_kbd = kbd;
        const uint32_t mod = is_command(code) && mac_command(kbd) ? (uint32_t)WLR_MODIFIER_LOGO : modifier_of(kbd, code);
        if (mod == WLR_MODIFIER_LOGO)
        {
            if (!press)
            {
                if (hold_state.kbd == kbd)
                {
                    hold_state.keys.erase(code);
                    if (hold_state.keys.empty())
                    {
                        hold_end();
                    }
                }

                return;
            }

            // (another key is down already: a chord, not a question)
            const bool others = std::any_of(kbd->keycodes, kbd->keycodes + kbd->num_keycodes,
                [&] (uint32_t k) { return (k != code) && !is_modifier_key(k); });
            if (hold_state.kbd || others || ((int)hold_delay <= 0))
            {
                if (hold_state.kbd == kbd)
                {
                    hold_state.keys.insert(code);
                }

                return;
            }

            hold_state.kbd  = kbd;
            hold_state.keys = {code};
            hold_state.timer.set_timeout(std::max(400, (int)hold_delay), [this] { hold_shown(); });
            return;
        }

        if ((mod == WLR_MODIFIER_SHIFT) || (mod == WLR_MODIFIER_CTRL) || (mod == WLR_MODIFIER_ALT))
        {
            if (press)
            {
                mods_down[kbd].insert(code);
            } else
            {
                mods_down[kbd].erase(code);
            }

            if (hold_state.up && (hold_state.kbd == kbd))
            {
                tell({{"kind", "hold"}, {"what", "mods"}, {"mods", mods_json()}});
            }

            return;
        }

        if (press && !mod && (code != KEY_FN))
        {
            hold_state.timer.disconnect();
            if (hold_state.up)
            {
                tell({{"kind", "hold"}, {"what", "key"}, {"key", code}});
            }
        }
    }

    // A click or the wheel with Super is for moving, resizing and zooming
    void hold_mouse(bool click)
    {
        hold_state.timer.disconnect();
        if (click && hold_state.up && wf::toplevel_cast(wf::get_core().get_cursor_focus_view()))
        {
            tell({{"kind", "hold"}, {"what", "click"}});
        }
    }

    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_axis_event>> on_axis =
        [this] (wf::input_event_signal<wlr_pointer_axis_event> *sig)
    {
        if (keep_out(sig->device))
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            return;
        }

        touched();
        hold_mouse(false);
    };

    // ---- a key let go in the text box it opened ------------------------------------

    // Fcitx's own keyboard while it holds the keys, or null
    static wlr_keyboard *typing_keyboard()
    {
        auto manager = wf::get_core().protocols.input_method;
        if (!manager || wl_list_empty(&manager->input_methods))
        {
            return nullptr;
        }

        // Only Fcitx may be an input method (src/capture/gate.cpp), so there is one
        // (wlroots 0.18 keeps that list by the resources' links, not by the
        // structs' own "link" its header names)
        auto typing = static_cast<wlr_input_method_v2*>(
            wl_resource_get_user_data(wl_resource_from_link(manager->input_methods.next)));
        if (!typing || !typing->keyboard_grab)
        {
            return nullptr;
        }

        for (auto& dev : wf::get_core().get_input_devices())
        {
            auto handle = dev->get_wlr_handle();
            if (handle->type != WLR_INPUT_DEVICE_KEYBOARD)
            {
                continue;
            }

            auto board = wlr_input_device_get_virtual_keyboard(handle);
            if (board && board->resource &&
                (wl_resource_get_client(board->resource) == wl_resource_get_client(typing->resource)))
            {
                return &board->keyboard;
            }
        }

        return nullptr;
    }

    // An app is about to get this key
    wf::signal::connection_t<wf::pre_client_input_event_signal<wlr_keyboard_key_event>> on_app_key =
        [this] (wf::pre_client_input_event_signal<wlr_keyboard_key_event> *sig)
    {
        if (!sig->device)
        {
            return;
        }

        if (sig->event->state != WL_KEYBOARD_KEY_STATE_PRESSED)
        {
            with_app[sig->device].erase(sig->event->keycode);
        } else if (!sig->carried_out && sig->focus_node)
        {
            with_app[sig->device].insert(sig->event->keycode);
        }
    };

    // Wayfire is done with this key. One let go that is still in with_app
    // never reached the app that saw it go down
    wf::signal::connection_t<wf::post_input_event_signal<wlr_keyboard_key_event>> on_key_done =
        [this] (wf::post_input_event_signal<wlr_keyboard_key_event> *sig)
    {
        if (!sig->device || (sig->event->state != WL_KEYBOARD_KEY_STATE_RELEASED))
        {
            return;
        }

        const uint32_t code = sig->event->keycode;
        auto it = with_app.find(sig->device);
        if ((it == with_app.end()) || !it->second.erase(code))
        {
            return;
        }

        wlr_keyboard *kbd = typing_keyboard();
        if (!kbd || (&kbd->base == sig->device))
        {
            return;
        }

        // wlroots drops the release of a key that isn't down on that keyboard.
        // Its modifiers are Fcitx's to set
        add_keycode(kbd, code);
        wlr_keyboard_key_event ev{};
        ev.time_msec    = sig->event->time_msec;
        ev.keycode      = code;
        ev.update_state = false;
        ev.state = WL_KEYBOARD_KEY_STATE_RELEASED;
        wlr_keyboard_notify_key(kbd, &ev);
    };

    // ---- every key ---------------------------------------------------------------

    wf::signal::connection_t<wf::input_event_signal<wlr_keyboard_key_event>> on_key =
        [this] (wf::input_event_signal<wlr_keyboard_key_event> *sig)
    {
        if (!injecting && keep_out(sig->device))
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            sig->event->update_state = false;
            return;
        }

        if (!injecting)
        {
            touched();
        }

        if (injecting || !sig->device || (sig->mode == wf::input_event_processing_mode_t::IGNORE))
        {
            return;
        }

        if ((sig->device->type == WLR_INPUT_DEVICE_KEYBOARD) && !wlr_input_device_get_virtual_keyboard(sig->device))
        {
            watch_hold(wlr_keyboard_from_input_device(sig->device), sig->event->keycode,
                sig->event->state == WL_KEYBOARD_KEY_STATE_PRESSED);
        }

        auto it = keyboards.find(sig->device);
        if (it == keyboards.end())
        {
            return;
        }

        keyboard_t& kb = it->second;
        auto ev = sig->event;
        // (Zirah Remote's keyboard: its keys move xkb's state, as a real one's do)
        if (kb.remote)
        {
            ev->update_state = true;
        }

        const uint32_t code = ev->keycode;
        const bool press    = ev->state == WL_KEYBOARD_KEY_STATE_PRESSED;
        auto consume = [&] ()
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            ev->update_state = false;
        };

        // A key changed on its way down goes up the same way
        if (!press)
        {
            auto h = kb.held.find(code);
            if (h != kb.held.end())
            {
                held_t done = h->second;
                kb.held.erase(h);
                consume();
                if (!done.consumed)
                {
                    send(kb, done.out, false);
                }

                for (uint32_t c : done.added)
                {
                    unhold(kb, c);
                }

                for (uint32_t c : done.hidden)
                {
                    unhide(kb, c);
                }

                return;
            }
        }

        if (code == KEY_FN)
        {
            kb.fn = press;
            return;
        }

        const bool mac = mac_keys && kb.mac;
        if (mac && is_command(code))
        {
            consume();
            if (press)
            {
                kb.command.insert(code);
            } else
            {
                kb.command.erase(code);
                if (kb.command.empty())
                {
                    kb.switching = false;
                    set_persona(kb, 0);
                }
            }

            return;
        }

        if (is_modifier_key(code))
        {
            if (press)
            {
                kb.mods.insert(code);
                if (kb.hidden.count(code))
                {
                    // Pressed again while a key still needs it let go: it goes
                    // down for xkb when that key is let go (unhide)
                    consume();
                }
            } else
            {
                kb.mods.erase(code);
                if (kb.hidden.count(code))
                {
                    // Let go for xkb already
                    consume();
                } else if (kb.repressed.erase(code))
                {
                    // Pressed again for xkb after its key: not an Alt tapped on its own
                    spacer(kb);
                }
            }

            return;
        }

        if (!press)
        {
            return;
        }

        kb.repressed.clear();

        uint32_t key = top_row(kb, code);
        if (((key == KEY_SLEEP) || (key == KEY_POWER)) && kb.apple)
        {
            // The moon key: Do Not Disturb, never sleep. The lock key (Touch
            // ID's): lock the screen. (Zirah's 70-power-switch.rules keeps
            // logind from acting on them.)
            consume();
            kb.held[code] = consumed_key();
            action(key == KEY_SLEEP ? "dnd" : "lock");
            return;
        }

        plan_t p;
        if (mac)
        {
            p = plan_for(kb, key);
        }

        if (!p.action.empty() || (p.window != WIN_NONE))
        {
            consume();
            kb.held[code] = consumed_key();
            if (!p.action.empty())
            {
                action(p.action);
            } else
            {
                window_op(p.window);
            }

            return;
        }

        if (!kb.command.empty() && mac)
        {
            const uint32_t keep = kb.persona_mod ? kb.persona_mod : (uint32_t)WLR_MODIFIER_CTRL;
            set_persona(kb, p.persona >= 0 ? (uint32_t)p.persona : keep);
            kb.switching |= p.switching;
        }

        held_t h;
        h.out = p.key ? p.key : key;
        for (uint32_t c : p.hide)
        {
            hide(kb, c);
            h.hidden.push_back(c);
        }

        for (uint32_t mod : p.add)
        {
            if (holds(kb, mod))
            {
                continue;
            }

            if (uint32_t c = hold(kb, mod))
            {
                h.added.push_back(c);
            }
        }

        if (h.out != code)
        {
            ev->keycode = h.out;
        }

        if ((h.out != code) || !h.hidden.empty() || !h.added.empty())
        {
            kb.held[code] = h;
        }
    };

    // ⌘-click is Ctrl+click (Command's stand-in goes down first); Control+click
    // is a right click
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_button_event>> on_button =
        [this] (wf::input_event_signal<wlr_pointer_button_event> *sig)
    {
        if (keep_out(sig->device))
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            return;
        }

        touched();
        if (sig->event->state == WL_POINTER_BUTTON_STATE_PRESSED)
        {
            hold_mouse(true);
        }

        if (!mac_keys)
        {
            return;
        }

        auto ev = sig->event;
        for (auto& [dev, kb] : keyboards)
        {
            if (!kb.mac)
            {
                continue;
            }

            if (ev->state == WL_POINTER_BUTTON_STATE_RELEASED)
            {
                auto click = kb.clicks.find(ev->button);
                if (click != kb.clicks.end())
                {
                    const auto hidden = click->second;
                    kb.clicks.erase(click);
                    ev->button = BTN_RIGHT;
                    for (uint32_t c : hidden)
                    {
                        unhide(kb, c);
                    }
                }

                continue;
            }

            if (!kb.command.empty() && !kb.persona_mod)
            {
                set_persona(kb, WLR_MODIFIER_CTRL);
            } else if (kb.command.empty() && (ev->button == BTN_LEFT) && holds(kb, WLR_MODIFIER_CTRL) &&
                       !holds(kb, WLR_MODIFIER_ALT) && !holds(kb, WLR_MODIFIER_SHIFT))
            {
                const auto ctrl = held_keys(kb, WLR_MODIFIER_CTRL);
                for (uint32_t c : ctrl)
                {
                    hide(kb, c);
                }

                kb.clicks[ev->button] = ctrl;
                ev->button = BTN_RIGHT;
            }
        }
    };

    // ---- gestures ----------------------------------------------------------------

    uint32_t swipe_fingers() const
    {
        return three_finger_drag ? 4 : 3;
    }

    static bool desktop_swipe_running()
    {
        for (auto *output : wf::get_core().output_layout->get_outputs())
        {
            if (output->is_plugin_active("vswipe"))
            {
                return true;
            }
        }

        return false;
    }

    // The overview open now, if any: "expo" (all desktops) or "scale" (all windows)
    static std::string open_overview()
    {
        for (auto *output : wf::get_core().output_layout->get_outputs())
        {
            for (const char *name : {"expo", "scale"})
            {
                if (output->is_plugin_active(name))
                {
                    return name;
                }
            }
        }

        return "";
    }

    void gesture(const std::string& what)
    {
        const std::string open = open_overview();
        if (watchers.empty())
        {
            wf::get_core().run("zirah-shell --input-action gesture-" + what + (open.empty() ? "" : "-" + open));
            return;
        }

        tell({{"kind", "gesture"}, {"what", what}, {"open", open}});
    }

    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_swipe_begin_event>> on_swipe_begin =
        [this] (wf::input_event_signal<wlr_pointer_swipe_begin_event> *sig)
    {
        swipe.on = gestures && (sig->event->fingers == swipe_fingers());
        swipe.dx = swipe.dy = 0;
        if (swipe.on)
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
        }
    };

    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_swipe_update_event>> on_swipe_update =
        [this] (wf::input_event_signal<wlr_pointer_swipe_update_event> *sig)
    {
        if (!swipe.on)
        {
            return;
        }

        swipe.dx += sig->event->dx;
        swipe.dy += sig->event->dy;
        sig->mode = wf::input_event_processing_mode_t::IGNORE;
    };

    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_swipe_end_event>> on_swipe_end =
        [this] (wf::input_event_signal<wlr_pointer_swipe_end_event> *sig)
    {
        if (!swipe.on)
        {
            return;
        }

        swipe.on  = false;
        sig->mode = wf::input_event_processing_mode_t::IGNORE;
        if (sig->event->cancelled || desktop_swipe_running())
        {
            return;
        }

        const double ax = std::abs(swipe.dx), ay = std::abs(swipe.dy);
        if ((ay >= (double)swipe_threshold) && (ay > 1.3 * ax))
        {
            gesture(swipe.dy < 0 ? "up" : "down");
        }
    };

    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_pinch_begin_event>> on_pinch_begin =
        [this] (wf::input_event_signal<wlr_pointer_pinch_begin_event> *sig)
    {
        pinch.on    = gestures && (sig->event->fingers >= 3);
        pinch.scale = 1;
        if (pinch.on)
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
        }
    };

    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_pinch_update_event>> on_pinch_update =
        [this] (wf::input_event_signal<wlr_pointer_pinch_update_event> *sig)
    {
        if (!pinch.on)
        {
            return;
        }

        pinch.scale = sig->event->scale;
        sig->mode   = wf::input_event_processing_mode_t::IGNORE;
    };

    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_pinch_end_event>> on_pinch_end =
        [this] (wf::input_event_signal<wlr_pointer_pinch_end_event> *sig)
    {
        if (!pinch.on)
        {
            return;
        }

        pinch.on  = false;
        sig->mode = wf::input_event_processing_mode_t::IGNORE;
        if (sig->event->cancelled)
        {
            return;
        }

        if (pinch.scale < 0.7)
        {
            gesture("pinch");
        } else if (pinch.scale > 1.4)
        {
            gesture("spread");
        }
    };

    // ---- IPC ---------------------------------------------------------------------

    void tell(nlohmann::json ev)
    {
        ev["event"] = "zirah-input";
        for (auto client : watchers)
        {
            client->send_json(ev);
        }
    }

    nlohmann::json devices_json() const
    {
        return {{"result", "ok"}, {"keyboards", keyboards_json()}, {"touchpads", touchpads_json()}};
    }

    wf::ipc::method_callback_full ipc_watch =
        [this] (nlohmann::json, wf::ipc::client_interface_t *client) -> nlohmann::json
    {
        if (client)
        {
            watchers.insert(client);
        }

        return devices_json();
    };

    wf::ipc::method_callback ipc_devices = [this] (nlohmann::json) -> nlohmann::json
    {
        return devices_json();
    };

    wf::ipc::method_callback ipc_keyboard = [this] (nlohmann::json) -> nlohmann::json
    {
        wlr_keyboard *kbd = last_kbd ? last_kbd : wlr_seat_get_keyboard(wf::get_core().get_current_seat());
        auto out = keyboard_json(kbd);
        out["result"] = "ok";
        return out;
    };

    wf::ipc::method_callback ipc_press = [] (nlohmann::json data) -> nlohmann::json
    {
        auto binding = data.contains("binding") && data["binding"].is_string() ?
            wf::option_type::from_string<wf::keybinding_t>(data["binding"].get<std::string>()) : std::nullopt;
        if (!binding || !binding->get_key())
        {
            return wf::ipc::json_error("not keys");
        }

        return {{"result", "ok"}, {"done", wf::get_core().bindings->handle_key(*binding, 0)}};
    };

    wf::ipc::method_callback ipc_remote = [this] (nlohmann::json data) -> nlohmann::json
    {
        if (!data.contains("pid") || !data["pid"].is_number_integer() || (data["pid"].get<int64_t>() <= 1) ||
            !data.contains("mac") || !data["mac"].is_boolean())
        {
            return wf::ipc::json_error("pid and mac");
        }

        // Only the keyboards that program has now, kept no longer than they
        // are (a keyboard that goes is forgotten, as any other): nothing is
        // kept for a program to come
        const pid_t pid = pid_t(data["pid"].get<int64_t>());
        const bool mac  = data["mac"].get<bool>();
        int found = 0;
        for (auto& dev : wf::get_core().get_input_devices())
        {
            auto h = dev->get_wlr_handle();
            if (!h || (h->type != WLR_INPUT_DEVICE_KEYBOARD) || !wlr_input_device_get_virtual_keyboard(h) ||
                (client_pid(h) != pid))
            {
                continue;
            }

            auto it = keyboards.find(h);
            if (mac && (it == keyboards.end()))
            {
                keyboard_t kb;
                kb.kbd    = wlr_keyboard_from_input_device(h);
                kb.name   = "Zirah Remote";
                kb.mac    = true;
                kb.remote = true;
                keyboards[h] = std::move(kb);
                LOGI("zirah-input: Zirah Remote's keyboard (program ", pid, ") is a Mac's");
            } else if (!mac && (it != keyboards.end()) && it->second.remote)
            {
                reset(it->second);
                keyboards.erase(it);
            }

            found += (keyboards.count(h) && keyboards[h].remote) ? 1 : 0;
        }

        return {{"result", "ok"}, {"found", found}};
    };

    wf::signal::connection_t<wf::ipc::client_disconnected_signal> on_client_disconnected =
        [this] (wf::ipc::client_disconnected_signal *ev)
    {
        watchers.erase(ev->client);
    };
};
}

DECLARE_WAYFIRE_PLUGIN(zirah_input::plugin_t);
