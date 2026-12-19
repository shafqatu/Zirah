// SPDX-License-Identifier: GPL-3.0-or-later
// The help page: a friend without Ferrix types the code here and helps from any
// browser ("Get help from a friend", src/friend/CONTRACT.md). It keeps nothing
// (no cookies, no storage), and talks to three places only: the website it came
// from, the meeting point (where.js) and the friend's computer.
//
//   texts.js   every word; words/ has the other languages
//   where.js   the meeting point's and the finder's address
//   code.js    the code and its pictures       rules.js   what the two may say
//   mailbox.js the meeting point               proof.js   the desktop's proof, with tweetnacl.js
//   visit.js   one visit, from start to end    screen.js  their screen   keys.js  the keyboard
import { digits, exactly, leading, matching, readPictures, spelled, wholeCode } from "./code.js";
import { Ahead, where } from "./mailbox.js";
import { MAX_FILE, fileName, goodName } from "./rules.js";
import { Screen } from "./screen.js";
import { learn, say as text, spoken } from "./texts.js";
import { Visit } from "./visit.js";
import { FINDER, MEETING, reachable } from "./where.js";

const $ = (id) => document.getElementById(id);
const SVG = "http://www.w3.org/2000/svg";
const mac = /Mac|iPhone|iPad/.test(navigator.platform);
const touch = matchMedia("(hover: none) and (pointer: coarse)").matches;
const clean = (name) => name.replace(/\p{Zs}+/gu, " ").trim();

// ---- pages: type, wait, over, live

function turnTo(page, head) {
  for (const id of ["type", "wait", "over", "live"]) $(id).hidden = id !== page;
  document.body.classList.toggle("live", page === "live");
  document.title = (page === "live" ? $("whose").textContent + " · " : "") + text("title") + " · Ferrix";
  if (head) {
    window.scrollTo(0, 0);
    $(head).focus({ preventScroll: true });
  }
}

/** The form is off, and why. */
export function shut(why) {
  $("notice").hidden = false;
  $("notice").firstElementChild.textContent = text(why);
  $("notice").lastElementChild.textContent = text(why + "Text");
  $("fields").disabled = true;
  $("panel").hidden = true;
}

// ---- the code

let pictures = [];
const code = { number: "", pictures: ["", "", ""] };
const slots = [...document.querySelectorAll(".slot.picture")];
const names = ["picture1", "picture2", "picture3"];
let now = 0;        // the tile that the next picture goes to
let marked = null;  // the picture that Enter takes

function drawing(p) {
  const svg = document.createElementNS(SVG, "svg");
  svg.setAttribute("viewBox", "0 0 100 100");
  svg.setAttribute("aria-hidden", "true");
  svg.classList.add("pic");
  svg.style.setProperty("--hue", p.hue);
  for (const part of ["b", "a", "c"]) {
    if (!p[part]) continue;
    const d = document.createElementNS(SVG, "path");
    d.setAttribute("d", p[part]);
    d.classList.add(part);
    svg.append(d);
  }
  return svg;
}

const free = () => code.pictures.indexOf("");

function showNumber() {
  const tile = $("number").parentElement;
  tile.classList.toggle("full", code.number !== "");
  tile.dataset.long = String(code.number.length);
  if ($("number").value !== code.number) $("number").value = code.number;
}

function showTile(i) {
  const p = pictures.find((x) => x.id === code.pictures[i]), tile = slots[i];
  tile.classList.toggle("full", Boolean(p));
  tile.classList.toggle("now", !p && i === now && free() >= 0 && code.number !== "");
  const input = tile.querySelector("input"), button = tile.querySelector("button");
  input.hidden = Boolean(p);
  button.hidden = !p;
  button.replaceChildren();
  if (!p) return;
  input.value = "";
  const name = document.createElement("span");
  name.textContent = p.name;
  tile.style.setProperty("--hue", p.hue);
  button.append(drawing(p), name);
  button.setAttribute("aria-label", text("change", p.name, text(names[i])));
}

function showTiles() {
  if (free() >= 0 && code.pictures[now]) now = free();
  slots.forEach((_, i) => showTile(i));
  $("panel").hidden = free() < 0;
  getReady();
}

function mark(option) {
  if (marked) marked.setAttribute("aria-selected", "false");
  marked = option;
  for (const s of slots) s.querySelector("input").removeAttribute("aria-activedescendant");
  if (!option) return;
  option.setAttribute("aria-selected", "true");
  slots[now].querySelector("input").setAttribute("aria-activedescendant", option.id);
  const box = $("pics"), top = option.offsetTop - box.offsetTop;
  if (top < box.scrollTop) box.scrollTop = top - 4;
  else if (top + option.offsetHeight > box.scrollTop + box.clientHeight) box.scrollTop = top + option.offsetHeight - box.clientHeight + 4;
}

const options = new Map();   // id → its tile among the 256
function filter(typed) {
  const found = matching(pictures, typed);
  $("pics").replaceChildren(...found.map((p) => options.get(p.id)));
  $("pics").scrollTop = 0;
  $("found").textContent = !typed.trim() ? text("picturesAll") : found.length === 0 ? text("picturesNone") : found.length === 1 ? text("picturesOne") : text("picturesSome", found.length);
  mark(typed.trim() && found.length ? options.get(found[0].id) : null);
  return found;
}

/** A picture for the tile that's next. byHand: picked with a finger, so no keyboard should come up. */
function take(id, byHand) {
  const at = code.pictures[now] ? free() : now;
  if (at < 0) return;
  code.pictures[at] = id;
  slots[at].querySelector("input").value = "";
  now = Math.max(0, code.pictures.indexOf("", at) >= 0 ? code.pictures.indexOf("", at) : free());
  showTiles();
  filter("");
  complain("");
  if (byHand) return;
  if (free() >= 0) slots[now].querySelector("input").focus();
  else if (!code.number) $("number").focus();
  else (goodName(clean($("me").value)) ? $("ask") : $("me")).focus();
}

function takeAll(words) {
  const whole = wholeCode(pictures, words) ?? (code.number ? wholeCode(pictures, code.number + " " + words) : null);
  if (!whole) return false;
  code.number = whole.number;
  code.pictures = whole.pictures;
  showNumber();
  showTiles();
  filter("");
  complain("");
  (goodName(clean($("me").value)) ? $("ask") : $("me")).focus();
  return true;
}

function typedNumber() {
  const value = $("number").value;
  if (takeAll(value)) return;
  code.number = digits(value).slice(0, 6);
  // "42 tea": what comes after the number is the first picture's name
  const rest = value.replace(/^[^\p{L}]*/u, "");
  const go = code.number && /\d\s+$/u.test(value);
  showNumber();
  showTiles();
  complain("");
  if ((!rest && !go) || free() < 0) return;
  now = free();
  const input = slots[now].querySelector("input");
  input.focus();
  if (rest) {
    input.value = rest;
    typedPicture(now);
  }
}

function typedPicture(i) {
  const input = slots[i].querySelector("input"), value = input.value;
  now = i;
  if (takeAll(value)) return;
  // "teapot ", "teapot lantern an": whole names, and the start of the next
  const { ids, rest } = leading(pictures, value);
  for (const id of ids) take(id);
  if (ids.length && rest && free() >= 0) {
    const next = slots[now].querySelector("input");
    next.value = rest;
    filter(rest);
  }
  if (ids.length) return;
  // Typed to the end, and nothing else it could be
  const found = filter(value), one = exactly(pictures, value);
  if (one && found.length === 1) take(one.id);
}

function onPictureKey(e, i) {
  if (e.isComposing) return;
  const all = [...$("pics").children], at = all.indexOf(marked);
  const wide = Math.max(1, all.filter((o) => o.offsetTop === all[0]?.offsetTop).length);
  const step = { ArrowDown: at < 0 ? 1 : wide, ArrowUp: -wide }[e.key];
  if (step && all.length) {
    e.preventDefault();
    mark(all[Math.min(all.length - 1, Math.max(0, at + step))]);
  } else if ((e.key === "ArrowRight" || e.key === "ArrowLeft") && marked && e.target.selectionEnd === e.target.value.length && e.target.selectionStart === e.target.selectionEnd) {
    e.preventDefault();
    mark(all[Math.min(all.length - 1, Math.max(0, at + (e.key === "ArrowRight" ? 1 : -1)))]);
  } else if (e.key === "Enter" && marked) {
    e.preventDefault();
    take(marked.id.slice(4));
  } else if (e.key === "Escape") {
    e.target.value = "";
    filter("");
  } else if (e.key === "Backspace" && !e.target.value) {
    e.preventDefault();
    if (i === 0) $("number").focus();
    else drop(i - 1);
  }
}

function drop(i) {
  code.pictures[i] = "";
  now = i;
  showTiles();
  filter("");
  slots[i].querySelector("input").focus();
}

function startOver() {
  $("notice").hidden = true;
  code.number = "";
  code.pictures = ["", "", ""];
  now = 0;
  showNumber();
  showTiles();
  filter("");
}

function complain(why) { $("me-why").textContent = text(why || "askWhy"); $("me-why").classList.toggle("muted", !why); }

function makeForm() {
  $("number").setAttribute("aria-label", text("number"));
  $("number").placeholder = text("number");
  $("number").addEventListener("input", typedNumber);
  slots.forEach((tile, i) => {
    const input = document.createElement("input"), button = document.createElement("button");
    Object.assign(input, { type: "text", autocomplete: "off", spellcheck: false, placeholder: text(names[i]) });
    for (const [k, v] of Object.entries({ role: "combobox", "aria-label": text(names[i]), "aria-autocomplete": "list", "aria-controls": "pics", "aria-expanded": "true", autocapitalize: "none", autocorrect: "off", enterkeyhint: "next" })) input.setAttribute(k, v);
    input.addEventListener("input", () => typedPicture(i));
    input.addEventListener("keydown", (e) => onPictureKey(e, i));
    input.addEventListener("focus", () => { if (now !== i) { now = i; showTiles(); } filter(input.value); });
    // Left with a whole name in it: that was meant
    input.addEventListener("blur", (e) => {
      const one = exactly(pictures, input.value);
      if (one && !code.pictures[i] && !$("pics").contains(e.relatedTarget)) { now = i; take(one.id, true); }
    });
    button.type = "button";
    button.addEventListener("click", () => drop(i));
    tile.append(button, input);
  });
  for (const p of pictures) {
    const o = document.createElement("div"), name = document.createElement("span");
    o.id = "pic-" + p.id;
    o.setAttribute("role", "option");
    o.setAttribute("aria-selected", "false");
    name.textContent = p.name;
    o.append(drawing(p), name);
    options.set(p.id, o);
  }
  // (a mouse press there leaves the typing where it is)
  $("pics").addEventListener("mousedown", (e) => e.preventDefault());
  $("pics").addEventListener("click", (e) => {
    const o = e.target.closest("[role=option]");
    if (o) take(o.id.slice(4), e.pointerType !== "mouse");
  });
  $("type").addEventListener("paste", (e) => { if (e.target !== $("me") && takeAll(e.clipboardData?.getData("text") ?? "")) e.preventDefault(); });
  $("type").addEventListener("submit", (e) => { e.preventDefault(); ask(); });
  $("me").addEventListener("input", () => complain(""));
  showNumber();
  showTiles();
  filter("");
}

// ---- one visit

let visit = null, screen = null, name = "", in_ = false, may = "see", asking = false, paused = false, shaky = false;
let useUntil = 0, clockTimer = 0, hintTimer = 0, toastTimer = 0, sending = null, fileId = 0;

function ask() {
  const me = clean($("me").value);
  if (!code.number) { complain("needNumber"); return $("number").focus(); }
  if (free() >= 0) { complain("needPicture"); return slots[now = free()].querySelector("input").focus(); }
  if (!goodName(me)) { complain("needName"); return $("me").focus(); }
  begin(spelled(code), me);
}

// The way to the meeting point is made while the name is typed: the line is there when it's
// needed. It says nothing yet, and goes after a minute without a question.
let ahead = null, aheadTimer = 0, soon = 0;
function getReady() {
  clearTimeout(soon);
  soon = setTimeout(goAhead, 200);   // (the number may still be growing)
}
function goAhead() {
  const address = code.number && free() < 0 && !visit ? where(MEETING, code.number) : "";
  if (ahead?.ws && ahead.address === address) return;
  clearTimeout(aheadTimer);
  ahead?.drop();
  ahead = null;
  if (!address || !reachable(MEETING, location.protocol)) return;
  ahead = new Ahead(address);
  aheadTimer = setTimeout(() => ahead?.drop(), 60000);
}

function begin(whole, me) {
  name = "";
  in_ = asking = paused = shaky = false;
  may = "see";
  step(1, "looking", "lookingText");
  turnTo("wait", "wait-h");
  clearTimeout(aheadTimer);
  clearTimeout(soon);
  const mine = ahead;
  ahead = null;
  const real = visit = new Visit({ code: whole, name: me, meeting: MEETING, finder: FINDER, ahead: mine, on: (what, detail) => { if (visit === real || what === "over") heard(what, detail, real, me); } });
}

function step(n, head, under) {
  $("wait-h").textContent = text(head, name);
  $("wait-p").textContent = text(under, name);
  [...document.querySelectorAll(".track li")].forEach((li, i) => {
    li.className = i + 1 < n ? "done" : i + 1 === n ? "now" : "";
    if (i + 1 === n) li.setAttribute("aria-current", "step");
    else li.removeAttribute("aria-current");
  });
}

let picture = null;
function heard(what, detail, from, me) {
  switch (what) {
    case "trying": return void ($("wait-p").textContent = text("trying"));
    case "proved":
      name = detail;
      return step(3, "proved", "provedText");
    case "linked": return step(3, "door", "doorText");
    case "picture":
      picture = detail;
      return screen?.show(detail);
    case "said": return said(detail, me);
    case "shaky": case "steady":
      shaky = what === "shaky";
      return status();
    case "over":
      if (visit !== from) return;
      visit = null;
      return over(detail, Boolean(from.other));
  }
}

function said(m, me) {
  if (m.t === "hello") {
    if (in_) return;
    in_ = true;
    name = m.s;
    may = m.may;
    enter(me);
    return;
  }
  if (!in_) return;
  switch (m.t) {
    case "may": {
      const was = may;
      asking = false;
      if (m.may === "no") toast(text("noUse", name));
      else {
        may = m.may;
        if (was === "use" && may !== "use") toast(text("noLonger", name));
        else if (was !== may) toast(text({ see: "nowSee", point: "nowPoint", use: "nowUse" }[may], name));
        useUntil = may === "use" ? performance.now() + (m.len ?? 600) * 1000 : 0;
        screen.setMay(may);
        hint("");
        if (may === "use" && was !== "use") hint(text(touch ? "touchHint" : mac ? "keysHintMac" : "keysHint", name), 9000);
      }
      return tools();
    }
    case "paused":
      paused = m.on;
      $("veil").hidden = !paused;
      $("veil").querySelector("b").textContent = text("paused", name);
      $("veil").querySelector("span").textContent = text("pausedText");
      screen.setPaused(paused);
      return tools();
    case "covered": return screen.setCovered(m.r);
    case "size": return void ($("video").videoWidth || screen.setSize(m.x, m.y));
    case "clear":
      if (screen.list.length) toast(text("cleared", name));
      return screen.wipe();
    case "file-yes": return fileYes(m.id);
    case "file-no": return fileEnd(m.id, "fileNo");
    case "file-done": return fileEnd(m.id, "fileDone");
  }
}

function enter(me) {
  $("whose").textContent = text("whose", name);
  turnTo("live", "whose");
  const parts = Object.fromEntries(["stage", "picture", "video", "covers", "marks", "notes", "arrow", "writer", "words", "unwrite"].map((id) => [id, $(id)]));
  screen = new Screen(parts, { say: (m) => visit?.say(m), me, mac });
  screen.changed = (n) => { $("clear").hidden = n === 0; };
  screen.out = () => $("use").focus();
  $("clear").hidden = true;
  $("veil").hidden = $("file").hidden = $("hint").hidden = $("toast").hidden = true;
  screen.setName(name);
  screen.setMay(may);
  if (may === "use") useUntil = performance.now() + 600000;
  screen.layout();
  if (picture) screen.show(picture);
  visit.say({ t: "look" });
  tools();
}

// What the tools and the line above say
function tools() {
  if (!screen) return;
  for (const b of document.querySelectorAll("#tools [data-tool]")) {
    const tool = b.dataset.tool;
    b.setAttribute("aria-pressed", String(may !== "see" && screen.tool === tool));
    b.disabled = paused || (tool === "use" ? asking : may === "see");
  }
  $("use").lastElementChild.textContent = text(may === "use" ? "use" : asking ? "askingUse" : "askUse");
  $("send").disabled = Boolean(sending?.busy);
  $("give").hidden = may !== "use";
  $("hint").hidden = $("hint").hidden || paused;
  status();
}

function status() {
  if (!screen) return;
  clearTimeout(clockTimer);
  const s = $("state");
  s.className = paused || shaky ? "off" : may === "use" ? "using" : "";
  const left = Math.max(0, Math.round((useUntil - performance.now()) / 1000));
  s.textContent = paused ? text("pausedState") : shaky ? text("shaky") : may === "use" ? text("mayUse", Math.floor(left / 60) + ":" + String(left % 60).padStart(2, "0")) : text(may === "see" ? "maySee" : "mayPoint");
  // (a screen reader shouldn't hear every second)
  s.setAttribute("aria-live", may === "use" && !paused && !shaky ? "off" : "polite");
  if (may === "use" && left > 0) clockTimer = setTimeout(status, 1000);
}

function hint(words, ms) {
  clearTimeout(hintTimer);
  $("hint").textContent = words;
  $("hint").hidden = !words;
  if (words && ms) hintTimer = setTimeout(() => { $("hint").hidden = true; }, ms);
}
function toast(words) {
  clearTimeout(toastTimer);
  $("toast").textContent = words;
  $("toast").hidden = false;
  toastTimer = setTimeout(() => { $("toast").hidden = true; }, 5000);
}

// ---- a file

function showFile() {
  $("file").hidden = !sending;
  if (!sending) return;
  $("file").querySelector("b").textContent = sending.name;
  $("file").querySelector("span").textContent = text(sending.state, name);
  $("file").querySelector("u").style.width = sending.part * 100 + "%";
  $("unsend").textContent = text(sending.busy ? "fileStop" : "fileClose");
}

function offer(file) {
  if (!file || !in_ || !visit || sending?.busy) return;
  if (!file.size) return toast(text("fileEmpty"));
  if (file.size > MAX_FILE) return toast(text("fileLarge", file.name));
  clearTimeout(sending?.timer);
  const id = ++fileId, called = fileName(file.name, fileName(text("fileFrom", clean($("me").value)), "file"));
  sending = { id, file, name: called, state: "fileAsking", part: 0, busy: true };
  visit.say({ t: "file", id, s: called, len: file.size });
  showFile();
  tools();
}

async function fileYes(id) {
  const s = sending, v = visit;
  if (!s || s.id !== id || s.state !== "fileAsking") return;
  s.state = "fileGoing";
  showFile();
  const all = await v.send(s.file, (part) => { s.part = part; if (sending === s) showFile(); }, () => sending !== s || !s.busy);
  if (sending !== s || !s.busy || visit !== v) return;
  if (all) v.say({ t: "file-end", id });
  else {
    v.say({ t: "file-off", id });
    fileEnd(id, "fileLost");
  }
}

function fileEnd(id, state) {
  const s = sending;
  if (!s || s.id !== id || !s.busy) return;
  Object.assign(s, { state, busy: false, part: state === "fileDone" ? 1 : s.part, file: null });
  s.timer = setTimeout(() => { if (sending === s) { sending = null; showFile(); } }, 8000);
  showFile();
  tools();
}

function unsend() {
  const s = sending;
  if (!s) return;
  clearTimeout(s.timer);
  sending = null;
  if (s.busy) visit?.say({ t: "file-off", id: s.id });
  showFile();
  tools();
}

// ---- the end

export function over(why, met = false, number = code.number) {
  for (const t of [clockTimer, hintTimer, toastTimer]) clearTimeout(t);
  if (screen) screen.end();
  screen = picture = null;
  if (sending) { clearTimeout(sending.timer); sending = null; }
  // A goodbye before being let in: they said no
  const what = why === "bye" && !in_ ? "sentaway" : why === "left" && !in_ ? "" : why;
  in_ = false;
  // The code is dead, unless nobody was there to use it up
  const alive = why === "unreachable" || why === "refused" || why === "nobody" || why === "setup";
  if (!what) {   // cancelled on the way
    if (met) startOver();   // (the code was tried: it's dead)
    return turnTo("type");
  }
  $("over-h").textContent = text("over_" + what, name, number);
  $("over-p").textContent = text("over_" + what + "Text", name, number);
  $("ways").hidden = what !== "blocked";
  $("again").textContent = text(alive ? "again" : "another");
  $("again").dataset.keep = alive ? "yes" : "";
  $("anew").hidden = !alive;
  if (!alive) startOver();
  turnTo("over", "over-h");
}

function leave() {
  // (its own "over" says the rest)
  if (visit) visit.leave();
}

function listen() {
  $("cancel").addEventListener("click", leave);
  $("leave").addEventListener("click", leave);
  $("again").addEventListener("click", () => {
    if ($("again").dataset.keep) return ask();
    turnTo("type");
    $("number").focus();
  });
  $("anew").addEventListener("click", () => { startOver(); turnTo("type"); $("number").focus(); });
  for (const b of document.querySelectorAll("#tools [data-tool]"))
    b.addEventListener("click", () => {
      if (!screen) return;
      const tool = b.dataset.tool;
      if (tool === "use" && may !== "use") {
        if (visit?.say({ t: "ask" })) asking = true;
      } else {
        screen.setTool(tool);
        hint(tool === "note" ? text("noteHint") : tool === "use" ? text(touch ? "touchHint" : mac ? "keysHintMac" : "keysHint", name) : "", 5000);
      }
      tools();
    });
  $("give").addEventListener("click", () => { screen?.letGo(); visit?.say({ t: "give" }); });
  $("clear").addEventListener("click", () => { visit?.say({ t: "clear" }); screen?.wipe(); });
  $("send").addEventListener("click", () => $("pick").click());
  $("pick").addEventListener("change", () => { offer($("pick").files[0]); $("pick").value = ""; });
  $("unsend").addEventListener("click", unsend);
  // A file dropped on their screen is sent; anywhere else it mustn't open in place of this page
  for (const n of ["dragover", "drop"]) window.addEventListener(n, (e) => {
    if (!e.dataTransfer?.types.includes("Files")) return;
    e.preventDefault();
    if (n === "drop" && in_) offer(e.dataTransfer.files[0]);
  });
  // Leaving the page closes the mailbox and says goodbye
  window.addEventListener("pagehide", () => { visit?.leave(true); ahead?.drop(); });
  window.addEventListener("hashchange", fromLink);
}

/** A friend's link has the code behind its "#", which browsers keep to themselves: it isn't sent to
 *  the website. It goes out of the address line at once, and so out of the browser's list of pages. */
function fromLink() {
  const words = location.hash.slice(1);
  if (!words) return;
  history.replaceState(null, "", location.pathname + location.search);
  if (visit || !wholeCode(pictures, words) || !takeAll(words)) return;
  $("notice").hidden = false;
  $("notice").classList.add("good");
  $("notice").firstElementChild.textContent = text("sent");
  $("notice").lastElementChild.textContent = text("sentText");
  $("me").focus();
}

async function start() {
  const drawn = fetch(new URL("pictures.json", import.meta.url));
  drawn.catch(() => {});   // (said below)
  await learn();
  document.documentElement.lang = spoken.lang;
  document.documentElement.dir = spoken.dir;
  for (const e of document.querySelectorAll("[data-t]")) e.textContent = text(e.dataset.t);
  if (window.top !== window.self) { turnTo("type"); return shut("cantFrame"); }
  turnTo("type");
  if (!globalThis.RTCPeerConnection || !globalThis.WebSocket) return shut("cantBrowser");
  try {
    const answer = await drawn;
    if (!answer.ok) throw new Error("pictures.json: " + answer.status);
    pictures = readPictures(await answer.json(), spoken.names, spoken.lang);
  } catch { return shut("cantLoad"); }
  makeForm();
  listen();
  if (!reachable(MEETING, location.protocol)) return shut("cantReach");
  if (location.hash) return fromLink();
  if (!matchMedia("(pointer: coarse)").matches) $("number").focus({ preventScroll: true });
}
await start();
