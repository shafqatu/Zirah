import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.KeyringPrompt

// The keyring's prompt: the desktop dimmed, and a card in the middle like
// the shell's "An administrator's password is needed" card. The daemon sends
// the words (Prompt.title, .message…); the card lays out the fields and
// buttons it asks for:
//   fields   any of "password", "repeat", "passphrase" (masked text fields)
//   choices  buttons that answer without typing (app access: Don't Allow /
//            Allow Once / Always Allow); otherwise Cancel and Prompt.primary
//   secondary  a button on the left ("Start a New Keyring…")
//
// Passkeys get sheets of their own, as on the design board (kinds
// passkeySave, passkeySignin, passkeyOther): near the top, where Firefox's
// page starts, with the site, what goes where, the accounts to pick from and
// "Other ways…". Their extra parts come in Prompt.card (site, letter, tint,
// lines, accounts, ways, graceNote, note, other, back).
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: Screen.width
    height: Screen.height
    title: qsTr("Keyring")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }
    Binding { target: Theme; property: "wallpaper"; value: (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme) }

    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    readonly property var icons: ({
        lock: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3",
        key: "M7.5 10a5.5 5.5 0 1 0 0 11a5.5 5.5 0 0 0 0-11z M21 2l-9.6 9.6 M15.5 7.5l3 3L22 7l-3-3",
        app: "M4 5h16v14H4z M4 9h16 M7 7h.01",
        export: "M12 15V4 M7 9l5-5 5 5 M5 20h14",
        import: "M12 4v11 M7 10l5 5 5-5 M5 20h14",
        // the passkey's key, as on the board
        passkey: "M8 14a4 4 0 1 1 3.5-6h9.5v3h-2v3h-3v-3h-4.5A4 4 0 0 1 8 14z M6.5 10h.01",
        globe: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.6 3.8 5.6 3.8 9s-1.3 6.4-3.8 9c-2.5-2.6-3.8-5.6-3.8-9s1.3-6.4 3.8-9z",
        usb: "M12 21V5 M9 7l3-3 3 3 M12 15l-4-2.5V10 M12 13l4-2.5V8 M7 9h2v2H7z M15 6h2v2h-2z",
        phone: "M7 3h10v18H7z M11 18h2",
        open: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 7.5-2",
        chevron: "M9 6l6 6-6 6"
    })

    // ---- the passkey sheets ----
    readonly property bool sheet: Prompt.kind === "passkeySave" || Prompt.kind === "passkeySignin" || Prompt.kind === "passkeyOther"
    readonly property var pc: Prompt.card || ({})
    readonly property string keyHue: "#4F46E5"
    property string account: ""
    function mix(a, b, amount) {
        function p(h) { return [1, 3, 5].map(i => parseInt(h.slice(i, i + 2), 16)) }
        const x = p(String(a)), y = p(String(b))
        return "#" + x.map((v, i) => ("0" + Math.round(v + (y[i] - v) * amount).toString(16)).slice(-2)).join("")
    }
    // A colour as the board paints it in each theme: a soft wash and its ink
    function soft(h) {
        if (win.mono) return "#FFFFFF"
        if (win.t.dark) { const c = Qt.color(h); return Qt.rgba(c.r, c.g, c.b, 0.24) }
        if (win.t.style === "unix") return win.mix(h, "#D3D6DE", 0.78)
        if (win.t.style === "gray") return win.mix(h, "#FFFFFF", 0.8)
        return win.mix(h, "#FFFFFF", 0.85)
    }
    function ink(h) {
        if (win.mono) return "#000000"
        if (win.t.dark) return win.mix(h, "#FFFFFF", 0.45)
        if (win.t.style === "unix") return win.mix(h, "#1F2330", 0.45)
        if (win.t.style === "gray") return win.mix(h, "#000000", 0.35)
        return win.mix(h, "#0F172A", 0.3)
    }
    readonly property color wellBg: win.mono ? "#FFFFFF" : win.t.dark ? Qt.rgba(1, 1, 1, 0.05)
                                    : win.classic ? Qt.rgba(1, 1, 1, 0.35) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.025)
    readonly property color wellBorder: win.mono ? "#000000" : win.t.dark ? Qt.rgba(1, 1, 1, 0.14)
                                        : win.classic ? "#5E6373" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.12)
    readonly property real cardRadius: win.t.appRadius === 0 ? 0 : 8
    readonly property color linkInk: win.mono ? "#000000" : win.t.dark ? "#93C5FD" : win.t.accent

    function pickInitialAccount() {
        const list = win.pc.accounts || []
        const chosen = list.find(a => a.selected) || list[0]
        win.account = chosen ? chosen.id : ""
    }

    onVisibleChanged: if (visible) focusFirst()
    function fields() { return win.sheet ? pkFieldRepeater : fieldRepeater }
    function focusFirst() {
        Qt.callLater(() => {
            const f = win.fields().itemAt(0)
            if (f) f.field.input.forceActiveFocus()
            else card.forceActiveFocus()
        })
    }
    function values() {
        const v = {}
        const rep = win.fields()
        for (let i = 0; i < rep.count; ++i) {
            const f = rep.itemAt(i)
            v[f.name] = f.field.text
        }
        if (Prompt.kind === "passkeySignin") v.account = win.account
        return v
    }
    function clearFields() {
        for (const rep of [fieldRepeater, pkFieldRepeater])
            for (let i = 0; i < rep.count; ++i) rep.itemAt(i).field.text = ""
    }
    function submit() {
        if (Prompt.busy) return
        if (win.sheet) {
            if (Prompt.kind === "passkeyOther" || !pkPrimary.enabled) return
        } else if (!primaryButton.enabled) {
            return
        }
        Prompt.submit(values())
        // What was typed has been sent; don't keep it on screen.
        win.clearFields()
    }
    Connections {
        target: Prompt
        function onClearFields() {
            win.clearFields()
            win.focusFirst()
        }
        function onChanged() {
            win.pickInitialAccount()
            repaint.kick()
        }
    }
    Component.onCompleted: pickInitialAccount()

    Repainter { id: repaint }

    // Snapshots and demos draw the desktop behind; for real the compositor shows it.
    Wallpaper { anchors.fill: parent; visible: Prompt.demo }
    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.3) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal

    Glass {
        id: card
        kind: "menu"
        width: Math.min(win.sheet ? 480 : 460, win.width - 32)
        height: (win.sheet ? pk.implicitHeight + 44 : col.implicitHeight + 44)
        // A passkey sheet hangs near the top, where the browser's page begins; the rest sit in the middle.
        x: Math.round((win.width - width) / 2)
        y: win.sheet ? Math.round(Math.max(24, Math.min(win.height * 0.1, win.height - height - 24))) : Math.round((win.height - height) / 2)
        focus: true
        Keys.onEscapePressed: Prompt.cancel()
        Accessible.role: Accessible.Dialog
        Accessible.name: Prompt.title

        // ---- the other cards ----
        Column {
            id: col
            visible: !win.sheet
            x: 22; y: 22
            width: parent.width - 44
            spacing: 10

            Row {
                width: parent.width
                spacing: 14
                Rectangle {
                    width: 44; height: 44; radius: win.t.tileRadius
                    color: win.mono ? "#FFFFFF" : (Prompt.danger ? win.t.danger : win.t.accent)
                    border.width: win.mono ? 1 : 0; border.color: "#000000"
                    PathIcon {
                        anchors.centerIn: parent; size: 22; lineWidth: 2
                        path: win.icons[Prompt.icon] || win.icons.lock
                        color: win.mono ? "#000000" : "#FFFFFF"
                    }
                }
                Column {
                    width: parent.width - 58
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: Prompt.title
                        color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        visible: text !== ""
                        text: Prompt.message
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            // A finger works here too: "Touch the reader, or type your login password"
            Rectangle {
                visible: Prompt.finger !== ""
                width: parent.width
                height: fingerZone.implicitHeight + 20
                radius: win.t.tileRadius
                color: win.mono ? "#FFFFFF" : Qt.alpha(fingerZone.ink, win.t.dark ? 0.10 : 0.06)
                border.width: 1
                border.color: win.mono ? "#000000" : Qt.alpha(fingerZone.ink, 0.35)
                FingerZone {
                    id: fingerZone
                    x: 10; y: 10
                    width: parent.width - 20
                    compact: true
                    state: Prompt.finger
                    tries: Prompt.fingerTries
                    text: qsTr("or type your login password below, whichever comes first")
                }
            }
            Repeater {
                id: fieldRepeater
                model: win.sheet ? [] : Prompt.fields
                delegate: PasswordBox {}
            }

            Text {
                visible: Prompt.error !== ""
                width: parent.width; wrapMode: Text.Wrap
                text: Prompt.error
                // One-bit Mono has no red: the error is bold there instead.
                color: win.t.danger; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                font.weight: win.mono ? Font.Bold : Font.Normal
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                visible: text !== ""
                text: Prompt.detail
                color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11)
            }

            Item {
                width: parent.width; height: 34
                FButton {
                    visible: Prompt.secondary !== "" && (Prompt.choices || []).length === 0
                    anchors.left: parent.left
                    text: Prompt.secondary
                    enabled: !Prompt.busy
                    onClicked: Prompt.choose("reset")
                }
                Text {
                    visible: Prompt.busy
                    anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Checking…")
                    color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
                // App access: answers without typing
                Row {
                    visible: (Prompt.choices || []).length > 0
                    anchors.right: parent.right
                    spacing: 8
                    Repeater {
                        model: Prompt.choices
                        delegate: FButton {
                            required property var modelData
                            text: modelData.label
                            primary: modelData.primary === true
                            onClicked: Prompt.choose(modelData.action)
                        }
                    }
                }
                Row {
                    visible: (Prompt.choices || []).length === 0
                    anchors.right: parent.right
                    spacing: 8
                    FButton { text: qsTr("Cancel"); enabled: !Prompt.busy; onClicked: Prompt.cancel() }
                    FButton {
                        id: primaryButton
                        text: Prompt.primary
                        primary: !Prompt.danger
                        danger: Prompt.danger
                        enabled: !Prompt.busy
                        onClicked: win.submit()
                    }
                }
            }
        }

        // ---- the passkey sheets ----
        Column {
            id: pk
            visible: win.sheet
            x: 22; y: 20
            width: parent.width - 44
            spacing: 12

            // Who asks, and what
            Row {
                width: parent.width
                spacing: 12
                Item {
                    width: 40; height: 40
                    anchors.verticalCenter: parent.verticalCenter
                    FxIcon { id: pwMark; anchors.fill: parent; size: 40; iconId: "passwords" }
                    IconTile { visible: !pwMark.available; anchors.fill: parent; size: 40; path: win.icons.passkey; fg: win.keyHue; bg: "#E0E7FF" }
                }
                Column {
                    width: parent.width - 52
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: Prompt.title
                        color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        visible: text !== ""
                        text: Prompt.message
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            // Save: the site keeps a lock, the key stays here
            Rectangle {
                id: flow
                visible: Prompt.kind === "passkeySave"
                width: parent.width; height: 104
                radius: win.cardRadius
                color: win.wellBg
                border.width: 1; border.color: win.wellBorder
                Accessible.role: Accessible.StaticText
                Accessible.name: (win.pc.site || "") + " " + (win.pc.siteLabel || "") + ". " + (win.pc.hereLabel || "")
                Column {
                    id: siteEnd
                    x: 18; anchors.verticalCenter: parent.verticalCenter
                    width: 96
                    spacing: 6
                    SiteTile { anchors.horizontalCenter: parent.horizontalCenter; size: 40; letter: win.pc.letter || ""; tint: win.pc.tint || "#2563EB" }
                    Text {
                        width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                        text: win.pc.siteLabel || ""
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                Column {
                    id: hereEnd
                    anchors.right: parent.right; anchors.rightMargin: 18
                    anchors.verticalCenter: parent.verticalCenter
                    width: 96
                    spacing: 6
                    IconTile { anchors.horizontalCenter: parent.horizontalCenter; size: 40; path: win.icons.passkey; fg: win.keyHue; bg: "#E0E7FF" }
                    Text {
                        width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                        text: win.pc.hereLabel || ""
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                // The dashed way between them, with the new key pair on it
                Item {
                    id: way
                    anchors.left: siteEnd.right; anchors.right: hereEnd.left
                    anchors.leftMargin: 4; anchors.rightMargin: 4
                    y: 33; height: 20
                    readonly property color lineInk: win.mono ? "#000000" : win.mix(win.keyHue, win.t.dark ? "#FFFFFF" : "#FFFFFF", win.t.dark ? 0.3 : 0.15)
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        Repeater {
                            model: Math.max(0, Math.floor((way.width - 8) / 8))
                            delegate: Rectangle { width: 4; height: 2; color: way.lineInk }
                        }
                    }
                    PathIcon {
                        anchors.right: parent.right; anchors.rightMargin: -4
                        anchors.verticalCenter: parent.verticalCenter
                        size: 14; lineWidth: 2.2
                        path: win.icons.chevron
                        color: way.lineInk
                    }
                    // The label sits on the way: an opaque pill of the sheet's own colour stops the
                    // dashes at its edge (the soft tint on top is see-through in the dark looks)
                    Rectangle {
                        anchors.centerIn: parent
                        width: chipRow.implicitWidth + 16; height: 22
                        radius: win.t.appRadius === 0 ? 0 : 11
                        color: card.fill
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: chipRow.implicitWidth + 16; height: 22
                        radius: win.t.appRadius === 0 ? 0 : 11
                        color: win.mono ? "#FFFFFF" : win.soft(win.keyHue)
                        border.width: win.mono || win.classic ? 1 : 0
                        border.color: win.mono ? "#000000" : "#5E6373"
                        Row {
                            id: chipRow
                            anchors.centerIn: parent
                            spacing: 5
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2; path: win.icons.passkey; color: win.ink(win.keyHue) }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: win.pc.pairLabel || ""
                                color: win.ink(win.keyHue); font.family: win.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                            }
                        }
                    }
                }
            }

            Text {
                visible: Prompt.kind === "passkeySave" && (win.pc.note || "") !== ""
                width: parent.width; wrapMode: Text.Wrap
                text: win.pc.note || ""
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }

            // Save: why it's safe
            Column {
                visible: Prompt.kind === "passkeySave"
                width: parent.width
                spacing: 6
                Repeater {
                    model: win.pc.lines || []
                    delegate: Row {
                        required property var modelData
                        width: pk.width
                        spacing: 8
                        PathIcon {
                            size: 14; lineWidth: 2
                            path: win.icons[modelData.icon] || win.icons.lock
                            color: win.mono ? "#000000" : (modelData.icon === "lock" ? win.ink(win.keyHue) : (win.t.dark ? "#4ADE80" : "#16A34A"))
                        }
                        Text {
                            width: parent.width - 22; wrapMode: Text.Wrap
                            text: modelData.text
                            color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }

            // Sign in: the accounts
            Column {
                visible: Prompt.kind === "passkeySignin"
                width: parent.width
                spacing: 6
                Repeater {
                    model: win.pc.accounts || []
                    delegate: Rectangle {
                        id: acct
                        required property var modelData
                        readonly property bool on: win.account === modelData.id
                        width: pk.width; height: 50
                        radius: win.cardRadius
                        color: on ? (win.mono ? "#FFFFFF" : win.soft(win.t.accent)) : "transparent"
                        border.width: on && !win.mono ? 2 : 1
                        border.color: on ? (win.mono ? "#000000" : win.t.accent) : win.wellBorder
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.user + ", " + modelData.sub
                        Accessible.checked: on
                        // the radio
                        Rectangle {
                            x: 12; anchors.verticalCenter: parent.verticalCenter
                            width: 16; height: 16; radius: 8
                            color: acct.on ? (win.mono ? "#000000" : win.t.accent) : "transparent"
                            border.width: acct.on ? 0 : 1.5
                            border.color: win.mono ? "#000000" : (win.t.dark ? Qt.rgba(1, 1, 1, 0.4) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.3))
                            Rectangle { visible: acct.on; anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: "#FFFFFF" }
                        }
                        SiteTile { x: 38; anchors.verticalCenter: parent.verticalCenter; size: 28; letter: acct.modelData.letter; tint: acct.modelData.tint }
                        Column {
                            x: 76; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - 12
                            spacing: 1
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: acct.modelData.user
                                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            }
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: acct.modelData.sub
                                color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        MouseArea { anchors.fill: parent; enabled: !Prompt.busy; onClicked: win.account = acct.modelData.id }
                    }
                }
                Keys.onUpPressed: win.stepAccount(-1)
                Keys.onDownPressed: win.stepAccount(1)
            }
            Row {
                visible: Prompt.kind === "passkeySignin" && (win.pc.graceNote || "") !== ""
                width: parent.width
                spacing: 8
                PathIcon { size: 14; lineWidth: 2; path: win.icons.open; color: win.mono ? "#000000" : (win.t.dark ? "#4ADE80" : "#16A34A") }
                Text {
                    width: parent.width - 22; wrapMode: Text.Wrap
                    text: win.pc.graceNote || ""
                    color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            // Other ways
            Repeater {
                model: Prompt.kind === "passkeyOther" ? (win.pc.ways || []) : []
                delegate: Rectangle {
                    id: wayCard
                    required property var modelData
                    readonly property bool usable: modelData.enabled === true
                    width: pk.width
                    height: Math.max(wayText.implicitHeight, 36) + 24
                    radius: win.cardRadius
                    color: win.wellBg
                    border.width: 1; border.color: win.wellBorder
                    Accessible.role: Accessible.Grouping
                    Accessible.name: modelData.title + ", " + modelData.chip
                    IconTile {
                        x: 12; y: 12; size: 36
                        opacity: wayCard.usable ? 1 : 0.62
                        path: win.icons[wayCard.modelData.icon] || win.icons.key
                        fg: wayCard.modelData.tint || "#64748B"
                        bg: win.mix(wayCard.modelData.tint || "#64748B", "#FFFFFF", 0.85)
                    }
                    Column {
                        id: wayText
                        x: 60; y: 12
                        width: parent.width - x - wayButton.width - 24
                        opacity: wayCard.usable ? 1 : 0.62
                        spacing: 3
                        Row {
                            spacing: 8
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: wayCard.modelData.title
                                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            }
                            Rectangle {
                                readonly property color hue: wayCard.modelData.tone === "ok" ? "#16A34A" : "#64748B"
                                anchors.verticalCenter: parent.verticalCenter
                                width: chipText.implicitWidth + 12; height: 18
                                radius: win.t.appRadius === 0 ? 0 : 9
                                color: win.soft(hue)
                                border.width: win.mono ? 1 : 0; border.color: "#000000"
                                Text {
                                    id: chipText
                                    anchors.centerIn: parent
                                    text: wayCard.modelData.chip
                                    color: win.ink(parent.hue); font.family: win.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                                }
                            }
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: wayCard.modelData.text
                            color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    FButton {
                        id: wayButton
                        anchors.right: parent.right; anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        padding: 12
                        text: wayCard.modelData.button
                        enabled: wayCard.usable && !Prompt.busy
                        onClicked: Prompt.choose(wayCard.modelData.id)
                    }
                }
            }

            // The login password
            Repeater {
                id: pkFieldRepeater
                model: win.sheet ? Prompt.fields : []
                delegate: PasswordBox {}
            }

            Text {
                visible: Prompt.error !== ""
                width: parent.width; wrapMode: Text.Wrap
                text: Prompt.error
                color: win.t.danger; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                font.weight: win.mono ? Font.Bold : Font.Normal
            }

            Item {
                width: parent.width; height: 34
                // "Other ways…": a link, as on the board
                Text {
                    id: otherLink
                    visible: Prompt.kind !== "passkeyOther" && (win.pc.other || "") !== "" && !Prompt.busy
                    anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                    text: win.pc.other || ""
                    color: win.linkInk; font.family: win.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    font.underline: otherMouse.containsMouse || win.mono
                    Accessible.role: Accessible.Link
                    Accessible.name: text
                    MouseArea { id: otherMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; onClicked: Prompt.choose("other") }
                }
                Text {
                    visible: Prompt.busy
                    anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Checking…")
                    color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    FButton {
                        text: Prompt.kind === "passkeyOther" && (win.pc.back || "") !== "" ? win.pc.back : qsTr("Cancel")
                        enabled: !Prompt.busy
                        onClicked: Prompt.kind === "passkeyOther" && (win.pc.back || "") !== "" ? Prompt.choose("back") : Prompt.cancel()
                    }
                    FButton {
                        id: pkPrimary
                        visible: Prompt.kind !== "passkeyOther"
                        text: Prompt.primary
                        primary: true
                        enabled: !Prompt.busy && (Prompt.kind !== "passkeySignin" || win.account !== "")
                        onClicked: win.submit()
                    }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                visible: text !== ""
                text: Prompt.detail
                color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        Keys.onReturnPressed: if ((Prompt.choices || []).length === 0 && Prompt.kind !== "passkeyOther") win.submit()
        Keys.onUpPressed: win.stepAccount(-1)
        Keys.onDownPressed: win.stepAccount(1)
    }

    function stepAccount(step) {
        const list = win.pc.accounts || []
        if (Prompt.kind !== "passkeySignin" || !list.length) return
        let i = list.findIndex(a => a.id === win.account)
        i = Math.max(0, Math.min(list.length - 1, i + step))
        win.account = list[i].id
    }

    // A password (or passphrase) field with its label
    component PasswordBox: Column {
        id: fieldBox
        required property string modelData
        required property int index
        readonly property string name: modelData
        property alias field: input
        width: win.sheet ? pk.width : col.width
        spacing: 4
        Text {
            id: label
            text: (Prompt.labels || {})[fieldBox.name] || ({
                password: qsTr("Login password"),
                passphrase: qsTr("Passphrase"),
                repeat: Prompt.fields.indexOf("passphrase") >= 0 ? qsTr("Passphrase again") : qsTr("Password again")
            })[fieldBox.name] || ""
            color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12)
        }
        Field {
            id: input
            width: parent.width
            name: label.text
            warn: Prompt.error !== "" && fieldBox.index === 0
            input.echoMode: TextInput.Password
            input.enabled: !Prompt.busy
            onAccepted: {
                const next = win.fields().itemAt(fieldBox.index + 1)
                if (next && next.field.text === "") next.field.input.forceActiveFocus()
                else win.submit()
            }
            Keys.onEscapePressed: Prompt.cancel()
        }
    }

    // A site's tile: its letter on a colour from its name (nothing is fetched from the site)
    component SiteTile: Rectangle {
        id: tile
        property int size: 32
        property string letter: ""
        property color tint: "#2563EB"
        width: size; height: size
        radius: win.t.appRadius === 0 ? 0 : Math.round(size * 0.22)
        color: win.mono ? "#000000" : tint
        border.width: win.classic ? 1 : 0
        border.color: "#000000"
        Text {
            anchors.centerIn: parent
            text: tile.letter
            color: "#FFFFFF"
            font.family: win.t.font; font.pixelSize: Math.round(tile.size * 0.45); font.weight: Font.Bold
        }
    }
}
