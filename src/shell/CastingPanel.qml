import QtQuick
import Zirah.Ui
import Zirah.Shell

// The rose light's card (canvas board Cast, step "Whole screen"): what is on
// which TV since when, how it gets there, the notifications choice, Pause
// and Stop. A video or photos get play, pause and where it is instead.
Item {
    id: panel
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property color rose: mono ? t.text : t.style === "unix" ? Qt.darker("#DB2777", 1.25) : "#DB2777"
    width: 400
    height: 330
    focus: true

    readonly property var live: Cast.sessions.filter(s => s.phase !== "ended" && s.phase !== "not-proven")
    readonly property var s: live.length > 0 ? live[0] : null
    readonly property bool linking: s !== null && (s.kind === "miracast" || s.kind === "mice")
                                    && ["connecting", "pin", "negotiating", "wants-picture"].indexOf(s.phase) >= 0
    readonly property bool picture: s !== null && !linking && (s.what === "screen" || s.what === "window")
    readonly property bool media: s !== null && (s.what === "video" || s.what === "music")

    function clock(secs) {
        secs = Math.max(0, Math.floor(secs || 0))
        const h = Math.floor(secs / 3600), m = Math.floor(secs / 60) % 60, x = secs % 60
        return (h > 0 ? h + ":" + String(m).padStart(2, "0") : m) + ":" + String(x).padStart(2, "0")
    }
    function since(secs) { return Say.date(new Date(secs * 1000), "hh:mm") }
    readonly property string headline: !s ? qsTr("Nothing is cast now")
        : s.phase === "pin" ? qsTr("Type the number %1 shows").arg(s.screenName)
        : s.phase === "connecting" || s.phase === "launching" || s.phase === "negotiating" || s.phase === "wants-picture" ? qsTr("Connecting to %1…").arg(s.screenName)
        : s.what === "screen" ? qsTr("Your whole screen is on %1").arg(s.screenName)
        : s.what === "window" ? qsTr("%1 is on %2").arg(s.title).arg(s.screenName)
        : s.what === "photo" ? qsTr("On %1").arg(s.screenName)
        : qsTr("Playing on %1").arg(s.screenName)

    Column {
        id: col
        x: 16; y: 16
        width: parent.width - 32
        spacing: 12

        Row {
            width: parent.width
            spacing: 12
            Rectangle {
                width: 40; height: 40
                radius: panel.square ? 0 : 10
                color: panel.mono ? "transparent" : panel.rose
                border.width: panel.mono ? 1 : 0
                border.color: panel.t.text
                PathIcon { anchors.centerIn: parent; size: 22; color: panel.mono ? panel.t.text : "#FFFFFF"
                           path: "M3 5h18v12H3z M8 21h8 M12 17v4 M10 8.5l5 2.5-5 2.5z" }
            }
            Column {
                width: parent.width - 52
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text { width: parent.width; elide: Text.ElideRight; text: panel.headline
                       color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: !panel.s ? "" : panel.s.what === "photo" && panel.s.photo
                          ? qsTr("%1 · %2 of %3").arg(panel.s.title).arg(panel.s.photo.index + 1).arg(panel.s.photo.count)
                          : panel.media ? panel.s.title
                          : qsTr("%1 · since %2").arg(panel.s.model || qsTr("Google Cast")).arg(panel.since(panel.s.since))
                    color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }

        // Miracast linking up (board step "Miracast"): three steps, and the display's number
        Column {
            visible: panel.linking
            width: parent.width
            spacing: 10
            Repeater {
                model: !panel.s ? [] : [
                    { n: "1", t: panel.s.kind === "mice" ? qsTr("Found on this network") : qsTr("Found by Wi-Fi Direct"),
                      d: panel.s.kind === "mice" ? qsTr("Zirah asked the display to call it back.") : qsTr("The display announced itself; Zirah asked for a direct link."),
                      done: panel.s.phase !== "connecting" && panel.s.phase !== "pin", now: panel.s.phase === "connecting" },
                    { n: "2", t: qsTr("Type the number the display shows"), d: qsTr("Or press OK on the display, if it asks for that instead."),
                      done: panel.s.phase === "negotiating" || panel.s.phase === "wants-picture", now: panel.s.phase === "pin" },
                    { n: "3", t: qsTr("The picture starts"), d: qsTr("Your screen in about a quarter of a second, with its sound."),
                      done: false, now: panel.s.phase === "negotiating" || panel.s.phase === "wants-picture" }]
                delegate: Row {
                    required property var modelData
                    width: col.width
                    spacing: 10
                    opacity: modelData.done || modelData.now ? 1 : 0.55
                    Rectangle {
                        width: 24; height: 24; radius: panel.square ? 0 : 12
                        color: modelData.done ? panel.c.ok : modelData.now ? (panel.mono ? panel.t.text : "#7C3AED") : "transparent"
                        border.width: modelData.done || modelData.now ? 0 : 1
                        border.color: panel.t.muted
                        Text { anchors.centerIn: parent; text: modelData.done ? "✓" : modelData.n
                               color: modelData.done || modelData.now ? (panel.mono ? panel.t.popSolid : "#FFFFFF") : panel.t.muted
                               font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                    }
                    Column {
                        width: parent.width - 34
                        Text { width: parent.width; text: modelData.t; color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.d; color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
            // The number, eight digits, as the display shows it
            Row {
                visible: panel.s !== null && panel.s.phase === "pin"
                spacing: 8
                Rectangle {
                    width: 200; height: 34
                    radius: panel.square ? 0 : 7
                    color: panel.t.fieldBg !== undefined ? panel.t.fieldBg : panel.t.popSolid
                    border.width: 1; border.color: pinInput.activeFocus ? panel.t.accent : Qt.alpha(panel.t.text, 0.25)
                    TextInput {
                        id: pinInput
                        anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                        verticalAlignment: TextInput.AlignVCenter
                        maximumLength: 9
                        validator: RegularExpressionValidator { regularExpression: /[0-9 ]{0,9}/ }
                        inputMethodHints: Qt.ImhDigitsOnly
                        color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(17); font.letterSpacing: 3
                        font.features: { "tnum": 1 }
                        onAccepted: if (text.replace(/ /g, "").length >= 4) Cast.setPin(panel.s.id, text)
                        Accessible.name: qsTr("The number the display shows")
                    }
                }
                PushButton { primary: true; text: qsTr("Connect"); fontSize: 12; padding: 12
                             enabled: pinInput.text.replace(/ /g, "").length >= 4
                             onClicked: Cast.setPin(panel.s.id, pinInput.text) }
            }
        }

        // How it gets there
        Flow {
            visible: panel.s !== null && !panel.linking
            width: parent.width
            spacing: 6
            Repeater {
                model: !panel.s ? [] : panel.picture
                    ? [{ k: "info", t: panel.s.kind === "googlecast" ? qsTr("About 1 s behind") : qsTr("About ¼ s behind") },
                       { k: "none", t: qsTr("Up to 1080p · 30 a second") },
                       { k: "none", t: panel.s.genuine === "yes" ? qsTr("Genuine Google Cast") : panel.s.kind === "googlecast" ? qsTr("Not proven, cast anyway") : qsTr("Miracast") }]
                    : (panel.s.steps || []).slice(1).map((x, i) => ({ k: i === 1 ? (panel.s.how === "convert" ? "warn" : panel.s.how === "remux" ? "info" : "ok") : "none", t: x }))
                delegate: Chip { required property var modelData; text: modelData.t; kind: modelData.k; dot: modelData.k !== "none" }
            }
        }

        // A video: where it is, and moving about
        Column {
            visible: panel.media
            width: parent.width
            spacing: 4
            Item {
                id: seekBar
                width: parent.width; height: 16
                Accessible.role: Accessible.Slider
                Accessible.name: qsTr("Position")
                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 4; radius: 2; color: panel.t.tOff }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: panel.s && panel.s.duration > 0 ? parent.width * Math.min(1, panel.s.position / panel.s.duration) : 0
                    height: 4; radius: 2; color: panel.rose
                }
                MouseArea {
                    id: seekMouse
                    anchors.fill: parent
                    enabled: panel.s !== null && panel.s.seekable && panel.s.duration > 0
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: (e) => Cast.seek(panel.s.id, panel.s.duration * e.x / width)
                }
                HoverTip { target: seekBar; hovered: seekMouse.containsMouse; text: qsTr("Position") }
            }
            Row {
                width: parent.width
                Text { width: parent.width / 2; text: panel.s ? panel.clock(panel.s.position) : ""
                       color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5); font.features: { "tnum": 1 } }
                Text { width: parent.width / 2; horizontalAlignment: Text.AlignRight; text: panel.s && panel.s.duration > 0 ? panel.clock(panel.s.duration) : ""
                       color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5); font.features: { "tnum": 1 } }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("The TV plays the file itself. Its own remote works too.")
                color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
            }
        }

        // The screen or a window: what stays off the TV
        Column {
            visible: panel.picture
            width: parent.width
            spacing: 6
            Row {
                width: parent.width
                Text { width: parent.width - hideSwitch.width; anchors.verticalCenter: parent.verticalCenter
                       text: qsTr("Hide notifications on the TV"); color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5) }
                Toggle { id: hideSwitch; checked: Cast.casting && Cast.hideNotifications(); name: qsTr("Hide notifications on the TV")
                         onToggled: (on) => Cast.setHideNotifications(on) }
            }
            Row {
                width: parent.width
                opacity: 0.6
                Text { width: parent.width - lockSwitch.width; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap
                       text: qsTr("Passwords, admin questions, lock screen: always hidden"); color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5) }
                Toggle { id: lockSwitch; checked: true; enabled: false; name: qsTr("Always hidden") }
            }
        }

        // Other casts, if more than one
        Repeater {
            model: panel.live.slice(1)
            delegate: Row {
                required property var modelData
                width: col.width
                spacing: 8
                Text { width: parent.width - stopOther.width - 8; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight
                       text: qsTr("Also: %1 on %2").arg(modelData.title).arg(modelData.screenName)
                       color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12) }
                PushButton { id: stopOther; text: qsTr("Stop"); fontSize: 12; padding: 10; onClicked: Cast.stop(modelData.id) }
            }
        }
    }

    // The way to Control Panel › Casting
    Text {
        id: settingsLink
        x: 16; anchors.verticalCenter: actions.verticalCenter
        width: Math.min(implicitWidth, actions.x - x - 12)
        elide: Text.ElideRight
        text: qsTr("Casting settings…")
        color: panel.t.style === "glass" && panel.t.dark === true ? "#FFFFFF" : panel.mono || Theme.name === "Unix Classic" ? panel.t.text : panel.t.accentInk
        font.family: panel.t.font; font.pixelSize: Theme.fs(12)
        font.underline: panel.mono || Theme.name === "Unix Classic" || settingsMouse.containsMouse
        Accessible.role: Accessible.Link
        Accessible.name: text
        MouseArea { id: settingsMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: Shell.openSettingsPage("casting") }
    }
    Row {
        id: actions
        anchors.right: parent.right; anchors.rightMargin: 16
        anchors.bottom: parent.bottom; anchors.bottomMargin: 16
        spacing: 8
        PushButton {
            visible: panel.s !== null && panel.s.what !== "photo"
            fontSize: 12; padding: 12
            text: !panel.s ? "" : panel.picture ? (panel.s.paused ? qsTr("Show the picture again") : qsTr("Pause the picture"))
                                : panel.s.paused ? qsTr("Play") : qsTr("Pause")
            onClicked: Cast.togglePause(panel.s.id)
        }
        PushButton {
            visible: panel.s !== null
            danger: true
            fontSize: 12; padding: 12
            text: qsTr("Stop casting")
            onClicked: { Cast.stopAll(); Shell.closePanels() }
        }
    }

    Keys.onEscapePressed: Shell.closePanels()
}
