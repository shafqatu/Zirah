import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// Live captions' bar (canvas board AccessibilityMore, step "Captions";
// captions.h): what is being said, worked out on this computer, dark in
// every theme so the words read over anything. "LIVE CAPTIONS · <the app
// playing>", the last finished line a little smaller, the one being spoken
// below it; Aa changes the size, × turns captions off, "On this computer"
// says where the words come from. Drag it anywhere; drag its right edge to
// make it wider. It never takes the keyboard. Whisper doesn't tell voices
// apart, so there are no speakers' names.
Window {
    id: win
    // (its side is where it is on the screen: Layer doesn't swap it in a language read from the right)
    property bool keepSides: true
    // (drawn where things are on the screen: never turned round)
    property bool upright: true
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray" || mono
    readonly property string state: Captions.state
    readonly property bool shown: Captions.on
    // The bar's place: x from the left (−1 centres it), y above the bottom
    property int barX: Captions.bar.x !== undefined ? Captions.bar.x : -1
    property int barY: Captions.bar.y !== undefined ? Captions.bar.y : 96
    property int barW: Captions.bar.w || 700
    readonly property int pad: 14                    // room for the shadow
    width: barW + 2 * pad
    height: Math.max(80, body.implicitHeight + 26) + 2 * pad
    readonly property int leftMargin: barX >= 0 ? Math.max(0, Math.min(barX, Screen.width - width)) : Math.max(0, Math.round((Screen.width - width) / 2))

    readonly property var sizes: ({ S: [12.5, 14.5], M: [15, 17], L: [18, 22] })
    readonly property var sz: sizes[Captions.size] || sizes.M
    readonly property color teal: "#0D9488"

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorBottom | Layer.AnchorLeft, -1, Layer.KeyboardNone, "zirah-captions",
                    0, 0, Math.max(0, barY - pad), leftMargin)
        updateInput()
        presence.ready = true
    }
    // Made when captions are first turned on (MainParts.qml), on the screen while on
    Presence { id: presence; window: win; shown: win.shown }
    function place() { Layer.setMargins(win, 0, 0, Math.max(0, barY - pad), leftMargin) }
    function updateInput() {
        if (shown) Layer.setInputRect(win, pad, pad, width - 2 * pad, height - 2 * pad)
        else Layer.setInputRect(win, 0, 0, 1, 1)
    }
    onShownChanged: { updateInput(); repaint.kick() }
    onWidthChanged: { Qt.callLater(updateInput); Qt.callLater(place) }
    onHeightChanged: Qt.callLater(updateInput)
    Connections { target: Captions; function onChanged() { if (!drag.pressed && !edge.pressed) win.place() } }

    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    // The hard shadow of the classic looks, the soft one of the glassy ones
    Rectangle {
        visible: win.shown && (win.square || win.t.hardShadow === true)
        x: win.pad + 4; y: win.pad + 4
        width: bar.width; height: bar.height
        color: "#000000"
        opacity: win.mono ? 1 : 0.35
    }
    Rectangle {
        visible: win.shown && !win.square
        x: win.pad - 2; y: win.pad + 6
        width: bar.width + 4; height: bar.height + 4
        radius: bar.radius + 4
        color: Qt.rgba(0, 0, 0, 0.18)
    }

    Rectangle {
        id: bar
        visible: win.shown
        x: win.pad; y: win.pad
        width: win.barW
        height: win.height - 2 * win.pad
        radius: win.square ? 0 : Math.max(8, win.t.popRadius)
        color: win.mono ? "#000000" : Qt.rgba(10 / 255, 10 / 255, 12 / 255, 0.88)
        border.width: win.mono ? 2 : 1
        border.color: win.mono ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.14)
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("Live captions") + ". " + Captions.previous + " " + Captions.current

        // Drag anywhere on it to move it
        MouseArea {
            id: drag
            anchors.fill: parent
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            property real px: 0
            property real py: 0
            onPressed: (m) => { px = m.x; py = m.y; if (win.barX < 0) win.barX = win.leftMargin }
            onPositionChanged: (m) => {
                if (!pressed) return
                win.barX = Math.max(0, Math.min(Screen.width - win.width, win.barX + Math.round(m.x - px)))
                win.barY = Math.max(0, Math.min(Screen.height - win.height, win.barY - Math.round(m.y - py)))
                win.place()
            }
            onReleased: Captions.setBar(win.barX, win.barY, win.barW)
        }

        Column {
            id: body
            x: 16; y: 12
            width: parent.width - 32 - side.width - 14
            spacing: 4
            Row {
                spacing: 8
                PathIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 13; lineWidth: 2.2
                    color: Qt.rgba(1, 1, 1, 0.65)
                    path: "M3 6h18v12H3z M10.5 10.2a2.5 2.5 0 1 0 0 3.6 M17 10.2a2.5 2.5 0 1 0 0 3.6"
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: (qsTr("Live captions") + (Captions.source === "mic" ? " · " + qsTr("Microphone")
                                                    : Captions.app !== "" ? " · " + Captions.app : "")).toUpperCase()
                    color: Qt.rgba(1, 1, 1, 0.65)
                    font.family: win.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.5
                }
            }
            // The last finished line
            Text {
                visible: text !== "" && (win.state === "listening" || win.state === "starting")
                width: parent.width
                text: Captions.previous
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideLeft
                color: Qt.rgba(1, 1, 1, 0.7)
                font.family: win.t.font; font.pixelSize: Theme.fs(win.sz[0]); lineHeight: 1.3
            }
            // What is being said, or why there is nothing
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                maximumLineCount: 3
                elide: Text.ElideLeft
                readonly property bool waiting: Captions.current === "" && Captions.previous === ""
                text: win.state === "needs-model" ? qsTr("The speech model isn’t on this computer yet.")
                    : win.state === "error" ? Captions.error
                    : win.state === "starting" ? qsTr("Starting the speech engine…")
                    : Captions.current !== "" ? Captions.current
                    : waiting ? (Captions.source === "mic" ? qsTr("Listening to the microphone…") : qsTr("Listening to this computer’s sound…"))
                    : ""
                color: win.state === "listening" && Captions.current !== "" ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.6)
                font.family: win.t.font; font.pixelSize: Theme.fs(win.sz[1]); font.weight: Font.Medium; lineHeight: 1.3
            }
            Text {
                visible: win.state === "needs-model" || win.state === "error"
                text: win.state === "needs-model" ? qsTr("Get it in Accessibility › Hearing") : qsTr("Try again")
                color: win.mono ? "#FFFFFF" : "#5EEAD4"
                font.family: win.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                font.underline: fix.containsMouse
                Accessible.role: Accessible.Button
                Accessible.name: text
                MouseArea {
                    id: fix
                    anchors.fill: parent; anchors.margins: -4
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: win.state === "needs-model" ? Captions.openSettings() : Captions.retry()
                }
            }
        }

        Column {
            id: side
            anchors { right: parent.right; rightMargin: 14; top: parent.top; topMargin: 12; bottom: parent.bottom; bottomMargin: 12 }
            width: Math.max(buttons.width, chip.width)
            Row {
                id: buttons
                anchors.right: parent.right
                spacing: 6
                Rectangle {
                    id: sizeButton
                    width: aa.implicitWidth + 16; height: 24
                    radius: win.square ? 0 : 6
                    color: Qt.rgba(1, 1, 1, sizeMouse.containsMouse ? 0.24 : 0.14)
                    border.width: win.mono ? 1 : 0; border.color: "#FFFFFF"
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Text size")
                    Text { id: aa; anchors.centerIn: parent; text: "Aa"; color: "#FFFFFF"; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    MouseArea { id: sizeMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Captions.cycleSize() }
                    HoverTip { target: sizeButton; hovered: sizeMouse.containsMouse; text: qsTr("Text size") }
                }
                Rectangle {
                    id: offButton
                    width: 24; height: 24
                    radius: win.square ? 0 : 6
                    color: Qt.rgba(1, 1, 1, closeMouse.containsMouse ? 0.24 : 0.14)
                    border.width: win.mono ? 1 : 0; border.color: "#FFFFFF"
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Turn off live captions")
                    PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.4; color: "#FFFFFF"; path: "M6 6l12 12 M18 6L6 18" }
                    MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Captions.turnOff() }
                    HoverTip { target: offButton; hovered: closeMouse.containsMouse; text: qsTr("Turn off live captions") }
                }
            }
            Item { width: 1; height: Math.max(8, side.height - buttons.height - chip.height) }
            Rectangle {
                id: chip
                anchors.right: parent.right
                width: chipRow.implicitWidth + 16; height: 20
                radius: win.square ? 0 : 10
                color: Qt.rgba(1, 1, 1, 0.14)
                border.width: win.mono ? 1 : 0; border.color: "#FFFFFF"
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Worked out on this computer; nothing is sent")
                Row {
                    id: chipRow
                    anchors.centerIn: parent
                    spacing: 5
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.4; color: "#FFFFFF"; path: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3" }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("On this computer"); color: "#FFFFFF"; font.family: win.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                }
                HoverHandler { id: chipHover }
                HoverTip { target: chip; hovered: chipHover.hovered; text: qsTr("Worked out on this computer; nothing is sent") }
            }
        }

        // The right edge makes it wider or narrower
        MouseArea {
            id: edge
            anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
            width: 8
            cursorShape: Qt.SizeHorCursor
            property real px: 0
            onPressed: (m) => { px = m.x; if (win.barX < 0) win.barX = win.leftMargin }
            onPositionChanged: (m) => { if (pressed) win.barW = Math.max(420, Math.min(1400, Screen.width - win.barX - 2 * win.pad, win.barW + Math.round(m.x - px))) }
            onReleased: Captions.setBar(win.barX, win.barY, win.barW)
        }
    }
}
