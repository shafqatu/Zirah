.pragma library
// What the top bar's status area shows, in each style and at each width.
// The same rules as the design canvas ("Top bar" boards). build() returns
// groups of cells; TopBar.qml draws them.
//
// style: "symbols" (A), "readings" (B), "island" (C), "custom" (per item)
// level: 0 full width, 1 shorter readings, 2 symbols for the less important
//        items, 3 narrow: Bluetooth, updates and the meters move into the » menu

var SIZES = {
    compact:  { h: 30, icon: 16, big: 18, font: 12.5, cap: 22, small: 9.5 },
    standard: { h: 34, icon: 18, big: 20, font: 13,   cap: 26, small: 10 },
    large:    { h: 40, icon: 21, big: 23, font: 14.5, cap: 30, small: 11 }
};

// One hue per kind of status, toned to each theme
var PALETTES = {
    frosted: { sec: "#16A34A", warn: "#D97706", wifi: "#0284C7", sound: "#DB2777", bt: "#4F46E5", bat: "#16A34A", low: "#D97706", crit: "#DC2626", bell: "#E11D48", upd: "#0D9488", cam: "#16A34A", mic: "#EA580C", red: "#DC2626", cpu: "#6366F1", gpu: "#C026D3", mem: "#0EA5E9", swap: "#0D9488", cal: "#E11D48", tint: 0.12, fill: 0.18, sw: 1.9 },
    glass:   { sec: "#4ADE80", warn: "#FBBF24", wifi: "#38BDF8", sound: "#F472B6", bt: "#A5B4FC", bat: "#4ADE80", low: "#FBBF24", crit: "#F87171", bell: "#FB7185", upd: "#2DD4BF", cam: "#4ADE80", mic: "#FB923C", red: "#F87171", cpu: "#A5B4FC", gpu: "#E879F9", mem: "#67E8F9", swap: "#5EEAD4", cal: "#FB7185", tint: 0.18, fill: 0.25, sw: 1.9 },
    gel:     { sec: "#1E9E48", warn: "#E08A00", wifi: "#1E6FE0", sound: "#D02E7E", bt: "#4B3FD6", bat: "#1E9E48", low: "#E08A00", crit: "#D62828", bell: "#E0284F", upd: "#0E9488", cam: "#1E9E48", mic: "#E35B0E", red: "#D62828", cpu: "#4B3FD6", gpu: "#B02CC4", mem: "#1E6FE0", swap: "#0E9488", cal: "#E0284F", tint: 0.14, fill: 0.22, sw: 2.1 },
    unix:    { sec: "#3F6E4C", warn: "#8A6A1E", wifi: "#35607F", sound: "#6E4A7A", bt: "#46508A", bat: "#3F6E4C", low: "#8A6A1E", crit: "#8E3434", bell: "#8A3F4E", upd: "#2F6B62", cam: "#3F6E4C", mic: "#94562A", red: "#8E3434", cpu: "#46508A", gpu: "#7A4A7E", mem: "#35607F", swap: "#2F6B62", cal: "#8A3F4E", tint: 0, fill: 0.25, sw: 1.8 },
    gray:    { sec: "#008000", warn: "#808000", wifi: "#000080", sound: "#800080", bt: "#000080", bat: "#008000", low: "#808000", crit: "#FF0000", bell: "#800000", upd: "#008080", cam: "#008000", mic: "#800000", red: "#FF0000", cpu: "#000080", gpu: "#800080", mem: "#008080", swap: "#008000", cal: "#000080", tint: 0, fill: 0, sw: 2 },
    mono:    { sec: "#000000", warn: "#000000", wifi: "#000000", sound: "#000000", bt: "#000000", bat: "#000000", low: "#000000", crit: "#000000", bell: "#000000", upd: "#000000", cam: "#000000", mic: "#000000", red: "#000000", cpu: "#000000", gpu: "#000000", mem: "#000000", swap: "#000000", cal: "#000000", tint: 0, fill: 0, sw: 1.9 }
};
// The VPN and hotspot signs' hue: the theme's accent, toned like the others
// (the canvas boards "VPN" and "Hotspot", step "Top bar")
var ACCENTS = { frosted: "#2563EB", glass: "#93C5FD", gel: "#1E6FE0", unix: "#46508A", gray: "#000080", mono: "#000000" };
for (var themeKey in ACCENTS) PALETTES[themeKey].acc = ACCENTS[themeKey];
// Something to look at one day, nothing that's wrong now (the disk isn't
// encrypted, say): the bar says it in the colour of its words, not in orange
var CALMS = { frosted: "#475569", glass: "#CBD5E1", gel: "#4B5563", unix: "#3A4150", gray: "#3A3A3A", mono: "#000000" };
for (var calmKey in CALMS) PALETTES[calmKey].calm = CALMS[calmKey];

var STYLE_LETTER = { symbols: "A", readings: "B", island: "C", custom: "X" };

function sizeOf(name) { return SIZES[name] || SIZES.standard; }

// d.order: the status items to draw, in order (a part of the bar: TopBar.qml);
// d.onBar: every item on the whole bar (what may move into the » menu).
// d.more: the » shows at level 3 even with none of these in it (items of the
// bar's own are there, TopBar.qml).
// d: { style, size, activity, meters, custom, level, themeStyle, ink, white,
//      net, sound, bat, bt, sec, privacy, act, notes, updates, time, date, day, ai,
//      week ("W49" or "" when switched off), longWeek ("Week 49", for the tooltip) }
// d.notes counts what's new (the bell's number); d.notesListed what the clock's
// list holds, seen or not; d.quiet: Do Not Disturb, for any reason.
//
// d.ai, the built-in assistant's light (canvas board AIDesktop "Top-bar light"),
// optional: { show, state: ready|asleep|starting|working|paused|nomodel|broken,
// who: "Notes" | "packing-list.txt" (while it works), pausedMin }. Left of the
// security badge in every style; like the camera and microphone lights it
// can't be hidden (Custom has no choice for it) and never moves into the »
// menu: on narrow bars only its words get shorter.
function build(d) {
    var z = sizeOf(d.size);
    var P = PALETTES[d.themeStyle] || PALETTES.frosted;
    // Glass by day is a clear pane with dark words (0.9.14): the light bar's
    // colours, Frosted's (Glass's own are made for the dark bar, below; the
    // calm shield was near white on the day pill)
    if (d.themeStyle === "glass" && !d.night) P = PALETTES.frosted;
    // Dark versions: the colours made for Glass's dark bar (the classic themes
    // keep their flat drawing); Mono Inverted draws in white
    if (d.night) {
        if (d.themeStyle === "mono") {
            var inv = {};
            for (var key in P) inv[key] = typeof P[key] === "string" ? "#FFFFFF" : P[key];
            P = inv;
        } else {
            // (not "lit": a var of that name would replace the lit() below)
            var dark = {};
            for (var g in PALETTES.glass) dark[g] = PALETTES.glass[g];
            dark.tint = P.tint; dark.fill = P.fill; dark.sw = P.sw;
            P = dark;
        }
    }
    var mono = d.themeStyle === "mono";
    var level = d.level || 0;
    var ink = d.ink, sw = P.sw;
    var style = STYLE_LETTER[d.style] || "C";

    // ---- symbol parts: { d, s, f, w, o, fo, dash } in a 24 × 24 box ----
    function part(path, stroke, extra) {
        var p = { d: path, s: stroke || "transparent", f: "transparent", w: sw, o: 1, fo: 1, dash: false };
        for (var k in (extra || {})) p[k] = extra[k];
        return p;
    }
    function lit(path, c, extra) { return part(path, c, extra); }
    function faint(path, extra) {
        var p = mono ? part(path, ink, { dash: true }) : part(path, ink, { o: 0.28 });
        for (var k in (extra || {})) p[k] = extra[k];
        return p;
    }
    function tinted(path, c) { return part(path, c, mono ? { f: "#FFFFFF" } : (P.fill > 0 ? { f: c, fo: P.fill } : {})); }
    // Ink for a solid capsule: white on dark colours, near-black on light ones (Glass's amber)
    function onHue(hex) {
        var h = String(hex);
        if (h.length !== 7 || h[0] !== "#") return d.white;
        var r = parseInt(h.substr(1, 2), 16) / 255, g = parseInt(h.substr(3, 2), 16) / 255, b = parseInt(h.substr(5, 2), 16) / 255;
        return 0.2126 * r + 0.7152 * g + 0.0722 * b > 0.6 ? "#111827" : d.white;
    }
    function white(parts, ink2) {
        var on = ink2 || d.white;
        return parts.map(function (p) {
            var q = {}; for (var k in p) q[k] = p[k];
            if (q.s !== "transparent") q.s = on;
            if (q.f !== "transparent") { q.f = on; q.fo = 1; }
            q.o = 1; q.dash = false;
            return q;
        });
    }

    var SHIELD = "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z";
    var checks = d.sec.checks || 0;
    // Just after signing in, before the security service has answered: the
    // plain shield, no count and no tick (d.sec.checking, shell.cpp)
    var checking = d.sec.checking === true;
    // Orange only when a protection that should be running isn't (d.sec.urgent)
    var secC = checking ? P.calm : checks === 0 ? P.sec : d.sec.urgent ? P.warn : P.calm;
    function shield() {
        if (checking) return [tinted(SHIELD, secC)];
        return [tinted(SHIELD, secC), checks === 0 ? lit("M8.6 12.1l2.4 2.4 4.5-4.7", secC) : lit("M12 7.8v4.6 M12 15.9h.01", secC, { w: sw + 0.5 })];
    }
    var ARCS = ["M8.7 15.6a4.8 4.8 0 0 1 6.6 0", "M5.6 12.4a9.2 9.2 0 0 1 12.8 0", "M2.6 9.2a13.5 13.5 0 0 1 18.8 0"];
    // Block all network (Quick settings) shows as offline, in red
    var blockedAll = d.net.offline === true;
    var online = d.net.up === true && !blockedAll;
    var wired = d.net.type === "wired";
    var signal = online ? (d.net.signal === undefined ? 3 : d.net.signal) : 0;
    // Zirah's VPN, hotspot and metered networks (the security service): all
    // optional, older callers (Control Panel's previews) pass only net.vpn.
    //   net.vpnState: off|connecting|signin|on|trying|failed|blocked, net.vpnName,
    //   net.vpnBlocked: the kill switch holds traffic back,
    //   net.hotspotOn, net.hotspotDevices, net.metered, net.meteredName,
    //   net.vpnPq: the VPN's post-quantum keys (Rosenpass): on|starting|plain|waiting, "" off,
    //   net.tsState: Tailscale's (on|login|…, "" none), net.tsTailnet, net.tsExit (its exit node)
    var vpnState = d.net.vpnState || "off";
    var vpnName = d.net.vpnName || "";
    var vpnPq = d.net.vpnPq || "";
    var tsOn = d.net.tsState === "on";
    var tsExit = d.net.tsExit || "";
    // (amber while it connects or tries again, even with the kill switch holding
    // things back meanwhile; red once it's down and nothing is being tried)
    var vpnBusy = vpnState === "connecting" || vpnState === "signin" || vpnState === "trying";
    var vpnHeld = !vpnBusy && (d.net.vpnBlocked === true || vpnState === "blocked");
    // Waiting for its post-quantum key: nothing goes through, like connecting
    if (vpnState === "on" && vpnPq === "waiting") vpnBusy = true;
    var vpnOn = !vpnHeld && !vpnBusy && vpnState === "on";
    // On, but without its post-quantum key for now (it goes on with WireGuard's own)
    var vpnPlain = vpnOn && vpnPq === "plain";
    var vpnSign = vpnHeld || vpnBusy || vpnOn;
    var hotOn = d.net.hotspotOn === true;
    var hotCount = d.net.hotspotDevices || 0;
    var metered = d.net.metered === true;
    function network() {
        if (!online) return [faint(ARCS[2]), faint(ARCS[1]), faint(ARCS[0]), faint("M12 18.6h.01", { w: 3 }), lit("M4 4l16 16", P.red, { w: sw + 0.3 })];
        var out;
        if (wired) out = [tinted("M4 8h16v9H4z", P.wifi), lit("M8 17v-3 M12 17v-3 M16 17v-3 M9 8V5.5h6V8", P.wifi)];
        else {
            out = ARCS.map(function (a, i) { return signal > i ? lit(a, P.wifi) : faint(a); });
            out.push(lit("M12 18.6h.01", P.wifi, { w: 3 }));
        }
        // (a tunnel Zirah doesn't run; Zirah's own VPN has its sign beside it)
        if (d.net.vpn && !vpnSign) {
            out.push(part("M15.8 17.2h6.4v5h-6.4z", P.wifi, { f: P.wifi, w: 1.2 }));
            out.push(lit("M17.3 17.2v-1.4a1.7 1.7 0 0 1 3.4 0v1.4", P.wifi, { w: 1.4 }));
        }
        return out;
    }
    var SPK = "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z";
    var muted = d.sound.muted === true || d.sound.percent === 0;
    var vol = d.sound.percent || 0;
    function speaker() {
        if (muted) return [tinted(SPK, P.red), lit("M16 9.5l5 5 M21 9.5l-5 5", P.red)];
        return [tinted(SPK, P.sound),
                vol > 0 ? lit("M15.6 9.6a3.5 3.5 0 0 1 0 4.8", P.sound) : faint("M15.6 9.6a3.5 3.5 0 0 1 0 4.8"),
                vol >= 50 ? lit("M18.2 7.1a7.2 7.2 0 0 1 0 9.8", P.sound) : faint("M18.2 7.1a7.2 7.2 0 0 1 0 9.8")];
    }
    var BT = "M7 7.6l10 8.9-5 4.4V3.1l5 4.4-10 8.9";
    var btOn = (d.bt.connected || 0) > 0;
    // Earbuds here (src/earbuds): their sign, and the lower bud's battery, for as long as they're connected
    var buds = d.bt.buds && d.bt.buds.name ? d.bt.buds : null;
    var budsPct = buds && buds.level >= 0 && level < 2 ? buds.level + "%" : "";
    var budsC = buds && buds.level >= 0 && buds.level <= 15 ? P.low : P.bt;
    var BUDS = "M8 4a4 4 0 0 1 3 6.6V19a2 2 0 0 1-4 0v-7.2A4 4 0 0 1 8 4z M17 4a4 4 0 0 0-3 6.6V19a2 2 0 0 0 4 0v-7.2A4 4 0 0 0 17 4z";
    var CANS = "M4 15v-3a8 8 0 0 1 16 0v3 M4 15a2 2 0 0 1 2-2h1v7H6a2 2 0 0 1-2-2z M20 15a2 2 0 0 0-2-2h-1v7h1a2 2 0 0 0 2-2z";
    function bluetooth() { return buds ? [lit(buds.headset ? CANS : BUDS, budsC)] : [btOn ? lit(BT, P.bt) : faint(BT)]; }
    var pct = d.bat.percent || 0;
    var charging = d.bat.charging === true;
    var batC = pct <= 15 && !charging ? P.crit : pct <= 30 && !charging ? P.low : P.bat;
    function battery() {
        var w = Math.max(1, Math.round(12 * pct / 100 * 10) / 10);
        var out = [lit("M5 7.5h12a2 2 0 0 1 2 2v5a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-5a2 2 0 0 1 2-2z", batC, { w: 1.5 }),
                   lit("M21 10.6v2.8", batC, { w: 1.8 }),
                   part("M5 9.5h" + w + "v5H5z", "transparent", { f: batC, w: 0 })];
        if (charging && !d.bat.full) out.push(lit("M11.6 8.3l-2.6 4h3.4l-1.8 3.5", d.white, { w: 1.6 }));
        return out;
    }
    // An alarm set within the next 24 hours (Zirah Clocks): a small alarm clock;
    // in the "reading" style its time too. A click opens the clock panel.
    var ALARM = "M12 5.5a7.5 7.5 0 1 0 0 15a7.5 7.5 0 1 0 0-15z M12 9.5v3.5l2.5 1.5 M4.5 4.5L2.5 6.5 M19.5 4.5l2 2";
    var al = d.alarm || {};
    function alarmSign() { return [lit(ALARM, ink)]; }
    var BELL = "M6 16.4V11a6 6 0 0 1 12 0v5.4l1.8 1.8H4.2z";
    var notes = d.notes || 0;
    var listed = Math.max(notes, d.notesListed || 0);
    function bell() { return notes === 0 ? [faint(BELL), faint("M10 20.4a2 2 0 0 0 4 0")] : [tinted(BELL, P.bell), lit("M10 20.4a2 2 0 0 0 4 0", P.bell)]; }
    var upd = d.updates || 0;
    function updates() { return [tinted("M5 4.5h14a1 1 0 0 1 1 1v13a1 1 0 0 1-1 1H5a1 1 0 0 1-1-1v-13a1 1 0 0 1 1-1z", P.upd), lit("M12 7.5v7.5 M8.6 11.8L12 15.2l3.4-3.4", P.upd)]; }
    function camera(c) { return [part("M3.5 7.5h11v9h-11z", c, { f: c }), part("M14.5 10.8l6-3.3v9l-6-3.3z", c, { f: c })]; }
    // A speaker with a recording dot: the computer's own sound is being recorded
    function speakerRec(c) { return [part("M3.5 9.5h3l4-3.5v12l-4-3.5h-3z", c, { f: c }), lit("M14 9.5a3.5 3.5 0 0 1 0 5", c), part("M17.5 5.5a2.5 2.5 0 1 0 5 0a2.5 2.5 0 1 0-5 0z", c, { f: c })]; }
    function micro(c) { return [part("M12 3.5a3 3 0 0 1 3 3v4.5a3 3 0 0 1-6 0V6.5a3 3 0 0 1 3-3z", c, { f: c }), lit("M6 11a6 6 0 0 0 12 0 M12 17v3.5", c)]; }
    function more() { return [lit("M6.5 7l5 5-5 5 M12.5 7l5 5-5 5", ink)]; }

    // ---- words ----
    var sigWord = [qsTr("no signal"), qsTr("weak signal"), qsTr("good signal"), qsTr("strong signal")][signal] || "";
    var netName = d.net.ssid || (wired ? qsTr("Wired") : "Wi-Fi");
    var tips = {
        sec: checking ? qsTr("Checking…") : checks === 0 ? qsTr("Security: everything checks out") : (checks === 1 ? qsTr("Security: 1 thing to check") : qsTr("Security: %n things to check", "", checks)),
        net: blockedAll ? qsTr("All network blocked. Quick settings turns it back on") : !online ? qsTr("Network: offline")
           : (wired ? qsTr("Wired network") : qsTr("Wi-Fi: %1, %2").arg(netName).arg(sigWord)) + (d.net.vpn || vpnOn ? qsTr(", through a VPN") : "") + (metered ? qsTr(", metered") : ""),
        sound: muted ? qsTr("Sound: muted") : qsTr("Sound: %1%").arg(vol),
        bt: buds ? (buds.level >= 0 ? qsTr("%1: battery %2%").arg(buds.name).arg(buds.level) : buds.name) : btOn ? qsTr("Bluetooth: %1").arg(d.bt.names && d.bt.names.length ? d.bt.names.join(", ") : qsTr("%n connected", "", d.bt.connected || 0)) : qsTr("Bluetooth: nothing connected"),
        bat: charging ? (d.bat.full ? qsTr("Battery: full") : qsTr("Battery: %1%, charging").arg(pct) + (d.bat.left ? qsTr(", full in %1").arg(d.bat.left) : ""))
                      : qsTr("Battery: %1%").arg(pct) + (d.bat.left ? qsTr(", about %1 left").arg(d.bat.left) : ""),
        // (seen ones stay in the clock's list: "No notifications" only when it's empty)
        bell: (notes > 0 ? qsTr("%n notification(s)", "", notes)
               : listed > 0 ? qsTr("Nothing new, %n in the list", "", listed) : qsTr("No notifications"))
              + (d.quiet === true ? " · " + qsTr("Do Not Disturb is on") : ""),
        upd: qsTr("%n update(s) ready to install", "", upd)
    };
    // The camera, a microphone, or what the computer plays (d.privacy.sound:
    // something records the speakers' sound, e.g. Zirah Recorder's "computer sound")
    var priv = d.privacy.camera === true || d.privacy.mic === true || d.privacy.sound === true;
    var privC = d.privacy.mic || d.privacy.sound ? P.mic : P.cam;
    var privWho = d.privacy.by || qsTr("an app");
    var privWhat = [d.privacy.camera ? qsTr("Camera") : "", d.privacy.mic ? qsTr("Microphone") : "", d.privacy.sound ? qsTr("Computer sound") : ""].filter(function (x) { return x; });
    var privAll = privWhat.length > 1 ? qsTr("%1 and %2").arg(privWhat.slice(0, -1).join(", ")).arg(privWhat[privWhat.length - 1].toLowerCase()) : privWhat[0] || qsTr("Microphone");
    tips.priv = d.privacy.sound && !d.privacy.camera && !d.privacy.mic ? qsTr("%1 recorded by %2").arg(privAll).arg(privWho) : qsTr("%1 in use by %2").arg(privAll).arg(privWho);
    // Remote access (Control Panel > Sharing): amber "Remote · 2" while it's on
    // (with how many are connected), red "Screen shared" while someone sees the
    // screen, like the camera. Always in words, in every style.
    var rem = d.remote || {};
    tips.remote = rem.on ? (rem.count > 0 ? qsTr("Remote access is on · %n connected", "", rem.count) : qsTr("Remote access is on")) : "";
    tips.shared = rem.shared > 0 ? qsTr("Someone is seeing your screen (remote desktop)") : "";
    // amber "Coming back" while a session whose line dropped waits for its app
    // (nobody sees the screen through it; the same panel, with End)
    tips.away = rem.away > 0 ? qsTr("A remote desktop session is waiting for its app to come back") : "";
    // Another computer's microphone, open here while its person works at this
    // Zirah (they asked for it): red, beside Screen shared, so nobody here wonders
    var remMic = rem.mic || [];
    tips.remoteMic = remMic.length > 0 ? qsTr("The microphone of %1 is on here: programs on this computer hear it").arg(remMic.join(", ")) : "";
    function remoteGroups() {
        var out = [];
        if (rem.shared > 0)
            out.push(solid(P.red, [cell({ parts: white([lit("M3 4h18v12H3z M8 20h8 M12 16v4", P.red)], onHue(P.red)), text: level < 3 ? qsTr("Screen shared") : "",
                                         fg: onHue(P.red), bold: true, action: "screenshared", tip: tips.shared })]));
        else if (rem.away > 0)
            out.push(solid(P.warn, [cell({ parts: white([lit("M3 4h18v12H3z M8 20h8 M12 16v4", P.warn)], onHue(P.warn)), text: level < 3 ? qsTr("Coming back", "a remote desktop session waiting for its app") : "",
                                          fg: onHue(P.warn), bold: true, action: "screenshared", tip: tips.away })]));
        if (remMic.length > 0)
            out.push(solid(P.red, [cell({ parts: white(micro(P.red), onHue(P.red)), text: level < 3 ? qsTr("Their mic", "another computer's microphone is on here") : "",
                                         fg: onHue(P.red), bold: true, action: "screenshared", tip: tips.remoteMic })]));
        if (rem.on)
            out.push(solid(P.warn, [cell({ parts: white([lit("M4 5h16v14H4z M7.5 9.5l3 2.5-3 2.5 M12.5 15h4", P.warn)], onHue(P.warn)),
                                          text: level < 2 ? qsTr("Remote", "remote access is on") + (rem.count > 0 ? " · " + rem.count : "") : "",
                                          fg: onHue(P.warn), bold: true, action: "remote", tip: tips.remote })]));
        return out;
    }
    // The assistant's light: an outline sparkle while on and waiting, filled
    // and lit with whom it works for while it answers, "Paused · 52 min" while
    // paused, nothing while off
    var ai = d.ai || {};
    var AI_HUE = "#9333EA";
    var SPARK = "M12 3l1.8 5.2L19 10l-5.2 1.8L12 17l-1.8-5.2L5 10l5.2-1.8z M19 16l.8 2.2L22 19l-2.2.8L19 22l-.8-2.2L16 19l2.2-.8z";
    // The bar is dark in the dark versions (and in Glass until 0.9.13)
    var barDark = d.night === true;
    var aiWorking = ai.state === "working" || ai.state === "starting";
    tips.ai = ai.state === "working" ? (ai.who ? qsTr("AI assistant: answering for %1").arg(ai.who) : qsTr("AI assistant: answering"))
            : ai.state === "starting" ? qsTr("AI assistant: waking up")
            : ai.state === "paused" ? (ai.pausedMin > 0 ? qsTr("AI assistant: paused for %n more min", "", ai.pausedMin) : qsTr("AI assistant: paused"))
            : ai.state === "nomodel" ? qsTr("AI assistant: no model yet")
            : ai.state === "broken" ? qsTr("AI assistant: can’t start")
            : qsTr("AI assistant: ready");
    tips.ai += qsTr(" (click for its panel)");
    function aiGroups() {
        if (!ai.show) return [];
        if (aiWorking) {
            var lit = d.themeStyle === "mono" ? (d.night ? "#000000" : "#FFFFFF")
                    : barDark ? "#F3E8FF" : d.themeStyle === "unix" || d.themeStyle === "gray" ? "#FFFFFF" : "#7E22CE";
            var who = ai.state === "starting" ? qsTr("waking up") : (ai.who || "");
            var words = level >= 3 ? "" : level >= 2 || who === "" ? qsTr("AI", "the assistant on the top bar") : qsTr("AI", "the assistant on the top bar") + " · " + who;
            var c = cell({ parts: [part(SPARK, lit, { f: lit, w: sw })], text: words, fg: lit, bold: true, action: "ai", tip: tips.ai });
            var g = solid(AI_HUE, [c]);
            // Each theme's own lit capsule (the board's lightOf; colours as #AARRGGBB)
            g.bg = d.themeStyle === "mono" ? (d.night ? "#FFFFFF" : "#000000")
                 : barDark ? "#57A855F7" : d.themeStyle === "unix" ? "#6B4BA8" : d.themeStyle === "gray" ? "#6E3CB0" : "#219333EA";
            g.border = d.themeStyle === "mono" ? (d.night ? "#FFFFFF" : "#000000")
                     : barDark ? "#80D8B4FE" : d.themeStyle === "unix" || d.themeStyle === "gray" ? "#2A2D38" : "#4D9333EA";
            return [g];
        }
        var faded = ai.state === "broken" || ai.state === "nomodel";
        var mark = part(SPARK, ink, faded ? (d.themeStyle === "mono" ? { dash: true } : { o: 0.5 }) : {});
        var text = ai.state === "paused" && level < 3 ? (ai.pausedMin > 0 && level < 2 ? qsTr("Paused · %1 min").arg(ai.pausedMin) : qsTr("Paused")) : "";
        return [plain([cell({ parts: [mark], text: text, bold: true, action: "ai", tip: tips.ai })])];
    }

    // Beside the network item, in words in every style, like remote access:
    //   the hotspot: tinted, its sign and how many devices joined;
    //   the VPN: tinted "VPN" while on, amber "VPN…" while connecting, signing
    //   in or trying again, red "Blocked" while the kill switch holds
    //   everything back; nothing while off;
    //   a metered network: a small amber gauge.
    var SHIELD_LOCK = "M10 11.5V10a2 2 0 0 1 4 0v1.5";
    // (on a solid capsule the shield is drawn as an outline, so the lock shows)
    function vpnGlyph(c, onSolid) {
        return [onSolid ? lit(SHIELD, c) : tinted(SHIELD, c), lit(SHIELD_LOCK, c, { w: sw - 0.3 }), part("M9 11.5h6v4H9z", c, { f: c, w: 1.2 })];
    }
    function lockGlyph(c) { return [lit("M7 11V8a5 5 0 0 1 10 0v3", c), lit("M5 11h14v10H5z", c), lit("M12 15.2v1.8", c, { w: sw + 0.4 })]; }
    function hotspotGlyph(c) {
        return [lit("M8.5 15.5a5 5 0 0 1 0-7 M15.5 8.5a5 5 0 0 1 0 7", c), lit("M5.6 18.4a9 9 0 0 1 0-12.8 M18.4 5.6a9 9 0 0 1 0 12.8", c),
                lit("M12 12h.01", c, { w: 3 })];
    }
    function meshGlyph(c) {
        return [lit("M8 6h8 M8 18h8 M6 8v8 M18 8v8 M7.6 7.6l8.8 8.8", c, { w: sw - 0.4 }),
                part("M6 4a2 2 0 1 0 0 4a2 2 0 1 0 0-4z M18 4a2 2 0 1 0 0 4a2 2 0 1 0 0-4z M6 16a2 2 0 1 0 0 4a2 2 0 1 0 0-4z M18 16a2 2 0 1 0 0 4a2 2 0 1 0 0-4z", c, { f: c, w: 1 })];
    }
    function gaugeGlyph(c) { return [lit("M3.5 17a8.5 8.5 0 0 1 17 0", c), lit("M12 17l4-5.5", c), lit("M6.5 17h.01 M17.5 17h.01", c, { w: sw + 0.6 })]; }
    var theVpn = vpnName || qsTr("the VPN");
    var vpnOnWords = vpnName ? qsTr("VPN on: %1").arg(vpnName) : qsTr("VPN on");
    tips.hotspot = hotOn ? (hotCount === 0 ? qsTr("Hotspot on: no devices yet") : qsTr("Hotspot on: %n device(s) joined", "", hotCount)) : "";
    tips.vpn = vpnHeld ? (vpnName ? qsTr("%1 is down.").arg(vpnName) : qsTr("No VPN is on.")) + " " + qsTr("The kill switch blocks the internet until it’s back")
             : vpnState === "signin" ? (vpnName ? qsTr("VPN: waiting for you to sign in to %1").arg(vpnName) : qsTr("VPN: waiting for you to sign in"))
             : vpnState === "trying" ? qsTr("VPN: %1 dropped, trying again").arg(theVpn)
             : vpnPq === "waiting" ? qsTr("VPN: %1 waits for its post-quantum key (Rosenpass doesn’t answer)").arg(theVpn)
             : vpnBusy ? (vpnName ? qsTr("VPN: connecting to %1").arg(vpnName) : qsTr("VPN: connecting"))
             : vpnPlain ? vpnOnWords + qsTr(", not post-quantum right now (Rosenpass doesn’t answer)")
             : vpnOn ? vpnOnWords + (vpnPq === "on" ? qsTr(", post-quantum") : "") : "";
    tips.tailscale = !tsOn ? "" : tsExit ? qsTr("Tailscale: everything goes through %1").arg(tsExit)
                   : d.net.tsTailnet ? qsTr("Tailscale on: %1").arg(d.net.tsTailnet) : qsTr("Tailscale on");
    if (vpnBusy && d.net.vpnBlocked === true) tips.vpn += qsTr(". The kill switch lets nothing out meanwhile");
    tips.metered = qsTr("%1 is metered: updates, downloads and backups wait").arg(d.net.meteredName || qsTr("This network"));
    function signGroups() {
        var out = [];
        var acc = P.acc || P.wifi;
        // Words in the accent on the coloured themes, in the bar's ink on the flat ones
        var accInk = P.tint > 0 ? acc : ink;
        if (hotOn)
            out.push(capsule(acc, [cell({ parts: hotspotGlyph(acc), text: hotCount > 0 && level < 3 ? String(hotCount) : "", fg: accInk, bold: true,
                                          action: "quick", tip: tips.hotspot })]));
        if (vpnHeld)
            out.push(solid(P.red, [cell({ parts: white(lockGlyph(P.red), onHue(P.red)), text: level < 3 ? qsTr("Blocked", "the VPN's kill switch holds") : "",
                                          fg: onHue(P.red), bold: true, action: "quick", tip: tips.vpn })]));
        else if (vpnBusy)
            out.push(solid(P.warn, [cell({ parts: white(vpnGlyph(P.warn, true), onHue(P.warn)), text: level < 2 ? "VPN…" : "",
                                           fg: onHue(P.warn), bold: true, action: "quick", tip: tips.vpn })]));
        else if (vpnPlain)
            out.push(solid(P.warn, [cell({ parts: white(vpnGlyph(P.warn, true), onHue(P.warn)), text: level < 2 ? "VPN" : "",
                                           fg: onHue(P.warn), bold: true, action: "quick", tip: tips.vpn })]));
        else if (vpnOn)
            out.push(capsule(acc, [cell({ parts: vpnGlyph(acc), text: level < 2 ? "VPN" : "", fg: accInk, bold: true, action: "quick", tip: tips.vpn })]));
        // Tailscale: a small mesh; "Exit" while an exit node carries everything
        if (tsOn)
            out.push(capsule(acc, [cell({ parts: meshGlyph(acc), text: tsExit && level < 2 ? qsTr("Exit", "a Tailscale exit node") : "", fg: accInk, bold: true,
                                          pad: tsExit ? 3 : 1, action: "quick", tip: tips.tailscale })]));
        if (metered)
            out.push(solid(P.warn, [cell({ parts: white(gaugeGlyph(P.warn), onHue(P.warn)), pad: 1, action: "quick", tip: tips.metered })]));
        return out;
    }
    var dateWords = (d.date || "").split(" ");
    // The week number ("W49", when it's on) goes beside the date while the bar
    // has room for the whole date; shorter bars drop it before the date itself
    var dated = d.week && level < 1 ? d.date + " · " + d.week : d.date;
    // (paler than the time, which is what one looks for)
    var beside = level >= 3 ? "" : level >= 2 ? dateWords[0] : dated;

    // ---- cells ----
    function cell(o) {
        var c = { parts: [], size: z.icon, text: "", lead: "", fg: ink, bold: false, label: "", badge: "", badgeDot: false, badgeColor: P.red,
                  cal: false, day: "", bars: [], graph: null, pad: 3, action: "", tip: "" };
        for (var k in o) c[k] = o[k];
        return c;
    }
    function badge(n, color) { return n > 0 ? { badge: n > 99 ? "99+" : String(n), badgeColor: color, pad: 7 } : {}; }
    function merge(a, b) { var o = {}; for (var k in a) o[k] = a[k]; for (var j in b) o[j] = b[j]; return o; }
    function cal() { return cell({ cal: level < 3, day: String(d.day), lead: beside, text: d.time || "", bold: true, pad: 5, action: "clock", tip: d.longDate + (d.longWeek ? " · " + d.longWeek : "") }); }
    // Zirah Weather (d.weather: { on, show, kind, temp, warn, tip, dark }): its picture and the
    // temperature just before the clock, a dot for a warning; gone on the narrowest bar
    var wx = d.weather || {};
    function wxParts(kind) {
        var dk = !!wx.dark || !!d.night, ts = d.themeStyle;
        var c = mono ? (dk ? { sun: "#000000", sl: "#FFFFFF", cl: "#000000", cs: "#FFFFFF", rain: "#FFFFFF", moon: "#000000" }
                           : { sun: "#FFFFFF", sl: "#000000", cl: "#FFFFFF", cs: "#000000", rain: "#000000", moon: "#FFFFFF" })
              : ts === "unix" ? { sun: "#D9A441", sl: "#2A2D38", cl: "#E6E8EE", cs: "#2A2D38", rain: "#3E5C8A", moon: "#E9D9A6" }
              : ts === "gray" ? { sun: "#FFCC00", sl: "#000000", cl: "#FFFFFF", cs: "#000000", rain: "#0000CC", moon: "#FFFF99" }
              : dk ? { sun: "#FBBF24", sl: "transparent", cl: "#F1F5F9", cs: "transparent", rain: "#7DD3FC", moon: "#FDE68A" }
              : { sun: "#F59E0B", sl: "transparent", cl: "#FFFFFF", cs: "#94A3B8", rain: "#3B82F6", moon: "#FBBF24" };
        var w = mono || ts === "unix" || ts === "gray" ? 1.4 : 1.2;
        var cloud = function (dd) { return part(dd, c.cs, { f: c.cl, w: w }); };
        var HIGH = "M7 15.5h10.5a4 4 0 0 0 .6-7.95a5.5 5.5 0 0 0-10.6-1.2A4.6 4.6 0 0 0 7 15.5z";
        var LOW = "M9 21h9.5a3.5 3.5 0 0 0 .5-6.96a4.8 4.8 0 0 0-9.2-1A4 4 0 0 0 9 21z";
        if (kind === "sun") return [part("M12 1.8v2.4 M12 19.8v2.4 M1.8 12h2.4 M19.8 12h2.4 M4.8 4.8l1.7 1.7 M17.5 17.5l1.7 1.7 M4.8 19.2l1.7-1.7 M17.5 6.5l1.7-1.7", mono ? c.sl : c.sun, { w: 2 }), part("M12 7a5 5 0 1 0 0 10a5 5 0 1 0 0-10z", c.sl, { f: c.sun, w: w })];
        if (kind === "partly") return [part("M9 3.5a4 4 0 1 0 0 8a4 4 0 1 0 0-8z", c.sl, { f: c.sun, w: w }), cloud(LOW)];
        if (kind === "night") return [part("M18.5 14.5A7 7 0 1 1 9.5 5.5a5.5 5.5 0 0 0 9 9z", c.sl, { f: c.moon, w: w })];
        if (kind === "nightCloud") return [part("M13 9.5A4.5 4.5 0 1 1 7.5 3.5a3.5 3.5 0 0 0 5.5 6z", c.sl, { f: c.moon, w: w }), cloud(LOW)];
        if (kind === "rain" || kind === "thunder") return [cloud(HIGH), part(kind === "thunder" ? "M13 15.5l-3 4.5h3l-2 3.5" : "M8.5 18.5l-1.2 2.8 M12.5 18.5l-1.2 2.8 M16.5 18.5l-1.2 2.8", kind === "thunder" ? (mono ? c.rain : c.sun) : c.rain, { w: 2 })];
        if (kind === "snow" || kind === "sleet") return [cloud(HIGH), part("M8 19.2h.01 M12 20.6h.01 M16 19.2h.01 M10 22.4h.01 M14 22.4h.01", c.rain, { w: 2.6 })];
        if (kind === "fog") return [cloud("M7 15h10.5a4 4 0 0 0 .6-7.95a5.5 5.5 0 0 0-10.6-1.2A4.6 4.6 0 0 0 7 15z"), part("M4 19h16 M6 22h12", mono ? c.rain : "#94A3B8", { w: 2 })];
        return [cloud("M7 19h10.5a4 4 0 0 0 .6-7.95a5.5 5.5 0 0 0-10.6-1.2A4.6 4.6 0 0 0 7 19z")];
    }
    function wxCells() {
        if (!wx.on || !wx.show || level >= 3) return [];
        var warnC = { yellow: mono ? ink : "#EAB308", orange: mono ? ink : "#F97316", red: mono ? ink : "#DC2626" }[wx.warn] || "";
        var o = { parts: wxParts(wx.kind), size: z.icon + 2, text: wx.temp || "", action: "clock", pad: 4, tip: wx.tip || "" };
        if (warnC) { o.badgeDot = true; o.badgeColor = warnC; }
        return [cell(o)];
    }

    // ---- activity meters ----
    var a = d.act || {};
    var meterDefs = [
        { k: "cpu", label: "CPU", v: a.cpu, hist: a.cpuHist, c: P.cpu },
        { k: "gpu", label: "GPU", v: a.gpu, hist: a.gpuHist, c: P.gpu },
        { k: "mem", label: "MEM", v: a.mem, hist: a.memHist, c: P.mem },
        { k: "swap", label: "SWAP", v: a.swap, hist: a.swapHist, c: P.swap },
        // Network: in and out together, against the recent peak; the number is the speed
        { k: "net", label: "NET", v: a.net, hist: a.netHist, c: P.wifi, text: a.netShort, action: "network" }
    ].filter(function (m) {
        return d.meters[m.k] !== false && m.v !== undefined && m.v >= 0 && (level < 2 || m.k === "cpu" || m.k === "mem");
    });
    function hot(m) { return m.k === "net" ? m.c : m.v >= 90 ? P.crit : m.v >= 75 ? P.low : m.c; }
    var actTip = qsTr("Processor %1%").arg(a.cpu || 0) + (a.gpu >= 0 ? " · " + qsTr("Graphics %1%").arg(a.gpu) : "")
               + " · " + qsTr("Memory %1").arg(a.memText || (a.mem || 0) + "%") + (a.swap >= 0 ? " · " + qsTr("Swap %1").arg(a.swapText || a.swap + "%") : "")
               + qsTr(" (click for Task Manager)");
    var netTip = qsTr("Network %1").arg(a.netText || "") + qsTr(" (click for Network Monitor)");
    var mode = d.activity || "off";
    if (level >= 1 && mode === "graphs") mode = "bars";
    if (level >= 3) mode = "off";
    function actCells() {
        if (mode === "off" || !meterDefs.length || a.cpu === undefined) return [];
        if (mode === "bars")
            return [cell({ bars: meterDefs.map(function (m) { return { v: m.v, c: hot(m) }; }), pad: 4, action: "activity", tip: actTip })];
        if (mode === "graphs")
            return meterDefs.map(function (m) { return cell({ label: m.label, graph: { hist: m.hist || [], c: hot(m) }, pad: 3, action: m.action || "activity", tip: m.k === "net" ? netTip : actTip }); });
        return meterDefs.map(function (m) { return cell({ label: m.label, text: m.text !== undefined ? m.text : m.v + "%", fg: hot(m) === m.c ? ink : hot(m), bold: true, pad: 3, action: m.action || "activity", tip: m.k === "net" ? netTip : actTip }); });
    }

    // ---- groups ----
    function plain(cells) { return { kind: "plain", hue: ink, cells: cells }; }
    function capsule(hue, cells) { return { kind: "tint", hue: hue, cells: cells }; }
    function solid(hue, cells) { return { kind: "solid", hue: hue, cells: cells }; }
    function island(cells) { return { kind: "island", hue: ink, cells: cells }; }

    var hasSound = d.sound.present === true;
    var hasBattery = d.bat.present === true;
    var hasBt = d.bt.present === true;
    var hasBell = d.notesPresent === true;
    var item = {
        sec: { sym: function () { return cell(merge({ parts: shield(), action: "security", tip: tips.sec }, badge(checks, secC))); },
               read: function () { return capsule(secC, [cell({ parts: shield(), text: checking ? "" : checks === 0 ? qsTr("Protected") : qsTr("%1 to check").arg(checks), action: "security", tip: tips.sec })]); } },
        upd: { sym: function () { return cell(merge({ parts: updates(), action: "updates", tip: tips.upd }, badge(upd, P.upd))); },
               read: function () { return capsule(P.upd, [cell({ parts: updates(), text: qsTr("%n update(s)", "", upd), action: "updates", tip: tips.upd })]); } },
        net: { sym: function () { return cell({ parts: network(), action: "quick", tip: tips.net }); },
               read: function () { return capsule(online ? P.wifi : P.red, [cell({ parts: network(), text: level < 2 ? (online ? netName + (d.net.vpn && !vpnSign && level < 1 ? " · VPN" : "") : qsTr("Offline")) : "", action: "quick", tip: tips.net })]); } },
        sound: { sym: function () { return cell({ parts: speaker(), action: "quick", tip: tips.sound }); },
                 read: function () { return capsule(muted ? P.red : P.sound, [cell({ parts: speaker(), text: level < 2 ? (muted ? qsTr("Muted") : vol + "%") : "", action: "quick", tip: tips.sound })]); } },
        bt: { sym: function () { return cell({ parts: bluetooth(), text: budsPct, action: "quick", tip: tips.bt }); },
              read: function () { return capsule(budsC, [cell({ parts: bluetooth(), text: buds ? budsPct : btOn && level < 2 ? String(d.bt.connected) : "", action: "quick", tip: tips.bt })]); } },
        bat: { sym: function () { return cell({ parts: battery(), size: z.big, text: charging && d.bat.full ? qsTr("Full", "battery") : pct + "%", action: "quick", tip: tips.bat }); },
               read: function () {
                   var words = charging ? (d.bat.full ? qsTr("Full", "battery") : qsTr("Charging")) : (level < 1 && d.bat.left ? pct + "% · " + d.bat.left : pct + "%");
                   return capsule(batC, [cell({ parts: battery(), size: z.big, text: words, action: "quick", tip: tips.bat })]);
               } },
        alarm: { sym: function () { return cell({ parts: alarmSign(), action: "clock", tip: al.tip || "" }); },
                 read: function () { return plain([cell({ parts: alarmSign(), text: level < 2 ? (al.time || "") : "", action: "clock", tip: al.tip || "" })]); } },
        bell: { sym: function () { return cell(merge({ parts: bell(), action: "clock", tip: tips.bell }, badge(notes, P.bell))); },
                read: function () { return capsule(P.bell, [cell(merge({ parts: bell(), text: notes > 0 && level < 2 ? String(notes) : "", action: "clock", tip: tips.bell }, level >= 2 ? badge(notes, P.bell) : {}))]); } }
    };
    var available = { sec: true, upd: upd > 0, net: true, sound: hasSound, bt: hasBt, bat: hasBattery, bell: hasBell, act: true, alarm: al.on === true };
    var overflowKeys = level >= 3 ? ["bt", "upd", "act"].filter(function (k) { return !d.onBar || d.onBar.indexOf(k) >= 0; }) : [];
    function shown(k) { return available[k] && overflowKeys.indexOf(k) < 0; }
    var custom = d.custom || {};
    function how(k) { return style === "A" ? "symbol" : style === "B" ? "reading" : style === "X" ? (custom[k] || "symbol") : "symbol"; }

    var groups = [];
    var act = actCells();
    var privCells = function (forSolid) {
        var c = [];
        if (d.privacy.camera) c.push(cell({ parts: forSolid ? white(camera(privC), onHue(privC)) : camera(P.cam), action: "privacy", tip: tips.priv }));
        if (d.privacy.mic) c.push(cell({ parts: forSolid ? white(micro(privC), onHue(privC)) : micro(P.mic), action: "privacy", tip: tips.priv }));
        if (d.privacy.sound) c.push(cell({ parts: forSolid ? white(speakerRec(privC), onHue(privC)) : speakerRec(P.mic), action: "privacy", tip: tips.priv }));
        return c;
    };
    function privRead(words) {
        var c = privCells(true);
        if (level < 3) c.push(cell({ text: words, fg: onHue(privC), bold: true, pad: 2, action: "privacy", tip: tips.priv }));
        return solid(privC, c);
    }
    // What to draw, in the person's order (Control Panel › Appearance › Top bar,
    // or arranged on the bar): d.order, the status items of one part of the
    // bar. priv and remote are the camera's and remote access's lights (the
    // lights that come and go, TopBar.qml); weather, clock and power are
    // items of their own. Without it, the whole bar as before 0.9.6.
    var order = d.order || ["priv", "remote", "sec", "upd", "act", "net", "sound", "bt", "bat", "alarm", "bell", "weather", "clock", "power"];
    // Items of one family sit together in one group, as they always did
    var FAMILY = { sec: "a", upd: "a", act: "b", net: "c", sound: "c", bt: "c", bat: "c", alarm: "c", bell: "d", weather: "d", clock: "d" };
    var run = [], runFamily = "", runIsland = false;
    function flush() { if (run.length) { groups.push(runIsland ? island(run) : plain(run)); run = []; } runFamily = ""; }
    function add(cells, family, inIsland) {
        if (!cells.length) return;
        if (family !== runFamily || inIsland !== runIsland) flush();
        runFamily = family; runIsland = inIsland;
        run = run.concat(cells);
    }
    function put(g) { flush(); groups.push(g); }
    var C = style === "C";
    var overflowShown = false;
    function overflowCell() {
        if (overflowShown) return;
        var moved = function (k) { return overflowKeys.indexOf(k) >= 0; };
        var hidden = (hasBt && moved("bt") ? 1 : 0) + (upd > 0 && moved("upd") ? 1 : 0) + ((mode !== "off" || d.activity !== "off") && moved("act") ? 1 : 0);
        // (d.more: items of the bar's own are in it too, no room for them even at level 3: TopBar.qml)
        if (hidden <= 0 && !d.more) return;
        overflowShown = true;
        var moreCell = cell({ parts: more(), action: "more", tip: qsTr("More") });
        moreCell.item = "more";
        if (upd > 0) { moreCell.badgeDot = true; moreCell.badgeColor = P.upd; moreCell.pad = 6; }
        // (before the group just before it: the clock's, in Zirah's own order)
        flush();
        groups.splice(Math.max(0, groups.length - 1), 0, plain([moreCell]));
    }
    // Each cell knows its item (StatusRow.itemAt: the right click's "Hide …", the bell's menu)
    function tag(k) {
        for (var gi = 0; gi < groups.length; ++gi)
            for (var ci = 0; ci < groups[gi].cells.length; ++ci) if (groups[gi].cells[ci].item === undefined) groups[gi].cells[ci].item = k;
        for (var ri = 0; ri < run.length; ++ri) if (run[ri].item === undefined) run[ri].item = k;
    }
    for (var i = 0; i < order.length; ++i) {
        placeItem(order[i]);
        tag(order[i]);
    }
    function placeItem(k) {
        if (k === "priv") {
            if (!priv) return;
            if (C) put(privRead((d.privacy.camera ? qsTr("Camera") : d.privacy.mic && d.privacy.sound ? qsTr("Mic + sound") : d.privacy.mic ? qsTr("Mic") : qsTr("Sound")) + " · " + privWho));
            else put(how("priv") === "reading" ? privRead(privWho) : plain(privCells(false)));
            return;
        }
        if (k === "remote") {
            var extra = remoteGroups().concat(aiGroups());
            for (var e = 0; e < extra.length; ++e) put(extra[e]);
            return;
        }
        if (k === "sec" && C) {
            if (checking || (checks > 0 && !d.sec.urgent)) put(island([cell({ parts: shield(), text: level < 2 && !checking ? qsTr("Check %1").arg(checks) : "", action: "security", tip: tips.sec })]));
            else put(solid(secC, [cell({ parts: white(shield(), onHue(secC)), text: level < 2 ? (checks === 0 ? qsTr("Secure") : qsTr("Check %1").arg(checks)) : "", fg: onHue(secC), bold: true, action: "security", tip: tips.sec })]));
            return;
        }
        if (k === "weather") { add(wxCells(), "d", false); return; }
        if (k === "clock") { add([cal()], "d", false); return; }
        if (k === "power") {
            // The » menu on the narrowest bar, near the power button
            overflowCell();
            // The power button: always the last thing on the bar, at every width
            // (lock, sleep, log out, restart, shut down; the canvas board "Power menu")
            put(plain([cell({ parts: [lit("M12 3v8 M6.4 6.4a8 8 0 1 0 11.2 0", ink, { w: sw + 0.3 })], action: "power", pad: 4,
                                 tip: qsTr("Power: lock, sleep, log out, restart, shut down") })]));
            flush();
            return;
        }
        if (!item[k] && k !== "act") return;
        // The VPN, hotspot and metered signs go just before the network item
        if (k === "net") {
            var signs = signGroups();
            for (var s = 0; s < signs.length; ++s) put(signs[s]);
        }
        if (!shown(k)) return;
        if (k === "act") {
            if (!act.length) return;
            if (C) put(island(act));
            else if (how(k) === "reading") put(capsule(P.cpu, act));
            else add(act, "b", false);
            return;
        }
        if (C) {
            if (k === "upd" || k === "bell") add([item[k].sym()], FAMILY[k], false);
            else add([item[k].sym()], "c", true);
            return;
        }
        if (how(k) === "reading") put(item[k].read());
        else add([item[k].sym()], FAMILY[k] || k, false);
    }
    flush();
    var overflow = [];
    if (overflowKeys.length) {
        if (hasBt && overflowKeys.indexOf("bt") >= 0) overflow.push({ parts: bluetooth(), text: tips.bt, action: "quick" });
        if (upd > 0 && overflowKeys.indexOf("upd") >= 0) overflow.push({ parts: updates(), text: tips.upd, action: "updates" });
        if (d.activity !== "off" && a.cpu !== undefined && overflowKeys.indexOf("act") >= 0) overflow.push({ parts: [], bars: meterDefs.map(function (m) { return { v: m.v, c: hot(m) }; }), text: actTip.replace(" (click for Task Manager)", ""), action: "activity" });
    }
    return { groups: groups, overflow: overflow, z: z, palette: P };
}
