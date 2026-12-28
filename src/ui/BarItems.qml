pragma Singleton
import QtQuick

// What can be on the top bar, for the bar itself (TopBar.qml, BarZones.qml),
// arranging it (ArrangeBar.qml) and Control Panel › Appearance › Top bar:
// each item's name and line icon (24-unit box), the three ready-made bars,
// and the lights that come and go. The rules are the shell's own
// (shell.cpp, normalizeTopBar): Start stays first and Power last; Security,
// the network and the lights that come and go can move but never leave.
// The canvas board "TopBarYourWay" (21 Dec 2026).

QtObject {
    // The status items, drawn by StatusRow (barmodel.js); the rest are items of their own
    readonly property var statusIds: ["sec", "upd", "act", "net", "sound", "bt", "bat", "alarm", "bell", "weather", "clock", "power"]
    readonly property var pinned: ["start", "power"]
    readonly property var staysOn: ["start", "power", "sec", "net", "lights"]
    readonly property var startOwn: ["start", "over"]
    readonly property var endOwn: ["lights", "flag", "professor", "sec", "upd", "act", "net", "sound", "bt", "bat", "alarm", "bell", "weather", "clock", "power"]
    readonly property var extras: ["shot", "clip", "emoji", "search", "spaces", "desk", "dnd"]

    // The bar's own items with no room even at its tightest: they are in its »
    // menu now (TopBar.qml sets it; MorePanel.qml lists them, ArrangeBar.qml marks them)
    property var movedOff: []
    // Which go into » first, when they must, first to last: the buttons that
    // have a shortcut, widgets, Workspaces, Overview, the
    // keyboard, the professor. The others never go (they stay on the bar, or
    // are status items, which have narrow looks of their own: barmodel.js).
    readonly property var moveOrder: ["shot", "clip", "emoji", "search", "desk", "dnd", "plugin", "spaces", "over", "flag", "professor"]
    function moveRank(id) { return moveOrder.indexOf(isPlugin(id) ? "plugin" : id); }

    // Plugins' items ("plugin:" and the plugin's id, src/widgets/CONTRACT.md):
    // the shell (Plugins.names) and Control Panel (the widget host's list) fill these in
    property var pluginNames: ({})
    property var pluginSymbols: ({})
    function isPlugin(id) { return typeof id === "string" && id.indexOf("plugin:") === 0 }
    function iconOf(id) { return isPlugin(id) ? symbolPath(pluginSymbols[id] || "puzzle") : (icons[id] || "") }

    // The symbols a plugin or a widget may use (the Widgets kit's Symbol, the
    // shell's pluginitems.cpp has the same names); Zirah's own (the shield, the
    // network, the camera, the lock) are never among them
    readonly property var symbols: ({
        tomato: "M12 7.5c-4.4 0-7.5 2.9-7.5 6.6S7.6 20.5 12 20.5s7.5-2.7 7.5-6.4S16.4 7.5 12 7.5z M12 7.5V4.5 M9 6.2c1.2.9 2 1.2 3 1.3 1-.1 1.8-.4 3-1.3",
        timer: "M12 8v5l3 2 M12 4.5a8.5 8.5 0 1 0 0 17a8.5 8.5 0 1 0 0-17z M10 2h4",
        clock: "M12 7v5.5l3.5 2 M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z",
        star: "M12 3.5l2.6 5.4 5.9.8-4.3 4.1 1 5.8L12 16.9l-5.2 2.7 1-5.8-4.3-4.1 5.9-.8z",
        heart: "M12 20s-7.5-4.6-7.5-10.2A4.3 4.3 0 0 1 12 7.2a4.3 4.3 0 0 1 7.5 2.6C19.5 15.4 12 20 12 20z",
        sun: "M12 1.8v2.4 M12 19.8v2.4 M1.8 12h2.4 M19.8 12h2.4 M4.8 4.8l1.7 1.7 M17.5 17.5l1.7 1.7 M4.8 19.2l1.7-1.7 M17.5 6.5l1.7-1.7 M12 7a5 5 0 1 0 0 10a5 5 0 1 0 0-10z",
        moon: "M20 14.5A8 8 0 1 1 9.5 4a6.5 6.5 0 0 0 10.5 10.5z",
        cloud: "M7 18h10.5a4 4 0 0 0 .6-7.95a5.5 5.5 0 0 0-10.6-1.2A4.6 4.6 0 0 0 7 18z",
        rain: "M7 14.5h10.5a4 4 0 0 0 .6-7.95a5.5 5.5 0 0 0-10.6-1.2A4.6 4.6 0 0 0 7 14.5z M8.5 17.5l-1 3 M12.5 17.5l-1 3 M16.5 17.5l-1 3",
        snow: "M12 3v18 M4.2 7.5l15.6 9 M4.2 16.5l15.6-9 M9.5 4.5L12 6.5l2.5-2 M9.5 19.5L12 17.5l2.5 2",
        music: "M9 18V5.5l11-2v12.5 M9 18a3 3 0 1 1-6 0a3 3 0 1 1 6 0z M20 16a3 3 0 1 1-6 0a3 3 0 1 1 6 0z",
        book: "M4 5.5A2.5 2.5 0 0 1 6.5 3H20v15H6.5A2.5 2.5 0 0 0 4 20.5z M4 20.5A2.5 2.5 0 0 0 6.5 21H20",
        cup: "M5 8h11v6a5 5 0 0 1-10 0z M16 9.5h1.5a2.5 2.5 0 0 1 0 5H16 M8 3.5v2 M11 3.5v2",
        ball: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M5.6 6.6c2.6 1.6 2.6 9.2 0 10.8 M18.4 6.6c-2.6 1.6-2.6 9.2 0 10.8",
        leaf: "M5 19c0-8 5-14 15-14 0 10-6 15-14 15 M5 19l7-7",
        flag: "M5 21V4 M5 4h11l-2 4 2 4H5",
        bolt: "M13 2.5L4.5 13.5H11l-1 8 8.5-11H12z",
        home: "M3.5 11L12 4l8.5 7 M6 9.5V20h12V9.5 M10 20v-5h4v5",
        chart: "M5 19v-6 M10 19V7 M15 19v-4 M20 19V9",
        check: "M5 12.5l4.5 4.5L19 7.5",
        pause: "M8 5v14 M16 5v14",
        play: "M7 4.5l12 7.5-12 7.5z",
        skip: "M5 5l9 7-9 7z M18 5v14",
        plus: "M12 5v14 M5 12h14",
        minus: "M5 12h14",
        "bell-off": "M6 16.4V11a6 6 0 0 1 9.4-4.9 M18 11v5.4l1.8 1.8H8 M10 20.4a2 2 0 0 0 4 0 M3 3l18 18",
        puzzle: "M5 7h3.5a2 2 0 1 1 4 0H16v3.5a2 2 0 1 1 0 4V19H5v-4.5a2 2 0 1 0 0-4z"
    })
    function symbolPath(name) { return symbols[name] || symbols.puzzle }

    readonly property var icons: ({
        start: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M12 8v8 M8.5 12h7",
        over: "M3 4.5h10v7.5H3z M10 11h11v8.5H10z",
        app: "M4 5h16v14H4z M4 9h16 M8 13h8",
        menus: "M4 6h16 M4 12h10 M4 18h13",
        lights: "M9 18V5.5l11-2v12.5 M9 18a3 3 0 1 1-6 0a3 3 0 1 1 6 0z M20 16a3 3 0 1 1-6 0a3 3 0 1 1 6 0z",
        flag: "M3 7h18v10H3z M7 11h.01 M11 11h.01 M15 11h.01 M8 14h8",
        professor: "M12 3.5a5 5 0 1 0 0 10a5 5 0 1 0 0-10z M4.5 21a7.5 7.5 0 0 1 15 0 M9.5 8.5h1.5 M13 8.5h1.5",
        sec: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M8.6 12.1l2.4 2.4 4.5-4.7",
        upd: "M5 4.5h14v15H5z M12 7.5v7.5 M8.6 11.8L12 15.2l3.4-3.4",
        act: "M5 19v-6 M10 19V7 M15 19v-4 M20 19V9",
        net: "M2.6 9.2a13.5 13.5 0 0 1 18.8 0 M5.6 12.4a9.2 9.2 0 0 1 12.8 0 M8.7 15.6a4.8 4.8 0 0 1 6.6 0 M12 18.6h.01",
        sound: "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M15.6 9.6a3.5 3.5 0 0 1 0 4.8 M18.2 7.1a7.2 7.2 0 0 1 0 9.8",
        bt: "M7 7.6l10 8.9-5 4.4V3.1l5 4.4-10 8.9",
        bat: "M5 7.5h12a2 2 0 0 1 2 2v5a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-5a2 2 0 0 1 2-2z M21 10.6v2.8 M5.5 10h6v4h-6z",
        alarm: "M12 5.5a7.5 7.5 0 1 0 0 15a7.5 7.5 0 1 0 0-15z M12 9.5v3.5l2.5 1.5 M4.5 4.5L2.5 6.5 M19.5 4.5l2 2",
        bell: "M6 16.4V11a6 6 0 0 1 12 0v5.4l1.8 1.8H4.2z M10 20.4a2 2 0 0 0 4 0",
        weather: "M12 1.8v2.4 M12 19.8v2.4 M1.8 12h2.4 M19.8 12h2.4 M4.8 4.8l1.7 1.7 M17.5 17.5l1.7 1.7 M4.8 19.2l1.7-1.7 M17.5 6.5l1.7-1.7 M12 7a5 5 0 1 0 0 10a5 5 0 1 0 0-10z",
        clock: "M12 7v5.5l3.5 2 M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z",
        power: "M12 3v8 M6.4 6.4a8 8 0 1 0 11.2 0",
        shot: "M4 8.5V5h3.5 M16.5 5H20v3.5 M20 15.5V19h-3.5 M7.5 19H4v-3.5 M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z",
        clip: "M8.5 3.5h7v3h-7z M6.5 5H5v16h14V5h-1.5 M8 11h8 M8 15h5.5",
        emoji: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M8.5 14.2a4.5 4.5 0 0 0 7 0 M9 9.5h.01 M15 9.5h.01",
        search: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20.5 20.5",
        spaces: "M3 6h8v5.5H3z M13 6h8v5.5h-8z M3 13.5h8v4.5H3z M13 13.5h8v4.5h-8z",
        desk: "M3 5h18v12H3z M8 21h8 M12 17v4",
        dnd: "M20 14.5A8 8 0 1 1 9.5 4a6.5 6.5 0 0 0 10.5 10.5z",
        // (marks of the arranging, and the lights' own)
        plug: "M9 3v5 M15 3v5 M6.5 8h11v3.5a5.5 5.5 0 0 1-11 0z M12 17v4",
        pin: "M12 16.5v5 M9 3h6l-.8 5.2 3.3 2.8v2H6.5v-2l3.3-2.8z",
        lock: "M7.5 11V8a4.5 4.5 0 0 1 9 0v3 M5.5 11h13v9.5h-13z",
        grip: "M9 6h.01 M15 6h.01 M9 12h.01 M15 12h.01 M9 18h.01 M15 18h.01",
        hide: "M3 3l18 18 M10.6 5.1A9.7 9.7 0 0 1 12 5c6 0 9.5 7 9.5 7a17 17 0 0 1-2.6 3.4 M6.6 6.6A16.5 16.5 0 0 0 2.5 12s3.5 7 9.5 7a9.4 9.4 0 0 0 4.4-1.1",
        settings: "M4 6h10 M18 6h2 M4 12h4 M12 12h8 M4 18h12 M20 18h0 M14 4v4 M8 10v4 M16 16v4",
        music: "M9 18V5.5l11-2v12.5 M9 18a3 3 0 1 1-6 0a3 3 0 1 1 6 0z M20 16a3 3 0 1 1-6 0a3 3 0 1 1 6 0z",
        timer: "M12 8v5l3 2 M12 4.5a8.5 8.5 0 1 0 0 17a8.5 8.5 0 1 0 0-17z M10 2h4",
        event: "M4 6h16v14H4z M4 10h16 M8 3.5v4 M16 3.5v4",
        phone: "M8 2.5h8a2 2 0 0 1 2 2v15a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2v-15a2 2 0 0 1 2-2z M11 18h2",
        clouds: "M7 18h10.5a4 4 0 0 0 .6-7.95a5.5 5.5 0 0 0-10.6-1.2A4.6 4.6 0 0 0 7 18z",
        travel: "M4 8h16v11H4z M9 8V5h6v3 M4 12.5h16",
        games: "M7 8h10a4.5 4.5 0 0 1 4.4 5.4l-.6 3a2.4 2.4 0 0 1-4.2 1L15 15.5H9l-1.6 1.9a2.4 2.4 0 0 1-4.2-1l-.6-3A4.5 4.5 0 0 1 7 8z M7.5 10.5v3 M6 12h3 M15.5 11h.01 M17.5 13h.01",
        once: "M5 11h14v10H5z M8 11V7a4 4 0 0 1 8 0v4 M12 15v2",
        keys: "M3 7h18v10H3z M7 11h.01 M11 11h.01 M15 11h.01 M8 14h8",
        rec: "M12 6.5a5.5 5.5 0 1 0 0 11a5.5 5.5 0 1 0 0-11z",
        cast: "M3 8V6a2 2 0 0 1 2-2h14a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2h-6 M3 12a8 8 0 0 1 8 8 M3 16a4 4 0 0 1 4 4 M3 20h.01",
        camera: "M3.5 7.5h11v9h-11z M14.5 10.8l6-3.3v9l-6-3.3z",
        reader: "M2.5 12s3.5-6 9.5-6 9.5 6 9.5 6-3.5 6-9.5 6-9.5-6-9.5-6z M12 9.5a2.5 2.5 0 1 0 0 5a2.5 2.5 0 1 0 0-5z"
    })

    function name(id) {
        switch (id) {
        case "start": return qsTr("Start");
        case "over": return qsTr("Overview");
        case "lights": return qsTr("Lights that come and go");
        case "flag": return qsTr("Keyboard");
        case "professor": return qsTr("The professor");
        case "sec": return qsTr("Security");
        case "upd": return qsTr("Updates");
        case "act": return qsTr("Activity meters");
        case "net": return qsTr("Network");
        case "sound": return qsTr("Sound");
        case "bt": return qsTr("Bluetooth");
        case "bat": return qsTr("Battery");
        case "alarm": return qsTr("Alarm");
        case "bell": return qsTr("Notifications");
        case "weather": return qsTr("Weather");
        case "clock": return qsTr("Date and time");
        case "power": return qsTr("Power");
        case "shot": return qsTr("Screenshot");
        case "clip": return qsTr("Clipboard");
        case "emoji": return qsTr("Emoji");
        case "search": return qsTr("Search");
        case "spaces": return qsTr("Workspaces");
        case "desk": return qsTr("Show desktop");
        case "dnd": return qsTr("Do Not Disturb");
        }
        if (isPlugin(id)) return pluginNames[id] || qsTr("A plugin");
        return id;
    }

    // The lights that come and go, in the bar's order; locked ones always show
    // (something records, is cast, watches or reads the screen)
    function lights() {
        return [
            { id: "music", name: qsTr("Music"), icon: icons.music, locked: false },
            { id: "timer", name: qsTr("Timer"), icon: icons.timer, locked: false },
            { id: "event", name: qsTr("Next event"), icon: icons.event, locked: false },
            { id: "phone", name: qsTr("Phone"), icon: icons.phone, locked: false },
            { id: "games", name: qsTr("Controllers and game mode"), icon: icons.games, locked: false },
            { id: "clouds", name: qsTr("Cloud drives"), icon: icons.clouds, locked: false },
            { id: "travel", name: qsTr("Travel"), icon: icons.travel, locked: false },
            { id: "once", name: qsTr("Just this once"), icon: icons.once, locked: false },
            { id: "keys", name: qsTr("Sticky keys"), icon: icons.keys, locked: false },
            { id: "rec", name: qsTr("Recording"), icon: icons.rec, locked: true },
            { id: "cast", name: qsTr("Cast"), icon: icons.cast, locked: true },
            { id: "camera", name: qsTr("Camera and microphone"), icon: icons.camera, locked: true },
            { id: "reader", name: qsTr("Screen reader"), icon: icons.reader, locked: true }
        ]
    }

    function layoutOf(start, middle, end) { return { start: start, middle: middle, end: end }; }

    // "Start from": Zirah's own bar, the clock in the middle, just the basics (as shell.cpp's presetLayout)
    function preset(which) {
        if (which === "clock") return layoutOf(startOwn.slice(), ["clock"], endOwn.filter(function (k) { return k !== "clock"; }));
        if (which === "basics") return layoutOf(["start"], [], ["lights", "sec", "upd", "net", "sound", "bat", "bell", "clock", "power"]);
        return layoutOf(startOwn.slice(), [], endOwn.slice());
    }

    function same(a, b) {
        if (!a || !b) return false;
        var zones = ["start", "middle", "end"]
        for (var z = 0; z < 3; ++z) {
            var x = a[zones[z]] || [], y = b[zones[z]] || []
            if (x.length !== y.length) return false;
            for (var i = 0; i < x.length; ++i) if (x[i] !== y[i]) return false;
        }
        return true;
    }

    // Which of the three ready-made bars this is, or ""
    function presetOf(layout) {
        var names = ["own", "clock", "basics"]
        for (var i = 0; i < names.length; ++i) if (same(layout, preset(names[i]))) return names[i]
        return "";
    }

    function onBar(layout, id) {
        return (layout.start || []).indexOf(id) >= 0 || (layout.middle || []).indexOf(id) >= 0 || (layout.end || []).indexOf(id) >= 0;
    }

    function canLeave(id) { return staysOn.indexOf(id) < 0; }
    function canMove(id) { return pinned.indexOf(id) < 0; }

    // Every item on the bar, in order
    function all(layout) { return (layout.start || []).concat(layout.middle || [], layout.end || []); }

    function copy(layout) { return layoutOf((layout.start || []).slice(), (layout.middle || []).slice(), (layout.end || []).slice()); }

    // The layout with `id` taken from where it is and put in `zone` at `index`
    // (counted among the others there); Start stays first, Power last
    function moved(layout, id, zone, index) {
        var l = copy(layout);
        var zones = ["start", "middle", "end"]
        for (var z = 0; z < 3; ++z) l[zones[z]] = l[zones[z]].filter(function (k) { return k !== id; });
        if (zone === "") return l;
        var list = l[zone]
        var lo = zone === "start" ? 1 : 0, hi = zone === "end" ? list.length - 1 : list.length;
        list.splice(Math.max(lo, Math.min(hi, index)), 0, id);
        return l;
    }

    // One step along the bar for the keyboard (← →): the zones' edges are steps
    // too, so an item walks from the start's end into the middle and on
    function stepped(layout, id, forward) {
        var flat = ["start"].concat(layout.start.slice(1), ["|"], layout.middle, ["|"], layout.end.slice(0, -1), ["power"]);
        var i = flat.indexOf(id);
        if (i < 0) return layout;
        var j = forward ? i + 1 : i - 1;
        if (j <= 0 || j >= flat.length - 1) return layout;
        flat[i] = flat[j]; flat[j] = id;
        var parts = [[], [], []], p = 0;
        for (var n = 0; n < flat.length; ++n) {
            if (flat[n] === "|") { ++p; continue; }
            parts[p].push(flat[n]);
        }
        return layoutOf(parts[0], parts[1], parts[2]);
    }
}
