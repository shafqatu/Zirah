// SPDX-License-Identifier: GPL-3.0-or-later
// KeyboardEvent.code → the key's number on the Zirah side (evdev, linux/input-event-codes.h).
// A code names a place on the keyboard, whatever is printed there; what it types goes
// with it as "s", so that two different layouts still give the letter that was meant.

const inRow = (first, codes) => codes.map((c, i) => [c, first + i]);

export const KEYS = Object.freeze(Object.fromEntries([
  ...inRow(1, ["Escape", "Digit1", "Digit2", "Digit3", "Digit4", "Digit5", "Digit6", "Digit7", "Digit8", "Digit9", "Digit0", "Minus", "Equal", "Backspace",
    "Tab", "KeyQ", "KeyW", "KeyE", "KeyR", "KeyT", "KeyY", "KeyU", "KeyI", "KeyO", "KeyP", "BracketLeft", "BracketRight", "Enter",
    "ControlLeft", "KeyA", "KeyS", "KeyD", "KeyF", "KeyG", "KeyH", "KeyJ", "KeyK", "KeyL", "Semicolon", "Quote", "Backquote",
    "ShiftLeft", "Backslash", "KeyZ", "KeyX", "KeyC", "KeyV", "KeyB", "KeyN", "KeyM", "Comma", "Period", "Slash", "ShiftRight",
    "NumpadMultiply", "AltLeft", "Space", "CapsLock", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "NumLock", "ScrollLock",
    "Numpad7", "Numpad8", "Numpad9", "NumpadSubtract", "Numpad4", "Numpad5", "Numpad6", "NumpadAdd", "Numpad1", "Numpad2", "Numpad3", "Numpad0", "NumpadDecimal"]),
  ...inRow(86, ["IntlBackslash", "F11", "F12", "IntlRo"]),
  ["Convert", 92], ["KanaMode", 93], ["NonConvert", 94],
  ...inRow(96, ["NumpadEnter", "ControlRight", "NumpadDivide", "PrintScreen", "AltRight"]),
  ...inRow(102, ["Home", "ArrowUp", "PageUp", "ArrowLeft", "ArrowRight", "End", "ArrowDown", "PageDown", "Insert", "Delete"]),
  ["NumpadEqual", 117], ["Pause", 119], ["NumpadComma", 121], ["Lang1", 122], ["Lang2", 123], ["IntlYen", 124],
  ["MetaLeft", 125], ["MetaRight", 126], ["OSLeft", 125], ["OSRight", 126], ["ContextMenu", 127],
]));

const HOLD = /^(Control|Shift|Alt|Meta|OS)(Left|Right)$/;

/**
 * The keys that are down on the other computer because of this one.
 * send({t: "key", …}) gets what there is to say; mac: this is a Mac.
 */
export class Keyboard {
  constructor(send, mac = false) {
    this.send = send;
    this.mac = mac;
    this.held = new Map();   // code → number
    this.lent = new Set();   // held only for the key that came with them (#agree)
  }
  // Ctrl, Shift, Alt and the logo key as the browser says they are: one that was down before
  // the picture got the keys was never heard of, so it goes down for this one key only; and one
  // let go elsewhere isn't down any more
  #agree(e, altGr) {
    for (const [flag, ...codes] of [["ctrlKey", "ControlLeft", "ControlRight"], ["shiftKey", "ShiftLeft", "ShiftRight"], ["altKey", "AltLeft", "AltRight"], ["metaKey", "MetaLeft", "MetaRight", "OSLeft", "OSRight"]]) {
      if (codes.includes(e.code) || typeof e[flag] !== "boolean" || (altGr && (flag === "ctrlKey" || flag === "altKey"))) continue;
      const down = codes.some((c) => this.held.has(c));
      if (e[flag] && !down && e.type === "keydown" && !HOLD.test(e.code)) {
        this.held.set(codes[0], KEYS[codes[0]]);
        this.lent.add(codes[0]);
        this.#say(KEYS[codes[0]], true);
      } else if (!e[flag] && down) this.letGo((c) => codes.includes(c));
    }
  }
  #say(n, on, s) { this.send(s === undefined ? { t: "key", n, on } : { t: "key", n, on, s }); }

  /** A keydown or keyup of the browser's. True: it was for the other computer. */
  event(e) {
    const n = Object.hasOwn(KEYS, e.code) ? KEYS[e.code] : 0;
    if (!n) return false;
    const on = e.type === "keydown", altGr = typeof e.getModifierState === "function" && e.getModifierState("AltGraph");
    this.#agree(e, altGr);
    if (e.code === "CapsLock" && this.mac) {   // a Mac says down when it goes on, up when it goes off
      this.#say(n, true);
      this.#say(n, false);
      return true;
    }
    if (!on) {
      if (this.held.delete(e.code)) this.#say(n, false);
      if (!HOLD.test(e.code)) this.letGo((code) => this.lent.has(code));
      // A Mac doesn't say that a key came up while ⌘ was down
      if (this.mac && /^(Meta|OS)/.test(e.code)) this.letGo((code) => !HOLD.test(code));
      return true;
    }
    if (e.repeat || this.held.has(e.code)) return true;   // (the other computer repeats it itself)
    // Windows makes AltGr of Ctrl and Alt: the Ctrl isn't meant
    if (e.code === "AltRight" && e.key === "AltGraph") this.letGo((code) => code === "ControlLeft");
    let s;
    if (Array.from(e.key || "").length === 1 && ((!e.ctrlKey && !e.metaKey) || altGr)) s = e.key;
    if (s !== undefined && s !== " " && /[\p{C}\p{Z}\ufffd]/u.test(s)) s = undefined;
    this.#say(n, true, s);
    if (this.mac && e.metaKey && !HOLD.test(e.code)) {
      this.#say(n, false);
      this.letGo((code) => this.lent.has(code));
    } else this.held.set(e.code, n);
    return true;
  }

  /** Nothing stays down (those the test picks; all without one). */
  letGo(which = () => true) {
    for (const [code, n] of [...this.held]) {
      if (!which(code)) continue;
      this.held.delete(code);
      this.lent.delete(code);
      this.#say(n, false);
    }
  }
  /** They were let go there already. */
  forget() { this.held.clear(); this.lent.clear(); }
}
