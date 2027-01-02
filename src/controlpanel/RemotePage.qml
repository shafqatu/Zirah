import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Remote access (the canvas board "Remote access"; until
// 0.9.14 Sharing & Casting, whose id "sharing" still opens it): remote login
// and remote desktop, both off until turned on here, and help from a friend.
// At the top, the three drawn, each with its state. Turning one on asks one
// question with the safe choices already picked, then the administrator's
// password (the shell's prompt). While one is on, the page shows how to
// connect, who is connected, and when it turns off by itself. Casting has a
// page of its own (CastingPage.qml), and Nearby Share opens its app.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#14B8A6"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property int onCount: (login.on === true ? 1 : 0) + (desk.on === true ? 1 : 0)
    readonly property var remote: Sharing.remote || ({})
    readonly property var login: remote.login || ({})
    readonly property var desk: remote.desktop || ({})
    // Turned on, but its line stopped too often (the shell's linestops)
    readonly property bool deskStopped: page.desk.on === true && page.desk.stopped === true
    readonly property bool canTurnOn: Sharing.service && !Sharing.strict && !Sharing.busy
    // (the shell's "service-away", and the service not answering: the same words)
    readonly property string waitsForService: qsTr("Remote desktop waits for the security service. If it was on, it starts again by itself once the service is back; if this stays, restart the computer.")
    // (a relay set before Zirah asked where it is, whose first lookup was of both kinds)
    readonly property string mixedWords: qsTr("This relay was set up before Zirah asked, and its first lookup pointed both inside the office and to the internet, so only its answers on the internet are used until an administrator says.")
    property string asking: ""          // login | desktop: the Turn on question is open
    property bool addingKey: false
    property bool fullPrint: false
    property bool settingRelay: false   // the relay's Set up… card is open

    function until(p) {
        if (!p.until) return qsTr("Only when you turn it off")
        return qsTr("By itself at %1, %2").arg(Sharing.clock(p.until)).arg(Sharing.left(p.until))
    }
    function where(p) {
        if (!p.on) return ""
        if (p.where === "any") return qsTr("on any network")
        return p.here ? qsTr("only on %1").arg(page.remote.network || qsTr("this network")) : qsTr("not on this network: only on the one where it was turned on")
    }
    // A line of what the service said, its parts that are there only: a
    // value it left out shows nothing, never "undefined"
    function joined(parts) { return parts.filter(v => v !== undefined && v !== null && String(v) !== "").join(" · ") }
    function status(p, name) {
        if (Sharing.strict) return qsTr("Off · Strict keeps it off")
        if (!p.on) return qsTr("Off")
        const n = name === "login" ? (p.sessions || []).length : 0
        return qsTr("On · %1").arg(page.where(p)) + (n > 0 ? " · " + qsTr("%1 connected").arg(n) : "")
    }

    // A short state for a tile: Off, On until…, Strict keeps it off
    function brief(p, name) {
        if (Sharing.strict) return qsTr("Strict keeps it off")
        if (!p.on) return qsTr("Off")
        if (name === "desktop" && page.deskStopped) return qsTr("Stopped · still turned on")
        const n = name === "login" ? (p.sessions || []).length : 0
        if (n > 0) return n === 1 ? qsTr("On · 1 connected") : qsTr("On · %1 connected").arg(n)
        return p.until ? qsTr("On until %1").arg(Sharing.clock(p.until)) : qsTr("On")
    }

    component Glyph: Shape {
        property string d
        property color ink
        property real px: 18
        property real stroke: 2
        width: px; height: px
        preferredRendererType: Shape.CurveRenderer
        ShapePath { scale: Qt.size(px / 24, px / 24); strokeColor: ink; strokeWidth: stroke; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: d } }
    }
    component Pill: Rectangle {
        id: pill
        property string text
        property string kind: "none"        // ok | warn | bad | none
        readonly property color tone: kind === "ok" ? page.c.ok : kind === "warn" ? page.c.warn : kind === "bad" ? page.c.bad : page.c.muted
        width: pillRow.implicitWidth + 18; height: 22
        radius: page.c.square ? 0 : 11
        color: page.c.mono ? page.c.bg : Paint.alpha(tone, kind === "none" ? 0.1 : 0.16)
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        Row {
            id: pillRow
            anchors.centerIn: parent
            spacing: 6
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: page.c.square ? 0 : 3.5; color: page.c.mono ? page.c.text : pill.tone }
            Text { anchors.verticalCenter: parent.verticalCenter; text: pill.text; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Medium }
        }
    }
    // The relay row's drawing: a computer, its name under it
    component Station: Column {
        id: st
        property string glyph
        property string label
        property color tone: page.hue.ink
        property bool lit: true
        width: 92
        spacing: 3
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 36; height: 36; radius: page.c.square ? 0 : 10
            color: page.c.mono ? page.c.bg : Paint.alpha(st.tone, st.lit ? 0.16 : 0.07)
            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
            PathIcon { anchors.centerIn: parent; size: 19; color: page.c.mono ? page.c.text : st.tone; path: st.glyph }
        }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideMiddle; text: st.label
               color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
    }
    // …and the line between two: solid, dashed while it's being made, crossed
    // where it can't be; sealed packets run along it a few times once it's up
    component LinkLine: Item {
        id: ll
        property color tone: page.c.muted
        property bool dashed: false
        property bool broken: false
        property bool flowing: false
        property string note
        height: 2
        Rectangle { visible: !ll.dashed; anchors.fill: parent; radius: 1; color: page.c.mono ? page.c.text : ll.tone }
        Row {
            visible: ll.dashed
            width: parent.width; height: 2; spacing: 4; clip: true
            Repeater { model: ll.dashed ? Math.max(0, Math.ceil(ll.width / 8)) : 0
                       delegate: Rectangle { width: 4; height: 2; radius: 1; color: page.c.mono ? page.c.text : ll.tone } }
        }
        Text { visible: ll.note !== ""; width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
               anchors.bottom: parent.top; anchors.bottomMargin: 4; text: ll.note
               color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
        Rectangle {
            visible: ll.broken
            anchors.centerIn: parent
            width: 16; height: 16; radius: page.c.square ? 0 : 8
            color: page.c.card
            PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 3; color: page.c.mono ? page.c.text : ll.tone; path: "M6 6l12 12 M18 6L6 18" }
        }
        Rectangle {
            id: packet
            visible: run.running
            y: -2; width: 6; height: 6; radius: page.c.square ? 0 : 3
            color: page.c.mono ? page.c.text : ll.tone
        }
        SequentialAnimation {
            id: run
            loops: 3
            NumberAnimation { target: packet; property: "x"; from: 0; to: Math.max(0, ll.width - 6); duration: 1400; easing.type: Easing.InOutSine }
            NumberAnimation { target: packet; property: "x"; from: Math.max(0, ll.width - 6); to: 0; duration: 1400; easing.type: Easing.InOutSine }
        }
        onFlowingChanged: if (flowing && !Theme.reduceMotion) run.restart(); else if (!flowing) run.stop()
        Component.onCompleted: if (flowing && !Theme.reduceMotion) run.restart()
    }

    // The screens in the tiles' drawings
    readonly property color ink: c.mono ? c.text : Paint.mix(hueColor, "#0F172A", 0.55)
    readonly property color screenFill: c.mono ? c.bg : "#0F172A"
    readonly property color glow: c.mono ? c.text : Paint.mix(hueColor, "#FFFFFF", 0.25)

    SplitNote { width: parent.width; host: page.host; here: "remote" }

    // ---- The three ways in, drawn ----------------------------------------------------
    PageHero {
        id: hero
        width: parent.width
        hue: page.hueColor
        padding: 18
        Column {
            width: parent.width
            spacing: 14
            Row {
                width: parent.width
                spacing: 14
                Rectangle {
                    width: 46; height: 46; radius: page.c.square ? 0 : 23
                    anchors.verticalCenter: parent.verticalCenter
                    color: page.c.mono ? page.c.bg : page.c.card
                    border.width: 1; border.color: page.c.mono ? page.c.text : page.hue.line
                    Glyph { anchors.centerIn: parent; px: 24; d: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M9 12l2 2 4-4"; ink: page.onCount > 0 && !page.c.mono ? page.c.warn : page.hue.ink }
                }
                Column {
                    width: parent.width - 60
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: page.onCount === 0 ? qsTr("Remote login and remote desktop are off") : page.onCount === 2 ? qsTr("Remote login and remote desktop are on")
                              : page.login.on === true ? qsTr("Remote login is on") : qsTr("Remote desktop is on")
                        color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Let other computers reach this one. Everything here is off until you turn it on, and the firewall opens only what you turn on.")
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
            Grid {
                id: ways
                width: parent.width
                columns: width > 520 ? 3 : 1
                spacing: 10
                Repeater {
                    model: [
                        { id: "login", name: qsTr("Remote login"), sub: qsTr("From another computer’s terminal, with SSH") },
                        { id: "desktop", name: qsTr("Remote desktop"), sub: qsTr("With the Zirah Remote app") },
                        { id: "friend", name: qsTr("Help from a friend"), sub: qsTr("A code for one time") }]
                    delegate: Rectangle {
                        id: way
                        required property var modelData
                        readonly property bool built: true
                        readonly property var info: modelData.id === "login" ? page.login : modelData.id === "desktop" ? page.desk : ({})
                        readonly property bool isOn: built && info.on === true
                        width: (ways.width - (ways.columns - 1) * ways.spacing) / ways.columns
                        height: 196
                        radius: page.c.itemRadius
                        color: page.c.mono ? page.c.bg : page.c.card
                        border.width: isOn ? 2 : 1
                        border.color: page.c.mono ? page.c.text : isOn ? page.c.warn : wayMouse.containsMouse && built ? page.hue.mid : page.hue.line
                        Accessible.role: built ? Accessible.Button : Accessible.StaticText
                        Accessible.name: modelData.name + ", " + (modelData.id === "friend" ? qsTr("Only when you ask") : page.brief(info, modelData.id))
                        MouseArea {
                            id: wayMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: way.built
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: if (page.host) page.host.scrollToItem(way.modelData.id === "login" ? loginCard : way.modelData.id === "desktop" ? deskCard : friendCard)
                        }
                        // The picture
                        Rectangle {
                            id: pic
                            x: 8; y: 8
                            width: parent.width - 16; height: 84
                            radius: page.c.square ? 0 : 6
                            color: page.c.mono ? page.c.bg : page.hue.wash
                            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                            clip: true
                            opacity: way.built ? 1 : 0.8

                            // Remote login: a terminal, logging in
                            Rectangle {
                                visible: way.modelData.id === "login"
                                anchors.centerIn: parent
                                width: Math.min(parent.width - 24, 136); height: 62
                                radius: page.c.square ? 0 : 5
                                color: page.screenFill
                                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                Row {
                                    x: 6; y: 5; spacing: 3
                                    Repeater { model: 3; delegate: Rectangle { width: 4; height: 4; radius: 2; color: page.c.mono ? page.c.text : "#475569" } }
                                }
                                Column {
                                    x: 8; y: 15
                                    width: parent.width - 14   // (the lines stay inside the little screen in every language)
                                    spacing: 3
                                    Text { width: parent.width; elide: Text.ElideRight; text: "$ ssh " + (Sharing.userName || "alex") + "@…"; color: page.glow; font.family: page.t.monoFont; font.pixelSize: 9 }
                                    Text { width: parent.width; elide: Text.ElideRight; text: way.isOn ? qsTr("Welcome to Zirah") : qsTr("Connection refused"); color: page.c.mono ? page.c.text : way.isOn ? "#E2E8F0" : "#94A3B8"; font.family: page.t.monoFont; font.pixelSize: 9 }
                                    Row {
                                        spacing: 3
                                        Text { text: "$"; color: page.glow; font.family: page.t.monoFont; font.pixelSize: 9 }
                                        Rectangle { width: 5; height: 10; color: page.glow; visible: way.isOn }
                                    }
                                }
                            }

                            // Remote desktop: this screen, shown on another
                            Item {
                                visible: way.modelData.id === "desktop"
                                anchors.centerIn: parent
                                width: 150; height: 64
                                Rectangle {
                                    id: bigScreen
                                    x: 0; y: 2; width: 84; height: 52
                                    radius: page.c.square ? 0 : 4
                                    color: page.screenFill
                                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                    Rectangle { x: 10; y: 10; width: 40; height: 26; radius: page.c.square ? 0 : 2; color: page.c.mono ? page.c.bg : "#E2E8F0"; border.width: page.c.mono ? 1 : 0; border.color: page.c.text }
                                    Glyph { x: 46; y: 26; px: 14; stroke: 2; d: "M5 3l14 8-6 2-3 6z"; ink: page.glow }
                                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; anchors.top: parent.bottom; width: 20; height: 6; color: page.ink; visible: !page.c.mono }
                                }
                                Shape {
                                    anchors.fill: parent
                                    preferredRendererType: Shape.CurveRenderer
                                    ShapePath { strokeColor: way.isOn ? page.glow : page.ink; strokeWidth: 1.5; fillColor: "transparent"; strokeStyle: ShapePath.DashLine; dashPattern: [2, 2]
                                                PathSvg { path: "M88 30 C 98 18, 108 18, 112 30" } }
                                }
                                Rectangle {
                                    x: 110; y: 24; width: 40; height: 26
                                    radius: page.c.square ? 0 : 3
                                    color: page.screenFill
                                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                    Rectangle { x: 5; y: 5; width: 20; height: 13; color: page.c.mono ? page.c.bg : "#E2E8F0"; border.width: page.c.mono ? 1 : 0; border.color: page.c.text }
                                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; anchors.top: parent.bottom; width: 48; height: 4; radius: 2; color: page.ink }
                                }
                            }

                            // Help from a friend: this screen with the friend's pointer on it,
                            // reached with a code for one time
                            Item {
                                visible: way.modelData.id === "friend"
                                anchors.centerIn: parent
                                width: 150; height: 64
                                Rectangle {
                                    x: 0; y: 2; width: 84; height: 52
                                    radius: page.c.square ? 0 : 4
                                    color: page.screenFill
                                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                    Rectangle { x: 10; y: 10; width: 44; height: 28; radius: page.c.square ? 0 : 2; color: page.c.mono ? page.c.bg : "#E2E8F0"; border.width: page.c.mono ? 1 : 0; border.color: page.c.text }
                                    Rectangle { x: 16; y: 17; width: 24; height: 3; radius: 1.5; color: page.c.mono ? page.c.text : "#94A3B8" }
                                    Rectangle { x: 16; y: 24; width: 16; height: 3; radius: 1.5; color: page.c.mono ? page.c.text : "#94A3B8" }
                                    Glyph { x: 50; y: 24; px: 14; stroke: 2; d: "M5 3l14 8-6 2-3 6z"; ink: page.c.mono ? page.c.text : "#F59E0B" }
                                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; anchors.top: parent.bottom; width: 20; height: 6; color: page.ink; visible: !page.c.mono }
                                }
                                Shape {
                                    anchors.fill: parent
                                    preferredRendererType: Shape.CurveRenderer
                                    ShapePath { strokeColor: page.ink; strokeWidth: 1.5; fillColor: "transparent"; strokeStyle: ShapePath.DashLine; dashPattern: [2, 2]
                                                PathSvg { path: "M88 30 C 96 20, 104 20, 108 26" } }
                                }
                                // The code, once
                                Rectangle {
                                    x: 106; y: 16; width: 44; height: 30
                                    radius: page.c.square ? 0 : 6
                                    color: page.c.mono ? page.c.bg : "#FFFFFF"
                                    border.width: 1; border.color: page.ink
                                    Row {
                                        anchors.centerIn: parent
                                        spacing: 3
                                        Repeater { model: 6; delegate: Rectangle { width: 4; height: 4; radius: page.c.square ? 0 : 2; color: page.ink } }
                                    }
                                }
                            }
                        }
                        Column {
                            x: 12; y: pic.y + pic.height + 9
                            width: parent.width - 24
                            spacing: 1
                            Text { width: parent.width; elide: Text.ElideRight; text: way.modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: way.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                        Pill {
                            x: 12; anchors.bottom: parent.bottom; anchors.bottomMargin: 10
                            text: way.modelData.id === "friend" ? qsTr("Only when you ask") : page.brief(way.info, way.modelData.id)
                            kind: way.modelData.id === "desktop" && page.deskStopped ? "bad" : way.isOn ? "warn" : "none"
                        }
                    }
                }
            }
        }
    }

    Text {
        visible: !Sharing.service
        width: parent.width; wrapMode: Text.Wrap
        text: qsTr("Zirah’s security service isn’t running, so remote access can’t be turned on.")
        color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(12)
    }
    Text {
        visible: Sharing.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: Sharing.error
        color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(12)
    }

    Text { text: qsTr("REMOTE LOGIN"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.letterSpacing: 0.5 }

    // ---- Remote login ----
    Card {
        id: loginCard
        width: parent.width
        padding: 16
        spacing: 12
        Row {
            width: parent.width
            spacing: 14
            Rectangle {
                width: 40; height: 40; radius: page.c.square ? 0 : 10
                color: page.c.mono ? page.c.bg : page.hue.soft
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                PathIcon { anchors.centerIn: parent; size: 22; color: page.hue.ink; path: "M4 5h16v14H4z M7.5 9.5l3 2.5-3 2.5 M12.5 15h4" }
            }
            Column {
                width: parent.width - 54 - loginSwitch.width - 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text { text: qsTr("Remote login"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Log in to this computer from another computer’s terminal, with SSH.")
                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Item { width: 1; height: 4 }
                Pill { text: page.status(page.login, "login"); kind: page.login.on ? "warn" : "none" }
            }
            Toggle {
                id: loginSwitch
                anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Remote login")
                checked: page.login.on === true
                enabled: page.login.on === true ? !Sharing.busy : page.canTurnOn
                onToggled: (on) => { if (on) page.asking = "login"; else Sharing.turnOff("login") }
            }
        }
        // Strict keeps remote login and remote desktop off: said beside the switch it keeps off
        Rectangle {
            visible: Sharing.strict
            x: 54
            width: parent.width - 54
            height: strictRow.implicitHeight + 20
            radius: page.c.square ? 0 : 8
            color: page.c.mono ? page.c.bg : Paint.alpha(page.c.ok, 0.08)
            border.width: 1; border.color: page.c.mono ? page.c.text : Paint.alpha(page.c.ok, 0.3)
            Row {
                id: strictRow
                x: 12; y: 10
                width: parent.width - 24
                spacing: 10
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 20; color: page.c.mono ? page.c.text : page.c.ok; path: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5" }
                Column {
                    width: parent.width - 30 - strictLink.width - 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Strict keeps remote access off"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("To use remote login or remote desktop, choose Standard in Security Center.")
                           color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                }
                PushButton { id: strictLink; anchors.verticalCenter: parent.verticalCenter; fontSize: 12; padding: 12; text: qsTr("Security Center"); onClicked: page.host.open("security") }
            }
        }
        // While it's on: how to connect, the fingerprint, the keys, who is connected, the end time
        Column {
            visible: page.login.on === true
            x: 54
            width: parent.width - 54
            DetailRow {
                label: qsTr("Connect with")
                value: "ssh " + (page.login.who === "admins" ? qsTr("name") : (page.login.owner || Sharing.userName)) + "@" + (page.remote.address || qsTr("this computer"))
                mono: true
                hint: page.login.here ? qsTr("From a terminal on the other computer, on %1").arg(page.remote.network || qsTr("this network"))
                                      : qsTr("It can’t be reached on this network: it’s on only on the network where it was turned on")
                action: qsTr("Copy")
                onAct: Sharing.copy(value)
            }
            DetailRow {
                label: qsTr("Fingerprint")
                value: page.fullPrint || (page.login.fingerprint || "").length < 24 ? (page.login.fingerprint || "") : page.login.fingerprint.slice(0, 13) + "…" + page.login.fingerprint.slice(-6)
                mono: true
                hint: qsTr("Check that it matches the first time you connect")
                action: page.fullPrint ? qsTr("Show less") : qsTr("Show all")
                onAct: page.fullPrint = !page.fullPrint
            }
            // The keys that may log in
            Item {
                width: parent.width
                height: keysCol.implicitHeight + 14
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
                Text { y: 9; width: 100; text: qsTr("Keys"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Column {
                    id: keysCol
                    x: 110; y: 7
                    width: parent.width - 110
                    spacing: 6
                    Repeater {
                        model: Sharing.keys
                        delegate: Item {
                            required property var modelData
                            width: keysCol.width; height: 22
                            Text {
                                width: parent.width - removeKey.width - 10; elide: Text.ElideRight
                                anchors.verticalCenter: parent.verticalCenter
                                text: page.joined([modelData.comment || modelData.short, modelData.type])
                                color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                            }
                            LinkText { id: removeKey; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Remove"); danger: true
                                       onClicked: Sharing.removeKey(modelData.line) }
                        }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: Sharing.keys.length === 0
                              ? (page.login.keys !== false ? qsTr("No keys yet, so nobody can log in. Add the public key of the computer you’ll connect from.")
                                                           : qsTr("No keys yet: your password works until you add one."))
                              : (page.login.keys !== false ? qsTr("Only these keys can log in; passwords are refused") : qsTr("These keys can log in, and passwords work too"))
                        color: Sharing.keys.length === 0 && page.login.keys !== false ? page.c.warn : page.c.muted
                        font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Row {
                        visible: !page.addingKey
                        LinkText { text: qsTr("Add a key…"); onClicked: { page.addingKey = true; keyField.text = ""; keyError.text = ""; keyField.input.forceActiveFocus() } }
                    }
                    Column {
                        visible: page.addingKey
                        width: parent.width
                        spacing: 6
                        Field {
                            id: keyField
                            width: parent.width
                            mono: true
                            placeholder: "ssh-ed25519 AAAA… name@computer"
                            name: qsTr("Public key")
                            onAccepted: saveKey.clicked()
                        }
                        Text {
                            id: keyError
                            visible: text !== ""
                            width: parent.width; wrapMode: Text.Wrap
                            color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: qsTr("Paste the public key from the other computer: the line in a file ending in .pub, such as ~/.ssh/id_ed25519.pub. Never the private key.")
                            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                        Row {
                            spacing: 8
                            PushButton { fontSize: 12; text: qsTr("Cancel"); onClicked: page.addingKey = false }
                            PushButton {
                                id: saveKey
                                primary: true; fontSize: 12; text: qsTr("Add key")
                                onClicked: {
                                    const why = Sharing.addKey(keyField.text)
                                    keyError.text = why
                                    if (!why) page.addingKey = false
                                }
                            }
                        }
                    }
                }
            }
            // Who is logged in from elsewhere now
            Item {
                width: parent.width
                height: sessCol.implicitHeight + 14
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
                Text { y: 9; width: 100; text: qsTr("Connected"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Column {
                    id: sessCol
                    x: 110; y: 7
                    width: parent.width - 110
                    spacing: 6
                    Text {
                        visible: (page.login.sessions || []).length === 0
                        text: qsTr("Nobody right now"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13)
                    }
                    Repeater {
                        model: page.login.sessions || []
                        delegate: Item {
                            required property var modelData
                            width: sessCol.width; height: 22
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                // (no time when the service left it out: never a lone "since")
                                text: modelData.since > 0 ? qsTr("%1 from %2 · since %3").arg(modelData.user || qsTr("Someone")).arg(modelData.from || qsTr("Unknown")).arg(Sharing.clock(modelData.since))
                                                          : qsTr("%1 from %2").arg(modelData.user || qsTr("Someone")).arg(modelData.from || qsTr("Unknown"))
                                color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                            }
                            LinkText { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Disconnect"); danger: true
                                       onClicked: Sharing.disconnect(modelData.id) }
                        }
                    }
                }
            }
            DetailRow {
                label: qsTr("Turns off")
                value: page.until(page.login)
                hint: page.login.until ? qsTr("Anyone connected then is disconnected") : ""
                action: page.login.until ? qsTr("Keep on longer") : ""
                onAct: Sharing.keepOn("login")
            }
        }
    }

    Text { text: qsTr("REMOTE DESKTOP"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.letterSpacing: 0.5 }

    // ---- Remote desktop ----
    Card {
        id: deskCard
        width: parent.width
        padding: 16
        spacing: 12
        Row {
            width: parent.width
            spacing: 14
            Rectangle {
                width: 40; height: 40; radius: page.c.square ? 0 : 10
                color: page.c.mono ? page.c.bg : page.hue.soft
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                PathIcon { anchors.centerIn: parent; size: 22; color: page.hue.ink; path: "M3 4h18v12H3z M8 20h8 M12 16v4" }
            }
            Column {
                width: parent.width - 54 - deskSwitch.width - 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text { text: qsTr("Remote desktop"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("See and use this screen from a Mac, a Windows PC or another Linux, with the Zirah Remote app.")
                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Item { width: 1; height: 4 }
                // (its line stopped too often: turned on, but nobody reaches it
                // till Try again; the shell's linestops)
                Pill { text: page.deskStopped ? qsTr("Stopped · still turned on") : page.status(page.desk, "desktop")
                       kind: page.deskStopped ? "bad" : page.desk.on ? "warn" : "none" }
            }
            Toggle {
                id: deskSwitch
                anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Remote desktop")
                checked: page.desk.on === true
                enabled: page.desk.on === true ? !Sharing.busy : page.canTurnOn
                onToggled: (on) => { if (on) page.asking = "desktop"; else Sharing.turnOff("desktop") }
            }
        }
        // The security service not answering at all: no line runs without it
        // (the shell stops it, "service-away"), whether it was on or not
        Text {
            visible: !Sharing.service
            x: 54
            width: parent.width - 54; wrapMode: Text.Wrap
            text: page.waitsForService
            color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
        // While it's off: this computer's key all the same, once one was made
        // (the security service's saved one), as the app shows it when it pairs
        Column {
            visible: page.desk.on !== true && !!page.desk.print
            x: 54
            width: parent.width - 54
            DetailRow {
                label: qsTr("This computer’s key")
                value: page.desk.print || ""
                mono: true
                hint: qsTr("The app shows the same when it pairs. Keys made on this computer, post-quantum: X25519 with ML-KEM-768, Ed25519 with ML-DSA-65")
            }
        }
        Column {
            visible: page.desk.on === true
            x: 54
            width: parent.width - 54
            // Why it couldn't start, as the shell says (RemoteDoorState's "trouble")
            Text {
                visible: !!page.desk.trouble
                width: parent.width; wrapMode: Text.Wrap
                bottomPadding: 8
                text: page.desk.trouble === "user-manager" ? qsTr("Remote desktop couldn’t start: your session’s own services aren’t answering. Log out and back in, then turn it off and on again.")
                      : page.desk.trouble === "firewall" ? qsTr("Remote desktop couldn’t start: the firewall isn’t loaded as Zirah has it, and remote desktop starts only behind it. Restart the computer, then turn it off and on again.")
                      : page.desk.trouble === "firewall-library" ? qsTr("Remote desktop couldn’t start: the firewall’s library couldn’t be loaded, and remote desktop starts only behind the firewall. Restart the computer, then turn it off and on again.")
                      : page.desk.trouble === "service-away" ? page.waitsForService
                      : page.deskStopped && page.desk.owner === Sharing.userName
                        ? qsTr("Remote desktop stopped 5 times in 10 minutes, so it isn’t started again by itself. It’s still turned on: try again, or turn it off and on.")
                      : qsTr("Remote desktop stopped 5 times in 10 minutes, so it stays off for now. Turn it off and on again to try once more.")
                color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(12)
            }
            // (no password: nothing else changes. Only its owner's shell runs its line)
            Item {
                visible: page.deskStopped && page.desk.owner === Sharing.userName
                width: parent.width; height: visible ? tryAgain.implicitHeight + 10 : 0
                PushButton { id: tryAgain; fontSize: 12; text: qsTr("Try again"); onClicked: Sharing.tryDesktopAgain() }
            }
            // (the canvas board "Zirah Remote": one card, the app's three steps, the paired apps)
            DetailRow {
                label: qsTr("Connect with")
                value: qsTr("The Zirah Remote app")
                hint: qsTr("For a Mac, a Windows PC or another Linux, from zirah.org/remote")
                action: qsTr("Copy")
                onAct: Sharing.copy("https://zirah.org/remote")
            }
            DetailRow {
                label: qsTr("Find it as")
                value: Sharing.computerName || page.remote.address || qsTr("this computer")
                mono: true
                hint: !page.desk.here ? qsTr("It can’t be reached on this network: it’s on only on the network where it was turned on")
                      : page.remote.address ? qsTr("The app finds it on this network by itself while pairing is open; elsewhere, type %1").arg(page.remote.address) : ""
            }
            // How apps reach it: directly, or through the relay the company runs
            // (CONTRACT.md "Through a relay"; the canvas board W2)
            Item {
                id: relayRow
                width: parent.width
                height: relayCol.implicitHeight + 14
                readonly property var relay: page.desk.relay || ({})
                readonly property bool set: !!relayRow.relay.host
                readonly property string host: relayRow.set ? (relayRow.relay.host.indexOf(":") >= 0 ? "[" + relayRow.relay.host + "]" : relayRow.relay.host)
                                                              + (relayRow.relay.port && relayRow.relay.port !== 443 ? ":" + relayRow.relay.port : "") : ""
                readonly property bool noAddress: relayRow.set && (relayRow.relay.addresses || []).length === 0
                                                  && (relayRow.relay.found === "no" || relayRow.relay.found === "failed")
                // linked | linking | unreachable | refused, lookup when its name has no
                // address, or away where it isn't used (on for trusted networks only, on
                // one that isn't: the line has no relay there)
                readonly property string link: !relayRow.set ? "" : relayRow.relay.used !== true ? "away" : relayRow.noAddress ? "lookup"
                                                : relayRow.relay.state === "linked" || relayRow.relay.state === "unreachable" || relayRow.relay.state === "refused" ? relayRow.relay.state
                                                : "linking"
                readonly property string why: relayRow.relay.why || ""
                // (its name's answers of the other kind: kept out, CONTRACT.md "Inside or outside, once")
                // (not while a guess of both kinds is shown: its note says the same)
                readonly property string keptOut: relayRow.relay.mixed === true ? ""
                                                  : relayRow.relay.keptOut === "office"
                                                  ? qsTr("%1 now points inside the office, but this relay is set as on the internet, so those answers aren’t used. Ask your administrator.").arg(relayRow.relay.host)
                                                  : relayRow.relay.keptOut === "internet"
                                                  ? qsTr("%1 now points to the internet, but this relay is set as inside the office, so those answers aren’t used. Ask your administrator.").arg(relayRow.relay.host)
                                                  : ""
                readonly property string kind: relayRow.link === "linked" ? "ok" : relayRow.link === "linking" || relayRow.link === "away" ? "none"
                                               : relayRow.link === "refused" && relayRow.why === "key-changed" ? "bad" : "warn"
                readonly property color tone: relayRow.kind === "ok" ? page.c.ok : relayRow.kind === "warn" ? page.c.warn : relayRow.kind === "bad" ? page.c.bad : page.c.muted
                property bool sureRemove: false
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
                Text { y: 9; width: 100; wrapMode: Text.Wrap; text: qsTr("Reach it through"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Column {
                    id: relayCol
                    x: 110; y: 7
                    width: parent.width - 110
                    spacing: 8
                    // The way drawn: an app, the relay if there is one, this computer
                    Item {
                        id: relayPic
                        width: Math.min(parent.width, 420)
                        height: 58
                        Accessible.role: Accessible.Graphic
                        Accessible.name: relayRow.set ? qsTr("An app, then the relay %1, then this computer").arg(relayRow.host) : qsTr("An app, then this computer, directly")
                        Station { id: stApp; y: 4; glyph: "M5 5h14v10H5z M2.5 18.5h19"; label: qsTr("An app") }
                        Station {
                            id: stRelay
                            visible: relayRow.set
                            x: (relayPic.width - width) / 2; y: 4
                            glyph: "M4 4h16v6H4z M4 14h16v6H4z M8 7h.01 M8 17h.01"
                            label: relayRow.relay.host || ""
                            tone: relayRow.kind === "none" ? page.hue.ink : relayRow.tone
                            lit: relayRow.link === "linked"
                        }
                        Station { id: stHere; x: relayPic.width - width; y: 4; glyph: "M3 4h18v12H3z M8 20h8 M12 16v4"; label: qsTr("This computer") }
                        // (lines from icon to icon: the icons are 36 wide in the middle of 92)
                        LinkLine {
                            visible: !relayRow.set
                            x: stApp.x + 46 + 24; y: 4 + 17
                            width: stHere.x + 46 - 24 - x
                            tone: page.hue.ink
                        }
                        LinkLine {
                            visible: relayRow.set
                            x: stApp.x + 46 + 24; y: 4 + 17
                            width: stRelay.x + 46 - 24 - x
                            tone: page.c.muted
                            dashed: relayRow.link !== "linked"
                        }
                        LinkLine {
                            visible: relayRow.set
                            x: stRelay.x + 46 + 24; y: 4 + 17
                            width: stHere.x + 46 - 24 - x
                            tone: relayRow.kind === "none" ? page.c.muted : relayRow.tone
                            dashed: relayRow.link !== "linked"
                            broken: relayRow.link === "unreachable" || relayRow.link === "refused" || relayRow.link === "lookup"
                            flowing: relayRow.link === "linked" && relayRow.visible
                            note: relayRow.link === "linked" ? (relayRow.relay.via === "tcp" ? "TCP 443" : "UDP") : ""
                        }
                    }
                    // In words: which way, and how it is now
                    Row {
                        width: parent.width
                        spacing: 10
                        Column {
                            width: parent.width - relayActs.width - 10
                            spacing: 2
                            Text { width: parent.width; wrapMode: Text.Wrap
                                   text: relayRow.set ? qsTr("The relay your company runs") : qsTr("Directly")
                                   color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                            Text { textFormat: Text.PlainText; visible: relayRow.set; width: parent.width; wrapMode: Text.WrapAnywhere; text: relayRow.host
                                   color: page.c.text; font.family: page.t.monoFont; font.pixelSize: Theme.fs(12.5) }
                            Text { visible: !relayRow.set; width: parent.width; wrapMode: Text.Wrap
                                   text: qsTr("Apps reach this computer itself: on this network, or where its router lets them in. Where neither side can be reached, a relay your company runs can pass the line along.")
                                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                        Row {
                            id: relayActs
                            spacing: 12
                            PushButton { visible: !relayRow.set; fontSize: 12; text: qsTr("Set up…"); enabled: !Sharing.busy; onClicked: page.settingRelay = true }
                            LinkText { visible: relayRow.set; text: qsTr("Change…"); onClicked: page.settingRelay = true }
                        }
                    }
                    Row {
                        visible: relayRow.set
                        width: parent.width
                        spacing: 8
                        Pill {
                            id: relayPill
                            kind: relayRow.kind
                            text: relayRow.link === "linked" ? qsTr("Linked over %1").arg(relayRow.relay.via === "tcp" ? "TCP 443" : "UDP")
                                  : relayRow.link === "linking" ? qsTr("Linking…")
                                  : relayRow.why === "key-changed" ? qsTr("Not the relay set up") : qsTr("Not linked")
                        }
                        Text {
                            width: parent.width - relayPill.width - 8
                            anchors.verticalCenter: parent.verticalCenter
                            wrapMode: Text.Wrap
                            text: relayRow.link === "linked" ? qsTr("Apps reach this computer through it, wherever they are.")
                                  : relayRow.link === "linking" ? qsTr("This computer is opening its line to the relay.")
                                  : relayRow.link === "away" ? qsTr("It can’t be reached on this network: it’s on only on the network where it was turned on")
                                  : relayRow.link === "unreachable" ? qsTr("This computer can’t reach the relay on its UDP port or on TCP 443. It tries again by itself.")
                                                                      + " " + qsTr("Over TCP, the relay must take port 443.")
                                  : relayRow.link === "lookup" && relayRow.keptOut !== "" ? relayRow.keptOut
                                  : relayRow.link === "lookup" ? (relayRow.relay.found === "no" ? qsTr("The name %1 has no address. It’s looked up again each minute.").arg(relayRow.relay.host)
                                                                                                 : qsTr("The network’s name servers didn’t answer for %1. It’s tried again each minute.").arg(relayRow.relay.host))
                                  : relayRow.why === "not-allowed" ? qsTr("The relay doesn’t know this computer yet: give its administrator this computer’s key.")
                                  : relayRow.why === "key-changed" ? qsTr("The relay’s key isn’t the one given here, so this computer doesn’t use it. Check the key with its administrator.")
                                  : relayRow.why === "other-version" ? qsTr("The relay runs another version. Its administrator can update it.")
                                  : relayRow.why === "full" ? qsTr("The relay carries as many computers as it may. Its administrator can let it carry more.")
                                  : qsTr("The relay didn’t say why.")
                            color: relayRow.kind === "bad" ? page.c.bad : page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    Text {
                        visible: relayRow.set && relayRow.keptOut !== "" && relayRow.link !== "lookup"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: relayRow.keptOut
                        color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    }
                    // (set before Zirah asked where it is: its first lookup
                    // decided, until an administrator saves it; answers of
                    // both kinds decided nothing, so only its internet ones
                    // are used meanwhile)
                    Row {
                        visible: relayRow.set && relayRow.relay.guessed === true
                        width: parent.width
                        spacing: 10
                        Text {
                            width: parent.width - checkWhere.width - 10
                            wrapMode: Text.Wrap
                            text: relayRow.relay.mixed === true
                                  ? qsTr("Check: inside the office?") + " " + page.mixedWords
                                  : (relayRow.relay.where === "office" ? qsTr("Check: inside the office?") : qsTr("Check: on the internet?")) + " "
                                    + qsTr("This relay was set up before Zirah asked, so its first lookup picked this.")
                            color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                        }
                        LinkText { id: checkWhere; text: qsTr("Check…"); onClicked: page.settingRelay = true }
                    }
                    // (the key its administrator needs, at hand where it's asked for)
                    Row {
                        visible: relayRow.set && relayRow.link === "refused" && relayRow.why === "not-allowed" && !!page.desk.ownKey
                        spacing: 12
                        LinkText { text: qsTr("Copy this computer’s key"); onClicked: Sharing.copy(page.desk.ownKey) }
                    }
                    LinkText { visible: relayRow.set && !relayRow.sureRemove; text: qsTr("Remove the relay"); danger: true; enabled: !Sharing.busy
                               onClicked: relayRow.sureRemove = true }
                    Row {
                        visible: relayRow.set && relayRow.sureRemove
                        width: parent.width
                        spacing: 10
                        Text { width: parent.width - removeRelaySure.width - keepRelay.width - 20; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap
                               text: qsTr("Stop going through the relay? Apps then reach this computer only directly, and anyone connected through it now connects again.")
                               color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        PushButton { id: removeRelaySure; fontSize: 12; danger: true; text: qsTr("Remove"); enabled: !Sharing.busy
                                     onClicked: { relayRow.sureRemove = false; Sharing.removeRelay() } }
                        LinkText { id: keepRelay; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Keep it"); onClicked: relayRow.sureRemove = false }
                    }
                }
            }
            // (the line's, or the saved one while no line says it; none only
            // while no key was ever made)
            DetailRow {
                visible: !!page.desk.print
                label: qsTr("This computer’s key")
                value: page.desk.print || ""
                mono: true
                hint: qsTr("The app shows the same when it pairs. Keys made on this computer, post-quantum: X25519 with ML-KEM-768, Ed25519 with ML-DSA-65")
            }
            // The apps paired with this computer: only they can connect
            Item {
                width: parent.width
                height: appsCol.implicitHeight + 14
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
                Text { y: 9; width: 100; wrapMode: Text.Wrap; text: qsTr("Paired apps"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Column {
                    id: appsCol
                    x: 110; y: 7
                    width: parent.width - 110
                    spacing: 8
                    readonly property var apps: page.desk.apps || []
                    readonly property var pairing: page.desk.pairing || ({})
                    property real now: Date.now() / 1000
                    Timer { interval: 1000; repeat: true; running: appsCol.pairing.open === true; onTriggered: appsCol.now = Date.now() / 1000 }
                    Repeater {
                        model: appsCol.apps
                        delegate: Item {
                            required property var modelData
                            width: appsCol.width; height: Math.max(26, appText.implicitHeight)
                            Column {
                                id: appText
                                width: parent.width - appMay.width - forgetApp.width - 20
                                anchors.verticalCenter: parent.verticalCenter
                                Text { textFormat: Text.PlainText; width: parent.width; elide: Text.ElideRight; text: page.joined([modelData.name || qsTr("An app"), modelData.system])
                                       color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                                Text { width: parent.width; elide: Text.ElideRight
                                       readonly property bool inNow: (page.desk.sessions || []).some(s => s.key === modelData.key)
                                       text: inNow ? qsTr("Connected now")
                                             : modelData.used ? qsTr("Last used %1").arg(Say.date(new Date(modelData.used * 1000), "d MMM yyyy"))
                                             : qsTr("Paired %1, not used yet").arg(Say.date(new Date(modelData.since * 1000), "d MMM yyyy"))
                                       color: inNow ? page.c.accent : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                                // (an app from before its pairing's own knock: CONTRACT.md "A knock of its own")
                                Text { visible: modelData.knock === "old"; width: parent.width; wrapMode: Text.Wrap
                                       text: qsTr("Update Zirah Remote on %1: it still knocks the old way").arg(modelData.name)
                                       color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                                // (one whose knock secret isn't here to read: no answer till paired again)
                                Text { visible: modelData.knock === "lost"; width: parent.width; wrapMode: Text.Wrap
                                       text: qsTr("%1 gets no answer: its knock secret is gone from this Zirah. Forget it here first, then pair it again").arg(modelData.name)
                                       color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                                // (one whose knock secret is there but can't be read now: kept, so it may read again)
                                Text { visible: modelData.knock === "unreadable"; width: parent.width; wrapMode: Text.Wrap
                                       text: qsTr("%1 gets no answer: this Zirah can’t read its knock secret right now. Restarting the Zirah may help; if it doesn’t, forget it here, then pair it again").arg(modelData.name)
                                       color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                            Segmented {
                                id: appMay
                                anchors.right: forgetApp.left; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                                itemHeight: 24; fontSize: 11.5
                                options: [{ label: qsTr("See and use"), value: "use" }, { label: qsTr("Only see"), value: "see" }]
                                current: modelData.may === "see" ? "see" : "use"
                                onPicked: (v) => Sharing.setAppMay(modelData.key, v)
                            }
                            LinkText { id: forgetApp; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Forget"); danger: true
                                       onClicked: Sharing.forgetApp(modelData.key) }
                        }
                    }
                    Text {
                        visible: appsCol.apps.length === 0
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("No app is paired yet, so nobody can connect. Pair the app on the computer you’ll connect from.")
                        color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Text {
                        visible: appsCol.apps.length > 0
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Unused for 6 months, an app is forgotten by itself. Each one still types your password every time.")
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                    }
                    // Pairing: the six numbers are on this screen's own card at the top
                    // right (the shell's), never here, so no other program can read them
                    Column {
                        visible: appsCol.pairing.open === true
                        width: parent.width
                        spacing: 4
                        Text { width: parent.width; wrapMode: Text.Wrap
                               text: qsTr("Pairing is open for %1:%2. The six numbers are at the top right of this screen: type them in the app, then check the four words.")
                                         .arg(Math.max(0, Math.floor((appsCol.pairing.until - appsCol.now) / 60))).arg(("0" + Math.max(0, Math.floor((appsCol.pairing.until - appsCol.now) % 60))).slice(-2))
                               color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        LinkText { text: qsTr("Stop pairing"); onClicked: Sharing.stopPairing() }
                    }
                    Row {
                        visible: appsCol.pairing.open !== true
                        spacing: 10
                        Segmented {
                            id: pairMay
                            anchors.verticalCenter: parent.verticalCenter
                            itemHeight: 26; fontSize: 12
                            options: [{ label: qsTr("It may see and use"), value: "use" }, { label: qsTr("Only see"), value: "see" }]
                            current: "use"
                            onPicked: (v) => current = v
                        }
                        PushButton { fontSize: 12; text: qsTr("Pair an app…"); enabled: !Sharing.busy; onClicked: Sharing.pair(pairMay.current) }
                    }
                }
            }
            DetailRow {
                label: qsTr("Password")
                value: qsTr("Your account password")
                hint: qsTr("Typed in the app each time it connects. After three wrong ones that computer waits 10 minutes.")
            }
            // The second step at sign-in (W10): six numbers from an authenticator app
            Item {
                id: secondRow
                width: parent.width
                height: secondCol.implicitHeight + 14
                readonly property var second: page.desk.second || ({})
                readonly property bool setting: !!Sharing.secondSetup.link
                // (someone connected from another computer sees this screen: the secret waits)
                readonly property bool watched: (page.desk.sessions || []).length > 0
                property bool sureRemove: false
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
                Text { y: 9; width: 100; wrapMode: Text.Wrap; text: qsTr("Second step"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Column {
                    id: secondCol
                    x: 110; y: 7
                    width: parent.width - 110
                    spacing: 6
                    // Not set up: what it is, and Set up…
                    Row {
                        visible: !secondRow.second.set && !secondRow.setting
                        width: parent.width
                        spacing: 10
                        Text { width: parent.width - setUpBtn.width - 10; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap
                               text: qsTr("Off. After the password, six numbers from an authenticator app on your phone can be asked too, so a password alone never lets an app in.")
                               color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        PushButton { id: setUpBtn; fontSize: 12; text: qsTr("Set up…"); enabled: !Sharing.busy; onClicked: Sharing.beginSecondStep() }
                    }
                    // Setting up: the phone scans the code (or types the key), then its first six numbers
                    Rectangle {
                        visible: secondRow.setting
                        width: parent.width
                        height: setupRow.implicitHeight + 24
                        radius: page.c.square ? 0 : 8
                        color: page.c.mono ? "transparent" : Qt.alpha(page.c.text, 0.04)
                        border.width: 1; border.color: page.c.divider
                        Row {
                            id: setupRow
                            x: 12; y: 12
                            width: parent.width - 24
                            spacing: 14
                            Rectangle {
                                width: 132; height: 132
                                color: secondRow.watched ? "transparent" : "#FFFFFF"
                                border.width: 1; border.color: page.c.mono ? page.c.text : page.c.divider
                                QrCode { visible: !secondRow.watched; anchors.fill: parent; anchors.margins: 6; text: secondRow.watched ? "" : (Sharing.secondSetup.link || "")
                                         Accessible.name: qsTr("QR code for an authenticator app") }
                                PathIcon { visible: secondRow.watched; anchors.centerIn: parent; size: 34; color: page.c.muted
                                           path: "M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M3 3l18 18" }
                            }
                            Column {
                                width: parent.width - 132 - 14
                                spacing: 6
                                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("On your phone, open an authenticator app, add an account and scan this code.")
                                       color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Any app that shows six numbers changing every 30 seconds will do. Can’t scan? Type this key instead:")
                                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                                Text { visible: !secondRow.watched; width: parent.width; wrapMode: Text.WrapAnywhere; text: secondRow.watched ? "" : (Sharing.secondSetup.key || "")
                                       color: page.c.text; font.family: page.t.monoFont; font.pixelSize: Theme.fs(12); font.letterSpacing: 0.5 }
                                Text { visible: secondRow.watched; width: parent.width; wrapMode: Text.Wrap
                                       text: qsTr("Someone is connected from another computer and sees this screen, so the code and key are hidden. They show once nobody is connected.")
                                       color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Then type the six numbers it shows:")
                                       color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                                Row {
                                    spacing: 8
                                    Field {
                                        id: firstCode
                                        width: 120
                                        mono: true
                                        placeholder: "000 000"
                                        name: qsTr("Six numbers from your phone")
                                        input.maximumLength: 7
                                        input.inputMethodHints: Qt.ImhDigitsOnly
                                        onAccepted: turnOnSecond.clicked()
                                    }
                                    PushButton { id: turnOnSecond; fontSize: 12; text: qsTr("Turn on"); enabled: !Sharing.busy
                                                 onClicked: { Sharing.confirmSecondStep(firstCode.text); firstCode.text = "" } }
                                    LinkText { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Cancel"); onClicked: { firstCode.text = ""; Sharing.cancelSecondStep() } }
                                }
                                Text { visible: Sharing.secondError !== ""; width: parent.width; wrapMode: Text.Wrap; text: Sharing.secondError
                                       color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("The secret stays on this computer and on your phone. Once on, every paired app asks for the six numbers.")
                                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                        }
                    }
                    // Set up: of which apps it's asked, and Remove (a new phone)
                    Segmented {
                        visible: !!secondRow.second.set && !secondRow.setting
                        itemHeight: 24; fontSize: 11.5
                        options: [{ label: qsTr("Every app"), value: "all" }, { label: qsTr("Apps paired over a month ago"), value: "old" },
                                  { label: qsTr("Off"), value: "off" }]
                        current: secondRow.second.require || "off"
                        enabled: !Sharing.busy
                        onPicked: (v) => Sharing.setSecondStep(v)
                    }
                    Text { visible: !!secondRow.second.set && !secondRow.setting; width: parent.width; wrapMode: Text.Wrap
                           text: secondRow.second.require === "off"
                                 ? qsTr("Set up, but not asked now: the password alone signs in.")
                                 : qsTr("After the password, the app asks for six numbers from the authenticator app on your phone. Asking less needs an administrator’s password.")
                           color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    LinkText { visible: !!secondRow.second.set && !secondRow.setting && !secondRow.sureRemove; text: qsTr("Remove it (for a new phone)"); danger: true; enabled: !Sharing.busy
                               onClicked: secondRow.sureRemove = true }
                    // (removing asks less: sure first, then an administrator’s password)
                    Row {
                        visible: !!secondRow.second.set && !secondRow.setting && secondRow.sureRemove
                        width: parent.width
                        spacing: 10
                        Text { width: parent.width - removeSure.width - keepIt.width - 20; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap
                               text: qsTr("Remove the second step? The phone’s numbers stop working, and the password alone signs in until you set it up again.")
                               color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        PushButton { id: removeSure; fontSize: 12; danger: true; text: qsTr("Remove"); enabled: !Sharing.busy
                                     onClicked: { secondRow.sureRemove = false; Sharing.removeSecondStep() } }
                        LinkText { id: keepIt; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Keep it"); onClicked: secondRow.sureRemove = false }
                    }
                }
            }
            DetailRow {
                label: qsTr("Each time")
                value: qsTr("A paired app with your password")
                hint: qsTr("Nobody needs to be here to allow it: pairing was the yes. The top bar says Screen shared, with Stop")
            }
            DetailRow {
                label: qsTr("They can")
                value: page.desk.can === "see" ? qsTr("Only see the screen") : qsTr("See and use the screen")
            }
            DetailRow {
                label: qsTr("Connected")
                value: (page.desk.sessions || []).length + (page.desk.away || []).length === 0 ? qsTr("Nobody now")
                       : (page.desk.sessions || []).map(s => page.joined([s.name || qsTr("An app"), s.address]))
                             .concat((page.desk.away || []).map(s => qsTr("%1 (coming back)").arg(s.name || qsTr("An app")))).join(", ")
                hint: qsTr("The top bar says Screen shared while anyone is, with Stop")
            }
            // How long a session whose line dropped waits for its app (the board "Coming back on its own")
            Item {
                width: parent.width
                height: backCol.implicitHeight + 14
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
                Text { y: 9; width: 100; wrapMode: Text.Wrap; text: qsTr("If the line drops"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Column {
                    id: backCol
                    x: 110; y: 7
                    width: parent.width - 110
                    spacing: 4
                    Segmented {
                        itemHeight: 24; fontSize: 11.5
                        options: [{ label: qsTr("2 min"), value: 120 }, { label: qsTr("10 min"), value: 600 },
                                  { label: qsTr("1 hour"), value: 3600 }, { label: qsTr("8 hours"), value: 28800 }]
                        current: page.desk.comeBack || 600
                        enabled: !Sharing.busy && ((page.desk.rules || {}).set || []).indexOf("comeBack") < 0
                        onPicked: (v) => Sharing.setComeBack(v)
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap
                           text: ((page.desk.rules || {}).set || []).indexOf("comeBack") >= 0 ? qsTr("Set by your company.")
                                 : qsTr("The app comes back by itself within this time, without your password. Your session waits as you left it. Longer asks for an administrator’s password.")
                           color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
            // How long a session may last (the board "Long days": for shared offices)
            Item {
                width: parent.width
                height: endCol.implicitHeight + 14
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
                Text { y: 9; width: 100; wrapMode: Text.Wrap; text: qsTr("End sessions after"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Column {
                    id: endCol
                    x: 110; y: 7
                    width: parent.width - 110
                    spacing: 4
                    Segmented {
                        itemHeight: 24; fontSize: 11.5
                        options: [{ label: qsTr("Never"), value: 0 }, { label: qsTr("4 hours"), value: 14400 },
                                  { label: qsTr("8 hours"), value: 28800 }, { label: qsTr("12 hours"), value: 43200 }]
                        current: page.desk.endAfter || 0
                        enabled: !Sharing.busy && ((page.desk.rules || {}).set || []).indexOf("endAfter") < 0
                        onPicked: (v) => Sharing.setEndAfter(v)
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap
                           text: ((page.desk.rules || {}).set || []).indexOf("endAfter") >= 0 ? qsTr("Set by your company.")
                                 : qsTr("A session ends this long after signing in, and its app says so 10 minutes before. Signing in again starts a new one. Later, or Never, asks for an administrator’s password.")
                           color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
            DetailRow {
                label: qsTr("Turns off")
                value: page.until(page.desk)
                hint: page.desk.until ? qsTr("Anyone connected then is disconnected") : ""
                action: page.desk.until ? qsTr("Keep on longer") : ""
                onAct: Sharing.keepOn("desktop")
            }
            Item { width: 1; height: 8 }
            // How, in three steps (drawn plainly)
            Rectangle {
                width: parent.width
                height: stepsCol.implicitHeight + 20
                radius: page.c.square ? 0 : 8
                color: page.c.mono ? "transparent" : Qt.alpha(page.c.text, 0.04)
                border.width: page.c.mono ? 1 : 0
                border.color: page.c.divider
                Column {
                    id: stepsCol
                    x: 12; y: 10
                    width: parent.width - 24
                    spacing: 7
                    Row {
                        spacing: 8
                        PathIcon { size: 15; color: page.c.text; path: "M5 5h14v10H5z M2.5 18.5h19" }
                        Text { text: qsTr("From a Mac, a Windows PC or Linux"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                    }
                    Repeater {
                        model: [qsTr("Get <b>Zirah Remote</b> from zirah.org/remote"),
                                qsTr("Here: <b>Pair an app…</b>; there: type the six numbers, then <b>Pair</b> here if the four words match"),
                                (page.desk.second || {}).set && (page.desk.second || {}).require !== "off"
                                    ? qsTr("<b>Connect</b>, and sign in with your account password, then six numbers from your phone")
                                    : qsTr("<b>Connect</b>, and sign in with your account password")]
                        delegate: Row {
                            required property var modelData
                            required property int index
                            width: stepsCol.width
                            spacing: 8
                            Rectangle {
                                width: 18; height: 18; radius: page.c.square ? 0 : 9
                                color: page.c.mono ? "transparent" : page.hue.soft
                                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                Text { anchors.centerIn: parent; text: Say.digits(String(index + 1)); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
                            }
                            Text { width: parent.width - 26; wrapMode: Text.Wrap; textFormat: Text.StyledText; text: modelData; lineHeight: 1.1
                                   color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        }
                    }
                }
            }
        }
        RemoteRules { x: 54; width: parent.width - 54; desk: page.desk; visible: Sharing.service }   // (the canvas board W9: its own file)
    }

    // ---- Help from a friend (src/friend): a code for one time, nothing that stays on ----
    Text { text: qsTr("HELP FROM A FRIEND"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.letterSpacing: 0.5 }
    FriendSharing { id: friendCard; width: parent.width; host: page.host }
    Timer { running: !!page.host && page.host.subPage === "help"; interval: 250; onTriggered: page.host.scrollToItem(friendCard) }   // once the page is laid out

    // ---- Turning one on: one question, the safe choices already picked ----
    Item {
        id: question
        parent: page.host ? page.host.contentItem : page
        anchors.fill: parent
        z: 120
        visible: page.asking !== ""
        readonly property bool isLogin: page.asking === "login"
        property string who: "me"
        property bool keys: true
        property string can: "use"
        property string where: "trusted"
        property int hours: 4
        onVisibleChanged: if (visible) { who = "me"; keys = true; can = "use"; where = "trusted"; hours = 4; qCard.forceActiveFocus() }

        Rectangle { anchors.fill: parent; color: page.c.ovBg !== undefined ? page.c.ovBg : Qt.rgba(0, 0, 0, 0.25) }
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal

        Glass {
            id: qCard
            kind: "menu"
            anchors.centerIn: parent
            width: 520
            height: qCol.implicitHeight + 44
            focus: true
            Keys.onEscapePressed: page.asking = ""
            Accessible.role: Accessible.Dialog
            Accessible.name: qTitle.text
            Column {
                id: qCol
                x: 24; y: 22
                width: parent.width - 48
                spacing: 14
                Row {
                    spacing: 14
                    width: parent.width
                    Rectangle {
                        width: 46; height: 46; radius: page.c.square ? 0 : 11
                        color: Qt.alpha(page.c.warn, page.c.mono ? 0 : 0.14)
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        PathIcon { anchors.centerIn: parent; size: 26; color: page.c.warn
                                   path: question.isLogin ? "M4 5h16v14H4z M7.5 9.5l3 2.5-3 2.5 M12.5 15h4" : "M3 4h18v12H3z M8 20h8 M12 16v4" }
                    }
                    Column {
                        width: parent.width - 60
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Text { id: qTitle; text: question.isLogin ? qsTr("Turn on remote login?") : qsTr("Turn on remote desktop?")
                               color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap
                               text: question.isLogin ? qsTr("Another computer can then log in and run commands as you.") : qsTr("Another computer can then see this screen, and use it if you let it.")
                               color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                    }
                }
                ChoiceGroup {
                    visible: question.isLogin
                    title: qsTr("Who can log in")
                    options: [{ label: qsTr("Only you (%1)").arg(Sharing.userName), value: "me" },
                              { label: qsTr("Any administrator on this computer"), value: "admins" }]
                    current: question.who
                    onPicked: (v) => question.who = v
                }
                ChoiceGroup {
                    visible: question.isLogin
                    title: qsTr("How they prove it’s them")
                    options: [{ label: qsTr("A key from their computer"), hint: qsTr("Safest: a guessed or stolen password isn’t enough"), value: true },
                              { label: qsTr("A key or the account password"), value: false }]
                    current: question.keys
                    onPicked: (v) => question.keys = v
                }
                ChoiceGroup {
                    visible: !question.isLogin
                    title: qsTr("What they can do")
                    options: [{ label: qsTr("See and use the screen"), value: "use" }, { label: qsTr("Only see it"), value: "see" }]
                    current: question.can
                    onPicked: (v) => question.can = v
                }
                ChoiceGroup {
                    title: qsTr("Where")
                    options: [{ label: page.remote.network ? qsTr("Only on networks you trust (now: %1)").arg(page.remote.network) : qsTr("Only on the network you’re on now"), value: "trusted" },
                              { label: qsTr("On any network, a café’s too"), value: "any" }]
                    current: question.where
                    onPicked: (v) => question.where = v
                }
                ChoiceGroup {
                    title: qsTr("Turn off by itself")
                    across: true
                    options: [{ label: qsTr("After 1 hour"), value: 1 }, { label: qsTr("After 4 hours"), value: 4 }, { label: qsTr("Never"), value: 0 }]
                    current: question.hours
                    onPicked: (v) => question.hours = v
                }
                Rectangle {
                    width: parent.width
                    height: infoText.implicitHeight + 18
                    radius: page.c.square ? 0 : 8
                    color: "transparent"
                    border.width: 1; border.color: page.c.divider
                    Text {
                        id: infoText
                        x: 12; y: 9
                        width: parent.width - 24; wrapMode: Text.Wrap; lineHeight: 1.15
                        text: question.isLogin
                              ? qsTr("Uses OpenSSH, which comes with Zirah switched off. The firewall opens port 22 only while this is on, only on the networks you chose.")
                              : qsTr("For the Zirah Remote app on a Mac, a Windows PC or another Linux, and only apps you pair. They sign in with your account password, sealed with post-quantum keys. The firewall opens UDP port 4741 and TCP port 443 only while this is on, only on the networks you chose.")
                        color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Turning it on asks for an administrator’s password.")
                    color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { text: qsTr("Cancel"); onClicked: page.asking = "" }
                    PushButton {
                        primary: true
                        text: qsTr("Turn on")
                        onClicked: {
                            const which = page.asking
                            const choices = which === "login"
                                ? { who: question.who, keys: question.keys, where: question.where, hours: question.hours }
                                : { can: question.can, where: question.where, hours: question.hours }
                            page.asking = ""
                            Sharing.turnOn(which, choices)
                        }
                    }
                }
            }
        }
    }

    // ---- Through a relay: its address and key, and this computer's key for it ----
    Item {
        id: relayAsk
        parent: page.host ? page.host.contentItem : page
        anchors.fill: parent
        z: 120
        visible: page.settingRelay
        readonly property var relay: page.desk.relay || ({})
        readonly property string ownKey: page.desk.ownKey || ""
        readonly property string addressWhy: Sharing.relayAddressWhy(relayAddress.text)
        readonly property string keyTyped: Sharing.plainKey(relayKey.text)
        readonly property string keyWhy: Sharing.relayKeyWhy(relayKey.text)
        readonly property bool keyOk: relayAsk.keyTyped.length === 64 && relayAsk.keyWhy === ""
        // (wrong, not just not finished: "%1 of 64 so far" is only a count)
        readonly property bool keyBad: relayAsk.keyWhy !== "" && (relayAsk.keyTyped.length >= 64 || !/^[0-9a-f]*$/.test(relayAsk.keyTyped))
        // A name's where: inside the office or on the internet (numbers work
        // either way). A name first set is picked by where it points now,
        // shown, and saved only with the rest
        readonly property bool isName: Sharing.relayIsName(relayAddress.text)
        readonly property string savedAddress: relayAsk.relay.host ? (relayAsk.relay.host.indexOf(":") >= 0 ? "[" + relayAsk.relay.host + "]" : relayAsk.relay.host)
                                                                     + (relayAsk.relay.port && relayAsk.relay.port !== 443 ? ":" + relayAsk.relay.port : "") : ""
        readonly property string typed: relayAddress.text
        readonly property var look: Sharing.relayLookup
        readonly property bool lookIsThis: !!relayAsk.look.typed && relayAsk.look.typed === relayAddress.text
        property string where: ""
        property bool pickedByHand: false
        function takeTyped() {
            if (relayAsk.isName && relayAsk.typed === relayAsk.savedAddress && !!relayAsk.relay.where) {
                relayAsk.where = relayAsk.relay.where
                relayAsk.pickedByHand = relayAsk.relay.guessed !== true
            } else {
                relayAsk.where = ""
                relayAsk.pickedByHand = false
                if (relayAsk.isName) lookTimer.restart()
            }
        }
        onTypedChanged: if (visible) takeTyped()
        Timer { id: lookTimer; interval: 700; onTriggered: if (relayAsk.visible && relayAsk.isName && relayAsk.addressWhy === "") Sharing.lookRelayUp(relayAddress.text) }
        readonly property string lookWhere: relayAsk.lookIsThis && relayAsk.look.done ? relayAsk.look.where : ""
        onLookWhereChanged: if (!relayAsk.pickedByHand && relayAsk.lookWhere !== "") relayAsk.where = relayAsk.lookWhere
        readonly property bool canSave: relayAddress.text.trim() !== "" && relayAsk.addressWhy === "" && relayAsk.keyOk && !Sharing.busy
                                        && (!relayAsk.isName || relayAsk.where !== "")
        property bool saving: false
        property string said: ""
        // (saved: the card closes; not: the service's words stay on it)
        readonly property bool busyNow: Sharing.busy
        onBusyNowChanged: if (!busyNow && saving) {
            saving = false
            if (Sharing.error === "") page.settingRelay = false
            else said = Sharing.error
        }
        onVisibleChanged: if (visible) {
            const r = relayAsk.relay
            relayAddress.text = r.host ? (r.host.indexOf(":") >= 0 ? "[" + r.host + "]" : r.host) + (r.port && r.port !== 443 ? ":" + r.port : "") : ""
            relayKey.text = r.key || ""
            takeTyped()
            saving = false
            said = ""
            rCard.forceActiveFocus()
            relayAddress.input.forceActiveFocus()
        }

        Rectangle { anchors.fill: parent; color: page.c.ovBg !== undefined ? page.c.ovBg : Qt.rgba(0, 0, 0, 0.25) }
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal

        Glass {
            id: rCard
            kind: "menu"
            anchors.centerIn: parent
            width: 540
            height: rCol.implicitHeight + 44
            focus: true
            Keys.onEscapePressed: page.settingRelay = false
            Accessible.role: Accessible.Dialog
            Accessible.name: rTitle.text
            Column {
                id: rCol
                x: 24; y: 22
                width: parent.width - 48
                spacing: 12
                Row {
                    spacing: 14
                    width: parent.width
                    Rectangle {
                        width: 46; height: 46; radius: page.c.square ? 0 : 11
                        color: page.c.mono ? "transparent" : page.hue.soft
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        PathIcon { anchors.centerIn: parent; size: 26; color: page.hue.ink; path: "M4 4h16v6H4z M4 14h16v6H4z M8 7h.01 M8 17h.01" }
                    }
                    Column {
                        width: parent.width - 60
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Text { id: rTitle; text: qsTr("Reach it through a relay")
                               color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap
                               text: qsTr("For networks where apps can’t reach this computer itself. A small program your company runs on its own server, zirah-relay, passes the line along.")
                               color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                    }
                }
                // The relay's address
                Column {
                    width: parent.width
                    spacing: 4
                    Text { text: qsTr("The relay’s address"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Field {
                        id: relayAddress
                        width: parent.width
                        mono: true
                        placeholder: "relay.example.com"
                        name: qsTr("The relay’s address")
                        warn: relayAsk.addressWhy !== ""
                        input.maximumLength: 262
                        onAccepted: relayKey.input.forceActiveFocus()
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap
                           text: relayAsk.addressWhy !== "" ? relayAsk.addressWhy : qsTr("A name or numbers. Port 443 unless you add another, like relay.example.com:4433.")
                           color: relayAsk.addressWhy !== "" ? page.c.warn : page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    // (a name's address comes from the network's name servers, which
                    // can lie; the key below is what decides, and answers of
                    // the other kind aren't used: CONTRACT.md "Through a relay")
                    Text { visible: relayAsk.addressWhy === ""; width: parent.width; wrapMode: Text.Wrap
                           text: qsTr("A name is looked up on each network, and only answers of the kind picked below are used. A false answer can only keep this computer from reaching the relay, as it checks the relay’s key. Numbers need no looking up, and work either way.")
                           color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                // Where it is (a name's): once, here
                Column {
                    visible: relayAsk.isName && relayAsk.addressWhy === ""
                    width: parent.width
                    spacing: 4
                    ChoiceGroup {
                        title: qsTr("Where is the relay?")
                        across: true
                        options: [{ label: qsTr("Inside the office"), value: "office" }, { label: qsTr("On the internet"), value: "internet" }]
                        current: relayAsk.where
                        onPicked: (v) => { relayAsk.where = v; relayAsk.pickedByHand = true }
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap
                           text: relayAsk.where === "office" ? qsTr("Its name must lead to the office’s own addresses, like 10.x or 192.168.x; other answers aren’t used.")
                                 : relayAsk.where === "internet" ? qsTr("Its name must lead to public addresses; answers inside the office aren’t used.")
                                 : relayAsk.lookIsThis && !relayAsk.look.done ? qsTr("Looking up %1…").arg(relayAsk.look.host)
                                 : relayAsk.lookIsThis && relayAsk.look.mixed === true ? qsTr("%1 points both inside the office and to the internet.").arg(relayAsk.look.host) + " " + qsTr("Pick one.")
                                 : relayAsk.lookIsThis ? qsTr("%1 couldn’t be looked up from here.").arg(relayAsk.look.host) + " " + qsTr("Pick one.")
                                 : qsTr("Pick one.")
                           color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    Text { visible: relayAsk.where !== "" && !relayAsk.pickedByHand; width: parent.width; wrapMode: Text.Wrap
                           text: relayAsk.relay.guessed === true && relayAsk.typed === relayAsk.savedAddress
                                 ? (relayAsk.relay.mixed === true ? page.mixedWords : qsTr("This relay was set up before Zirah asked, so its first lookup picked this."))
                                   + " " + qsTr("Saving confirms it.")
                                 : qsTr("Picked by where %1 points now. Check it before saving.").arg(relayAsk.look.host || relayAddress.text)
                           color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                // The relay's key, in full
                Column {
                    width: parent.width
                    spacing: 4
                    Text { text: qsTr("The relay’s key"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Field {
                        id: relayKey
                        width: parent.width
                        mono: true
                        placeholder: qsTr("64 digits and letters a to f")
                        name: qsTr("The relay’s key")
                        warn: relayAsk.keyBad
                        input.maximumLength: 140
                        onAccepted: if (relayAsk.canSave) saveRelay.clicked()
                    }
                    Row {
                        width: parent.width
                        spacing: 6
                        PathIcon { visible: relayAsk.keyOk; anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.6; color: page.c.ok; path: "M5 12.5l4.5 4.5L19 7.5" }
                        Text { width: parent.width - (relayAsk.keyOk ? 19 : 0); wrapMode: Text.Wrap
                               text: relayAsk.keyOk ? qsTr("64 of 64. This computer takes this relay only, and no other that claims its address.")
                                     : relayAsk.keyWhy !== "" ? relayAsk.keyWhy : qsTr("On the relay, zirah-relay key prints it.")
                               color: relayAsk.keyBad ? page.c.warn : relayAsk.keyOk ? page.c.ok : page.t.muted
                               font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
                // This computer's key, for the relay's list
                Rectangle {
                    width: parent.width
                    height: ownCol.implicitHeight + 20
                    radius: page.c.square ? 0 : 8
                    color: page.c.mono ? "transparent" : Qt.alpha(page.c.text, 0.04)
                    border.width: 1; border.color: page.c.divider
                    Column {
                        id: ownCol
                        x: 12; y: 10
                        width: parent.width - 24
                        spacing: 6
                        Row {
                            width: parent.width
                            Text { width: parent.width - copyOwn.width; text: qsTr("This computer’s key"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            LinkText { id: copyOwn; visible: relayAsk.ownKey !== ""; text: qsTr("Copy"); onClicked: Sharing.copy(relayAsk.ownKey) }
                        }
                        // (eight groups of eight, to read out over the phone)
                        Text { visible: relayAsk.ownKey !== ""; width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.2
                               text: Sharing.grouped(relayAsk.ownKey.slice(0, 32)) + "\n" + Sharing.grouped(relayAsk.ownKey.slice(32))
                               color: page.t.text; font.family: page.t.monoFont; font.pixelSize: Theme.fs(13); font.letterSpacing: 0.4 }
                        Text { visible: relayAsk.ownKey !== ""; width: parent.width; wrapMode: Text.Wrap
                               text: qsTr("On the relay, its administrator adds it to the relay’s list with zirah-relay allow, this key and this computer’s name.")
                               color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        Text { visible: relayAsk.ownKey !== ""; width: parent.width; wrapMode: Text.WrapAnywhere
                               text: "zirah-relay allow " + relayAsk.ownKey + " " + (Sharing.computerName || "zirah")
                               color: page.t.muted; font.family: page.t.monoFont; font.pixelSize: Theme.fs(11) }
                        LinkText { visible: relayAsk.ownKey !== ""; text: qsTr("Copy the whole command")
                                   onClicked: Sharing.copy("zirah-relay allow " + relayAsk.ownKey + " " + (Sharing.computerName || "zirah")) }
                        Text { visible: relayAsk.ownKey === ""; width: parent.width; wrapMode: Text.Wrap
                               text: qsTr("It shows here once remote desktop has started, to the person who turned it on.")
                               color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
                // What a relay sees
                Row {
                    width: parent.width
                    spacing: 10
                    PathIcon { size: 18; color: page.hue.ink; path: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M9.5 11V9.5a2.5 2.5 0 0 1 5 0V11 M9 11h6v4.5H9z" }
                    Text { width: parent.width - 28; wrapMode: Text.Wrap; lineHeight: 1.15
                           text: qsTr("The relay passes sealed packets and sees nothing inside them: never the screen, what’s typed or your password. It does learn which apps meet this computer, when, and how much passes.")
                           color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                }
                Text { visible: relayAsk.said !== ""; width: parent.width; wrapMode: Text.Wrap; text: relayAsk.said
                       color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Saving asks for an administrator’s password. Anyone connected now connects again, through the relay or directly.")
                    color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { text: qsTr("Cancel"); onClicked: page.settingRelay = false }
                    PushButton {
                        id: saveRelay
                        primary: true
                        text: relayAsk.saving ? qsTr("Saving…") : qsTr("Save")
                        enabled: relayAsk.canSave && !relayAsk.saving
                        onClicked: {
                            relayAsk.said = ""
                            relayAsk.saving = true
                            Sharing.setRelay(relayAddress.text, relayKey.text, relayAsk.isName ? relayAsk.where : "")
                            // (not sent at all: its words, at once)
                            if (!Sharing.busy) { relayAsk.saving = false; relayAsk.said = Sharing.error }
                        }
                    }
                }
            }
        }
    }

    // A label, a value and its note, and an action on the right
    component DetailRow: Item {
        id: dr
        property string label
        property string value
        property string hint
        property string action
        property bool mono: false
        signal act()
        width: parent ? parent.width : 0
        height: visible ? Math.max(drCol.implicitHeight, drLabel.implicitHeight + 2) + 14 : 0
        Rectangle { width: parent.width; height: 1; color: page.c.divider }
        // (a label longer than its column, in some languages too, goes on two lines)
        Text { id: drLabel; y: 9; width: 100; wrapMode: Text.Wrap; text: dr.label; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
        Column {
            id: drCol
            x: 110; y: 7
            width: parent.width - 110 - (drAct.visible ? drAct.width + 12 : 0)
            spacing: 2
            Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.WrapAnywhere; text: dr.value; color: page.c.text
                   font.family: dr.mono ? page.t.monoFont : page.t.font; font.pixelSize: Theme.fs(dr.mono ? 12.5 : 13); font.weight: dr.mono ? Font.Normal : Font.Medium }
            Text { visible: dr.hint !== ""; width: parent.width; wrapMode: Text.Wrap; text: dr.hint; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        LinkText { id: drAct; visible: dr.action !== ""; anchors.right: parent.right; y: 8; text: dr.action; onClicked: dr.act() }
    }

    // A link-like button
    component LinkText: Text {
        id: lt
        property bool danger: false
        signal clicked()
        color: danger ? page.c.bad : page.c.accent
        font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
        font.underline: ltMouse.containsMouse
        Accessible.role: Accessible.Button
        Accessible.name: text
        MouseArea { id: ltMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lt.clicked() }
    }

    // A titled group of radio choices: [{label, hint?, value}]
    component ChoiceGroup: Column {
        id: cg
        property string title
        property var options: []
        property var current
        property bool across: false
        signal picked(var value)
        width: parent ? parent.width : 0
        spacing: 6
        Accessible.role: Accessible.Grouping
        Accessible.name: title
        Text { text: cg.title; color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        Flow {
            width: parent.width
            spacing: cg.across ? 18 : 6
            flow: Flow.LeftToRight
            Repeater {
                model: cg.options
                delegate: Item {
                    id: opt
                    required property var modelData
                    readonly property bool on: cg.current === modelData.value
                    width: cg.across ? optRow.implicitWidth : cg.width
                    height: optRow.implicitHeight
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.label
                    Accessible.checked: on
                    Row {
                        id: optRow
                        spacing: 8
                        Rectangle {
                            y: 2
                            width: 14; height: 14
                            radius: page.c.square ? 0 : 7
                            color: "transparent"
                            border.width: 1.5; border.color: opt.on ? page.c.accent : page.t.muted
                            Rectangle { anchors.centerIn: parent; width: 6; height: 6; radius: page.c.square ? 0 : 3; color: page.c.accent; visible: opt.on }
                        }
                        Column {
                            spacing: 1
                            Text { text: opt.modelData.label; color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                            Text { visible: !!opt.modelData.hint; text: opt.modelData.hint || ""; color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                        }
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: cg.picked(opt.modelData.value) }
                }
            }
        }
    }
}
