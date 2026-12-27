// SPDX-License-Identifier: GPL-3.0-or-later
// The help page (website/help/) without a browser: node page.mjs
// Nothing here opens a connection: the meeting point and the direct line are stand-ins.
import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync, readdirSync, rmSync } from "node:fs";
import { createRequire } from "node:module";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { fileURLToPath } from "node:url";
import { digits, exactly, isCode, leading, matching, readPictures, spelled, wholeCode } from "../../../website/help/code.js";
import { FRIEND, HELPED, MAX_FILE, Meter, PIECE, fileName, goodFileName, goodName, read, readDetails, readVersion, right, version, withoutRelays, write } from "../../../website/help/rules.js";
import { KEYS, Keyboard } from "../../../website/help/keys.js";
import { Ahead, KNOCKS, MAX_TRIES, Mailbox, WAITS, knockWait } from "../../../website/help/mailbox.js";
import { FINDER, MEETING, reachable } from "../../../website/help/where.js";
import { LANGUAGES, TEXTS, learn, pick, say, spoken } from "../../../website/help/texts.js";

// (a script in a browser, a module of the old kind here)
globalThis.nacl = createRequire(import.meta.url)("../../../website/help/tweetnacl.js");
const { APP, prove, sha256 } = await import("../../../website/help/proof.js");
const { TIMES, Visit } = await import("../../../website/help/visit.js");

const site = fileURLToPath(new URL("../../../website/", import.meta.url));
const text = (f) => readFileSync(site + f, "utf8");
let count = 0, failed = 0;
async function test(name, f) {
  count++;
  try { await f(); console.log("ok   " + name); } catch (e) { failed++; console.log("FAIL " + name + "\n     " + (e.stack || e)); }
}

// Always the same "random" numbers
let seed = 7;
const rnd = (n) => { seed = (seed * 1103515245 + 12345) % 2147483648; return Math.floor(seed / 2147483648 * n); };

// ---- the code

const list = JSON.parse(text("help/pictures.json")), pictures = readPictures(list);

await test("256 pictures, each with its own id and name", () => {
  assert.equal(pictures.length, 256);
  assert.equal(new Set(pictures.map((p) => p.id)).size, 256);
  assert.equal(new Set(pictures.map((p) => p.key)).size, 256);
  for (const p of pictures) assert.equal(exactly(pictures, p.name)?.id, p.id, p.name);
});

await test("a code however it's typed or pasted", () => {
  const right = { number: "42", pictures: ["teapot", "lantern", "anchor"] };
  for (const s of ["42 teapot lantern anchor", "42-teapot-lantern-anchor", " 42  Teapot,  LANTERN, anchor. ", "42: teapot · lantern · anchor", "42\nteapot\nlantern\nanchor", "“42 teapot lantern anchor”", "The code is 42 teapot lantern anchor, hurry!", "٤٢ teapot lantern anchor", "４２ teapot lantern anchor"])
    assert.deepEqual(wholeCode(pictures, s), right, s);
  assert.deepEqual(wholeCode(pictures, "7 bow tie teddy bear ice cream"), { number: "7", pictures: ["bowtie", "teddybear", "icecream"] });
  assert.deepEqual(wholeCode(pictures, "7 bowtie teddybear icecream"), { number: "7", pictures: ["bowtie", "teddybear", "icecream"] });
  assert.equal(spelled(right), "42-teapot-lantern-anchor");
  assert.ok(isCode("42-teapot-lantern-anchor"));
});

await test("every three pictures in a row are read as they were written", () => {
  for (let i = 0; i < 3000; i++) {
    const three = [0, 0, 0].map(() => pictures[rnd(256)]);
    assert.deepEqual(wholeCode(pictures, (i % 999 + 1) + " " + three.map((p) => p.name).join(" ")), { number: String(i % 999 + 1), pictures: three.map((p) => p.id) });
  }
});

await test("what isn't a code gives none, and never breaks", () => {
  for (const s of ["", " ", "42", "teapot lantern anchor", "42 teapot lantern", "42 teapot lantern nothing", "1234567 teapot lantern anchor", "42 <b> lantern anchor", "42 __proto__ constructor toString", "x".repeat(1e5), "42 " + "teapot ".repeat(1e4), "\0\0\0", "\ud800"])
    assert.equal(wholeCode(pictures, s), null, s.slice(0, 40));
  const signs = "42 teapot-lantern,anchor\0\u202e<>'\"/\\😀٤é\n".split("");
  for (let i = 0; i < 20000; i++) {
    const s = Array.from({ length: rnd(40) }, () => signs[rnd(signs.length)]).join(""), c = wholeCode(pictures, s);
    if (c) assert.ok(isCode(spelled(c)), s);
    matching(pictures, s); leading(pictures, s); exactly(pictures, s); digits(s);
  }
  for (const s of ["", "42", "42-teapot-lantern", "42-Teapot-lantern-anchor", "42-teapot-lantern-anchor-x", "42-teapot-lantern-anchor\n", "1234567-a-b-c", null, undefined, 42, {}]) assert.ok(!isCode(s), String(s));
});

await test("names typed one after another", () => {
  assert.deepEqual(leading(pictures, "teapot lantern an"), { ids: ["teapot", "lantern"], rest: "an" });
  assert.deepEqual(leading(pictures, "teapot "), { ids: ["teapot"], rest: "" });
  assert.deepEqual(leading(pictures, "bow t"), { ids: [], rest: "bow t" });
  assert.deepEqual(leading(pictures, "an"), { ids: [], rest: "an" });
  assert.equal(matching(pictures, "teap")[0].id, "teapot");
  assert.equal(matching(pictures, "").length, 256);
  assert.equal(matching(pictures, "qqqq").length, 0);
});

// ---- what the two may say (the lists of src/friend/go/wire/wire_test.go)

const many = (s, n) => s.repeat(n);
const good = [
  '{"t":"at","x":0.5,"y":1}', '{"t":"away"}', '{"t":"draw","id":1,"p":[0.1,0.2,0.3,0.4]}', '{"t":"ring","id":2,"x":0,"y":0}',
  '{"t":"note","id":3,"x":0.1,"y":0.1,"s":"Here it is.\\nPick A4."}', '{"t":"clear"}', '{"t":"ask"}', '{"t":"move","x":0.1,"y":0.1}',
  '{"t":"button","n":1,"on":true}', '{"t":"wheel","x":0,"y":-3}', '{"t":"key","n":30,"on":true,"s":"a"}', '{"t":"key","n":57,"on":true,"s":" "}', '{"t":"key","n":28,"on":false}',
  '{"t":"file","id":1,"s":"manual.pdf","len":240000}', '{"t":"file-end","id":1}', '{"t":"bye"}', '{"t":"key","n":30,"on":true,"s":"ب"}'];
const goodHelped = ['{"t":"hello","s":"Anna","may":"point"}', '{"t":"may","may":"use","len":600}', '{"t":"may","may":"no"}', '{"t":"paused","on":true}',
  '{"t":"covered","r":[]}', '{"t":"covered","r":[0,0,0.5,0.5]}', '{"t":"size","x":1920,"y":1080}', '{"t":"bye"}'];
const bad = [
  "", "{", "null", "[]", "1", '"at"', "{}", '{"t":""}', '{"t":"at"}', '{"t":"at","x":0.5}', '{"t":"at","x":2,"y":0}', '{"t":"at","x":-0.01,"y":0}',
  '{"t":"at","x":1e999,"y":0}', '{"t":"at","x":"0","y":0}', '{"t":"at","x":0,"y":0,"z":1}', '{"t":"at","x":0,"y":0,"s":"x"}', '{"t":"at","x":0,"y":0}{"t":"bye"}',
  '{"t":"run","s":"sh"}', '{"t":"hello","s":"Sam","may":"use"}', '{"t":"may","may":"use"}', '{"t":"paused","on":false}',
  '{"t":"note","id":1,"x":0,"y":0,"s":""}', `{"t":"note","id":1,"x":0,"y":0,"s":"${many("a", 281)}"}`,
  '{"t":"note","id":1,"x":0,"y":0,"s":"a\\u0007"}', '{"t":"note","id":1,"x":0,"y":0,"s":"a\\u202eb"}', '{"t":"note","id":-1,"x":0,"y":0,"s":"a"}',
  '{"t":"draw","id":1,"p":[]}', '{"t":"draw","id":1,"p":[0.1]}', '{"t":"draw","id":1,"p":[0.1,7]}', `{"t":"draw","id":1,"p":[${many("0,", 129)}0]}`,
  '{"t":"button","n":0,"on":true}', '{"t":"button","n":4,"on":true}', '{"t":"button","n":1}', '{"t":"wheel","x":1000,"y":0}',
  '{"t":"key","n":0,"on":true}', '{"t":"key","n":999,"on":true}', '{"t":"key","n":30,"on":true,"s":"ab"}', '{"t":"key","n":30,"on":true,"s":"\\u001b"}', '{"t":"key","n":30.5,"on":true}',
  '{"t":"file","id":1,"s":"../x","len":1}', '{"t":"file","id":1,"s":".bashrc","len":1}', '{"t":"file","id":1,"s":"a/b","len":1}', '{"t":"file","id":1,"s":"-rf","len":1}',
  '{"t":"file","id":1,"s":"x","len":0}', '{"t":"file","id":1,"s":"x","len":104857601}', '{"t":"file","id":1,"s":"x","len":-1}', '{"t":"file","id":1,"s":"x\\u0000y","len":1}',
  '{"t":"note","id":1,"x":0,"y":0,"s":"\ufffd\ufffd"}', `{"t":"${many("a", 5000)}"}`, '{"t":"__proto__"}', '{"t":"constructor"}', '{"t":"toString"}'];
const badHelped = ['{"t":"hello","s":"","may":"see"}', '{"t":"hello","s":"Anna","may":"all"}', '{"t":"hello","s":"Anna","may":"no"}', `{"t":"hello","s":"${many("a", 41)}","may":"see"}`,
  '{"t":"may","may":"use","len":6000}', '{"t":"may","may":"look"}', '{"t":"covered","r":[0,0,1]}', '{"t":"covered","r":[0,0,1,2]}', `{"t":"covered","r":[${many("0,", 35)}0]}`, '{"t":"size","x":0,"y":10}', '{"t":"size","x":1e9,"y":10}', '{"t":"move","x":0,"y":0}',
  '{"t":"hello","s":"<b>","may":"see","x":1}', '{"t":"at","x":0,"y":0}', '{"t":"bye","s":"x"}', '{"t":"file-yes"}', '{"t":"file-yes","id":1.5}'];

await test("good messages are read and written, garbage isn't", () => {
  for (const s of good) { const m = read(s, FRIEND); assert.ok(m, s); assert.deepEqual(read(write(m, FRIEND), FRIEND), m); }
  for (const s of goodHelped) assert.ok(read(s, HELPED), s);
  for (const s of bad) assert.equal(read(s, FRIEND), null, s.slice(0, 80));
  for (const s of badHelped) assert.equal(read(s, HELPED), null, s.slice(0, 80));
  for (const s of [null, undefined, 5, {}, new ArrayBuffer(8), new Uint8Array(3)]) assert.equal(read(s, HELPED), null);
  assert.equal(write({ t: "move", x: 2, y: 0 }), null);
  assert.equal(write({ t: "hello", s: "x", may: "use" }), null);
});

await test("60000 messages with some letters changed: what is taken holds to its rule", () => {
  const seeds = [...good, ...goodHelped];
  let taken = 0;
  for (let i = 0; i < 60000; i++) {
    const a = seeds[rnd(seeds.length)].split("");
    for (let n = rnd(6); n >= 0; n--) a[rnd(a.length)] = String.fromCharCode(rnd(rnd(4) ? 128 : 65536));
    for (const side of [FRIEND, HELPED]) { const m = read(a.join(""), side); if (m) { taken++; assert.ok(right(m, side) && write(m, side)); } }
  }
  assert.ok(taken > 100);
});

await test("names, files' names, the sealed notes", () => {
  for (const s of ["Sam", "Åsa Öberg", "سارة", "名", "😀", "a".repeat(40)]) assert.ok(goodName(s), s);
  for (const s of ["", "  ", "a".repeat(41), "a\nb", "a\u202eb", "a\0", null, 3]) assert.ok(!goodName(s), String(s));
  for (const [a, b] of [["manual.pdf", "manual.pdf"], ["../../etc/passwd", "_.._etc_passwd"], [".bashrc", "bashrc"], ["-rf", "rf"], ["a\u202ffdp.exe", "a fdp.exe"], ["a\u202efdp.exe", "a_fdp.exe"], ["", "file"], ["...", "file"], ["a\0b", "a_b"]]) assert.equal(fileName(a, "file"), b);
  const long = fileName("x".repeat(300) + ".pdf", "file");
  assert.ok(goodFileName(long) && long.endsWith(".pdf"));
  for (let i = 0; i < 20000; i++) assert.ok(goodFileName(fileName(String.fromCodePoint(...Array.from({ length: rnd(9) }, () => rnd(rnd(3) ? 0x100 : 0x110000))), "file")));
  assert.equal(readVersion(version("Sam")), "Sam");
  for (const s of ["", "{", "{}", "null", '{"app_versions":{}}', '{"app_versions":{"zirah-help":0,"name":"A"}}', '{"app_versions":{"zirah-help":1}}', '{"app_versions":{"zirah-help":1,"name":"a\\u0000"}}', null]) assert.equal(readVersion(s), null, String(s));
  const sdp = "v=0\r\nm=video 9 UDP/TLS/RTP/SAVPF 96\r\na=candidate:1 1 udp 1 10.0.0.2 5 typ host\r\na=candidate:2 1 udp 1 9.9.9.9 5 typ relay raddr 0.0.0.0 rport 0\r\nm=application 9 UDP/DTLS/SCTP webrtc-datachannel\r\n";
  assert.ok(readDetails(JSON.stringify({ sdp })).includes("typ host") && !readDetails(JSON.stringify({ sdp })).includes("relay"));
  assert.ok(!withoutRelays(sdp).includes("relay"));
  for (const s of ["", "{}", '{"sdp":5}', '{"sdp":"x"}', JSON.stringify({ sdp: sdp + "m=audio 9 x 1\r\n" }), JSON.stringify({ sdp: sdp + "m=video 9 x 1\r\n" }), JSON.stringify({ sdp: "v=0\r\n" }), JSON.stringify({ sdp: sdp + "a=" + "x".repeat(17000) })]) assert.equal(readDetails(s), null);
});

await test("the meter counts as the Go side's does", () => {
  const m = new Meter(10, 20, 3);
  let n = 0, now = 0;
  for (let i = 0; i < 100; i++) n += m.take(1, now);
  assert.equal(n, 20);
  for (let i = 0; i < 100; i++) n += m.take(1, now += 10);
  assert.ok(n >= 29 && n <= 31, String(n));
  assert.deepEqual([m.bad(), m.bad(), m.bad(), m.bad()], [false, false, false, true]);
});

// ---- the keys

await test("the key table", () => {
  const known = { Escape: 1, Digit1: 2, Digit0: 11, Minus: 12, Backspace: 14, Tab: 15, KeyQ: 16, KeyP: 25, Enter: 28, ControlLeft: 29, KeyA: 30, KeyL: 38, Semicolon: 39, Quote: 40, Backquote: 41, ShiftLeft: 42, Backslash: 43, KeyZ: 44, KeyM: 50, Slash: 53, ShiftRight: 54, NumpadMultiply: 55, AltLeft: 56, Space: 57, CapsLock: 58, F1: 59, F10: 68, NumLock: 69, ScrollLock: 70, Numpad7: 71, NumpadSubtract: 74, Numpad4: 75, NumpadAdd: 78, Numpad1: 79, Numpad0: 82, NumpadDecimal: 83, IntlBackslash: 86, F11: 87, F12: 88, IntlRo: 89, NumpadEnter: 96, ControlRight: 97, NumpadDivide: 98, PrintScreen: 99, AltRight: 100, Home: 102, ArrowUp: 103, PageUp: 104, ArrowLeft: 105, ArrowRight: 106, End: 107, ArrowDown: 108, PageDown: 109, Insert: 110, Delete: 111, Pause: 119, MetaLeft: 125, MetaRight: 126, ContextMenu: 127 };
  for (const [code, n] of Object.entries(known)) assert.equal(KEYS[code], n, code);
  for (const n of Object.values(KEYS)) assert.ok(write({ t: "key", n, on: true }));
  // The usual 105: all there
  const usual = [...Array(26)].map((_, i) => "Key" + String.fromCharCode(65 + i)).concat([...Array(10)].flatMap((_, i) => ["Digit" + i, "Numpad" + i]), [...Array(12)].map((_, i) => "F" + (i + 1)), ["Equal", "BracketLeft", "BracketRight", "Comma", "Period"], Object.keys(known));
  assert.ok(new Set(usual).size >= 105, String(new Set(usual).size));
  for (const code of usual) assert.ok(KEYS[code], code);
});

await test("keys: no repeats, all let go, the ways of a Mac and of Windows", () => {
  const key = (type, code, k, more = {}) => ({ type, code, key: k, getModifierState: () => false, ...more });
  let said = [];
  const kb = new Keyboard((m) => { assert.ok(write(m), JSON.stringify(m)); said.push(m); });
  const took = () => { const s = said.map((m) => (m.on ? "+" : "-") + m.n + (m.s ?? "")).join(" "); said = []; return s; };
  kb.event(key("keydown", "ShiftLeft", "Shift")); kb.event(key("keydown", "KeyQ", "Q")); kb.event(key("keydown", "KeyQ", "Q", { repeat: true })); kb.event(key("keydown", "KeyQ", "Q"));
  assert.equal(took(), "+42 +16Q");
  kb.letGo();
  assert.equal(took(), "-42 -16");
  kb.event(key("keyup", "KeyQ", "q"));
  assert.equal(took(), "");
  kb.event(key("keydown", "ControlLeft", "Control")); kb.event(key("keydown", "KeyC", "c", { ctrlKey: true })); kb.event(key("keyup", "KeyC", "c")); kb.event(key("keyup", "ControlLeft", "Control"));
  assert.equal(took(), "+29 +46 -46 -29");
  kb.event(key("keydown", "Quote", "Dead")); kb.event(key("keyup", "Quote", "Dead")); kb.event(key("keydown", "Space", " ")); kb.event(key("keyup", "Space", " "));
  assert.equal(took(), "+40 -40 +57  -57");
  // Windows: AltGr comes as Ctrl and Alt
  kb.event(key("keydown", "ControlLeft", "Control")); kb.event(key("keydown", "AltRight", "AltGraph")); kb.event(key("keydown", "KeyQ", "@", { ctrlKey: true, altKey: true, getModifierState: (m) => m === "AltGraph" })); kb.letGo();
  assert.equal(took(), "+29 -29 +100 +16@ -100 -16");
  assert.equal(kb.event(key("keydown", "BrowserBack", "BrowserBack")), false);
  assert.equal(kb.event(key("keydown", "__proto__", "x")), false);
  assert.equal(kb.event(key("keydown", "", "x")), false);
  // A Mac never says that a key came up while ⌘ is down
  const mac = new Keyboard((m) => said.push(m), true);
  mac.event(key("keydown", "MetaLeft", "Meta", { metaKey: true })); mac.event(key("keydown", "KeyC", "c", { metaKey: true })); mac.event(key("keyup", "MetaLeft", "Meta"));
  assert.equal(took(), "+125 +46 -46 -125");
  mac.event(key("keydown", "CapsLock", "CapsLock"));
  assert.equal(took(), "+58 -58");
});

await test("keys: Ctrl, Shift, Alt and the logo key held before the picture had the keys", () => {
  const up = { ctrlKey: false, shiftKey: false, altKey: false, metaKey: false };
  const key = (type, code, k, more = {}) => ({ type, code, key: k, getModifierState: () => false, ...up, ...more });
  let said = [];
  const kb = new Keyboard((m) => { assert.ok(write(m), JSON.stringify(m)); said.push(m); });
  const took = () => { const s = said.map((m) => (m.on ? "+" : "-") + m.n + (m.s ?? "")).join(" "); said = []; return s; };
  // Ctrl was down already: it goes down for this key, and up again with it
  kb.event(key("keydown", "KeyA", "a", { ctrlKey: true })); kb.event(key("keyup", "KeyA", "a", { ctrlKey: true }));
  assert.equal(took(), "+29 +30 -30 -29");
  kb.event(key("keyup", "ControlLeft", "Control"));
  assert.equal(took(), "");
  // Shift too, with a second key before the first is up: nothing is left down at the end
  kb.event(key("keydown", "KeyA", "A", { shiftKey: true })); kb.event(key("keydown", "KeyB", "B", { shiftKey: true })); kb.event(key("keyup", "KeyA", "A", { shiftKey: true })); kb.event(key("keyup", "KeyB", "B", { shiftKey: true }));
  assert.equal(took(), "+42 +30A +48B -30 -42 -48");
  assert.equal(kb.held.size + kb.lent.size, 0);
  // One that was let go elsewhere isn't down any more
  kb.event(key("keydown", "ControlLeft", "Control", { ctrlKey: true })); kb.event(key("keydown", "KeyC", "c"));
  assert.equal(took(), "+29 -29 +46c");
  kb.letGo(); said = [];
  // AltGr is no Ctrl and no Alt
  kb.event(key("keydown", "KeyQ", "@", { ctrlKey: true, altKey: true, getModifierState: (m) => m === "AltGraph" })); kb.letGo();
  assert.equal(took(), "+16@ -16");
  // ⌘ on a Mac, where a key's way up is never heard
  const mac = new Keyboard((m) => said.push(m), true);
  mac.event(key("keydown", "KeyC", "c", { metaKey: true }));
  assert.equal(took(), "+125 +46 -46 -125");
  assert.equal(mac.held.size + mac.lent.size, 0);
});

// ---- the proof

const CODE = "42-teapot-lantern-anchor";

await test("the proof is the desktop's: the same numbers, the same notes", () => {
  for (let i = 0; i < 200; i++) {
    const b = Uint8Array.from({ length: i }, () => rnd(256));
    assert.equal(Buffer.from(sha256(b)).toString("hex"), createHash("sha256").update(b).digest("hex"), String(i));
  }
  // Made by go/proof/twin: a few, and some of those where the shared point ends in a zero
  const tries = JSON.parse(readFileSync(new URL("proof.json", import.meta.url), "utf8"));
  assert.ok(tries.length >= 15);
  for (const v of tries) {
    const [a, b] = [v.a, v.b].map((h) => {
      const row = Buffer.from(h.random, "hex");
      let at = 0;
      return prove(v.code, (n) => Uint8Array.from(row.subarray(at, at += n)));
    });
    assert.deepEqual([a.side, a.start, b.side, b.start], [v.a.side, v.a.start, v.b.side, v.b.start]);
    assert.ok(a.finish(v.b.start) && b.finish(v.a.start));
    assert.deepEqual([a.seal("version", v.text), b.seal("version", v.text)], [v.a.note, v.b.note]);
    assert.equal(a.open(v.b.side, "version", v.b.note), v.text);
  }
});

await test("the proof: what isn't a point of the curve, or is one to learn the code with", () => {
  const start = (point) => Buffer.from(JSON.stringify({ pake_v1: "53" + point })).toString("hex");
  const le = (n) => { let s = ""; for (let i = 0; i < 32; i++, n >>= 8n) s += Number(n & 255n).toString(16).padStart(2, "0"); return s; };
  const p = (1n << 255n) - 19n;
  for (const point of [le(1n), le(0n), le(p - 1n), le(p), le(p + 1n), le(2n), le((1n << 255n) + 1n), "ff".repeat(32), "26e8958fc2b227b045c3f489f2ef98f0d5dfac05d3c63339b13802886d53fc05", "c7176a703d4dd84fba3c0b760d10670f2a2053fa2c39ccc64ec7fd7792ac037a"])
    assert.equal(prove(CODE).finish(start(point)), false, point);
  assert.equal(prove(CODE).finish(start(le(1n)) + "00"), false);
});

await test("the proof: the right code, a wrong one, a meddled note", () => {
  assert.equal(APP, "shafqatu.github.io/Zirah/help-v1");
  const a = prove(CODE), b = prove(CODE);
  assert.notEqual(a.side, b.side);
  assert.notEqual(a.start, b.start);
  assert.equal(a.seal("version", "x"), null);   // not before the proof
  assert.ok(a.finish(b.start) && b.finish(a.start));
  const note = a.seal("version", "hello ✓");
  assert.equal(b.open(a.side, "version", note), "hello ✓");
  assert.equal(b.open(a.side, "0", note), null);        // another phase
  assert.equal(b.open(b.side, "version", note), null);  // another side
  for (let i = 0; i < note.length; i += 7) {
    const meddled = note.slice(0, i) + ((parseInt(note[i], 16) + 1) % 16).toString(16) + note.slice(i + 1);
    assert.equal(b.open(a.side, "version", meddled), null);
  }
  for (const s of ["", "zz", "00", note.slice(2), null, undefined, 5, "0".repeat(100000)]) assert.equal(b.open(a.side, "version", s), null, String(s).slice(0, 20));
  const c = prove(CODE), d = prove("42-teapot-lantern-apple");
  assert.ok(c.finish(d.start) && d.finish(c.start));   // (nobody knows yet …)
  assert.equal(d.open(c.side, "version", c.seal("version", "x")), null);   // … until now
  for (const s of ["", "7b7d", "zz", null, "00".repeat(40)]) assert.notEqual(prove(CODE).finish(s), true, String(s));
  // This side's own notes sent back to it prove nothing
  const e = prove(CODE);
  assert.notEqual(e.finish(e.start), true);
  a.forget();
  assert.equal(a.seal("version", "x"), null);
});

// ---- the meeting point: a stand-in for the server, and a clock that's wound by hand

class Clock {
  constructor() { this.t = 0; this.due = new Map(); this.n = 0; this.set = this.set.bind(this); this.clear = this.clear.bind(this); this.now = () => this.t; this.random = () => 0; }
  set(f, ms) { this.due.set(++this.n, { at: this.t + ms, f, n: this.n }); return this.n; }
  clear(n) { this.due.delete(n); }
  async go(ms) {
    const until = this.t + ms;
    for (;;) {
      await settled();
      const next = [...this.due.values()].filter((d) => d.at <= until).sort((a, b) => a.at - b.at || a.n - b.n)[0];
      if (!next) break;
      this.due.delete(next.n);
      this.t = Math.max(this.t, next.at);
      next.f();
    }
    this.t = until;
  }
}
// The stand-in network: what's under way arrives before the clock moves on
let under = 0;
const net = (f) => { under++; setImmediate(() => { under--; f(); }); };
const breathe = () => new Promise((r) => setImmediate(r));
const settled = async () => { for (let quiet = 0; quiet < 4; quiet++) { await breathe(); if (under) quiet = -1; } };

/** A mailbox server on paper. how: welcome, dead (nobody answers), drop (after so many messages). */
function server(how = {}) {
  const s = { how, sockets: [], log: [], box: new Map(), claimedBy: new Set(), holders: new Set(), taps: [] };
  s.Socket = class {
    constructor(address) {
      this.address = address;
      this.ended = false;
      s.sockets.push(this);
      if (how.throws) throw new Error("no");
      net(() => {
        if (this.ended) return;
        if (how.dead) return this.onclose?.({});
        this.onopen?.({});
        this.give({ type: "welcome", welcome: how.welcome ?? {} });
      });
    }
    give(m) { if (!this.ended) this.onmessage?.({ data: typeof m === "string" ? m : JSON.stringify(m) }); }
    close() { this.ended = true; }
    send(raw) {
      assert.ok(!this.ended, "said something after hanging up");
      const m = JSON.parse(raw);
      s.log.push(m);
      if (how.drop && s.log.length === how.drop) { this.ended = true; net(() => this.onclose?.({})); return; }
      net(() => {
        this.give({ type: "ack" });
        if (m.type === "bind") this.side = m.side;
        else if (m.type === "claim") {
          if (how.crowded) return this.give({ type: "error", error: "crowded" });
          if (how.nobody) return this.give({ type: "error", error: "nobody" });
          this.give({ type: "claimed", mailbox: "box1" });
        } else if (m.type === "open") {
          this.open = true;
          for (const [, n] of s.box) this.give(n);
          s.opened?.(this);
        } else if (m.type === "add") {
          const n = { type: "message", side: this.side, phase: m.phase, body: m.body };
          if (!s.box.has(this.side + m.phase)) s.box.set(this.side + m.phase, n);
          for (const x of s.sockets) if (x.open) x.give(n);
          s.taps.forEach((f) => f(n));
        } else if (m.type === "release") this.give({ type: "released" });
        else if (m.type === "close") this.give({ type: "closed" });
      });
    }
  };
  s.said = () => s.log.map((m) => m.type + (m.phase ? ":" + m.phase : "") + (m.mood ? ":" + m.mood : "")).join(" ");
  s.leaves = (side, phase, body) => { const n = { type: "message", side, phase, body }; s.box.set(side + phase, n); for (const x of s.sockets) if (x.open) x.give(n); };
  return s;
}

function mailbox(s, clock, more = {}) {
  const seen = { ended: [], heard: [], tries: 0 };
  const box = new Mailbox({ address: "ws://127.0.0.1:1/v1", number: "42", app: APP, side: "0123456789", socket: s.Socket, clock, heard: (m) => seen.heard.push(m), ended: (w) => seen.ended.push(w), trying: (n) => { seen.tries = n; }, ...more });
  return { box, seen };
}

await test("manners: an error in the welcome is the last word", async () => {
  for (const welcome of [{ error: "Zirah: please don't" }, { "permission-required": { hashcash: { bits: 20 } } }]) {
    const s = server({ welcome }), clock = new Clock(), { seen } = mailbox(s, clock);
    await clock.go(600000);
    assert.deepEqual(seen.ended, ["refused"]);
    assert.equal(s.sockets.length, 1);
    assert.equal(s.log.length, 0);   // not a word
  }
  const s = server({ welcome: { "permission-required": { none: {}, hashcash: {} } } }), clock = new Clock(), { seen } = mailbox(s, clock);
  await clock.go(1000);
  assert.deepEqual(seen.ended, []);
  assert.equal(s.said(), "bind claim open");
});

await test("manners: nobody answers: five tries, later and later", async () => {
  const s = server({ dead: true }), clock = new Clock(), at = [], { seen } = mailbox(s, clock, { trying: () => at.push(clock.t) });
  await clock.go(3600000);
  assert.deepEqual(seen.ended, ["unreachable"]);
  assert.equal(s.sockets.length, MAX_TRIES);
  assert.deepEqual(at.slice(1).map((t, i) => t - at[i]), WAITS);
  const t = server({ throws: true }), c2 = new Clock(), m2 = mailbox(t, c2);
  assert.deepEqual(m2.seen.ended, []);   // (not before the one who made it has it)
  await c2.go(1000);
  assert.deepEqual(m2.seen.ended, ["unreachable"]);
  assert.equal(t.sockets.length, 1);
});

await test("manners: one number, one mailbox, three small notes, given back and closed", async () => {
  const s = server(), clock = new Clock(), { box, seen } = mailbox(s, clock);
  assert.ok(box.add("pake", "aa"));
  await clock.go(100);
  s.leaves("9999999999", "pake", "bb");
  await clock.go(100);
  assert.ok(box.add("version", "cc") && box.add("0", "dd"));
  assert.ok(!box.add("0", "ee") && !box.add("1", "ee") && !box.add("x", "zz"));
  await clock.go(100);
  assert.deepEqual(seen.heard, [{ side: "9999999999", phase: "pake", body: "bb" }]);
  box.close("happy");
  box.close("errory");
  await clock.go(60000);
  assert.deepEqual(seen.ended, ["closed"]);
  assert.equal(s.said(), "bind claim open add:pake release add:version add:0 close:happy");
  assert.deepEqual(s.log[0], { type: "bind", appid: "shafqatu.github.io/Zirah/help-v1", side: "0123456789", client_version: ["zirah-help", "1"], id: "0001" });
  assert.equal(s.sockets.length, 1);
  assert.ok(s.sockets[0].ended);
});

await test("manners: cancelled at every moment, the number is given back and nothing stays open", async () => {
  for (const mood of ["lonely", "scary", "errory", "happy"])
    for (let ms = 0; ms < 12; ms++) {
      const s = server(), clock = new Clock(), { box, seen } = mailbox(s, clock);
      box.add("pake", "aa");
      for (let i = 0; i < ms; i++) await breathe();
      const before = s.said();
      box.close(mood);
      await clock.go(60000);
      assert.deepEqual(seen.ended, ["closed"], mood + ms);
      assert.ok(s.sockets.every((x) => x.ended));
      if (s.log.some((m) => m.type === "claim")) assert.ok(s.log.some((m) => m.type === "release") && s.said().endsWith("close:" + mood), s.said());
      // A cancel says nothing more: the code lives on if nobody tried it yet
      if (mood !== "scary" && !before.includes("add")) assert.ok(!s.said().includes("add"), s.said());
      assert.equal(clock.due.size, 0);
    }
});

await test("a connection that drops at any point: told again, once each", async () => {
  for (let drop = 1; drop <= 6; drop++) {
    const s = server({ drop }), clock = new Clock(), { box, seen } = mailbox(s, clock);
    box.add("pake", "aa");
    await clock.go(5000);
    s.leaves("9999999999", "pake", "bb");
    await clock.go(5000);
    box.add("version", "cc");
    await clock.go(5000);
    assert.deepEqual(seen.heard.map((m) => m.phase), ["pake"], String(drop));
    assert.deepEqual([...s.box.keys()].sort(), ["0123456789pake", "0123456789version", "9999999999pake"], String(drop));
    box.close("happy");
    await clock.go(60000);
    assert.deepEqual(seen.ended, ["closed"]);
    assert.ok(s.sockets.length <= 2);
  }
});

await test("a server that talks nonsense", async () => {
  for (const junk of ["", "{", "null", "5", "[]", "{}", '{"type":"claimed"}', '{"type":"claimed","mailbox":5}', '{"type":"message"}', '{"type":"message","side":"a","phase":"pake","body":"zz"}', '{"type":"welcome"}', "x".repeat(100000), new ArrayBuffer(4)]) {
    const s = server(), clock = new Clock(), { box, seen } = mailbox(s, clock);
    s.opened = (x) => { x.onmessage?.({ data: junk }); };
    await clock.go(1000);
    box.close("errory");
    await clock.go(60000);
    assert.equal(seen.ended.length, 1);
    for (const m of seen.heard) assert.equal(m.body, "");
    assert.ok(s.sockets.length <= MAX_TRIES && s.sockets.every((x) => x.ended));
  }
  const s = server(), clock = new Clock(), { seen } = mailbox(s, clock);
  s.opened = (x) => { for (let i = 0; i < 100; i++) x.onmessage?.({ data: '{"type":"ack"}' }); };
  await clock.go(60000);
  assert.deepEqual(seen.ended, ["toomuch"]);
});

// ---- a whole visit, with a stand-in for the browser's WebRTC

const OFFER = "v=0\r\no=- 1 1 IN IP4 0.0.0.0\r\nm=video 9 UDP/TLS/RTP/SAVPF 96\r\nm=application 9 UDP/DTLS/SCTP webrtc-datachannel\r\n";
class Peer extends EventTarget {
  static made = [];
  constructor(o) { super(); this.o = o; this.iceGatheringState = "complete"; this.connectionState = "new"; Peer.made.push(this); }
  async setRemoteDescription(d) { this.remote = d; }
  async createAnswer() { return { type: "answer", sdp: OFFER + "a=candidate:1 1 udp 1 9.9.9.9 5 typ relay raddr 0.0.0.0 rport 0\r\n" }; }
  async setLocalDescription(d) { this.localDescription = d; }
  close() { this.connectionState = "closed"; }
}
class Channel extends EventTarget {
  constructor(label = "zirah-help") { super(); this.label = label; this.readyState = "open"; this.bufferedAmount = 0; this.sent = []; }
  send(x) { this.sent.push(x); }
  close() { this.readyState = "closed"; }
}

/** Anna's side, as zirah-friend-line does it, with her own proof and the stand-in server. */
function anna(s, code, how = {}) {
  const ex = prove(code), a = { ex, name: "", wrong: false, answer: null };
  s.leaves(ex.side, "pake", how.pake ?? ex.start);
  s.taps.push((n) => {
    if (n.phase === "pake") { ex.finish(n.body); if (!how.silent) s.leaves(ex.side, "version", how.version ?? ex.seal("version", version("Anna"))); }
    else if (n.phase === "version") {
      a.name = readVersion(ex.open(n.side, "version", n.body));
      if (!a.name) a.wrong = true;
      else if (!how.late) s.leaves(ex.side, "0", how.offer ?? ex.seal("0", JSON.stringify({ sdp: OFFER })));
    } else a.answer = ex.open(n.side, "0", n.body);
  });
  return a;
}
function visit(s, clock, code = CODE, more = {}) {
  const on = [];
  const v = new Visit({ code, name: "Sam", meeting: "ws://127.0.0.1:1/v1", finder: "", on: (what, detail) => on.push(detail === undefined ? what : [what, detail]), socket: s.Socket, peer: Peer, clock, ...more });
  return { v, on };
}
async function linked(more) {
  const s = server(), clock = new Clock(), a = anna(s, CODE), { v, on } = visit(s, clock, CODE, more);
  await clock.go(100);
  const pc = Peer.made.at(-1), dc = new Channel();
  pc.ondatachannel({ channel: dc });
  await clock.go(5000);
  return { s, clock, a, v, on, pc, dc, hears: (m) => dc.onmessage?.({ data: typeof m === "string" ? m : JSON.stringify(m) }) };
}

await test("a visit: proved, answered, linked, and the mailbox closed at once", async () => {
  const { s, a, on, pc, dc, v, hears } = await linked();
  assert.equal(a.name, "Sam");
  assert.deepEqual(on, [["proved", "Anna"], "linked"]);
  assert.deepEqual(pc.o, { iceServers: [], iceCandidatePoolSize: 1 });   // no relay, and no finder in this test
  assert.ok(JSON.parse(a.answer).sdp.startsWith("v=0") && !a.answer.includes("relay"));
  assert.equal(s.said(), "bind claim open release add:pake add:version add:0 close:happy".replace("release add:pake", s.said().includes("release add:pake") ? "release add:pake" : "add:pake release"));
  assert.ok(s.sockets.every((x) => x.ended));
  hears({ t: "hello", s: "Anna", may: "point" });
  assert.deepEqual(on.at(-1), ["said", { t: "hello", s: "Anna", may: "point" }]);
  assert.ok(v.say({ t: "ring", id: 1, x: 0.5, y: 0.5 }));
  assert.ok(!v.say({ t: "hello", s: "x", may: "use" }));
  hears({ t: "bye" });
  assert.deepEqual(on.at(-1), ["over", "bye"]);
  assert.equal(dc.sent.length, 1);
});

await test("its own addresses: a moment after the first answer, never longer than agreed", async () => {
  class Slow extends Peer {
    constructor(o) { super(o); this.iceGatheringState = "gathering"; }
    finds(line) { const e = new Event("icecandidate"); e.candidate = line ? { candidate: line } : null; this.dispatchEvent(e); }
    complete() { this.iceGatheringState = "complete"; this.dispatchEvent(new Event("icegatheringstatechange")); }
  }
  const answered = async (f) => {
    const s = server(), clock = new Clock(), a = anna(s, CODE), n = Peer.made.length;
    visit(s, clock, CODE, { peer: Slow });
    await clock.go(0);
    const pc = Peer.made[n];
    assert.equal(a.answer, null);
    f(pc, clock);
    for (let ms = 1; ms < 5000; ms++) { await clock.go(1); if (a.answer !== null) return ms; }
    return Infinity;
  };
  const srflx = "candidate:2 1 udp 1 203.0.113.9 5 typ srflx raddr 0.0.0.0 rport 0", host = "candidate:1 1 udp 1 x.local 5 typ host";
  assert.equal(await answered((pc) => pc.complete()), 1);
  assert.equal(await answered((pc) => { pc.finds(host); pc.finds(srflx); pc.finds(srflx); }), TIMES.more);
  assert.equal(await answered((pc, c) => { c.set(() => pc.finds(srflx), 200); c.set(() => pc.finds(srflx), 250); }), 200 + TIMES.more);
  assert.equal(await answered((pc, c) => { pc.finds(srflx); c.set(() => pc.complete(), 30); }), 30);
  assert.equal(await answered((pc) => pc.finds(host)), TIMES.gather);
  assert.ok(TIMES.gather <= 1500 && TIMES.more <= 150);
});

await test("a connection made ahead is used, and only for its own number", async () => {
  for (const early of [false, true]) {
    const s = server(), clock = new Clock(), ahead = new Ahead("ws://127.0.0.1:1/v1", s.Socket);
    if (early) await clock.go(1);
    assert.equal(s.log.length, 0);   // it says nothing yet
    const { seen, box } = mailbox(s, clock, { ahead });
    await clock.go(50);
    assert.equal(s.sockets.length, 1);
    assert.equal(s.said(), "bind claim open");
    box.close("lonely");
    await clock.go(50);
    assert.deepEqual(seen.ended, ["closed"]);
  }
  // Another address, one that's gone meanwhile, one that talks too much
  for (const spoil of [(a) => { a.address += "?n=7"; }, (a) => a.drop(), (a, x) => { for (let i = 0; i < 5; i++) x.onmessage?.({ data: "{}" }); }, (a, x) => x.onclose?.({})]) {
    const s = server(), clock = new Clock(), ahead = new Ahead("ws://127.0.0.1:1/v1", s.Socket);
    await clock.go(1);
    spoil(ahead, s.sockets[0]);
    mailbox(s, clock, { ahead });
    await clock.go(50);
    assert.equal(s.sockets.length, 2);
    assert.ok(s.sockets[0].ended);
    assert.equal(s.said(), "bind claim open");
  }
  const none = new Ahead("ws://127.0.0.1:1/v1", class { constructor() { throw new Error("no"); } });
  none.drop();
  assert.ok(!none.ws);
});

await test("the number goes with a locked address, so that its own place answers", async () => {
  for (const [address, at] of [["wss://meeting.example.org/v1", "wss://meeting.example.org/v1?n=42"], ["ws://127.0.0.1:1/v1", "ws://127.0.0.1:1/v1"]]) {
    const s = server(), clock = new Clock();
    mailbox(s, clock, { address });
    await clock.go(10);
    assert.equal(s.sockets[0].address, at);
  }
});

await test("Zirah's own meeting point: three knocks at most in any ten seconds, however often", async () => {
  const s = server({ nobody: true }), clock = new Clock(), at = [], address = "wss://meeting.example.org/v1";
  const Socket = class extends s.Socket { constructor(a) { at.push(clock.t); super(a); } };
  const ahead = new Ahead(address + "?n=42", Socket, clock);
  const ended = [];
  // "Try again", pressed again and again
  for (let i = 0; i < 6; i++) {
    mailbox(s, clock, { address, socket: Socket, ended: (w) => ended.push(w), ahead: i ? null : ahead });
    await clock.go(400);
  }
  await clock.go(60000);
  assert.deepEqual(ended, Array(6).fill("nobody"));   // each one was answered, a little later
  assert.equal(at.length, 6);                          // (the first took over the one made ahead)
  for (const t of at) assert.ok(at.filter((x) => x >= t && x < t + 10000).length <= KNOCKS, at.join(" "));
  // A connection ahead isn't made when the page knocked often just now
  const c2 = new Clock(), s2 = server(), made = [];
  for (let i = 0; i < 4; i++) made.push(new Ahead(address + "?n=" + (i + 1), s2.Socket, c2));
  assert.deepEqual(made.map((a) => Boolean(a.ws)), [true, true, true, false]);
  assert.equal(knockWait(address, c2), 10500);
  await c2.go(10500);
  assert.equal(knockWait(address, c2), 0);
  // A meeting point of one's own (ws://) isn't behind Cloudflare: not held up
  assert.equal(knockWait("ws://127.0.0.1:1/v1", c2), 0);
  // A dropped connection is tried again as before: 2, 6, 15 and 30 seconds later
  const s3 = server({ dead: true }), c3 = new Clock(), tries = [];
  mailbox(s3, c3, { address, trying: () => tries.push(c3.t) });
  await c3.go(3600000);
  assert.deepEqual(tries.slice(1).map((t, i) => t - tries[i]), WAITS);
});

await test("a second channel, or one with another name, is shut", async () => {
  const { pc, dc, on } = await linked(), other = new Channel(), named = new Channel("x");
  pc.ondatachannel({ channel: other });
  pc.ondatachannel({ channel: named });
  assert.deepEqual([dc.readyState, other.readyState, named.readyState], ["open", "closed", "closed"]);
  let stopped = 0;
  pc.ontrack({ track: { kind: "audio", stop: () => stopped++ }, streams: [] });
  pc.ontrack({ track: { kind: "video", stop: () => stopped++ }, streams: ["one"] });
  pc.ontrack({ track: { kind: "video", stop: () => stopped++ }, streams: ["two"] });
  assert.equal(stopped, 2);
  assert.deepEqual(on.at(-1), ["picture", "one"]);
});

await test("a wrong code: both sides learn it, and the code is dead", async () => {
  const s = server(), clock = new Clock(), a = anna(s, "42-teapot-lantern-apple"), { on } = visit(s, clock);
  await clock.go(60000);
  assert.deepEqual(on, [["over", "wrong"]]);
  assert.ok(a.wrong);
  assert.ok(s.said().endsWith("close:scary"), s.said());
  assert.equal(clock.due.size, 0);
});

await test("notes that were meddled with, are missing or come twice", async () => {
  for (const [how, why] of [[{ pake: "" }, "wrong"], [{ pake: "zz" }, "wrong"], [{ version: "00".repeat(60) }, "wrong"], [{ offer: "00".repeat(60) }, "wrong"], [{ silent: true, late: true }, "lost"], [{ late: true }, "lost"]]) {
    const s = server(), clock = new Clock();
    anna(s, CODE, how);
    const { on } = visit(s, clock);
    await clock.go(120000);
    assert.deepEqual(on.at(-1), ["over", why], JSON.stringify(how));
    assert.ok(s.sockets.every((x) => x.ended));
  }
  // Somebody else is there too
  const s = server(), clock = new Clock();
  anna(s, CODE, { late: true });
  const { on } = visit(s, clock);
  await clock.go(100);
  s.leaves("eeeeeeeeee", "pake", prove(CODE).start);
  await clock.go(1000);
  assert.deepEqual(on.at(-1), ["over", "wrong"]);
});

await test("nobody there, used, refused, unreachable, blocked: each said as it is", async () => {
  const when = async (how, ms, f) => {
    const s = server(how), clock = new Clock();
    f?.(s);
    const { on } = visit(s, clock), from = clock.t;
    on.push = function (x) { if (Array.isArray(x) && x[0] === "over") this.at = clock.t - from; return Array.prototype.push.call(this, x); };
    await clock.go(ms);
    return [on.filter((x) => x[0] === "over").map((x) => x[1]).join(), on.at, s];
  };
  let [why, at, s] = await when({}, 120000);
  assert.deepEqual([why, at], ["nobody", TIMES.nobody]);
  assert.ok(s.said().endsWith("release close:lonely"));
  assert.equal((await when({ crowded: true }, 120000))[0], "used");
  [why, at, s] = await when({ nobody: true }, 120000);   // (Zirah's own meeting point says so at once)
  assert.deepEqual([why, at, s.sockets.length], ["nobody", 0, 1]);
  assert.equal((await when({ welcome: { error: "no" } }, 120000))[0], "refused");
  assert.equal((await when({ dead: true }, 600000))[0], "unreachable");
  [why, at, s] = await when({}, 120000, (x) => anna(x, CODE));
  assert.deepEqual([why, at], ["blocked", TIMES.link]);
  assert.ok(s.said().endsWith("close:errory"));
  assert.equal(Peer.made.at(-1).connectionState, "closed");
  const bad = new Clock(), { on } = visit(server(), bad, "42-teapot");
  assert.deepEqual(on, []);
  await bad.go(10);
  assert.deepEqual(on, [["over", "setup"]]);
});

await test("a hostile other side: garbage is dropped, too much of it ends the visit", async () => {
  const { on, hears, clock, dc } = await linked(), n = on.length;
  for (const s of badHelped) hears(s);
  assert.equal(on.length, n);
  dc.onmessage({ data: new ArrayBuffer(100) });
  for (const s of bad.slice(0, 3)) hears(s);
  assert.deepEqual(on.at(-1), ["over", "rubbish"]);
  const b = await linked(), m = b.on.length;
  for (let i = 0; i < 1000; i++) b.hears({ t: "clear" });
  assert.ok(b.on.length - m <= 201 + 1);
  assert.deepEqual(b.on.at(-1), ["over", "rubbish"]);
  assert.ok(clock.t > 0);
});

await test("no more than the other side hears: pointing is left out, the rest isn't", async () => {
  const { v, clock, dc } = await linked();
  for (let i = 0; i < 500; i++) v.say({ t: "move", x: 0, y: 0 });
  assert.equal(dc.sent.length, 100);
  assert.ok(v.say({ t: "key", n: 30, on: false }));
  await clock.go(1000);
  for (let i = 0; i < 500; i++) v.say({ t: "move", x: 0, y: 0 });
  assert.ok(dc.sent.length <= 201, String(dc.sent.length));
});

await test("a file: pieces of 16 KB, in order, no faster than agreed, stopped when told", async () => {
  const { v, clock, dc } = await linked(), bytes = Uint8Array.from({ length: 5e6 + 7 }, (_, i) => i * 31 % 251);
  let part = 0, done = null;
  const file = { size: bytes.length, slice: (a, b) => ({ arrayBuffer: async () => bytes.slice(a, b).buffer }) };
  const from = clock.t;
  v.send(file, (p) => { assert.ok(p >= part); part = p; }).then((ok) => { done = [ok, clock.t - from]; });
  for (let i = 0; i < 2000 && !done; i++) await clock.go(10);
  assert.equal(done[0], true);
  assert.ok(done[1] >= 400, String(done[1]));
  assert.equal(part, 1);
  assert.ok(dc.sent.every((p) => p.byteLength <= PIECE));
  assert.deepEqual(Buffer.concat(dc.sent.map((p) => Buffer.from(p))), Buffer.from(bytes));
  dc.sent.length = 0;
  let stop = false, over = null;
  v.send(file, (p) => { if (p > 0.1) stop = true; }, () => stop).then((ok) => { over = ok; });
  for (let i = 0; i < 200 && over === null; i++) await clock.go(10);
  assert.equal(over, false);
  assert.ok(dc.sent.length < 40);
  assert.ok(PIECE === 16384 && MAX_FILE === 104857600);
});

await test("leaving, also when the page goes away", async () => {
  for (const now of [false, true]) {
    const { v, on, dc, pc, clock } = await linked();
    v.leave(now);
    assert.deepEqual(on.at(-1), ["over", "left"]);
    assert.equal(dc.sent.at(-1), '{"t":"bye"}');
    await clock.go(1000);
    assert.equal(pc.connectionState, now ? "new" : "closed");
  }
  const s = server(), clock = new Clock(), { v, on } = visit(s, clock);
  await clock.go(100);
  v.leave();
  await clock.go(5000);
  assert.deepEqual(on, [["over", "left"]]);
  assert.ok(s.said().endsWith("release close:lonely"));
});

// ---- the page itself

await test("where: the meeting point and whether a page can reach it", () => {
  assert.ok(reachable("ws://127.0.0.1:4000/v1", "http:") && reachable("wss://example.org/v1", "https:"));
  for (const a of ["ws://relay.example.org:4000/v1", "http://example.org", "", "javascript:alert(1)", "wss://a:b@example.org/", "wss://example.org/?x", "wss://example.org/#x"]) assert.ok(!reachable(a, "https:"), a);
  assert.ok(/^wss?:\/\/[a-z0-9.-]+(:\d+)?\/v1$/.test(MEETING));
  assert.ok(FINDER === "" || /^[a-z0-9.-]+:\d+$/.test(FINDER));
});

await test("where: the desktop's meeting point, and a published page that our own lets in", () => {
  const settings = readFileSync(new URL("../settings.h", import.meta.url), "utf8"), wrangler = readFileSync(new URL("../meeting/wrangler.toml", import.meta.url), "utf8");
  assert.equal(settings.match(/^inline const QString kMeeting = QStringLiteral\("([^"]+)"\);$/m)?.[1], MEETING, "kMeeting");
  const page = settings.match(/^inline const QString kPage = (?:QString\(\)|QStringLiteral\("([^"]+)"\));$/m);
  assert.ok(page, "kPage");
  const pages = wrangler.match(/^PAGES = "([^"]*)"$/m)[1].split(" "), domain = wrangler.match(/^routes = \[\{ pattern = "([a-z0-9.-]+)", custom_domain = true \}\]$/m)?.[1];
  assert.ok(pages.every((p) => new URL(p).origin === p && p.startsWith("https://")), "PAGES");
  if (!page[1]) return;   // (not published: nothing speaks of it)
  assert.match(page[1], /^https:\/\/[a-z0-9.-]+\/help\.html$/);
  assert.ok(reachable(MEETING, "https:"), "a page with a lock can reach MEETING");
  if (new URL(MEETING).host === domain) assert.ok(pages.includes(new URL(page[1]).origin), "PAGES lets kPage in");
});

await test("the page: a strict policy, nothing inline, nothing from elsewhere, nothing kept", () => {
  const html = text("help.html"), policy = html.match(/http-equiv="Content-Security-Policy"\s+content="([^"]*)"/)[1];
  for (const part of ["default-src 'none'", "script-src 'self';", "style-src 'self'", "connect-src 'self' {{meeting_point}}", "base-uri 'none'", "form-action 'none'"]) assert.ok(policy.includes(part), part);
  assert.ok(!policy.includes("unsafe-inline") && !policy.includes("*"));
  assert.ok(/<meta name="referrer" content="no-referrer">/.test(html));
  assert.ok(!/ style="/.test(html) && !/ on[a-z]+="/.test(html) && !/<script(?![^>]* src=)/.test(html) && !/<style/.test(html));
  for (const [, a] of html.matchAll(/(?:src|href)="([^"]*)"/g)) assert.ok(!/^(https?:)?\/\//.test(a), a);
  for (const f of readdirSync(site + "help").filter((f) => f.endsWith(".js") && f !== "tweetnacl.js")) {
    const js = text("help/" + f);
    assert.ok(!/innerHTML|outerHTML|insertAdjacentHTML|document\.write|localStorage|sessionStorage|indexedDB|document\.cookie|\beval\(|new Function/.test(js), f);
    for (const [a] of js.matchAll(/\b(?:https?|wss?):\/\/[^\s"'`)]+/g)) assert.ok(f === "where.js" || a.startsWith("http://www.w3.org/"), f + ": " + a);
  }
});

await test("every language: every text, with its places to fill in, and its pictures", async () => {
  // (as the site has them: website/build.py puts the pictures' names in)
  const out = mkdtempSync(join(tmpdir(), "zirah-page-"));
  try {
    execFileSync("python3", [site + "build.py", "--offline", "--help-page", "--out", out], { stdio: ["ignore", "ignore", "pipe"] });
    const at = (f) => readFileSync(join(out, "help", f), "utf8"), real = globalThis.fetch, t = TEXTS.en;
    assert.deepEqual(readdirSync(join(out, "help/words")).sort(), LANGUAGES.map((l) => l + ".json").sort());
    const places = (x) => [...new Set(x.match(/%[1-9]/g) ?? [])].sort().join();
    try {
      globalThis.fetch = async (u) => new Response(at("words/" + String(u).split("/").at(-1)));
      for (const l of LANGUAGES) {
        const { texts } = JSON.parse(at(`words/${l}.json`));
        // (these two are for a page that isn't published)
        assert.deepEqual(Object.keys(t).filter((k) => !texts[k]), ["cantReach", "cantReachText"], l);
        for (const [k, v] of Object.entries(texts)) {
          assert.equal(places(v), places(t[k] ?? "?"), `${l} ${k}`);
          assert.ok(!/[<>{}]/.test(v) && v === v.trim(), `${l} ${k}`);
        }
        await learn(l);
        assert.equal(say("title"), texts.title);
        assert.equal(spoken.dir, ["ar", "ps", "ur"].includes(l) ? "rtl" : "ltr");
        // Every picture can be typed by its name there, and by its English one; in a link by its id
        const there = readPictures(list, spoken.names, spoken.lang);
        for (const p of there) assert.equal(exactly(there, p.name)?.id, p.id, `${l} ${p.name}`);
        for (const p of pictures) assert.equal(exactly(there, p.name)?.id, there.find((x) => x.key === p.key)?.id ?? p.id, `${l} ${p.name}`);
        for (const p of pictures) assert.equal(wholeCode(there, `7-${p.id}-${p.id}-${p.id}`)?.pictures[2], p.id, `${l} ${p.id}`);
        const [a, b, c] = [there[rnd(256)], there[rnd(256)], there[rnd(256)]];
        assert.deepEqual(wholeCode(there, `42 ${a.name}, ${b.name}, ${c.name}`), { number: "42", pictures: [a.id, b.id, c.id] }, `${l} ${a.name}, ${b.name}, ${c.name}`);
      }
    } finally { globalThis.fetch = real; }
  } finally { rmSync(out, { recursive: true, force: true }); }
});

await test("the browser's language, or the nearest there is", () => {
  for (const [wanted, l] of [[["sv-SE", "en"], "sv"], [["en-GB", "sv"], "en"], [["pt-BR"], "pt_BR"], [["pt-PT"], "pt"], [["pt"], "pt"], [["no"], "nb"], [["nn-NO"], "nb"], [["zh-Hans-CN"], "zh_CN"], [["zh-TW"], "zh_CN"], [["tl"], "fil"], [["ja", "de-AT"], "de"], [["ja"], "en"], [[], "en"], [undefined, "en"], [["", "../../x", "constructor"], "en"]])
    assert.equal(pick(wanted), l, String(wanted));
});

await test("every text there is, and every one there is is used", () => {
  const html = text("help.html"), js = text("help/help.js") + text("help/screen.js"), t = TEXTS.en;
  for (const [, k] of html.matchAll(/data-t="([^"]*)"/g)) assert.ok(t[k], k);
  for (const why of ["nobody", "used", "wrong", "refused", "unreachable", "blocked", "lost", "bye", "sentaway", "rubbish", "setup", "left"]) assert.ok(t["over_" + why] && t["over_" + why + "Text"], why);
  for (const k of Object.keys(t)) assert.ok(k.startsWith("over_") || html.includes('"' + k + '"') || js.includes('"' + k) || js.includes('"' + k.replace(/(Text|Title)$/, "") + '"'), k + " isn't used");
});

console.log(failed ? `\n${failed} of ${count} FAILED` : `\nall ${count} pass`);
process.exit(failed ? 1 : 0);
