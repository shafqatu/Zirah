import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Sharing & Casting (the canvas board "Remote access"):
// remote login and remote desktop, both off until turned on here. At the top,
// the four ways this computer can share, drawn, each with its state: remote
// login, remote desktop, Nearby Share and Cast (the shell's panel). Turning
// one on asks one question with the safe choices already picked, then the
// administrator's password (the shell's prompt). While one is on, the page
// shows how to connect, who is connected, and when it turns off by itself.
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
    readonly property bool canTurnOn: Sharing.service && !Sharing.strict && !Sharing.busy
    property string asking: ""          // login | desktop: the Turn on question is open
    property bool addingKey: false
    property bool fullPrint: false

    function until(p) {
        if (!p.until) return qsTr("Only when you turn it off")
        return qsTr("By itself at %1, %2").arg(Sharing.clock(p.until)).arg(Sharing.left(p.until))
    }
    function where(p) {
        if (!p.on) return ""
        if (p.where === "any") return qsTr("on any network")
        return p.here ? qsTr("only on %1").arg(page.remote.network) : qsTr("not on this network: only on the one where it was turned on")
    }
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
    // The screens in the tiles' drawings
    readonly property color ink: c.mono ? c.text : Paint.mix(hueColor, "#0F172A", 0.55)
    readonly property color screenFill: c.mono ? c.bg : "#0F172A"
    readonly property color glow: c.mono ? c.text : Paint.mix(hueColor, "#FFFFFF", 0.25)

    // ---- The four ways to share, drawn ------------------------------------------------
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
                        text: page.onCount === 0 ? qsTr("Nothing is shared") : page.onCount === 2 ? qsTr("Remote login and remote desktop are on")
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
                columns: width > 620 ? 4 : 2
                spacing: 10
                Repeater {
                    model: [
                        { id: "login", name: qsTr("Remote login"), sub: qsTr("From another computer’s terminal, with SSH") },
                        { id: "desktop", name: qsTr("Remote desktop"), sub: qsTr("With the Zirah Remote app") },
                        { id: "nearby", name: qsTr("Nearby Share"), sub: qsTr("Send and receive files with phones that run LocalSend") },
                        { id: "cast", name: qsTr("Cast to a screen"), sub: qsTr("Google Cast and Miracast screens") }]
                    delegate: Rectangle {
                        id: way
                        required property var modelData
                        readonly property bool built: modelData.id === "login" || modelData.id === "desktop" || modelData.id === "nearby" || modelData.id === "cast"
                        readonly property var info: modelData.id === "login" ? page.login : modelData.id === "desktop" ? page.desk : ({})
                        readonly property bool isOn: built && info.on === true
                        width: (ways.width - (ways.columns - 1) * ways.spacing) / ways.columns
                        height: 196
                        radius: page.c.itemRadius
                        color: page.c.mono ? page.c.bg : page.c.card
                        border.width: isOn ? 2 : 1
                        border.color: page.c.mono ? page.c.text : isOn ? page.c.warn : wayMouse.containsMouse && built ? page.hue.mid : page.hue.line
                        Accessible.role: built ? Accessible.Button : Accessible.StaticText
                        Accessible.name: modelData.name + ", " + (modelData.id === "nearby" ? Sharing.nearbyMode : modelData.id === "cast" ? qsTr("in Quick settings") : built ? page.brief(info, modelData.id) : qsTr("coming later"))
                        MouseArea {
                            id: wayMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: way.built
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: {
                                if (way.modelData.id === "nearby") Sharing.openNearby()
                                else if (way.modelData.id === "cast") Sharing.openCast()
                                else if (page.host) page.host.scrollToItem(way.modelData.id === "login" ? loginCard : deskCard)
                            }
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
                                    spacing: 3
                                    Text { text: "$ ssh " + (Sharing.userName || "alex") + "@…"; color: page.glow; font.family: page.t.monoFont; font.pixelSize: 9 }
                                    Text { text: way.isOn ? qsTr("Welcome to Zirah") : qsTr("Connection refused"); color: page.c.mono ? page.c.text : way.isOn ? "#E2E8F0" : "#94A3B8"; font.family: page.t.monoFont; font.pixelSize: 9 }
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

                            // Nearby Share: a file, from a laptop to a phone
                            Item {
                                visible: way.modelData.id === "nearby"
                                anchors.centerIn: parent
                                width: 150; height: 64
                                Rectangle {
                                    x: 0; y: 18; width: 54; height: 34
                                    radius: page.c.square ? 0 : 3
                                    color: page.screenFill
                                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; anchors.top: parent.bottom; width: 64; height: 4; radius: 2; color: page.ink }
                                }
                                Shape {
                                    anchors.fill: parent
                                    preferredRendererType: Shape.CurveRenderer
                                    ShapePath { strokeColor: page.ink; strokeWidth: 1.5; fillColor: "transparent"; strokeStyle: ShapePath.DashLine; dashPattern: [2, 2]
                                                PathSvg { path: "M58 22 C 80 -2, 104 -2, 120 16" } }
                                }
                                Rectangle {
                                    x: 70; y: 0; width: 16; height: 20
                                    radius: page.c.square ? 0 : 2
                                    color: page.c.mono ? page.c.bg : "#FFFFFF"
                                    border.width: 1; border.color: page.ink
                                    Column { x: 3; y: 6; spacing: 2; Repeater { model: 3; delegate: Rectangle { width: 9; height: 1.5; color: page.ink } } }
                                }
                                Rectangle {
                                    x: 120; y: 14; width: 26; height: 46
                                    radius: page.c.square ? 0 : 5
                                    color: page.screenFill
                                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 4; width: 8; height: 2; radius: 1; color: page.c.mono ? page.c.text : "#475569" }
                                }
                            }

                            // Casting: a television, and Zirah's cast sign (play, moving along;
                            // not Google's corner arcs)
                            Item {
                                visible: way.modelData.id === "cast"
                                anchors.centerIn: parent
                                width: 110; height: 64
                                Rectangle {
                                    x: 0; y: 2; width: 110; height: 52
                                    radius: page.c.square ? 0 : 4
                                    color: page.screenFill
                                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                    Glyph { anchors.centerIn: parent; px: 26; stroke: 2; d: "M11 6.5l8 5.5-8 5.5z M2 8h6 M1 12h7 M2 16h6"; ink: page.glow }
                                }
                                Rectangle { x: 20; y: 56; width: 4; height: 7; color: page.ink }
                                Rectangle { x: 86; y: 56; width: 4; height: 7; color: page.ink }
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
                            text: way.modelData.id === "nearby" ? (Sharing.nearbyMode === "off" ? qsTr("Off") : Sharing.nearbyMode === "everyone" ? qsTr("Everyone, 10 min") : qsTr("Devices you know"))
                                : way.modelData.id === "cast" ? qsTr("In Quick settings")
                                : way.built ? page.brief(way.info, way.modelData.id) : qsTr("Coming later")
                            kind: way.isOn ? "warn" : "none"
                        }
                    }
                }
            }
        }
    }

    // Strict keeps it off
    Card {
        visible: Sharing.strict
        width: parent.width
        padding: 14
        Row {
            width: parent.width
            spacing: 12
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 22; color: page.c.ok; path: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5" }
            Column {
                width: parent.width - 34 - strictLink.width - 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text { text: qsTr("Strict keeps remote access off"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("To use remote login or remote desktop, choose Standard in Security Center.")
                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            }
            PushButton { id: strictLink; anchors.verticalCenter: parent.verticalCenter; fontSize: 12; text: qsTr("Security Center"); onClicked: page.host.open("security") }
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

    // ---- Help from a friend (src/friend): a code for one time, nothing that stays on ----
    FriendSharing { id: friendCard; width: parent.width; host: page.host }
    Timer { running: !!page.host && page.host.subPage === "help"; interval: 250; onTriggered: page.host.scrollToItem(friendCard) }   // once the page is laid out

    Text { text: qsTr("REMOTE ACCESS"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.letterSpacing: 0.5 }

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
        // While it's on: how to connect, the fingerprint, the keys, who is connected, the end time
        Column {
            visible: page.login.on === true
            x: 54
            width: parent.width - 54
            DetailRow {
                label: qsTr("Connect with")
                value: "ssh " + (page.login.who === "admins" ? qsTr("name") : (page.login.owner || Sharing.userName)) + "@" + (page.remote.address || qsTr("this computer"))
                mono: true
                hint: page.login.here ? qsTr("From a terminal on the other computer, on %1").arg(page.remote.network)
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
                                text: (modelData.comment || modelData.short) + " · " + modelData.type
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
                                text: qsTr("%1 from %2 · since %3").arg(modelData.user).arg(modelData.from).arg(Sharing.clock(modelData.since))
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
                Pill { text: page.status(page.desk, "desktop"); kind: page.desk.on ? "warn" : "none" }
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
        Column {
            visible: page.desk.on === true
            x: 54
            width: parent.width - 54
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
            DetailRow {
                label: qsTr("This computer’s key")
                value: page.desk.print || qsTr("Being made…")
                mono: !!page.desk.print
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
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.name + (modelData.system ? " · " + modelData.system : "")
                                       color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                                Text { width: parent.width; elide: Text.ElideRight
                                       readonly property bool inNow: (page.desk.sessions || []).some(s => s.key === modelData.key)
                                       text: inNow ? qsTr("Connected now")
                                             : modelData.used ? qsTr("Last used %1").arg(Say.date(new Date(modelData.used * 1000), "d MMM yyyy"))
                                             : qsTr("Paired %1, not used yet").arg(Say.date(new Date(modelData.since * 1000), "d MMM yyyy"))
                                       color: inNow ? page.c.accent : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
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
                       : (page.desk.sessions || []).map(s => s.name + " · " + s.address)
                             .concat((page.desk.away || []).map(s => qsTr("%1 (coming back)").arg(s.name))).join(", ")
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
                        enabled: !Sharing.busy
                        onPicked: (v) => Sharing.setComeBack(v)
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap
                           text: qsTr("The app comes back by itself within this time, without your password. Your session waits as you left it. Longer asks for an administrator’s password.")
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
    }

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
                              : qsTr("For the Zirah Remote app on a Mac, a Windows PC or another Linux, and only apps you pair. They sign in with your account password, sealed with post-quantum keys. The firewall opens port 4741 (UDP and TCP) and TCP port 443 only while this is on, only on the networks you chose.")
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
            Text { width: parent.width; wrapMode: Text.WrapAnywhere; text: dr.value; color: page.c.text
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
