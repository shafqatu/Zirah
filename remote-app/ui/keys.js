// Keys as the Zirah takes them: the place a key has on the keyboard
// (KeyboardEvent.code, the same on every layout) as Linux's own key code
// (linux/input-event-codes.h). The Zirah's own keyboard layout then makes the
// letter, so "KeyQ" is Q on a QWERTY Zirah and A on an AZERTY one.
'use strict';
const ZirahKeys = (function () {
  const T = {
    Escape: 1,
    Digit1: 2, Digit2: 3, Digit3: 4, Digit4: 5, Digit5: 6, Digit6: 7, Digit7: 8, Digit8: 9, Digit9: 10, Digit0: 11,
    Minus: 12, Equal: 13, Backspace: 14, Tab: 15,
    KeyQ: 16, KeyW: 17, KeyE: 18, KeyR: 19, KeyT: 20, KeyY: 21, KeyU: 22, KeyI: 23, KeyO: 24, KeyP: 25,
    BracketLeft: 26, BracketRight: 27, Enter: 28, ControlLeft: 29,
    KeyA: 30, KeyS: 31, KeyD: 32, KeyF: 33, KeyG: 34, KeyH: 35, KeyJ: 36, KeyK: 37, KeyL: 38,
    Semicolon: 39, Quote: 40, Backquote: 41, ShiftLeft: 42, Backslash: 43,
    KeyZ: 44, KeyX: 45, KeyC: 46, KeyV: 47, KeyB: 48, KeyN: 49, KeyM: 50,
    Comma: 51, Period: 52, Slash: 53, ShiftRight: 54, NumpadMultiply: 55, AltLeft: 56, Space: 57, CapsLock: 58,
    F1: 59, F2: 60, F3: 61, F4: 62, F5: 63, F6: 64, F7: 65, F8: 66, F9: 67, F10: 68,
    NumLock: 69, ScrollLock: 70,
    Numpad7: 71, Numpad8: 72, Numpad9: 73, NumpadSubtract: 74, Numpad4: 75, Numpad5: 76, Numpad6: 77, NumpadAdd: 78,
    Numpad1: 79, Numpad2: 80, Numpad3: 81, Numpad0: 82, NumpadDecimal: 83,
    Lang5: 85, IntlBackslash: 86, F11: 87, F12: 88, IntlRo: 89, Lang3: 90, Lang4: 91, Convert: 92, KanaMode: 93, NonConvert: 94,
    NumpadEnter: 96, ControlRight: 97, NumpadDivide: 98, PrintScreen: 99, AltRight: 100,
    Home: 102, ArrowUp: 103, PageUp: 104, ArrowLeft: 105, ArrowRight: 106, End: 107, ArrowDown: 108, PageDown: 109,
    Insert: 110, Delete: 111,
    AudioVolumeMute: 113, VolumeMute: 113, AudioVolumeDown: 114, VolumeDown: 114, AudioVolumeUp: 115, VolumeUp: 115,
    Power: 116, NumpadEqual: 117, Pause: 119, NumpadComma: 121, Lang1: 122, Lang2: 123, IntlYen: 124,
    MetaLeft: 125, OSLeft: 125, MetaRight: 126, OSRight: 126, ContextMenu: 127,
    BrowserStop: 128, Again: 129, Props: 130, Undo: 131, Select: 132, Copy: 133, Open: 134, Paste: 135, Find: 136, Cut: 137, Help: 138,
    LaunchApp2: 140, Sleep: 142, WakeUp: 143, LaunchMail: 155, BrowserFavorites: 156, LaunchApp1: 157,
    BrowserBack: 158, BrowserForward: 159, Eject: 161, MediaTrackNext: 163, MediaPlayPause: 164, MediaTrackPrevious: 165, MediaStop: 166,
    BrowserHome: 172, BrowserRefresh: 173, NumpadParenLeft: 179, NumpadParenRight: 180,
    F13: 183, F14: 184, F15: 185, F16: 186, F17: 187, F18: 188, F19: 189, F20: 190, F21: 191, F22: 192, F23: 193, F24: 194,
    BrowserSearch: 217, MediaSelect: 226
  };
  // Keys that are held while others are pressed (never sent down and up at once)
  const MODIFIERS = new Set(['ShiftLeft', 'ShiftRight', 'ControlLeft', 'ControlRight', 'AltLeft', 'AltRight', 'MetaLeft', 'MetaRight', 'OSLeft', 'OSRight']);
  // Each modifier as a key event says it, and its keys (the first is the one pressed for it)
  const SIDES = [['shiftKey', 'ShiftLeft', 'ShiftRight'], ['ctrlKey', 'ControlLeft', 'ControlRight'],
                 ['altKey', 'AltLeft', 'AltRight'], ['metaKey', 'MetaLeft', 'MetaRight', 'OSLeft', 'OSRight']];
  // Keys a program may mean by their name on another key's event
  const NAMED = { Enter: 28, Tab: 15, Backspace: 14, Escape: 1 };

  /**
   * What a key event stands for when its characters aren't what its key
   * types here. Programs that type for someone (text expanders, "auto-type",
   * accessibility and desktop-control tools) send each character on key code
   * 0, the A key, or (Windows' VK_PACKET) on no key at all. Returns { text }
   * (those characters), { key } (a key by its name, Enter or Tab, to tap), or
   * null: the key itself, as ever. typed: what each place types on this
   * computer's layout (the app's key_table: with nothing, Shift, Option,
   * Shift+Option, and for two places another four; null where it isn't
   * known, and then only a key with no place here is taken for its characters).
   */
  function stands(e, typed) {
    if (e.ctrlKey || e.metaKey || e.isComposing) return null;
    const k = e.key;
    if (typeof k !== 'string' || !k) return null;
    const mine = typed && typed[e.code];
    if ([...k].length === 1) {
      if (!T[e.code]) return { text: k };
      if (!mine) return null;
      // What this key types with the event's own Shift and Option (Caps Lock:
      // either case); a level the layout has nothing for: any of the key's
      const level = (e.shiftKey ? 1 : 0) + (e.altKey ? 2 : 0);
      const caps = typeof e.getModifierState === 'function' && e.getModifierState('CapsLock');
      const fits = (c) => typeof c === 'string' && c !== '' && (c === k || (caps && (c.toUpperCase() === k || c.toLowerCase() === k)));
      const here = [mine[level], mine[level + 4]].filter((c) => typeof c === 'string' && c !== '');
      if (here.length ? here.some(fits) : mine.some(fits)) return null;
      return { text: k };
    }
    if (NAMED[k] && mine) return { key: NAMED[k] };
    return null;
  }

  /**
   * The modifiers to press and let go so that the Zirah's are the ones the key
   * event itself says are down. A program may say Shift only in the event
   * (no Shift key of its own), and WebKit hands the page a modifier's own
   * down and up before key presses still waiting, so a fast Shift+= has its
   * Shift up first. isHeld(place): down at the Zirah now. AltGr (Windows,
   * Linux) says Ctrl and Alt its own way: those two are left as they are then.
   */
  function modsFor(e, isHeld) {
    const press = [], lift = [];
    const altGr = typeof e.getModifierState === 'function' && e.getModifierState('AltGraph');
    for (const [flag, ...places] of SIDES) {
      if (altGr && (flag === 'ctrlKey' || flag === 'altKey')) continue;
      const down = places.filter(isHeld);
      if (e[flag] && !down.length) press.push(places[0]);
      else if (!e[flag]) lift.push(...down);
    }
    return { press, lift };
  }

  return {
    TABLE: T,
    MODIFIERS,
    /** Linux's key code for a KeyboardEvent.code, or 0 for a key the Zirah has no code for */
    evdev: (code) => T[code] || 0,
    stands,
    modsFor
  };
})();
if (typeof module !== 'undefined') module.exports = ZirahKeys;
