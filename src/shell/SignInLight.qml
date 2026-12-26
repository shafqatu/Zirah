import QtQuick
import Zirah.Ui
import Zirah.Shell

// "↩ Work 4:38" in the top bar (0.9.7, the board "Doors for Linux boxes"): an
// app in a Linux box opened a sign-in page whose return address is on this
// computer, and for 5 minutes at most the browser can reach that one port in
// that box (SignIns, signins.h). Counts down; a click opens its card
// (SignInPanel.qml), which can close it early. Shows only while one is open.
// A crowded bar keeps the arrow and the time.
Item {
    id: light
    property var sz: ({ cap: 26, font: 13 })
    property bool compact: false
    signal act(string action)
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    readonly property bool dark: t.dark === true
    readonly property var port: SignIns.ports.length > 0 ? SignIns.ports[0] : null
    readonly property real secondsLeft: port ? Math.max(0, port.until - SignIns.now) / 1000 : 0
    readonly property string time: Say.digits(Math.floor(secondsLeft / 60) + ":" + String(Math.floor(secondsLeft % 60)).padStart(2, "0"))
    readonly property string who: !port ? "" : SignIns.ports.length > 1 ? qsTr("%n boxes", "", SignIns.ports.length) : SignIns.title(port.box)
    readonly property color fill: mono ? "#000000" : classic ? t.accent : dark ? Qt.rgba(0.376, 0.647, 0.98, 0.45) : t.accent
    readonly property color ink: "#FFFFFF"
    readonly property real fullWidth: port ? Math.ceil(full.advanceWidth) + 14 + 7 + 18 : 0
    TextMetrics { id: full; text: light.who + "  " + light.time; font: words.font }
    visible: port !== null
    width: visible ? inner.implicitWidth + 18 : 0
    height: sz.cap
    Accessible.role: Accessible.Button
    Accessible.name: port ? qsTr("A sign-in can come back to %1: %2 left").arg(who).arg(time) : ""

    Rectangle {
        anchors.fill: parent
        radius: light.t.popRadius === 0 ? 0 : 12
        color: light.fill
        border.width: light.mono || light.classic ? 1 : 0; border.color: light.mono ? "#000000" : Qt.darker(light.fill, 1.3)
    }
    Rectangle {
        visible: area.containsMouse || Shell.openPanel === "signin"
        anchors.fill: parent
        radius: light.t.popRadius === 0 ? 0 : 12
        color: Qt.rgba(1, 1, 1, 0.16)
    }
    Row {
        id: inner
        x: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 7
        PathIcon {
            anchors.verticalCenter: parent.verticalCenter
            size: 14; lineWidth: 2.3
            path: "M9 14l-4-4 4-4 M5 10h9a5 5 0 0 1 0 10h-1"
            color: light.ink
        }
        Text {
            textFormat: Text.PlainText
            id: words
            visible: !light.compact
            anchors.verticalCenter: parent.verticalCenter
            text: light.who
            color: light.ink
            font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 1); font.weight: Font.DemiBold
        }
        Text {
            textFormat: Text.PlainText
            anchors.verticalCenter: parent.verticalCenter
            text: light.time
            color: light.ink; opacity: 0.92
            font.family: light.t.monoFont; font.pixelSize: Theme.fs(light.sz.font - 1); font.weight: Font.Medium
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: light.act("signin")
    }
    HoverTip { target: area; hovered: area.containsMouse; text: light.Accessible.name }
}
