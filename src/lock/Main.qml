import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Lock

// The lock screen, drawn like the login screen (Night steel since 29 Dec
// 2026, the same in every theme): the clock with "Locked", the person's picture in its ring, a
// field that takes the password or a touch of the reader, and the count of
// notifications (never what they say). One window per screen; the card is on
// the first.
Window {
    id: win
    property bool primary: true
    visible: false
    color: "#717883"
    title: qsTr("Locked")
    readonly property var t: Theme.t
    property bool largeText: false
    property bool highContrast: false
    property string menu: ""              // "", "restart", "power", "a11y", "lend"
    property bool keysShown: false        // the lock screen's own keyboard
    readonly property real textScale: largeText ? 1.12 : 1
    // Small screens in points (a 1440 × 900 screen at 200 % is 720 × 450): in
    // 0.9.8 the card covered the clock there, and the corner buttons the card.
    // fit is 1 on a screen 760 points tall or more and 0 at 450; the clock,
    // the picture, the room between and the edges' margins shrink with it.
    readonly property real fit: Math.max(0, Math.min(1, (height - 450) / 310))
    function sized(small, big) { return Math.round(small + (big - small) * fit) }
    readonly property real edge: sized(18, 40)    // from the screen's left and right
    // Where the card may reach down to: above the corner buttons, and the build,
    // when they're under it (a narrow screen), else the screen's foot
    function footFor(cardWidth) {
        const l = (width - cardWidth) / 2 - 8, r = (width + cardWidth) / 2 + 8
        let foot = height - 12
        if (corner.visible && corner.x < r) foot = Math.min(foot, corner.y - sized(10, 16))
        if (buildChip.visible && buildChip.x + buildChip.width > l) foot = Math.min(foot, buildChip.y - sized(10, 16))
        return foot
    }
    // A card between `top` (under the clock) and `foot` (above the corner
    // buttons or the keyboard): one taller than that room is drawn smaller,
    // down to 70 %, before it would cover the clock or go under the buttons
    function shrink(h, top, foot) { return Math.max(0.7, Math.min(1, (foot - top) / Math.max(1, h))) }
    // and its place there, a little below the middle when there's room; short of
    // room the buttons and the keyboard stay clear, or with `keepTop` what's above
    function place(h, s, top, foot, keepTop) {
        const seen = h * s, middle = (height - seen) / 2 + sized(20, 40)
        return keepTop ? Math.max(top, Math.min(middle, foot - seen))
                       : Math.max(8, Math.min(Math.max(top, middle), foot - seen))
    }
    // How many notifications came while locked, and from phones (counts only):
    // under the date, one under the other, or on a short screen beside "Locked"
    readonly property var counts: {
        const out = []
        if (Lock.notifications > 0) out.push(Lock.notifications === 1 ? qsTr("1 notification") : qsTr("%1 notifications").arg(Lock.notifications))
        // From phones (Zirah Phone): a count per phone, the text hidden
        for (const p of Lock.phoneCounts) out.push(qsTr("%1 from %2 · text hidden").arg(p.count).arg(p.phone))
        return out
    }
    readonly property bool countsBeside: fit < 0.6
    Component {
        id: countChip
        Rectangle {
            required property string modelData
            width: countText.implicitWidth + 22; height: win.sized(22, 24); radius: height / 2
            color: win.chip; border.width: 1; border.color: win.rule
            Text {
                id: countText
                anchors.centerIn: parent
                text: parent.modelData
                color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    // Night steel (29 Dec 2026, as on the login screen): white ink, light
    // steel-blue edges, the steel-blue Unlock button of Morning steel kept
    readonly property color ink: "#FFFFFF"
    readonly property color inkMuted: highContrast ? "#FFFFFF" : "#EEF1F4"
    readonly property color rule: "#8C95A1"
    readonly property color chip: Qt.rgba(46 / 255, 51 / 255, 58 / 255, 0.45)
    readonly property color chipHover: Qt.rgba(46 / 255, 51 / 255, 58 / 255, 0.72)
    readonly property color plateTop: "#626A74"         // the cards, a darker steel plate
    readonly property color plateBottom: "#5A616B"
    readonly property color well: "#3F454D"             // fields, the switch's track
    readonly property color blueEdge: "#9CC0EC"         // light steel-blue: field edges, rings, the finger
    readonly property color picked: Qt.rgba(156 / 255, 192 / 255, 236 / 255, 0.28)
    readonly property color hover: Qt.rgba(1, 1, 1, 0.10)
    readonly property color lift: Qt.rgba(11 / 255, 15 / 255, 22 / 255, 0.45)   // the faint shadow under words on the steel
    readonly property color accent: "#2B5A8A"
    readonly property color accentLight: "#3E73A8"
    readonly property color accentDark: "#1E4266"
    readonly property color accentInk: "#FFFFFF"
    readonly property color warn: "#FFD29A"
    readonly property string displayFont: "Sora"

    // Lend it safely (src/lend/CONTRACT.md): which face this lock shows (Lock.lendMode):
    // "" the usual one, "takeback" the owner's while it's lent, "timeup" the
    // borrower's when the time's up or it was given back, "borrower" theirs
    // while it's lent (their PIN)
    readonly property string lendMode: Lock.lendMode
    property bool lendNext: false         // "Lend this computer" › Next: the password, then the shell's Lend sheet
    property bool moreOpen: false         // "Give Alex more time…"
    property int moreChoice: 0            // +30 minutes, +1 hour, until I take it back
    property bool moreSent: false
    // Brass, the lending's own colour (the boards' Lent tag and key badge)
    readonly property color brass: "#B7791F"
    readonly property color brassLight: "#E3B04B"
    readonly property color brassSoft: Qt.rgba(183 / 255, 121 / 255, 31 / 255, 0.13)
    readonly property string keyPath: "M15 3.5a5.5 5.5 0 1 0 0.01 0 M11.2 12.8L3.5 20.5 M5.5 18.5l2.2 2.2 M8 16l2.2 2.2 M15 7.2h.01"
    readonly property string arrowPath: "M5 12h14 M13 6l6 6-6 6"
    // What the borrower asked for, so the owner's lock opens on it: "time", "back" or ""
    readonly property string asked: Lend.status.asked || ""
    // The field the keyboard types into: the face's own (the time's-up face has none:
    // the owner's password is never typed on the borrower's screen)
    readonly property TextInput typing: lendMode === "takeback" ? lendField.input : password
    function initials(n) { return (n || "?").split(" ").filter(w => w).slice(0, 2).map(w => w[0].toUpperCase()).join("") }
    function duration(m) {
        if (m < 60) return m === 1 ? qsTr("1 minute") : qsTr("%n minutes", "", m)
        const h = Math.floor(m / 60), r = m % 60
        if (r === 0) return h === 1 ? qsTr("1 hour") : qsTr("%n hours", "", h)
        return qsTr("%1 h %2 min").arg(h).arg(r)
    }
    // "Lent 14:05 – 14:58 · 53 minutes" (now is the lock's clock: tick re-reads it)
    function lentSpan(now) {
        const since = Lend.status.since || 0
        return since > 0 ? qsTr("Lent %1 – %2 · %3").arg(Lock.clockAt(since)).arg(now).arg(win.duration(Lend.minutesLent)) : ""
    }
    // The Lent tag on the borrower's own lock, as on their top bar
    function lentTag(left) {
        if (left < 0) return qsTr("Lent to %1 · until %2 takes it back").arg(Lend.name).arg(Lend.ownerFirst)
        return qsTr("Lent to %1 · %n min left", "", left).arg(Lend.name)
    }
    // More time: from the end time, or from now once it's passed (unix seconds; 0 = no end)
    function moreUntil(choice, now) {
        if (choice === 2) return 0
        const until = Lend.status.until || 0
        const from = Math.max(Math.floor(Date.now() / 1000), until)
        return from + (choice === 0 ? 1800 : 3600)
    }

    // Fingers: the finger broker's word, through PAM's step (never while it's
    // lent: the password unlocks the keyring again)
    readonly property bool fingerOn: lendMode === "" && Lock.finger !== "" && Lock.finger !== "password"
    readonly property color fingerInk: Lock.finger === "missed" || Lock.finger === "retry" ? warn : (Lock.finger === "matched" ? "#86EFAC" : blueEdge)
    readonly property string fingerPath: "M12 10.8v4.2 M9.2 9.6a2.9 2.9 0 0 1 5.6 0v6.2 M14.8 18.6a6.6 6.6 0 0 1-.7 1.7 M6.6 15.2V9.8a5.4 5.4 0 0 1 10.8 0v2.4 M9.2 13.4v2.8a5 5 0 0 0 1.4 3.4 M4 12.4V9.8a8 8 0 0 1 16 0v3 M5.8 4.6a10.2 10.2 0 0 1 12.4 0"
    readonly property string lockPath: "M7 11h10v8H7z M9 11V8a3 3 0 0 1 6 0v3"
    readonly property string fingerLine: {
        if (win.lendMode !== "") return ""
        const f = Lock.finger
        if (f === "waiting") return qsTr("Touch the reader, or type your password")
        if (f === "retry") return qsTr("Lift your finger, then touch the reader again")
        if (f === "missed") return qsTr("Not a match. Try again, or type your password.")
        if (f === "matched") return qsTr("That’s you")
        return ({ "restart": qsTr("After a restart, your password first. Then your finger works again."),
                  "travel": qsTr("While you’re travelling, only your password opens this."),
                  "hours": qsTr("It’s been 48 hours: your password this time."),
                  "misses": qsTr("Fingers rest after 5 misses in a row: type your password."),
                  "tries": qsTr("Three tries: now your password."),
                  "reader": qsTr("A different fingerprint reader: your password first."),
                  "fingers-changed": qsTr("Your fingers changed: your password first, then a finger works again."),
                  "password-changed": qsTr("Your password changed: type it once, then a finger works again."),
                  "level": qsTr("The security level changed: your password first."),
                  "lid": qsTr("The lid is closed, so the reader is too: type your password."),
                  "remote": qsTr("Someone is connected from another computer: type your password.") })[Lock.fingerNote] || ""
    }

    Image {
        anchors.fill: parent
        source: "file:///usr/share/zirah/login.png"
        fillMode: Image.PreserveAspectCrop
        sourceSize.width: Math.round(win.width * Screen.devicePixelRatio); sourceSize.height: Math.round(win.height * Screen.devicePixelRatio)
    }
    // Pictures for the docs have no login.png on the Mac side: steel lit from above
    Rectangle {
        anchors.fill: parent
        z: -1
        gradient: Gradient {
            GradientStop { position: 0; color: "#7E8691" }
            GradientStop { position: 0.6; color: "#727984" }
            GradientStop { position: 1; color: "#636A74" }
        }
    }
    // Lend it safely: the owner's own wallpaper behind their lock while it's lent,
    // from their home, which the borrower can't read, so a copy of this screen
    // drawn on the borrower's side can't show it
    Image {
        id: ownPicture
        anchors.fill: parent
        visible: win.lendMode === "takeback" && Lock.ownPicture !== "" && status === Image.Ready
        source: win.lendMode === "takeback" ? Lock.ownPicture : ""
        asynchronous: true
        fillMode: Image.PreserveAspectCrop
        sourceSize.width: Math.round(win.width * Screen.devicePixelRatio); sourceSize.height: Math.round(win.height * Screen.devicePixelRatio)
    }
    // (darker at the top, so the white clock and the card still read)
    Rectangle {
        anchors.fill: parent
        visible: ownPicture.visible
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(11 / 255, 15 / 255, 22 / 255, 0.62) }
            GradientStop { position: 0.3; color: Qt.rgba(11 / 255, 15 / 255, 22 / 255, 0.38) }
            GradientStop { position: 1; color: Qt.rgba(11 / 255, 15 / 255, 22 / 255, 0.30) }
        }
    }
    // High contrast: the steel darker behind the white words
    Rectangle { anchors.fill: parent; visible: win.highContrast; color: Qt.rgba(11 / 255, 15 / 255, 22 / 255, 0.55) }
    MouseArea { anchors.fill: parent; onClicked: win.menu = "" }

    // ---- Lend it safely's pieces: the brass tag and key, steel buttons and fields ----------
    component LentTag: Rectangle {
        id: tag
        property string text: ""
        property int textSize: 12
        width: tagRow.implicitWidth + 22; height: Theme.fs(textSize) + 12; radius: height / 2
        gradient: Gradient {
            GradientStop { position: 0; color: win.brassLight }
            GradientStop { position: 1; color: win.brass }
        }
        border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.35)
        Accessible.role: Accessible.StaticText
        Accessible.name: text
        Row {
            id: tagRow
            anchors.centerIn: parent; spacing: 6
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: Theme.fs(tag.textSize) + 2; lineWidth: 2.2; path: win.keyPath; color: "#FFFFFF" }
            Text { anchors.verticalCenter: parent.verticalCenter; text: tag.text; color: "#FFFFFF"; font.family: win.t.font; font.pixelSize: Theme.fs(tag.textSize); font.weight: Font.Bold }
        }
    }
    component KeyBadge: Rectangle {
        id: badge
        property int size: 40
        width: size; height: size; radius: size / 2
        gradient: Gradient {
            GradientStop { position: 0; color: win.brassLight }
            GradientStop { position: 1; color: win.brass }
        }
        PathIcon { anchors.centerIn: parent; size: Math.round(badge.size * 0.55); lineWidth: 2.2; path: win.keyPath; color: "#FFFFFF" }
    }
    // A person's picture in the steel ring, or their initials
    component SteelAvatar: Item {
        id: av
        property int size: 84
        property string name: ""
        property string picture: ""
        width: size; height: size
        Rectangle {
            anchors.fill: parent; radius: av.size / 2
            gradient: Gradient {
                GradientStop { position: 0; color: "#A8C8EF" }
                GradientStop { position: 0.55; color: "#5B8BC4" }
                GradientStop { position: 1; color: "#2F6296" }
            }
            Rectangle {
                anchors.centerIn: parent
                width: av.size - Math.max(4, Math.round(av.size / 10)); height: width; radius: width / 2
                gradient: Gradient {
                    GradientStop { position: 0; color: "#757E89" }
                    GradientStop { position: 1; color: "#616973" }
                }
                Text {
                    anchors.centerIn: parent
                    visible: !av.picture
                    text: win.initials(av.name)
                    color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(Math.round(av.size / 3)); font.weight: Font.DemiBold
                }
                Image { anchors.fill: parent; visible: !!av.picture; source: av.picture; sourceSize: Qt.size(av.size * 2, av.size * 2); smooth: true }
            }
        }
    }
    component SteelButton: Rectangle {
        id: sb
        property string label: ""
        property string icon: ""
        property bool filled: true
        property bool active: true
        signal clicked()
        implicitWidth: sbRow.implicitWidth + 32
        height: 42; radius: 9
        border.width: 1; border.color: filled ? win.accentDark : win.rule
        opacity: active ? 1 : 0.6
        color: filled ? win.accent : (sbMouse.containsMouse ? win.chipHover : win.chip)
        gradient: filled ? steelBlue : null
        Gradient {
            id: steelBlue
            GradientStop { position: 0; color: sbMouse.pressed ? "#2F6296" : win.accentLight }
            GradientStop { position: 0.48; color: "#2F6296" }
            GradientStop { position: 0.52; color: "#285484" }
            GradientStop { position: 1; color: sbMouse.containsMouse ? "#33689E" : win.accent }
        }
        Rectangle { visible: sb.filled; x: 1; y: 1; width: parent.width - 2; height: 1; color: Qt.rgba(1, 1, 1, 0.16) }
        Row {
            id: sbRow
            anchors.centerIn: parent; spacing: 7
            PathIcon { visible: sb.icon !== ""; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.2; path: sb.icon; color: sb.filled ? win.accentInk : win.ink }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: sb.label
                color: sb.filled ? win.accentInk : win.ink
                font.family: win.t.font; font.pixelSize: Theme.fs(sb.height < 40 ? 13 : 15); font.weight: Font.DemiBold
            }
        }
        MouseArea { id: sbMouse; anchors.fill: parent; hoverEnabled: true; enabled: sb.active; onClicked: sb.clicked() }
        Accessible.role: Accessible.Button
        Accessible.name: label
    }
    component SteelField: Rectangle {
        id: sf
        property alias input: sfInput
        property string placeholder: ""
        signal accepted()
        function shake() { sfShake.restart() }
        height: 42; radius: 9
        color: win.well
        border.width: 1; border.color: win.blueEdge
        Rectangle { anchors.fill: parent; anchors.margins: -4; radius: 13; color: "transparent"; border.width: 3; border.color: Qt.rgba(156 / 255, 192 / 255, 236 / 255, sfInput.activeFocus ? 0.30 : 0) }
        // (the text inside moves: the field itself is laid out by its column)
        SequentialAnimation {
            id: sfShake
            NumberAnimation { target: sfInput; property: "anchors.leftMargin"; to: 20; duration: 50 } NumberAnimation { target: sfInput; property: "anchors.leftMargin"; to: 8; duration: 50 }
            NumberAnimation { target: sfInput; property: "anchors.leftMargin"; to: 18; duration: 50 } NumberAnimation { target: sfInput; property: "anchors.leftMargin"; to: 14; duration: 50 }
        }
        TextInput {
            id: sfInput
            anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14
            verticalAlignment: TextInput.AlignVCenter
            echoMode: TextInput.Password
            passwordCharacter: "•"
            color: win.ink; selectionColor: win.accentLight; selectedTextColor: win.accentInk
            font.family: win.t.font; font.pixelSize: Theme.fs(15)
            enabled: Lock.state !== "busy" && Lock.state !== "unlocking"
            onAccepted: sf.accepted()
            Keys.onEscapePressed: { text = ""; win.moreOpen = false }
            Accessible.name: sf.placeholder
            Text {
                visible: sfInput.text === ""
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width; elide: Text.ElideRight
                text: sf.placeholder
                color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(15)
            }
        }
    }
    component LinkText: Text {
        id: lt
        signal clicked()
        color: ltMouse.containsMouse ? "#DCEBFC" : win.blueEdge
        font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; font.underline: true
        MouseArea { id: ltMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lt.clicked() }
        Accessible.role: Accessible.Link
        Accessible.name: text
    }
    // "Give Alex more time": how much, then the owner's password in the face's field
    component MoreTime: Column {
        id: mt
        signal give()
        spacing: 8
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("Give %1 more time").arg(Lend.name)
            color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
        }
        Repeater {
            model: [qsTr("+30 minutes"), qsTr("+1 hour"), qsTr("Until I take it back")]
            delegate: Rectangle {
                id: choice
                required property string modelData
                required property int index
                readonly property bool on: win.moreChoice === index
                width: mt.width; height: 38; radius: 9
                color: on ? win.picked : (choiceMouse.containsMouse ? win.chipHover : win.chip)
                border.width: 1; border.color: on ? win.blueEdge : win.rule
                Rectangle {
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    width: 16; height: 16; radius: 8
                    color: win.well; border.width: choice.on ? 5 : 1.5; border.color: choice.on ? win.blueEdge : win.rule
                }
                Text {
                    x: 38; anchors.verticalCenter: parent.verticalCenter
                    text: choice.modelData
                    color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: choice.on ? Font.DemiBold : Font.Normal
                }
                Text {
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    text: choice.index === 2 ? qsTr("no end time") : qsTr("until %1", "a time of day: until 14:00").arg(Lock.clockAt(win.moreUntil(choice.index, Lock.timeText)))
                    color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
                MouseArea { id: choiceMouse; anchors.fill: parent; hoverEnabled: true; onClicked: { win.moreChoice = choice.index; win.typing.forceActiveFocus() } }
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData
                Accessible.checked: on
            }
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("Then the computer goes back to %1.").arg(Lend.name)
            color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            SteelButton { height: 36; filled: false; label: qsTr("Cancel"); onClicked: { win.moreOpen = false; win.typing.forceActiveFocus() } }
            SteelButton {
                height: 36; icon: win.keyPath
                label: Lock.state === "busy" ? qsTr("Checking…") : qsTr("Give more time")
                active: win.typing.text !== "" && Lock.state !== "busy" && Lock.state !== "unlocking"
                onClicked: mt.give()
            }
        }
    }

    // ---- top: "Locked", the clock and the date ------------------------------------------
    Column {
        id: topInfo
        visible: win.lendMode !== "timeup"
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: win.sized(12, 44) }
        spacing: win.sized(3, 6)
        scale: win.textScale; transformOrigin: Item.Top
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 6
            // A borrower's own lock: the Lent tag, as on their top bar
            LentTag {
                visible: win.lendMode === "borrower"
                text: win.lentTag(Lend.minutesLeft)
            }
            Rectangle {
                visible: win.lendMode !== "borrower"
                width: lockedRow.implicitWidth + 22; height: win.sized(22, 26); radius: height / 2
                color: win.chip; border.width: 1; border.color: win.rule
                Row {
                    id: lockedRow
                    anchors.centerIn: parent; spacing: 6
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; path: win.lockPath; color: win.inkMuted }
                    Text { text: qsTr("Locked"); color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
            Repeater { model: win.countsBeside ? win.counts : []; delegate: countChip }
        }
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: Lock.timeText; color: win.ink; style: Text.Raised; styleColor: win.lift; font.family: win.displayFont; font.pixelSize: Theme.fs(win.sized(44, 76)); font.weight: Font.Medium; font.letterSpacing: -1 }
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: Lock.dateText; color: win.inkMuted; style: Text.Raised; styleColor: win.lift; font.family: win.t.font; font.pixelSize: Theme.fs(win.sized(14, 18)) }
        Grid {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: !win.countsBeside && win.counts.length > 0
            columns: 1; spacing: 6
            horizontalItemAlignment: Grid.AlignHCenter
            Repeater { model: win.countsBeside ? [] : win.counts; delegate: countChip }
        }
    }

    // ---- top right: battery, network, keyboard ----------------------------------------
    Row {
        anchors { right: parent.right; rightMargin: win.edge; top: parent.top; topMargin: win.sized(16, 40) }
        spacing: 12
        Text { visible: Lock.battery.present === true; text: Say.digits((Lock.battery.percent || 0) + "%"); color: win.inkMuted; style: Text.Raised; styleColor: win.lift; font.family: win.t.font; font.pixelSize: Theme.fs(13) }
        Text { text: Lock.network.up ? qsTr("Online") : qsTr("Offline"); color: win.inkMuted; style: Text.Raised; styleColor: win.lift; font.family: win.t.font; font.pixelSize: Theme.fs(13) }
        Text { text: Lock.keyboardLayout; color: win.inkMuted; style: Text.Raised; styleColor: win.lift; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
    }

    // ---- an alarm or timer ringing (Zirah Clocks): Snooze and Stop, no password ----------
    Rectangle {
        id: alarmCard
        readonly property var r: LockAlarm.ring
        visible: win.primary && r.key !== undefined
        anchors.horizontalCenter: parent.horizontalCenter
        // Under the clock and the date; the person's card moves down while it rings
        anchors.top: topInfo.bottom; anchors.topMargin: 18
        width: 400 * win.textScale; height: alarmCol.implicitHeight + 32
        radius: 16
        color: Qt.rgba(1, 1, 1, 0.97)
        border.width: 1; border.color: win.rule
        Accessible.role: Accessible.AlertMessage
        Accessible.name: (r.name || qsTr("Alarm")) + " " + Say.date(new Date(r.at || 0), "HH:mm")
        Column {
            id: alarmCol
            x: 16; y: 16; width: parent.width - 32
            spacing: 12
            Row {
                width: parent.width; spacing: 10
                FxIcon { iconId: "clocks"; size: 30; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    width: parent.width - 40 - waveRow.width - 10
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: alarmCard.r.kind === "timer" ? qsTr("%1: time’s up").arg(alarmCard.r.name || qsTr("Timer"))
                                                           : (alarmCard.r.name ? alarmCard.r.name + " · " : "") + Say.date(new Date(alarmCard.r.at || 0), "HH:mm")
                        color: "#111827"; font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
                    }
                    Text {
                        text: (alarmCard.r.kind === "timer" ? qsTr("Timer, ringing") : qsTr("Alarm, ringing")) + (alarmCard.r.soundName ? " · " + alarmCard.r.soundName : "")
                        color: "#4B5563"; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Row {
                    id: waveRow
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    property int beat: 0
                    Timer { interval: 130; repeat: true; running: alarmCard.visible; onTriggered: waveRow.beat++ }
                    Repeater {
                        model: 9
                        delegate: Rectangle {
                            required property int index
                            width: 3; radius: 1.5
                            height: 5 + 15 * Math.abs(Math.sin((index + waveRow.beat) * 0.8))
                            anchors.verticalCenter: parent.verticalCenter
                            color: "#2563EB"
                        }
                    }
                }
            }
            Row {
                width: parent.width; spacing: 10
                Rectangle {
                    width: parent.width - 120 - 10; height: 40; radius: 9
                    color: snoozeArea.containsMouse ? Qt.darker("#2563EB", 1.1) : "#2563EB"
                    Text {
                        anchors.centerIn: parent
                        text: alarmCard.r.kind === "timer" ? qsTr("+1 min") : qsTr("Snooze %1 min").arg(alarmCard.r.snoozeMin || 9)
                        color: "#FFFFFF"; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                    }
                    MouseArea { id: snoozeArea; anchors.fill: parent; hoverEnabled: true; onClicked: LockAlarm.snooze(alarmCard.r.key) }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Snooze")
                }
                Rectangle {
                    width: 120; height: 40; radius: 9
                    color: stopArea.containsMouse ? "#E5E7EB" : "#FFFFFF"
                    border.width: 1; border.color: "#D1D5DB"
                    Text { anchors.centerIn: parent; text: qsTr("Stop"); color: "#111827"; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    MouseArea { id: stopArea; anchors.fill: parent; hoverEnabled: true; onClicked: LockAlarm.stop(alarmCard.r.key) }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Stop")
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("No password needed to snooze or stop an alarm. Nothing else opens.")
                color: "#6B7280"; font.family: win.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }

    // ---- the card --------------------------------------------------------------------
    Rectangle {
        id: card
        visible: win.primary && (win.lendMode === "" || win.lendMode === "borrower")
        anchors.horizontalCenter: parent.horizontalCenter
        // A little below the middle; under the clock and the date, and a ringing
        // alarm's card, however tall the counts above them are; above the corner
        // buttons where they reach under it, and above the screen keyboard, so the
        // password's dots stay in sight. Short of room, it's drawn smaller; short
        // of room still, the alarm's card stays clear, else the buttons and the keyboard do.
        readonly property real highest: Math.max(topInfo.y + topInfo.height * topInfo.scale + win.sized(10, 20),
                                                 alarmCard.visible ? alarmCard.y + alarmCard.height + 20 : 0)
        readonly property real lowest: lockKeys.visible ? lockKeys.y - 16 : win.footFor(width)
        scale: win.shrink(height, highest, lowest); transformOrigin: Item.Top
        y: win.place(height, scale, highest, lowest, alarmCard.visible)
        width: 340 * win.textScale
        height: cardColumn.implicitHeight + 2 * pad
        readonly property real pad: win.sized(14, 24)
        radius: 16
        gradient: Gradient {
            GradientStop { position: 0; color: win.plateTop }
            GradientStop { position: 1; color: win.plateBottom }
        }
        border.width: 1; border.color: win.rule
        // its top edge catching the light
        Rectangle { x: 16; y: 1; width: parent.width - 32; height: 1; color: Qt.rgba(1, 1, 1, 0.10) }
        MouseArea { anchors.fill: parent }

        Column {
            id: cardColumn
            x: card.pad; y: card.pad
            width: parent.width - 2 * card.pad
            spacing: win.sized(7, 12)

            // Lend it safely: the switch to the borrower didn't come through (the shell's words)
            Row {
                visible: Lock.switchFailed
                width: parent.width
                spacing: 10
                Rectangle {
                    anchors.top: parent.top; anchors.topMargin: 2
                    width: 20; height: 20; radius: 10
                    color: Qt.rgba(255 / 255, 210 / 255, 154 / 255, 0.16)
                    Text { anchors.centerIn: parent; text: "!"; color: win.warn; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                }
                Column {
                    width: parent.width - 30
                    spacing: 2
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("It wasn’t lent"); color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Nothing changed. Unlock your screen as usual."); color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
            // The picture, the finger's ring around it, and its badge
            Item {
                anchors.horizontalCenter: parent.horizontalCenter
                width: win.sized(54, 104); height: width
                Item {
                    anchors.centerIn: parent
                    width: 104; height: 104
                    scale: parent.width / 104
                    Rectangle {
                        anchors.centerIn: parent
                        width: 104; height: 104; radius: 52
                        color: "transparent"
                        visible: win.fingerOn
                        border.width: 2; border.color: win.fingerInk
                        SequentialAnimation on opacity {
                            running: Lock.finger === "waiting"
                            loops: Animation.Infinite
                            NumberAnimation { to: 0.35; duration: Theme.durBreath; easing.type: Easing.InOutSine }
                            NumberAnimation { to: 0.9; duration: Theme.durBreath; easing.type: Easing.InOutSine }
                        }
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: 84; height: 84; radius: 42
                        gradient: Gradient {
                            GradientStop { position: 0; color: "#A8C8EF" }
                            GradientStop { position: 0.55; color: "#5B8BC4" }
                            GradientStop { position: 1; color: "#2F6296" }
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: 76; height: 76; radius: 38
                            gradient: Gradient {
                                GradientStop { position: 0; color: "#757E89" }
                                GradientStop { position: 1; color: "#616973" }
                            }
                            Text {
                                anchors.centerIn: parent
                                visible: !Lock.picture
                                text: (Lock.fullName || "?").split(" ").filter(w => w).slice(0, 2).map(w => w[0].toUpperCase()).join("")
                                color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(28); font.weight: Font.DemiBold
                            }
                            Image { anchors.fill: parent; visible: !!Lock.picture; source: Lock.picture || ""; sourceSize: Qt.size(152, 152); smooth: true }
                        }
                    }
                    Rectangle {
                        visible: win.fingerOn || (win.lendMode === "" && Lock.fingerNote !== "")
                        x: 72; y: 72
                        width: 28; height: 28; radius: 14
                        color: win.fingerOn ? win.fingerInk : win.well
                        border.width: 2; border.color: win.plateTop
                        PathIcon {
                            anchors.centerIn: parent; size: 16; lineWidth: 2
                            path: win.fingerOn ? win.fingerPath : win.lockPath
                            color: win.fingerOn ? win.well : win.inkMuted
                        }
                    }
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: Lock.fullName
                color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(win.sized(16, 18)); font.weight: Font.DemiBold
            }

            Rectangle {
                id: field
                width: parent.width; height: win.sized(36, 42)
                radius: 9
                color: win.well
                border.width: 1; border.color: win.blueEdge
                Rectangle { anchors.fill: parent; anchors.margins: -4; radius: 13; color: "transparent"; border.width: 3; border.color: Qt.rgba(156 / 255, 192 / 255, 236 / 255, password.activeFocus ? 0.30 : 0) }
                SequentialAnimation on x {
                    id: shake
                    running: false
                    NumberAnimation { to: 6; duration: 50 } NumberAnimation { to: -6; duration: 50 } NumberAnimation { to: 4; duration: 50 } NumberAnimation { to: 0; duration: 50 }
                }
                TextInput {
                    id: password
                    anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14
                    verticalAlignment: TextInput.AlignVCenter
                    echoMode: TextInput.Password
                    passwordCharacter: "•"
                    color: win.ink; selectionColor: win.accentLight; selectedTextColor: win.accentInk
                    font.family: win.t.font; font.pixelSize: Theme.fs(15)
                    focus: win.primary
                    enabled: Lock.state !== "busy" && Lock.state !== "unlocking"
                    onAccepted: win.submit()
                    Keys.onEscapePressed: { text = ""; win.lendNext = false }
                    Accessible.name: win.lendMode === "borrower" ? qsTr("PIN") : qsTr("Password")
                    Text {
                        visible: password.text === ""
                        anchors.verticalCenter: parent.verticalCenter
                        text: win.lendMode === "borrower" ? qsTr("PIN") : (win.fingerOn ? qsTr("Password, or touch the reader") : qsTr("Password"))
                        color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(15)
                    }
                }
            }

            Rectangle {
                width: parent.width; height: win.sized(36, 42)
                radius: 9
                border.width: 1; border.color: win.accentDark
                opacity: password.enabled ? 1 : 0.6
                gradient: Gradient {
                    GradientStop { position: 0; color: unlockMouse.pressed ? "#2F6296" : win.accentLight }
                    GradientStop { position: 0.48; color: "#2F6296" }
                    GradientStop { position: 0.52; color: "#285484" }
                    GradientStop { position: 1; color: unlockMouse.containsMouse ? "#33689E" : win.accent }
                }
                Rectangle { x: 1; y: 1; width: parent.width - 2; height: 1; color: Qt.rgba(1, 1, 1, 0.16) }
                Text {
                    anchors.centerIn: parent
                    text: Lock.state === "busy" ? qsTr("Checking…") : (Lock.state === "unlocking" ? qsTr("Unlocking…") : (win.lendNext ? qsTr("Next") : qsTr("Unlock")))
                    color: win.accentInk; font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                }
                MouseArea { id: unlockMouse; anchors.fill: parent; hoverEnabled: true; onClicked: win.submit() }
                Accessible.role: Accessible.Button
                Accessible.name: win.lendNext ? qsTr("Next") : qsTr("Unlock")
            }

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                width: Math.min(implicitWidth, parent.width)
                PathIcon {
                    id: statusIcon
                    anchors.verticalCenter: parent.verticalCenter
                    visible: Lock.state !== "error" && win.fingerLine !== ""
                    size: 16; lineWidth: 2
                    path: Lock.finger === "missed" || Lock.finger === "retry" ? "M12 4l9 16H3z M12 10v4 M12 17h.01"
                        : win.fingerOn ? win.fingerPath : "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 8h.01 M11 12h1v5h1"
                    color: Lock.finger === "missed" || Lock.finger === "retry" ? win.warn : (win.fingerOn ? win.ink : win.warn)
                }
                Text {
                    width: Math.min(implicitWidth, cardColumn.width - (statusIcon.visible ? 24 : 0))
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: Lock.state === "error" ? Lock.message
                        : (win.fingerLine !== "" ? win.fingerLine
                        : (win.lendMode === "borrower" ? qsTr("Type your PIN to unlock")
                        : (win.lendNext ? qsTr("Type your password to lend this computer") : qsTr("Type your password to unlock"))))
                    color: Lock.state === "error" ? win.warn : (Lock.finger === "missed" ? win.warn : (win.fingerOn ? win.ink : (Lock.fingerNote !== "" ? win.warn : win.inkMuted)))
                    font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: Lock.fingerTries > 0 && win.fingerOn
                spacing: 5
                Repeater {
                    model: 3
                    delegate: Rectangle {
                        required property int index
                        anchors.verticalCenter: parent.verticalCenter
                        width: 10; height: 10; radius: 5
                        color: index < Lock.fingerTries ? win.warn : "transparent"
                        border.width: index < Lock.fingerTries ? 0 : 1.5
                        border.color: win.rule
                    }
                }
                Text { text: qsTr("tries on this screen"); color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(11) }
            }
        }
    }


    // ---- Lend it safely: the owner's lock while it's lent ("Taking it back from Alex") ----
    // The password only (it unlocks the keyring again): PAM, then zirah-lendd,
    // then the keyring, then the session (Lock.takeBack)
    Rectangle {
        id: lendCard
        visible: win.primary && win.lendMode === "takeback"
        anchors.horizontalCenter: parent.horizontalCenter
        // Under the clock and the date (and an alarm), above the corner buttons and
        // the screen keyboard; when the more-time choices make it tall, or the
        // screen is short, it's drawn smaller before it covers the date
        readonly property real below: Math.max(topInfo.y + topInfo.height * topInfo.scale + win.sized(10, 20), alarmCard.visible ? alarmCard.y + alarmCard.height + 20 : 0)
        readonly property real above: lockKeys.visible ? lockKeys.y - 16 : win.footFor(width)
        scale: win.shrink(height, below, above); transformOrigin: Item.Top
        y: win.place(height, scale, below, above, false)
        width: 380 * win.textScale
        height: lendColumn.implicitHeight + 2 * lendColumn.y
        radius: 16
        gradient: Gradient {
            GradientStop { position: 0; color: win.plateTop }
            GradientStop { position: 1; color: win.plateBottom }
        }
        border.width: 1; border.color: win.rule
        MouseArea { anchors.fill: parent }
        Column {
            id: lendColumn
            x: 24; y: win.sized(16, 22)
            width: parent.width - 48
            spacing: win.sized(8, 12)
            Rectangle {
                visible: Lend.name !== ""
                width: parent.width; height: bannerRow.implicitHeight + 20
                radius: 10
                color: win.brassSoft
                Row {
                    id: bannerRow
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    KeyBadge { size: 34; anchors.verticalCenter: parent.verticalCenter }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: lendColumn.width - 24 - 44
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: win.asked === "time" ? qsTr("%1 asks for more time").arg(Lend.name) : qsTr("Taking it back from %1").arg(Lend.name)
                            color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
                        }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: win.lentSpan(Lock.timeText)
                            color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }
            // (the more-time choices need the room on a short screen: the name stays)
            SteelAvatar { visible: !win.moreOpen || win.height >= 900; anchors.horizontalCenter: parent.horizontalCenter; size: win.sized(52, 72); name: Lock.fullName; picture: Lock.picture }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: Lock.fullName
                color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
            }
            SteelField {
                id: lendField
                width: parent.width
                placeholder: qsTr("Password")
                onAccepted: win.submit()
            }
            Text {
                visible: Lock.state === "error" && Lock.message !== ""
                width: parent.width; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                text: Lock.message
                color: win.warn; font.family: win.t.font; font.pixelSize: Theme.fs(12)
            }
            // The borrower's side never asks for this password
            Text {
                visible: Lend.name !== ""
                width: parent.width; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                text: qsTr("Type your password only here, on your own screen — never on %1’s").arg(Lend.name)
                color: win.accentDark; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Text {
                visible: !win.moreOpen
                width: parent.width; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                text: qsTr("Your password unlocks your keyring again, so your finger isn’t enough here.")
                color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
            }
            SteelButton {
                visible: !win.moreOpen
                width: parent.width
                icon: win.keyPath
                label: Lock.state === "busy" ? qsTr("Checking…") : (Lock.state === "unlocking" ? qsTr("Unlocking…") : qsTr("Take it back", "the lent computer"))
                active: Lock.state !== "busy" && Lock.state !== "unlocking"
                onClicked: win.submit()
            }
            LinkText {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: !win.moreOpen && Lend.active && Lend.name !== ""
                text: qsTr("Give %1 more time…").arg(Lend.name)
                onClicked: { win.moreOpen = true; lendField.input.forceActiveFocus() }
            }
            // Given back, the time's up, or here by itself while it's lent: straight back to the borrower, no password
            LinkText {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: !win.moreOpen && Lend.name !== "" && (Lend.state === "handing" || Lend.state === "timeup" || Lend.state === "lent")
                text: qsTr("Back to %1’s desktop").arg(Lend.name)
                onClicked: Lock.resume()
            }
            MoreTime {
                visible: win.moreOpen
                width: parent.width
                onGive: win.submit()
            }
        }
    }

    // ---- Lend it safely: the owner's lock while it switches to the borrower ----
    // zirah-lendd locks the session, then starts the borrower's desktop: this
    // lock covers the shell's Switching card for those seconds, so it shows the
    // same lines itself (src/shell/LendSwitching.qml). No password here.
    Rectangle {
        id: switchCard
        visible: win.primary && win.lendMode === "switching"
        anchors.horizontalCenter: parent.horizontalCenter
        // As the card: a little below the middle, under the clock, above the corners
        readonly property real below: topInfo.y + topInfo.height * topInfo.scale + win.sized(10, 20)
        scale: win.shrink(height, below, win.footFor(width)); transformOrigin: Item.Top
        y: win.place(height, scale, below, win.footFor(width), false)
        width: 440 * win.textScale
        height: switchColumn.implicitHeight + 2 * switchColumn.y
        radius: 16
        gradient: Gradient {
            GradientStop { position: 0; color: win.plateTop }
            GradientStop { position: 1; color: win.plateBottom }
        }
        border.width: 1; border.color: win.rule
        MouseArea { anchors.fill: parent }
        readonly property var st: Lend.status
        readonly property string who: Lend.name
        readonly property string kind: String(st.kind || "")
        readonly property double until: Number(st.until || 0)
        readonly property string space: String(st.space || "")
        readonly property double spaceBytes: Number(st.spaceBytes || 0)
        function spaceLine() {
            if (space === "kept" || (st.keptId || "") !== "") return qsTr("%1’s kept desktop, opened with its own key").arg(who)
            if (spaceBytes > 0 && space === "memory") return qsTr("A space for %1: %2 in memory, gone at a restart").arg(who).arg(Lock.sizeText(spaceBytes))
            if (spaceBytes > 0) return qsTr("A space for %1: %2 in the swap part, with a key of its own").arg(who).arg(Lock.sizeText(spaceBytes))
            return qsTr("A space for %1, with a key of its own").arg(who)
        }
        function wallsLine() {
            const sw = st.switches || {}
            if (kind === "child") return qsTr("%1’s walls up: an account of their own, only the sites you ticked").arg(who)
            if (sw.internet === false) return qsTr("%1’s walls up: an account of their own, no internet").arg(who)
            if (sw.homeDevices === true) return qsTr("%1’s walls up: an account of their own, with your home devices").arg(who)
            return qsTr("%1’s walls up: an account of their own, the internet only").arg(who)
        }
        // By the time this lock is up the rest is done: only the desktop is still coming
        readonly property var lines: [
            { text: qsTr("Your apps wait behind, locked"), done: true },
            { text: qsTr("Your keyring locked: passwords encrypted again, keys out of memory"), done: true },
            { text: spaceLine(), done: true },
            { text: wallsLine(), done: true },
            { text: qsTr("Opening %1’s desktop…").arg(who), done: false, now: true }
        ]
        Column {
            id: switchColumn
            x: 24; y: win.sized(16, 24)
            width: parent.width - 48
            spacing: win.sized(10, 16)
            Row {
                spacing: 16
                KeyBadge { id: switchBadge; size: win.sized(48, 64); anchors.verticalCenter: parent.verticalCenter }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: switchColumn.width - switchBadge.size - 16
                    spacing: 6
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Starting %1’s desktop…").arg(switchCard.who)
                        color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("About 3 seconds. No restart.")
                        color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                    }
                    LentTag {
                        visible: switchCard.who !== ""
                        textSize: 12
                        text: switchCard.until > 0 ? qsTr("Lent to %1 · until %2").arg(switchCard.who).arg(Lock.clockAt(switchCard.until))
                                                   : qsTr("Lent to %1 · until you take it back").arg(switchCard.who)
                    }
                }
            }
            Column {
                width: parent.width
                spacing: win.sized(6, 9)
                Repeater {
                    model: switchCard.lines
                    delegate: Row {
                        id: stepRow
                        required property var modelData
                        width: switchColumn.width
                        spacing: 10
                        Item {
                            width: 16; height: 18
                            PathIcon {
                                visible: stepRow.modelData.done
                                anchors.centerIn: parent
                                size: 16; lineWidth: 2.6
                                color: "#86EFAC"
                                path: "M5 12.5l4.5 4.5L19 7.5"   // (LendLook.checkPath)
                            }
                            // In hand: a turning arc
                            Rectangle {
                                visible: !stepRow.modelData.done
                                anchors.centerIn: parent
                                width: 14; height: 14; radius: 7
                                color: "transparent"
                                border.width: 2; border.color: Qt.alpha(win.inkMuted, 0.45)
                                Rectangle { width: 5; height: 5; radius: 2.5; x: 4.5; y: -1.5; color: win.blueEdge }
                                RotationAnimation on rotation { running: switchCard.visible; from: 0; to: 360; duration: 900; loops: Animation.Infinite }
                            }
                        }
                        Text {
                            width: parent.width - 26
                            wrapMode: Text.Wrap
                            text: stepRow.modelData.text
                            color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Medium
                        }
                    }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Only your password ends the lending or gives more time.")
                color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    // ---- Lend it safely: the borrower's lock when the time's up, or it was given back ----
    // No password here: the owner's is typed only on the owner's own lock (an
    // app of the borrower's could draw a copy of this screen). Both buttons
    // bring that lock up (zirah-lendd switches to it), opened on the choice.
    Column {
        id: upTop
        visible: win.lendMode === "timeup"
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: win.height < 820 ? win.sized(12, 24) : 40 }
        spacing: win.sized(6, 10)
        scale: win.textScale; transformOrigin: Item.Top
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: Lock.timeText; color: win.ink; style: Text.Raised; styleColor: win.lift; font.family: win.displayFont; font.pixelSize: Theme.fs(win.sized(44, 64)); font.weight: Font.Medium; font.letterSpacing: -1 }
        LentTag {
            anchors.horizontalCenter: parent.horizontalCenter
            textSize: 13
            text: Lend.state === "handing" ? qsTr("Lent to %1 · given back").arg(Lend.name) : qsTr("Lent to %1 · time’s up").arg(Lend.name)
        }
    }
    Rectangle {
        id: upCard
        visible: win.primary && win.lendMode === "timeup"
        anchors.horizontalCenter: parent.horizontalCenter
        // Under the clock and the tag, above the corner buttons and the screen
        // keyboard when it's out; drawn smaller on a short screen
        readonly property real below: upTop.y + upTop.height * upTop.scale + win.sized(12, 24)
        readonly property real above: lockKeys.visible ? lockKeys.y - 16 : win.footFor(width)
        scale: win.shrink(height, below, above); transformOrigin: Item.Top
        y: Math.max(8, Math.min(below, above - height * scale))
        width: 420 * win.textScale
        height: upColumn.implicitHeight + 2 * upColumn.y
        radius: 16
        gradient: Gradient {
            GradientStop { position: 0; color: win.plateTop }
            GradientStop { position: 1; color: win.plateBottom }
        }
        border.width: 1; border.color: win.rule
        MouseArea { anchors.fill: parent }
        Column {
            id: upColumn
            x: 24; y: win.sized(16, 22)
            width: parent.width - 48
            spacing: win.sized(8, 12)
            // (left out on a short screen, where the words need its room)
            KeyBadge { visible: win.fit >= 0.25; anchors.horizontalCenter: parent.horizontalCenter; size: win.sized(48, 64) }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: Lend.state === "handing" ? qsTr("Given back") : qsTr("Time’s up")
                color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.Bold
            }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: Lend.state === "handing" || !(Lend.status.until > 0) ? qsTr("%1 gave this computer back.").arg(Lend.name)
                                                                           : qsTr("%1 lent this computer until %2.").arg(Lend.ownerFirst).arg(Lock.clockAt(Lend.status.until))
                color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(14)
            }
            // What the borrower saved waits for the owner
            Rectangle {
                visible: (Lock.things.count || 0) > 0
                width: parent.width; height: thingsRow.implicitHeight + 20
                radius: 10
                color: win.chip; border.width: 1; border.color: win.rule
                Row {
                    id: thingsRow
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    Item {
                        width: 32; height: 32
                        anchors.verticalCenter: parent.verticalCenter
                        FxIcon { id: filesIcon; anchors.fill: parent; iconId: "files"; size: 32 }
                        PathIcon { visible: !filesIcon.available; anchors.centerIn: parent; size: 26; lineWidth: 2; color: win.blueEdge; path: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z" }
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: upColumn.width - 24 - 42
                        spacing: 1
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: qsTr("%1’s things are kept").arg(Lend.name)
                            color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: qsTr("%1 · %2. They wait here, locked, until %3 decides.")
                                      .arg(Lock.things.count === 1 ? qsTr("1 item") : qsTr("%n items", "", Lock.things.count || 0))
                                      .arg(Lock.things.size || "").arg(Lend.ownerFirst)
                            color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }
            // The owner, who decides on their own screen
            Row {
                width: parent.width
                spacing: 10
                SteelAvatar { anchors.verticalCenter: parent.verticalCenter; size: 36; name: Lend.ownerName || Lend.ownerFirst; picture: Lock.pictureOf(Lend.status.owner || "") }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 46
                    Text { width: parent.width; elide: Text.ElideRight; text: Lend.ownerFirst; color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                    Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Your apps are waiting, locked"); color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
            SteelButton {
                width: parent.width
                icon: win.keyPath
                label: qsTr("Give it back", "the lent computer")
                active: Lock.state !== "busy" && Lock.state !== "unlocking"
                onClicked: Lock.giveBack("back")
            }
            SteelButton {
                width: parent.width
                filled: false
                label: qsTr("Ask %1 for more time").arg(Lend.ownerFirst)
                active: Lock.state !== "busy" && Lock.state !== "unlocking"
                onClicked: Lock.giveBack("time")
            }
            Text {
                visible: Lock.state === "error" && Lock.message !== ""
                width: parent.width; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                text: Lock.message
                color: win.warn; font.family: win.t.font; font.pixelSize: Theme.fs(12)
            }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: qsTr("Only %1’s password ends the lending, or gives more time.").arg(Lend.ownerFirst)
                color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    // ---- bottom left: the build ---------------------------------------------------------
    Rectangle {
        id: buildChip
        visible: win.primary
        anchors { left: parent.left; leftMargin: win.edge; bottom: parent.bottom; bottomMargin: win.sized(17, 32) }
        width: buildRow.implicitWidth + 28; height: 30; radius: 15
        color: win.chip; border.width: 1; border.color: win.rule
        Row {
            id: buildRow
            anchors.centerIn: parent; spacing: 8
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: 4; color: "#4ADE80" }
            Text { text: Lock.version; color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
        }
    }

    // ---- bottom right: accessibility, restart, shut down --------------------------------
    component RoundButton: Rectangle {
        id: rb
        property string icon: ""
        property string label: ""
        property string tip: label          // what a click does, after a short hover
        property bool on: false
        signal clicked()
        width: 40; height: 40; radius: 20
        color: on ? win.picked : (rbMouse.containsMouse ? win.chipHover : win.chip)
        border.width: 1; border.color: on ? win.blueEdge : win.rule
        PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2; path: rb.icon; color: win.ink }
        MouseArea { id: rbMouse; anchors.fill: parent; hoverEnabled: true; onClicked: rb.clicked() }
        HoverTip { target: rb; hovered: rbMouse.containsMouse; text: rb.tip }
        Accessible.role: Accessible.Button
        Accessible.name: label
    }
    Row {
        id: corner
        visible: win.primary
        anchors { right: parent.right; rightMargin: win.edge; bottom: parent.bottom; bottomMargin: win.sized(12, 28) }
        spacing: 10
        RoundButton {
            label: qsTr("Accessibility"); on: win.menu === "a11y"
            icon: "M12 4a1.5 1.5 0 1 0 0 3a1.5 1.5 0 1 0 0-3z M5 9l7 1 7-1 M12 10v4 M9 21l3-7 3 7"
            onClicked: win.menu = win.menu === "a11y" ? "" : "a11y"
        }
        // The lock screen's own on-screen keyboard (Accessibility's "a11y.osk")
        RoundButton {
            // (not on the borrower's time's-up face: nothing to type there)
            visible: Lock.keyboardButton && win.lendMode !== "timeup" && win.lendMode !== "switching"
            label: qsTr("On-screen keyboard"); on: win.keysShown
            tip: win.keysShown ? qsTr("Hide the keyboard") : label
            icon: "M3 7h18v11H3z M6 10h.01 M10 10h.01 M14 10h.01 M18 10h.01 M7 14h10"
            onClicked: { win.keysShown = !win.keysShown; win.typing.forceActiveFocus() }
        }
        // Lend it safely: "can I use your laptop?" without unlocking first. Only
        // the owner of a person's account, and not while something is lent
        Rectangle {
            id: lendButton
            readonly property bool on: win.menu === "lend" || win.lendNext
            visible: Lock.canLend && win.lendMode === "" && !Lend.active && !Lend.borrower
            width: lendRow.implicitWidth + 28; height: 40; radius: 20
            color: lendMouse.containsMouse ? win.chipHover : win.chip
            border.width: 1; border.color: on ? win.brass : win.rule
            Rectangle {
                anchors.fill: parent; radius: parent.radius
                visible: lendButton.on
                gradient: Gradient {
                    GradientStop { position: 0; color: win.brassLight }
                    GradientStop { position: 1; color: win.brass }
                }
            }
            Row {
                id: lendRow
                anchors.centerIn: parent; spacing: 7
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 17; lineWidth: lendButton.on ? 2.2 : 2; path: win.keyPath; color: lendButton.on ? "#FFFFFF" : win.ink }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Lend…")
                    color: lendButton.on ? "#FFFFFF" : win.ink
                    font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: lendButton.on ? Font.Bold : Font.Normal
                }
            }
            MouseArea {
                id: lendMouse; anchors.fill: parent; hoverEnabled: true
                onClicked: {
                    if (lendButton.on) { win.menu = ""; win.lendNext = false } else win.menu = "lend"
                    password.forceActiveFocus()
                }
            }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Lend this computer")
        }
        // A borrower's lock never restarts or shuts the computer down: the owner's
        // session waits behind it (Sleep is theirs, on their desktop)
        RoundButton {
            visible: !Lend.borrower && win.lendMode !== "switching"
            label: qsTr("Restart"); on: win.menu === "restart"
            tip: qsTr("Restart…")
            icon: "M4 12a8 8 0 1 0 2.4-5.7 M4 4v4h4"
            onClicked: win.menu = win.menu === "restart" ? "" : "restart"
        }
        RoundButton {
            visible: !Lend.borrower && win.lendMode !== "switching"
            label: qsTr("Shut down"); on: win.menu === "power"
            tip: qsTr("Shut down…")
            icon: "M12 3v9 M6.3 7.3a8 8 0 1 0 11.4 0"
            onClicked: win.menu = win.menu === "power" ? "" : "power"
        }
    }

    component SteelPanel: Rectangle {
        radius: 12
        color: "#4A515A"
        border.width: 1; border.color: win.rule
        MouseArea { anchors.fill: parent }
    }
    // Restarting or shutting down from here asks once: open apps lose unsaved work
    SteelPanel {
        visible: win.menu === "restart" || win.menu === "power"
        anchors { right: corner.right; bottom: corner.top; bottomMargin: 10 }
        width: 280; height: confirmCol.implicitHeight + 28
        Column {
            id: confirmCol
            x: 14; y: 14; width: parent.width - 28
            spacing: 10
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: win.menu === "restart" ? qsTr("Restart now? Apps that are open lose what isn’t saved.") : qsTr("Shut down now? Apps that are open lose what isn’t saved.")
                color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                Repeater {
                    model: [{ label: qsTr("Cancel"), act: "cancel" }, { label: win.menu === "restart" ? qsTr("Restart") : qsTr("Shut Down"), act: "go" }]
                    delegate: Rectangle {
                        required property var modelData
                        width: actText.implicitWidth + 24; height: 32; radius: 8
                        color: modelData.act === "go" ? win.accent : (am.containsMouse ? win.chipHover : win.chip)
                        border.width: 1; border.color: modelData.act === "go" ? win.accentDark : win.rule
                        Text { id: actText; anchors.centerIn: parent; text: modelData.label; color: modelData.act === "go" ? win.accentInk : win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        MouseArea {
                            id: am; anchors.fill: parent; hoverEnabled: true
                            onClicked: {
                                // Everything read before win.menu changes: the
                                // Repeater's model uses win.menu, so clearing it
                                // destroys this button (and its modelData) at once
                                const go = modelData.act === "go"
                                const which = win.menu
                                win.menu = ""
                                if (!go) return
                                if (which === "restart") Lock.restart(); else Lock.shutDown()
                            }
                        }
                    }
                }
            }
        }
    }
    // "Lend this computer": what happens, then the password (the shell's Lend sheet comes after)
    SteelPanel {
        visible: win.menu === "lend"
        anchors { right: corner.right; bottom: corner.top; bottomMargin: 10 }
        width: 380; height: lendHintColumn.implicitHeight + 32
        Column {
            id: lendHintColumn
            x: 16; y: 16; width: parent.width - 32
            spacing: 14
            Row {
                width: parent.width
                spacing: 12
                KeyBadge { size: 40 }
                Column {
                    width: parent.width - 52
                    spacing: 3
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Lend this computer"); color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Hand it over without unlocking first. The next card asks your password, so only you can lend it, and only you can take it back.")
                        color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                    }
                }
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                SteelButton { height: 34; filled: false; label: qsTr("Cancel"); onClicked: { win.menu = ""; password.forceActiveFocus() } }
                SteelButton {
                    height: 34; label: qsTr("Next"); icon: win.arrowPath
                    onClicked: { win.menu = ""; win.lendNext = true; password.forceActiveFocus() }
                }
            }
        }
    }
    SteelPanel {
        visible: win.menu === "a11y"
        anchors { right: corner.right; rightMargin: 100; bottom: corner.top; bottomMargin: 10 }
        width: 300; height: 116
        Column {
            anchors.fill: parent; anchors.margins: 14
            Repeater {
                model: [{ label: qsTr("Larger text"), hint: qsTr("Makes this screen easier to read"), key: "large" }, { label: qsTr("High contrast"), hint: qsTr("Darkens the background behind text"), key: "contrast" }]
                delegate: Item {
                    id: a11yRow
                    required property var modelData
                    readonly property bool on: modelData.key === "large" ? win.largeText : win.highContrast
                    width: parent.width; height: 44
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 52
                        Text { text: a11yRow.modelData.label; color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                        Text { text: a11yRow.modelData.hint; color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    Rectangle {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: 40; height: 22; radius: 11
                        color: a11yRow.on ? win.accentLight : win.well
                        border.width: 1; border.color: a11yRow.on ? win.blueEdge : win.rule
                        Rectangle { width: 16; height: 16; radius: 8; y: 3; x: a11yRow.on ? 21 : 3; color: a11yRow.on ? win.accentInk : "#C9D0D8" }
                        MouseArea { anchors.fill: parent; onClicked: { if (a11yRow.modelData.key === "large") win.largeText = !win.largeText; else win.highContrast = !win.highContrast } }
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: a11yRow.modelData.label
                        Accessible.checked: a11yRow.on
                    }
                }
            }
        }
    }

    // ---- The keyboard: the person's layout, typed straight into the password (0.9.6) ----
    // No Fcitx here: a keyboard way's letters (KeyFaces) go into the field as
    // they are; the sign goes to the next of the person's keyboard ways.
    // Nothing of what's typed shows, and there are no candidates.
    property int wayIndex: 0
    readonly property string wayId: Lock.keyboardWays[wayIndex % Math.max(1, Lock.keyboardWays.length)] || "keyboard-us"
    readonly property var way: KeyFaces.layoutOf(wayId)
    readonly property var wayFaces: KeyFaces.faces(way.layout, way.variant)
    // The sign: the language in its own words (اردو, Deutsch, العربية), as on
    // the screen keyboard's space bar; else the layout's letters
    function ownName(code) {
        const loc = Qt.locale(code)
        const n = loc.name !== "C" ? loc.nativeLanguageName : ""
        return n ? n.charAt(0).toUpperCase() + n.slice(1) : ""
    }
    readonly property string wayName: {
        const l = way.layout, v = way.variant || ""
        if (l === "pk" && v.startsWith("urd")) return "اردو"
        if (l === "af" && v === "ps" || l === "pk" && v === "ps") return "پښتو"
        if (l === "ara") return ownName("ar")
        if (l === "ir") return ownName("fa")
        if (["us", "gb", "au", "ca", "ie", "nz", "za"].includes(l) && !v) return "English"
        return ownName(l) || (v ? l + " " + v : l).toUpperCase()
    }
    Rectangle {
        id: lockKeys
        visible: win.primary && win.keysShown && Lock.keyboardButton && win.lendMode !== "timeup" && win.lendMode !== "switching"
        anchors.horizontalCenter: parent.horizontalCenter
        // Down beside the corner buttons when there's room for both
        anchors.bottom: parent.bottom; anchors.bottomMargin: (win.width - width) / 2 >= 250 ? 24 : 92
        width: Math.min(900, win.width - 48)
        height: lockKeyGrid.implicitHeight + 64
        radius: win.t.popRadius === 0 ? 0 : 16
        // (in the person's theme, as the desktop's keyboard)
        color: win.t.popSolid
        border.width: 1; border.color: win.t.popBorder
        // A shade under the keys, so the light keys stand out (as on the desktop)
        Rectangle {
            visible: win.t.style !== "mono"
            anchors.fill: parent; anchors.margins: 1
            radius: Math.max(0, parent.radius - 1)
            color: win.t.dark ? Qt.rgba(0, 0, 0, 0.22) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.07)
        }
        Rectangle {
            id: lockSign
            x: 12; y: 10
            width: signText.implicitWidth + 18; height: 30
            radius: win.t.popRadius === 0 ? 0 : 6
            color: win.accent
            Text {
                id: signText
                anchors.centerIn: parent
                text: win.wayName
                color: win.accentInk
                font.family: /[\u0600-\u06FF]/.test(text) ? "Noto Naskh Arabic" : win.t.font
                font.pixelSize: Theme.fs(13); font.weight: Font.Bold
            }
            MouseArea {
                id: signMouse
                anchors.fill: parent
                enabled: Lock.keyboardWays.length > 1
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: win.wayIndex = (win.wayIndex + 1) % Lock.keyboardWays.length
            }
            HoverTip { target: lockSign; hovered: signMouse.containsMouse; text: qsTr("Next way to type: %1").arg(win.wayName) }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Next way to type: %1").arg(win.wayName)
        }
        ScreenKeys {
            id: lockKeyGrid
            x: 12; y: 50
            width: parent.width - 24
            showMods: false
            keyH: 40
            faces: win.wayFaces.keys || {}
            rtl: win.wayFaces.rtl === true
            spaceLabel: win.wayName
            onTyped: (text, place) => { const f = win.typing; if (f.enabled) f.insert(f.cursorPosition, text) }
            onSpecial: (name) => {
                const f = win.typing
                if (!f.enabled) return
                if (name === "BackSpace" && f.cursorPosition > 0) f.remove(f.cursorPosition - 1, f.cursorPosition)
                else if (name === "Return") win.submit()
                else if (name === "Left") f.cursorPosition = Math.max(0, f.cursorPosition - 1)
                else if (name === "Right") f.cursorPosition = Math.min(f.length, f.cursorPosition + 1)
                else if (name === "space") f.insert(f.cursorPosition, " ")
                else if (name === "Tab") f.forceActiveFocus()
            }
        }
    }

    function submit() {
        const f = win.typing
        if (f.text === "") return
        // Lend it safely: on the owner's own lock the password takes it back, or
        // gives more time; the borrower's time's-up face takes no typing at all
        if (win.lendMode === "timeup" || win.lendMode === "switching") return
        if (win.lendMode === "takeback") {
            if (win.moreOpen) { win.moreSent = true; Lock.moreTime(f.text, win.moreUntil(win.moreChoice, Lock.timeText)) }
            else Lock.takeBack(f.text)
        } else {
            Lock.submit(f.text, win.lendNext)
        }
        f.text = ""
    }
    Connections {
        target: Lock
        function onStateChanged() {
            if (Lock.state === "error") {
                if (win.lendMode === "takeback") lendField.shake()
                else if (win.lendMode !== "timeup") shake.restart()
                win.typing.forceActiveFocus()
            }
            // More time was given: the sheet's done
            if (Lock.state === "ready" && win.moreSent) { win.moreSent = false; win.moreOpen = false }
            if (Lock.state === "error") win.moreSent = false
        }
        function onFingerChanged() { if (Lock.finger === "missed" && win.lendMode === "") shake.restart() }
    }
    // Another face: its field takes the keys
    onLendModeChanged: {
        // The owner's lock opens on what the borrower asked for
        moreOpen = lendMode === "takeback" && asked === "time"
        lendNext = false
        if (menu === "lend") menu = ""
        if (primary) Qt.callLater(() => win.typing.forceActiveFocus())
    }
    onAskedChanged: if (lendMode === "takeback" && asked === "time") moreOpen = true
    Component.onCompleted: {
        if (lendMode === "takeback" && asked === "time") moreOpen = true
        if (win.primary && win.lendMode !== "") Qt.callLater(() => win.typing.forceActiveFocus())
        // Pictures (ZIRAH_LOCK_DEMO=lend-more, lend-hint, lend-next): a sheet shown open
        if (Lock.demoKind === "lend-more") moreOpen = true
        else if (Lock.demoKind === "lend-hint") menu = "lend"
        else if (Lock.demoKind === "lend-next") lendNext = true
    }
}
