import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Phone
import "Glyphs.js" as G

// Zirah Phone's window "Phone" (canvas boards PhoneAnswer and PhoneMessages),
// in the window USB Maker draws: the theme's backdrop with the sidebar and the
// page floating on it. With no phone linked it starts on "Can I see my
// phone's messages?"; linking has its own steps in the sidebar.
Window {
    id: win
    width: 1180; height: 740
    minimumWidth: 900; minimumHeight: 580
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Phone")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property bool mono: t.style === "mono"
    readonly property bool dark: Theme.dark
    readonly property var st: Phone.status
    readonly property var ph: Phone.phone
    readonly property bool linked: Phone.phones.length > 0
    readonly property bool iphone: ph.kind === "iphone"
    readonly property bool linking: Phone.page === "link"
    readonly property bool before: !linked && !linking || Phone.page === "answer" || (Phone.page === "works" && !linked)
    property real now: Date.now()
    Timer { interval: 1000; repeat: true; running: true; onTriggered: win.now = Date.now() }

    // The phone link's own hue: teal
    readonly property color teal: mono ? c.text : dark ? "#2DD4BF" : "#0D9488"
    function tone(name) {
        switch (name) {
        case "ok": return mono ? c.text : (dark ? Qt.lighter(c.ok, 1.25) : Qt.darker(c.ok, 1.35))
        case "warn": return mono ? c.text : (dark ? Qt.lighter(c.warn, 1.2) : Qt.darker(c.warn, 1.6))
        case "bad": return mono ? c.text : (dark ? Qt.lighter(c.bad, 1.3) : c.bad)
        case "accent": return mono ? c.text : (dark ? Qt.lighter(c.accent, 1.2) : Qt.darker(c.accent, 1.08))
        case "teal": return teal
        default: return c.text
        }
    }
    function fill(name) { return mono ? c.text : name === "ok" ? c.ok : name === "warn" ? c.warn : name === "bad" ? c.bad : name === "teal" ? teal : c.accent }
    function soft(name, a) { return mono ? "transparent" : Qt.alpha(fill(name), a === undefined ? (dark ? 0.2 : 0.13) : a) }
    function when(ms) {
        if (!ms) return ""
        const d = new Date(ms), today = new Date(win.now)
        if (d.toDateString() === today.toDateString()) return Qt.formatTime(d, "hh:mm")
        const y = new Date(win.now - 86400000)
        if (d.toDateString() === y.toDateString()) return qsTr("Yesterday")
        if (win.now - ms < 6 * 86400000) return Qt.formatDate(d, "ddd")
        return Qt.formatDate(d, "d MMM")
    }
    function personName(p) { return p ? (p.name || p.number || "") : "" }
    function initials(s) {
        // Letters only (a number has no initials); no regular-expression classes
        // for letters in QML's JavaScript, so a letter is what has two cases
        const isLetter = (ch) => ch.toUpperCase() !== ch.toLowerCase()
        const words = String(s || "").split(/\s+/).map(w => Array.from(w).filter(isLetter).join("")).filter(w => w !== "")
        if (!words.length) return "#"
        return (words[0][0] + (words.length > 1 ? words[words.length - 1][0] : "")).toUpperCase()
    }
    readonly property var avatarHues: ["#0EA5E9", "#E11D48", "#DB2777", "#7C3AED", "#0D9488", "#EA580C", "#4F46E5", "#16A34A", "#CA8A04"]
    function hue(s) { let h = 0; for (const ch of String(s)) h = (h * 31 + ch.charCodeAt(0)) % 9973; return mono ? c.text : avatarHues[h % avatarHues.length] }
    function phoneWhere(p) {
        if (!p || !p.id) return ""
        if (p.kind === "iphone") {
            if (p.iphone && p.iphone.map) return qsTr("Bluetooth · linked %1").arg(Qt.formatTime(new Date(p.since || win.now), "hh:mm"))
            if (p.iphone && p.iphone.gone) return qsTr("Out of reach since %1").arg(Qt.formatTime(new Date(p.iphone.gone), "hh:mm"))
            return qsTr("Bluetooth · waiting for it")
        }
        if (!p.here) return p.lastSeen ? qsTr("Last here %1").arg(when(p.lastSeen)) : qsTr("Not here now")
        const net = st.network && st.network.name ? st.network.name : qsTr("Wi-Fi")
        const s = p.signal && Object.keys(p.signal).length ? p.signal[Object.keys(p.signal)[0]] : null
        return s ? qsTr("%1 · signal %2 of 4").arg(net).arg(s.bars) : net
    }

    Connections {
        target: Phone
        function onShowRequested() {
            if (win.visibility === Window.Minimized) win.showNormal()
            win.raise()
            win.requestActivate()
        }
    }
    // ---- commands: one list (CommandList.qml) for the menu button, F10, the top bar and the check ----
    readonly property var page: pageLoader.item
    CommandList {
        id: commands
        window: win
        appName: qsTr("Phone")
        helpAbout: "app:org.zirah.Phone"
        spelling: true     // Edit › Next Misspelt Word, Check Spelling Here (SpellCheck.qml)
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("go"),
                { id: "phone", title: qsTr("Phone"), icon: G.phone }]
        entries: () => {
            const link = qsTr("Link a phone first")
            const media = win.ph.media || {}
            const shares = win.ph.shares || {}
            const onMessages = Phone.page === "messages" && !!win.page && typeof win.page.sendNow === "function"
            const go = (id, label, words, on) => ({ id: id, menu: "go", label: label, checked: on === undefined ? Phone.page === id : on,
                                                    enabled: win.linked, reason: link, words: words })
            const canRing = win.linked && !win.iphone && !!win.ph.here && shares.ring !== false
            const canMedia = win.linked && !win.iphone && !!media.player
            const kinds = (p) => Phone.phones.filter(q => q.kind === p.kind).length > 1 ? p.name : (p.kind === "iphone" ? qsTr("iPhone") : qsTr("Android"))
            return [
                { id: "newMessage", menu: "file", label: qsTr("New Message…"), shortcut: "Ctrl+N", enabled: win.linked, reason: link,
                  words: qsTr("text sms write compose") },
                { separator: true, menu: "file" },
                { id: "linkAndroid", menu: "file", label: qsTr("Link an Android Phone…"), words: qsTr("pair connect add kde connect") },
                { id: "linkIphone", menu: "file", label: qsTr("Link an iPhone…"), words: qsTr("pair connect add bluetooth") },
                { id: "unlink", menu: "file", label: win.linked ? qsTr("Unlink %1…").arg(win.ph.name || "") : qsTr("Unlink…"), enabled: win.linked,
                  reason: link, words: qsTr("forget remove disconnect") },
                { id: "find", menu: "edit", label: qsTr("Search Messages"), shortcut: "Ctrl+F", enabled: win.linked, reason: link, words: qsTr("find look for") },
                go("messages", qsTr("Messages"), qsTr("texts sms conversations")),
                go("notifications", qsTr("Notifications"), qsTr("alerts")),
                go("calls", qsTr("Calls"), qsTr("missed recent")),
                go("phone", qsTr("This Phone"), qsTr("battery ring music")),
                { separator: true, menu: "go" },
                { id: "works", menu: "go", label: qsTr("What Works"), checked: Phone.page === "works", words: qsTr("features") },
                { id: "answer", menu: "go", label: qsTr("What You Get"), checked: Phone.page === "answer", words: qsTr("before you link") },
                { separator: true, menu: "go" },
                { id: "switchPhone", menu: "go", label: qsTr("Phone"), enabled: Phone.phones.length > 1, reason: qsTr("Only one phone is linked"),
                  words: qsTr("switch other"),
                  submenu: Phone.phones.map((p, i) => ({ id: "switchPhone:" + i, label: kinds(p), checked: p.id === Phone.current })) },
                { id: "older", menu: "go", label: qsTr("Older Messages"),
                  enabled: onMessages && !win.iphone && (Phone.thread.messages || []).length >= 40,
                  reason: qsTr("Only in a long conversation from an Android phone"), words: qsTr("earlier history more") },
                { id: "send", menu: "phone", label: qsTr("Send"), shortcut: "Return", enabled: onMessages && win.page.canSend,
                  reason: qsTr("Type a message first"), words: qsTr("reply text") },
                { separator: true, menu: "phone" },
                { id: "ring", menu: "phone", label: win.ph.ringing ? qsTr("Stop Ringing") : qsTr("Ring My Phone"), enabled: canRing,
                  reason: !win.linked ? link : win.iphone ? qsTr("An iPhone can’t be rung from here") : !win.ph.here ? qsTr("The phone isn’t near")
                                                                                                  : qsTr("Ringing is off on the phone"),
                  words: qsTr("find lost loud") },
                { separator: true, menu: "phone" },
                { id: "mediaPrevious", menu: "phone", label: qsTr("Previous Track"), enabled: canMedia, reason: qsTr("Nothing is playing on the phone"),
                  words: qsTr("music back") },
                { id: "mediaPlayPause", menu: "phone", label: media.isPlaying ? qsTr("Pause the Music") : qsTr("Play the Music"), enabled: canMedia,
                  reason: qsTr("Nothing is playing on the phone"), words: qsTr("music pause play") },
                { id: "mediaNext", menu: "phone", label: qsTr("Next Track"), enabled: canMedia, reason: qsTr("Nothing is playing on the phone"),
                  words: qsTr("music skip") }]
        }
        onTriggered: (id) => win.run(id)
    }
    function tipOf(id) { return commands.tipOf(id) }
    function run(id) {
        const [what, n] = id.split(":")
        switch (what) {
        case "newMessage": if (linked) { Phone.page = "messages"; Phone.sheet = "new" } break
        case "linkAndroid": Phone.page = "link"; Phone.step = "android-app"; break
        case "linkIphone": Phone.page = "link"; Phone.step = "iphone-pair"; break
        case "unlink":
            // This phone's own two steps: "Unlink now" or "Keep it"
            Phone.page = "phone"
            Qt.callLater(() => { if (win.page && win.page.confirm !== undefined) win.page.confirm = true })
            break
        case "find":
            Phone.page = "messages"
            Qt.callLater(() => { if (win.page && typeof win.page.focusSearch === "function") win.page.focusSearch() })
            break
        case "messages": case "notifications": case "calls": case "phone": case "works": case "answer": Phone.page = what; break
        case "switchPhone": if (Phone.phones[Number(n)]) Phone.current = Phone.phones[Number(n)].id; break
        case "older": Phone.older(); break
        case "send": if (win.page && typeof win.page.sendNow === "function") win.page.sendNow(); break
        case "ring": Phone.ring(!ph.ringing); break
        case "mediaPrevious": Phone.media("Previous"); break
        case "mediaPlayPause": Phone.media("PlayPause"); break
        case "mediaNext": Phone.media("Next"); break
        }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+N"; onActivated: commands.run("newMessage") }
    Shortcut { sequence: StandardKey.Find; onActivated: commands.run("find") }
    Shortcut { sequence: "Escape"; enabled: Phone.sheet !== ""; onActivated: Phone.sheet = "" }

    component SideRow: Rectangle {
        id: row
        property bool on: false
        property string glyph: ""
        property string label: ""
        property string value: ""
        property string number: ""       // a step's number ("" for a check)
        property bool done: false
        signal activated()
        readonly property color ink: on ? win.t.selText : win.t.sideText
        readonly property color flat: on ? win.t.selBg : (rowMouse.containsMouse || activeFocus ? win.t.sideHover : "transparent")
        width: parent ? parent.width : 0; height: 32
        radius: win.c.itemRadius
        gradient: Gradient {
            GradientStop { position: 0; color: row.on && win.t.selGrad.length === 2 ? win.t.selGrad[0] : row.flat }
            GradientStop { position: 1; color: row.on && win.t.selGrad.length === 2 ? win.t.selGrad[1] : row.flat }
        }
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: label + (value !== "" ? ", " + value : "")
        Keys.onReturnPressed: activated()
        Keys.onSpacePressed: activated()
        Rectangle {
            x: 7; anchors.verticalCenter: parent.verticalCenter
            width: row.glyph !== "" ? 22 : 18; height: width
            radius: row.glyph !== "" ? (win.c.square ? 0 : 5) : width / 2
            color: row.done ? win.fill("ok") : row.on ? (win.mono ? win.t.selText : win.c.accent) : Qt.alpha(row.ink, win.mono ? 0 : 0.08)
            border.width: win.mono && !row.on ? 1 : 0; border.color: row.ink
            PathIcon {
                visible: row.glyph !== "" || row.done
                anchors.centerIn: parent; size: row.done ? 12 : 14; lineWidth: 2.2
                path: row.done ? G.check : row.glyph
                color: row.done || row.on ? (win.mono ? win.t.selBg : "#FFFFFF") : row.ink
            }
            Text {
                visible: row.glyph === "" && !row.done
                anchors.centerIn: parent; text: row.number
                color: row.on ? (win.mono ? win.t.selBg : "#FFFFFF") : row.ink
                font.family: win.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
            }
        }
        Text {
            x: 38; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - valueBadge.width - 14; elide: Text.ElideRight
            text: row.label; color: row.ink
            font.family: win.t.font; font.pixelSize: Theme.fs(12.5); font.weight: row.on ? Font.DemiBold : Font.Normal
        }
        Rectangle {
            id: valueBadge
            visible: row.value !== ""
            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
            width: visible ? Math.max(18, valueText.implicitWidth + 10) : 0; height: 18; radius: win.c.square ? 0 : 9
            color: row.on ? Qt.alpha(row.ink, 0.18) : (win.mono ? "transparent" : win.c.accent)
            border.width: win.mono ? 1 : 0; border.color: row.ink
            Text { id: valueText; anchors.centerIn: parent; text: row.value; color: row.on || win.mono ? row.ink : "#FFFFFF"
                   font.family: win.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
        }
        MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: row.activated() }
    }
    component SideHead: Text {
        leftPadding: 8; topPadding: 12; bottomPadding: 4
        color: win.t.sideMuted; font.family: win.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
        font.capitalization: Font.AllUppercase; font.letterSpacing: 0.4
        Accessible.role: Accessible.Heading
    }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            commands: commands
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }

        // ---- the sidebar
        Panel {
            id: sidebar
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 232
            height: frame.height - y - frame.gap
            Column {
                x: 10; y: 12
                width: parent.width - 20
                spacing: 2
                Item {
                    width: parent.width; height: 52
                    AppIcon { id: mark; x: 4; anchors.verticalCenter: parent.verticalCenter; appId: "org.zirah.Phone"; size: 38 }
                    Column {
                        anchors.left: mark.right; anchors.leftMargin: 10; anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Phone"); color: win.t.sideText
                               font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
                        Text {
                            width: parent.width; elide: Text.ElideRight; color: win.t.sideMuted
                            font.family: win.t.font; font.pixelSize: Theme.fs(11)
                            text: win.linking ? (Phone.step.startsWith("iphone") ? qsTr("Linking an iPhone") : qsTr("Linking an Android phone"))
                                : !win.linked ? qsTr("No phone linked yet")
                                : Phone.phones.length === 1 ? qsTr("%1 · linked").arg(win.ph.name)
                                : qsTr("%n phones linked", "", Phone.phones.length)
                        }
                    }
                }

                // Before linking: the three steps of the answer
                Column {
                    visible: win.before
                    width: parent.width; spacing: 2
                    SideHead { text: qsTr("Before you link") }
                    SideRow { number: "1"; label: qsTr("What you get"); on: Phone.page === "answer"; done: Phone.page === "works"; onActivated: Phone.page = "answer" }
                    SideRow { number: "2"; label: qsTr("What works"); on: Phone.page === "works"; onActivated: Phone.page = "works" }
                    SideRow { number: "3"; label: qsTr("Link a phone"); onActivated: { Phone.page = "link"; Phone.step = "android-app" } }
                }
                // Linking: its steps
                Column {
                    visible: win.linking
                    width: parent.width; spacing: 2
                    readonly property bool apple: Phone.step.startsWith("iphone")
                    readonly property var steps: apple ? [["iphone-pair", qsTr("Pair over Bluetooth")], ["iphone-switches", qsTr("Three switches on the iPhone")], ["iphone-done", qsTr("Done")]]
                                                       : [["android-app", qsTr("Get the app")], ["android-key", qsTr("Check the key")], ["android-allow", qsTr("Pick what it shares")]]
                    readonly property int at: steps.findIndex(s => s[0] === Phone.step)
                    // Which phone: the link page opens without knowing (Control Panel's
                    // "Link a phone", "Link another phone"), so the first step lets you pick
                    Item {
                        visible: Phone.step === "android-app" || Phone.step === "iphone-pair"
                        width: parent.width; height: which.height + 8
                        Segmented {
                            id: which
                            width: parent.width
                            itemHeight: 24; fontSize: 11
                            options: [{ label: qsTr("Android phone"), value: "android-app" }, { label: qsTr("iPhone"), value: "iphone-pair" }]
                            current: Phone.step
                            onPicked: (v) => Phone.step = v
                        }
                    }
                    SideHead { visible: Phone.step !== "android-app" && Phone.step !== "iphone-pair"; text: parent.apple ? qsTr("iPhone") : qsTr("Android phone") }
                    Repeater {
                        model: parent.steps
                        SideRow {
                            required property var modelData
                            required property int index
                            number: String(index + 1); label: modelData[1]
                            on: Phone.step === modelData[0]; done: index < parent.at
                            onActivated: if (index <= parent.at) Phone.step = modelData[0]
                        }
                    }
                    Item { width: 1; height: 8 }
                    SideRow { glyph: G.back; label: win.linked ? qsTr("Back to your phones") : qsTr("Back to the answer")
                              onActivated: { Phone.step = ""; Phone.page = win.linked ? "messages" : "answer" } }
                }
                // Linked: which phone, how it is, the pages
                Column {
                    visible: !win.before && !win.linking
                    width: parent.width; spacing: 2
                    Item { width: 1; height: 2 }
                    Segmented {
                        visible: Phone.phones.length > 1
                        width: parent.width
                        itemHeight: 24; fontSize: 11
                        options: Phone.phones.map(p => ({ label: Phone.phones.filter(q => q.kind === p.kind).length > 1 ? p.name : (p.kind === "iphone" ? qsTr("iPhone") : qsTr("Android")), value: p.id }))
                        current: Phone.current
                        onPicked: (v) => Phone.current = v
                    }
                    Item { width: 1; height: 6 }
                    // The phone, as it is now
                    Rectangle {
                        width: parent.width; height: 52
                        radius: win.c.square ? 0 : 10
                        readonly property bool away: win.iphone ? !(win.ph.iphone && win.ph.iphone.map) : !win.ph.here
                        color: away && win.iphone && win.ph.iphone && win.ph.iphone.gone ? win.soft("warn") : win.dark ? Qt.rgba(1, 1, 1, 0.06) : win.mono ? "transparent" : Qt.rgba(1, 1, 1, 0.62)
                        border.width: 1
                        border.color: win.dark ? Qt.rgba(1, 1, 1, 0.1) : win.mono ? win.t.sideText : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)
                        BatteryRing {
                            id: ring
                            x: 9; anchors.verticalCenter: parent.verticalCenter
                            level: win.ph.battery === undefined ? -1 : win.ph.battery
                            charging: !!win.ph.charging
                            away: parent.away
                            ink: win.t.sideText; okColor: win.fill("ok")
                        }
                        Column {
                            anchors.left: ring.right; anchors.leftMargin: 9; anchors.right: parent.right; anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            Text { width: parent.width; elide: Text.ElideRight; text: win.ph.name || ""; color: win.t.sideText
                                   font.family: win.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; elide: Text.ElideRight; text: win.phoneWhere(win.ph)
                                   color: parent.parent.away && win.iphone && win.ph.iphone && win.ph.iphone.gone ? win.tone("warn") : win.t.sideMuted
                                   font.family: win.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                    }
                    Item { width: 1; height: 8 }
                    SideRow { glyph: G.message; label: qsTr("Messages"); value: win.ph.unread ? String(win.ph.unread) : ""
                              on: Phone.page === "messages"; onActivated: Phone.page = "messages" }
                    SideRow { glyph: G.bell; label: qsTr("Notifications"); value: win.ph.notes ? String(win.ph.notes) : ""
                              on: Phone.page === "notifications"; onActivated: Phone.page = "notifications" }
                    SideRow { glyph: G.call; label: qsTr("Calls"); on: Phone.page === "calls"; onActivated: Phone.page = "calls" }
                    SideRow { glyph: G.phone; label: qsTr("This phone"); on: Phone.page === "phone"; onActivated: Phone.page = "phone" }
                    SideRow { glyph: G.info; label: qsTr("What works"); on: Phone.page === "works"; onActivated: Phone.page = "works" }
                    Item { width: 1; height: 8 }
                    SideRow { glyph: G.plus; label: qsTr("Link another phone"); onActivated: { Phone.page = "link"; Phone.step = "android-app" } }
                }
            }

            // At the foot: where things go
            Rectangle {
                id: foot
                x: 10; width: parent.width - 20
                y: parent.height - height - 10
                height: footCol.implicitHeight + 20
                radius: win.c.square ? 0 : 9
                color: win.before || win.linking ? (win.dark ? Qt.rgba(1, 1, 1, 0.06) : win.mono ? "transparent" : Qt.rgba(1, 1, 1, 0.62)) : "transparent"
                border.width: win.before || win.linking ? 1 : 0
                border.color: win.dark ? Qt.rgba(1, 1, 1, 0.1) : win.mono ? win.t.sideText : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)
                Column {
                    id: footCol
                    x: 10; y: 10; width: parent.width - 20; spacing: 4
                    Row {
                        visible: win.before || win.linking
                        spacing: 6
                        PathIcon { size: 13; lineWidth: 2; path: G.lock; color: win.t.sideText; anchors.verticalCenter: parent.verticalCenter }
                        Text { text: qsTr("Stays on this computer"); color: win.t.sideText; font.family: win.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        color: win.t.sideMuted; font.family: win.t.font; font.pixelSize: Theme.fs(10.5)
                        text: win.before || win.linking
                              ? qsTr("Messages and notifications go only between your phone and this computer: no account, no Zirah server, nothing through the internet.")
                              : win.iphone ? qsTr("Over Bluetooth. Only what arrives while it’s linked and near shows here.")
                              : qsTr("Over Wi-Fi with KDE Connect. The phone keeps the real copies.")
                    }
                }
            }
        }

        // ---- the page
        Panel {
            id: content
            x: sidebar.x + sidebar.width + frame.gap
            y: sidebar.y
            width: frame.width - x - frame.gap
            height: sidebar.height
            Loader {
                id: pageLoader
                anchors.fill: parent
                source: Phone.page === "answer" || (!win.linked && Phone.page !== "works" && Phone.page !== "link") ? "AnswerPage.qml"
                      : Phone.page === "works" ? "WorksPage.qml"
                      : Phone.page === "link" ? (Phone.step.startsWith("iphone") ? "LinkIphonePage.qml" : "LinkAndroidPage.qml")
                      : Phone.page === "notifications" ? "NotificationsPage.qml"
                      : Phone.page === "calls" ? "CallsPage.qml"
                      : Phone.page === "phone" ? "ThisPhonePage.qml"
                      : "MessagesPage.qml"
            }
        }

        NewMessageSheet { anchors.fill: parent; anchors.topMargin: titleBar.height; visible: Phone.sheet === "new"; onDismissed: Phone.sheet = "" }

        // What went wrong, in words, for a few seconds
        Glass {
            kind: "menu"
            visible: Phone.error !== ""
            z: 50
            anchors.horizontalCenter: content.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 22
            width: Math.min(errText.implicitWidth + 32, content.width - 40)
            height: errText.implicitHeight + 18
            Text { id: errText; anchors.centerIn: parent; width: Math.min(implicitWidth, content.width - 72); wrapMode: Text.Wrap
                   text: Phone.error; color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12.5) }
            Timer { running: Phone.error !== ""; interval: 6000; onTriggered: Phone.clearError() }
        }
    }
}
