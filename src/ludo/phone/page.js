// SPDX-License-Identifier: GPL-3.0-or-later
// Ludo's page for phones and other browsers. The host's computer serves it on
// the Wi-Fi (plain HTTP, so this page says what others on the Wi-Fi could
// read); it sends only a first name, moves and reactions. The host rolls
// every dice and checks every move: this page only asks.
"use strict";
(function () {
  const $ = (id) => document.getElementById(id);
  const NS = "http://www.w3.org/2000/svg";
  let W = {};            // the host's words, in the host's language
  const t = (s, ...a) => { let x = W[s] || s; a.forEach((v, i) => { x = x.split("%" + (i + 1)).join(String(v)); }); return x; };
  const KEY = "ludo:" + location.host;   // this browser's seat, for coming back
  let me = null;         // { id } from the host
  let view = null;       // what the host last said
  let seat = -1;
  let version = 0;
  let polling = false;
  let failures = 0;
  let hostName = "";
  // "Roll all your 6s first": the turn's rolls are used in any order; the one
  // the next move uses (an index into the state's rolls)
  let pick = 0;
  let rollsSeen = "";

  // ---- the board's geometry (as Zirah's Ludo draws it) ----
  const TRACK = (() => {
    const t = [];
    for (let c = 0; c < 6; ++c) t.push([6, c]);
    for (let r = 5; r >= 0; --r) t.push([r, 6]);
    t.push([0, 7]);
    for (let r = 0; r < 6; ++r) t.push([r, 8]);
    for (let c = 9; c < 15; ++c) t.push([6, c]);
    t.push([7, 14]);
    for (let c = 14; c > 8; --c) t.push([8, c]);
    for (let r = 9; r < 15; ++r) t.push([r, 8]);
    t.push([14, 7]);
    for (let r = 14; r > 8; --r) t.push([r, 6]);
    for (let c = 5; c >= 0; --c) t.push([8, c]);
    t.push([7, 0]);
    return t;
  })();
  const START = [1, 14, 27, 40], STARS = [9, 22, 35, 48];
  const YARD = [[0, 0], [0, 9], [9, 9], [9, 0]];
  const SPOTS = [[75, 75], [165, 75], [75, 165], [165, 165]];
  const COLOURS = ["Red", "Green", "Yellow", "Blue"];
  const lane = (c, s) => c === 0 ? [7, s] : c === 1 ? [s, 7] : c === 2 ? [7, 14 - s] : [14 - s, 7];
  function where(c, piece, place) {
    if (place < 0) { const y = YARD[c], s = SPOTS[piece % 4]; return { x: y[1] * 40 + s[0], y: y[0] * 40 + s[1] }; }
    if (place <= 50) { const rc = TRACK[(START[c] + place) % 52]; return { x: rc[1] * 40 + 20, y: rc[0] * 40 + 20 }; }
    if (place <= 55) { const rc = lane(c, place - 50); return { x: rc[1] * 40 + 20, y: rc[0] * 40 + 20 }; }
    const hg = [[-24, -46], [0, -46], [24, -46], [0, -24]], p = hg[piece % 4];
    let dx = p[0], dy = p[1];
    if (c === 0) { dx = p[1]; dy = -p[0]; } else if (c === 2) { dx = -p[1]; dy = p[0]; } else if (c === 3) { dx = -p[0]; dy = -p[1]; }
    return { x: 300 + dx, y: 300 + dy, home: true };
  }
  function el(name, attrs, parent) {
    const e = document.createElementNS(NS, name);
    for (const k in attrs) e.setAttribute(k, attrs[k]);
    if (parent) parent.appendChild(e);
    return e;
  }
  // Each colour's shape: red a circle, green a square, yellow a triangle, blue a diamond
  function glyph(c, x, y, s, cls, parent) {
    if (c === 0) return el("circle", { cx: x, cy: y, r: s * 0.5, class: cls }, parent);
    if (c === 1) return el("rect", { x: x - s * 0.44, y: y - s * 0.44, width: s * 0.88, height: s * 0.88, class: cls }, parent);
    if (c === 2) return el("path", { d: `M${x} ${y - s * 0.6}L${x + s * 0.6} ${y + s * 0.44}L${x - s * 0.6} ${y + s * 0.44}z`, class: cls }, parent);
    return el("path", { d: `M${x} ${y - s * 0.66}L${x + s * 0.54} ${y}L${x} ${y + s * 0.66}L${x - s * 0.54} ${y}z`, class: cls }, parent);
  }
  function token(c, x, y, r, parent) {
    const g = el("g", {}, parent);
    el("circle", { cx: x, cy: y + r / 6, r: r, class: "shade" }, g);
    el("circle", { cx: x, cy: y, r: r, class: "tok c" + c }, g);
    glyph(c, x, y, r, "glyph" + (c === 2 ? " y" : ""), g);
    return g;
  }
  function mini(c) {
    const s = el("svg", { viewBox: "0 0 40 40", "aria-hidden": "true" });
    token(c, 20, 19, 15, s);
    return s;
  }
  function drawBoard(svg, st, mine) {
    while (svg.firstChild) svg.removeChild(svg.firstChild);
    el("rect", { width: 600, height: 600, rx: 16, class: "bd" }, svg);
    YARD.forEach((y, c) => {
      el("rect", { x: y[1] * 40, y: y[0] * 40, width: 240, height: 240, class: "c" + c }, svg);
      el("rect", { x: y[1] * 40 + 30, y: y[0] * 40 + 30, width: 180, height: 180, rx: 14, class: "inner" }, svg);
      SPOTS.forEach((s) => el("circle", { cx: y[1] * 40 + s[0], cy: y[0] * 40 + s[1], r: 24, class: "s" + c }, svg));
    });
    TRACK.forEach((rc, i) => {
      const own = START.indexOf(i);
      el("rect", { x: rc[1] * 40, y: rc[0] * 40, width: 40, height: 40, class: own >= 0 ? "l" + own : "cell" }, svg);
    });
    for (let c = 0; c < 4; ++c)
      for (let s = 1; s <= 5; ++s) {
        const rc = lane(c, s);
        el("rect", { x: rc[1] * 40, y: rc[0] * 40, width: 40, height: 40, class: "l" + c }, svg);
        glyph(c, rc[1] * 40 + 20, rc[0] * 40 + 20, 11, "lg" + (c === 2 ? " y" : ""), svg);
      }
    STARS.forEach((i) => {
      const cx = TRACK[i][1] * 40 + 20, cy = TRACK[i][0] * 40 + 20;
      let d = "";
      for (let k = 0; k < 10; ++k) {
        const a = -Math.PI / 2 + k * Math.PI / 5, r = k % 2 ? 4.8 : 11.5;
        d += (k ? "L" : "M") + (cx + r * Math.cos(a)).toFixed(1) + " " + (cy + r * Math.sin(a)).toFixed(1);
      }
      el("path", { d: d + "z", class: "star" }, svg);
    });
    el("path", { d: "M240 240L240 360L300 300z", class: "c0" }, svg);
    el("path", { d: "M240 240L360 240L300 300z", class: "c1" }, svg);
    el("path", { d: "M360 240L360 360L300 300z", class: "c2" }, svg);
    el("path", { d: "M240 360L360 360L300 300z", class: "c3" }, svg);
    if (!st) return;
    const places = st.place || [], seats = st.seats || [], n = st.pieces || 4;
    // What the picked roll moves (from a host without rolls: its one dice's)
    const opt = (st.options || [])[pick];
    const movable = mine && st.phase === "move" ? ((opt ? opt.movable : st.movable) || []) : [];
    const targets = (opt ? opt.targets : st.targets) || [];
    // Where each move lands
    movable.forEach((p, i) => {
      const w = where(st.mover, p, targets[i]);
      if (!w.home) el("rect", { x: w.x - 18, y: w.y - 18, width: 36, height: 36, rx: 5, class: "target" }, svg);
    });
    // Pieces on one square stand side by side
    const groups = {};
    for (let c = 0; c < 4; ++c) {
      if (!seats[c] || seats[c].kind === "empty") continue;
      for (let p = 0; p < n; ++p) {
        const known = (places[c] || [])[p];
        const pl = known === undefined || known === null ? -1 : known;
        const w = where(c, p, pl);
        const k = pl < 0 || pl >= 56 ? c + "/" + p : Math.round(w.x) + "," + Math.round(w.y);
        (groups[k] = groups[k] || []).push({ c, p, w, pl });
      }
    }
    Object.values(groups).forEach((g) => g.forEach((it, k) => {
      const shift = g.length > 1 ? (k - (g.length - 1) / 2) * 10 : 0;
      const r = it.w.home ? 9.5 : g.length > 1 ? 12 : 15;
      const canMove = it.c === st.mover && movable.indexOf(it.p) >= 0;
      const tok = token(it.c, it.w.x + shift, it.w.y, r, svg);
      if (canMove) {
        el("circle", { cx: it.w.x + shift, cy: it.w.y, r: r + 5, class: "ring" }, tok);
        tok.setAttribute("class", "piece");
        tok.setAttribute("role", "button");
        tok.setAttribute("tabindex", "0");
        tok.setAttribute("aria-label", t("Move this piece"));
        // A bigger place to tap than the piece itself
        el("circle", { cx: it.w.x + shift, cy: it.w.y, r: 26, fill: "transparent" }, tok);
        // (left: the rolls this view has; the host refuses a move made in a view older than its last move)
        const go = () => act({ a: "move", piece: it.p, roll: (st.options || []).length ? pick : -1, left: (st.rolls || []).length });
        tok.addEventListener("click", go);
        tok.addEventListener("keydown", (e) => { if (e.key === "Enter" || e.key === " ") { e.preventDefault(); go(); } });
      }
    }));
    el("rect", { width: 600, height: 600, rx: 16, class: "frame" }, svg);
  }
  function pips(d, n) {
    while (d.firstChild) d.removeChild(d.firstChild);
    const at = { 1: [[50, 50]], 2: [[28, 28], [72, 72]], 3: [[28, 28], [50, 50], [72, 72]], 4: [[28, 28], [72, 28], [28, 72], [72, 72]],
                 5: [[28, 28], [72, 28], [50, 50], [28, 72], [72, 72]], 6: [[28, 26], [72, 26], [28, 50], [72, 50], [28, 74], [72, 74]] }[n] || [];
    at.forEach((p) => { const i = document.createElement("i"); i.style.left = p[0] + "%"; i.style.top = p[1] + "%"; d.appendChild(i); });
  }
  function drawDie(n) { pips($("die"), n); }
  // Two rolls or three: a dice each; a tap picks the one the next move uses
  function drawRolls(st, rolls, active, canUse) {
    const box = $("rolls");
    while (box.firstChild) box.removeChild(box.firstChild);
    box.classList.toggle("idle", !active);   // still rolling, or someone else's: shown, not faded
    rolls.forEach((n, i) => {
      const b = document.createElement("button");
      b.className = active && i === pick ? "picked" : "";
      b.disabled = !(active && canUse(i));
      b.setAttribute("aria-label", t("Move with the %1", n));
      if (active) b.setAttribute("aria-pressed", String(i === pick));
      const d = document.createElement("div");
      d.className = "die";
      pips(d, n);
      b.appendChild(d);
      b.addEventListener("click", () => { pick = i; if (view) show(view); });
      box.appendChild(b);
    });
  }

  // ---- talking to the host ----
  async function call(path, body) {
    const r = await fetch(path, body ? { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body), cache: "no-store" }
                                     : { cache: "no-store" });
    let o = {};
    try { o = await r.json(); } catch (e) { o = {}; }
    o.httpStatus = r.status;
    return o;
  }
  async function act(o) {
    if (!me) return;
    try {
      const v = await call("/api/act", Object.assign({ id: me.id }, o));
      if (v.httpStatus === 200) show(v);
    } catch (e) { /* the next poll says how things are */ }
  }
  async function poll() {
    if (polling || !me) return;
    polling = true;
    while (me) {
      try {
        const v = await call("/api/poll?id=" + encodeURIComponent(me.id) + "&v=" + version);
        failures = 0;
        if (!me) break;
        if (v.httpStatus === 404) { forget(); showJoin(t("The game doesn’t know this browser any more. Ask again.")); break; }
        if (v.httpStatus !== 200) { await sleep(2000); continue; }
        show(v);
        if (v.status === "left" || v.status === "no") break;
      } catch (e) {
        // The Wi-Fi dropped, or the host went away: keep trying for a while
        ++failures;
        $("sub").textContent = t("Lost the Wi-Fi: trying again…");
        await sleep(Math.min(10000, 1000 * failures));
        if (failures > 120) break;
      }
    }
    polling = false;
  }
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  function forget() { me = null; version = 0; try { localStorage.removeItem(KEY); } catch (e) { /* private mode */ } }

  // ---- what the page shows ----
  function whyText(w, host) {
    return ({ host: t("%1 said no this time.", host), taken: t("Someone else took that seat. Pick another."),
              started: t("The game has started: nobody new can join it."), closed: t("%1 isn’t letting people in now.", host),
              code: t("That code word isn’t right."), full: t("The game is full."), name: t("Give a first name first."),
              slow: t("Too many tries: wait a minute.") })[w] || t("The link to the game closed.");
  }
  function seatName(st, c) {
    const s = (st.seats || [])[c] || {};
    if (s.kind === "computer") return t("The computer");
    return s.name || t(COLOURS[c]);
  }
  // Who a seat's player is in a sentence: this phone's own ("you"), a
  // computer player, or someone by name
  function whoIn(st, c, you) {
    if (c === you) return "you";
    return ((st.seats || [])[c] || {}).kind === "computer" ? "computer" : "name";
  }
  // The last move, as the window's Last moves says it: the host's sentence
  // for the line and the players in it ("@lines", src/ludo/engine/lines.h),
  // %1 the one who acted, %2 whose piece went home (or the seat's colour)
  function lastMove(st, you) {
    const log = st.log || [];
    const l = log[log.length - 1];
    if (!l) return "";
    const other = l.k === "sent" && l.o !== undefined ? whoIn(st, l.o, you) : "name";
    return sentence(l.k, whoIn(st, l.c, you), other, seatName(st, l.c), l.k === "away" ? t(COLOURS[l.c]) : l.o !== undefined ? seatName(st, l.o) : "");
  }
  // The host's sentence for a kind of line and who is in it, with %1 and %2 filled in once
  function sentence(kind, who, other, one, two) {
    const s = (W["@lines"] || {})[kind + "/" + who + "/" + other];
    return s ? s.replace(/%([12])/g, (m, d) => (d === "1" ? one : two)) : "";
  }
  function only(id) { ["join", "wait", "play"].forEach((s) => { $(s).hidden = s !== id; }); }
  function drawSeats(room) {
    const box = $("seats");
    while (box.firstChild) box.removeChild(box.firstChild);
    (room.seats || []).forEach((s, c) => {
      const free = s.state === "free" || s.state === "computer";
      const b = document.createElement("button");
      b.className = "seat";
      b.setAttribute("role", "radio");
      b.setAttribute("aria-checked", String(seat === c));
      b.disabled = !free;
      b.appendChild(mini(c));
      const n = document.createElement("strong");
      n.textContent = s.name || t(COLOURS[c]);
      const st = document.createElement("span");
      st.textContent = t({ free: "free", computer: "computer", cpu: "computer", asked: "asked for", empty: "no one" }[s.state] || "taken");
      b.appendChild(n);
      b.appendChild(st);
      b.addEventListener("click", () => { seat = c; drawSeats(room); });
      box.appendChild(b);
    });
    if (seat >= 0 && !["free", "computer"].includes(((room.seats || [])[seat] || {}).state)) seat = -1;
  }
  function showJoin(why) {
    only("join");
    $("why").hidden = !why;
    $("why").textContent = why || "";
    $("ask").disabled = false;
  }
  function show(v) {
    // An answer older than the one shown (a move's answer that came after
    // the next poll's): the page doesn't step back to it
    if (v.v && v.v < version) return;
    view = v;
    version = v.v || version;
    const host = v.host || (v.room || {}).name || hostName;
    hostName = host;
    $("title").textContent = t("%1’s game", host);
    $("sub").textContent = t("Ludo on a Zirah computer");
    if (v.status === "asking") {
      only("wait");
      $("waitText").textContent = t("Waiting for %1 to let you in…", host);
      return;
    }
    if (v.status === "no" || v.status === "closed" || v.status === "left") {
      if (v.status !== "left" || !me) {
        if (v.room) drawSeats(v.room);
        showJoin(v.status === "left" ? "" : whyText(v.why || (v.status === "closed" ? "closed" : ""), host));
      }
      if (v.status === "no") { forget(); }
      return;
    }
    if (v.status !== "in") return;
    only("play");
    const st = v.state || {};
    const mine = st.turn === v.you && !st.computer && (st.phase === "roll" || st.phase === "move") && !st.paused;
    const handed = !!((st.seats || [])[v.you] || {}).handed;
    $("back").hidden = !(handed && st.phase !== "over");
    $("turn").classList.toggle("mine", mine);
    const rolls = st.rolls || [], options = st.options || [];
    const canUse = (i) => ((options[i] || {}).movable || []).length > 0;
    const first = () => Math.max(0, options.findIndex((o, i) => canUse(i)));
    const seen = JSON.stringify(rolls) + "/" + st.turn + "/" + ((st.stats || {}).rolled || 0) + "/" + st.phase;
    if (seen !== rollsSeen) { rollsSeen = seen; pick = first(); }
    if (options.length && !canUse(pick)) pick = first();
    const many = rolls.length > 1;
    const stacking = (st.rules || {}).sixAgain !== false && (st.rules || {}).sixesFirst === true;
    $("die").hidden = many;
    $("rolls").hidden = !many;
    drawDie(st.dice || 0);
    drawRolls(st, many ? rolls : [], mine && st.phase === "move", canUse);
    $("roll").hidden = !(mine && st.phase === "roll");
    if (st.phase === "waiting") {
      $("turnTitle").textContent = t("You’re in. %1 starts the game when everyone is there.", host);
      $("turnSub").textContent = "";
    } else if (st.phase === "over") {
      const w = st.winner;
      $("turnTitle").textContent = w >= 0 ? t("%1 wins!", seatName(st, w)) : t("The host ended the game");
      $("turnSub").textContent = t("Game over");
    } else if (st.phase === "pass") {
      // Nothing to do with this dice: it stays a moment, then the next player
      $("turnTitle").textContent = st.pass === "left" ? t("No piece can move with what’s left")
                                   : sentence(st.pass === "three" ? "turn-three" : "turn-none", whoIn(st, st.turn, v.you), "name", seatName(st, st.turn), String(st.dice));
      $("turnSub").textContent = t("The turn passes to the next player.");
    } else if (handed) {
      $("turnTitle").textContent = t("The computer is playing for you");
      $("turnSub").textContent = t("Tap Play again to take your seat back.");
    } else if (mine) {
      $("turnTitle").textContent = st.phase === "roll" ? (stacking && rolls.length ? t("You rolled a 6: roll again") : t("Your turn: roll the dice"))
                                   : many ? t("Tap a dice, then a piece with a ring") : t("You rolled %1: tap a piece with a ring", st.dice);
      $("turnSub").textContent = lastMove(st, v.you);
    } else {
      $("turnTitle").textContent = t("%1’s turn", seatName(st, st.turn));
      $("turnSub").textContent = lastMove(st, v.you);
    }
    const svg = $("board");
    svg.setAttribute("aria-label", t("Ludo board"));
    drawBoard(svg, st, mine);
    // The players
    const box = $("players");
    while (box.firstChild) box.removeChild(box.firstChild);
    const says = {};
    const now = Date.now();
    (v.says || []).forEach((s) => { if (now - s.t < 8000) says[s.c] = s.r; });
    (st.seats || []).forEach((s, c) => {
      if (s.kind === "empty") return;
      const row = document.createElement("div");
      row.className = "player" + (c === st.turn && st.phase !== "over" ? " now" : "");
      row.appendChild(mini(c));
      const who = document.createElement("div");
      who.className = "who";
      const n = document.createElement("p");
      n.textContent = c === v.you ? t("%1 (you)", seatName(st, c)) : seatName(st, c);
      const sub = document.createElement("p");
      sub.className = "small muted";
      const home = ((st.place || [])[c] || []).filter((p) => p >= 56).length;
      sub.textContent = s.kind === "nearby" && s.connected === false ? t("away: the computer plays for now") : s.handed ? t("the computer plays for now") : t("%1 home", home);
      who.appendChild(n);
      who.appendChild(sub);
      if (says[c]) {
        const b = document.createElement("p");
        b.className = "bubble";
        b.textContent = "“" + t({ nice: "Nice!", luck: "Good luck", oops: "Oops", played: "Well played" }[says[c]]) + "”";
        who.appendChild(b);
      }
      row.appendChild(who);
      box.appendChild(row);
    });
  }

  // ---- start ----
  async function start() {
    try { W = await call("/api/words"); } catch (e) { W = {}; }
    if (W["@dir"] === "rtl") document.documentElement.dir = "rtl";
    if (W["@lang"]) document.documentElement.lang = W["@lang"];
    document.querySelectorAll("[data-w]").forEach((e) => { e.textContent = t(e.getAttribute("data-w")); });
    const code = decodeURIComponent((location.hash || "").slice(1)).replace(/[^A-Za-z]/g, "").toUpperCase();
    $("code").value = code;
    $("codeNote").hidden = !code;
    try { $("name").value = localStorage.getItem("ludo:name") || ""; } catch (e) { /* private mode */ }
    let room = {};
    try { room = await call("/api/room"); } catch (e) { room = {}; }
    const host = room.name || "";
    hostName = host;
    $("title").textContent = t("%1’s game", host);
    $("sub").textContent = t("Ludo on a Zirah computer");
    $("foot").textContent = t("This page comes from %1’s computer on your Wi-Fi, not the internet. It sends only your name, moves and reactions. Others on this Wi-Fi could read those; nothing private goes over it.", host);
    drawSeats(room);
    // Coming back: the same browser gets its seat back
    let saved = null;
    try { saved = JSON.parse(localStorage.getItem(KEY) || "null"); } catch (e) { saved = null; }
    if (saved && saved.id) {
      const r = await call("/api/join", { id: saved.id }).catch(() => ({}));
      if (r.httpStatus === 200 && r.id === saved.id) { me = { id: r.id }; poll(); return; }
      forget();
    }
    showJoin(room.started ? whyText("started", host) : !room.letting ? whyText("closed", host) : "");
  }
  $("ask").addEventListener("click", async () => {
    const name = $("name").value.trim();
    if (!name) { showJoin(whyText("name")); return; }
    if (seat < 0) { showJoin(t("Pick a free seat first.")); return; }
    $("ask").disabled = true;
    try { localStorage.setItem("ludo:name", name); } catch (e) { /* private mode */ }
    const r = await call("/api/join", { name: name, seat: seat, code: $("code").value.trim() }).catch(() => ({ why: "" }));
    if (r.httpStatus === 200 && r.id) {
      me = { id: r.id };
      try { localStorage.setItem(KEY, JSON.stringify(me)); } catch (e) { /* private mode */ }
      only("wait");
      $("waitText").textContent = t("Waiting for %1 to let you in…", hostName);
      poll();
      return;
    }
    showJoin(whyText(r.why, hostName));
    try { const room = await call("/api/room"); drawSeats(room); } catch (e) { /* stays */ }
  });
  $("cancel").addEventListener("click", () => { act({ a: "leave" }); forget(); showJoin(""); });
  $("leave").addEventListener("click", () => { act({ a: "leave" }); forget(); showJoin(""); });
  // Enter (a computer's keyboard, or a phone's Go) asks, as the button does
  ["name", "code"].forEach((id) => $(id).addEventListener("keydown", (e) => { if (e.key === "Enter" && !$("ask").disabled) $("ask").click(); }));
  $("roll").addEventListener("click", () => act({ a: "roll" }));
  $("back").addEventListener("click", () => act({ a: "back" }));
  [["nice", "Nice!"], ["luck", "Good luck"], ["oops", "Oops"], ["played", "Well played"]].forEach(([r, w]) => {
    const b = document.createElement("button");
    b.textContent = t(w);
    b.addEventListener("click", () => act({ a: "say", r: r }));
    $("says").appendChild(b);
  });
  // Another game's QR code opened in this tab: its own code word and seats
  window.addEventListener("hashchange", () => location.reload());
  start().then(() => {
    // The words came after the buttons: name them again
    $("says").querySelectorAll("button").forEach((b, i) => { b.textContent = t(["Nice!", "Good luck", "Oops", "Well played"][i]); });
  });
})();
