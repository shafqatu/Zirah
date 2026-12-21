import QtQuick
import Zirah.Ui
import Zirah.Terminal

// While a long output is read, its command stays at the top (command blocks,
// F1): its mark, the command, how long it took, and a way back to its start.
Rectangle {
    id: head
    property TerminalView view: null
    property var look: ({})
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    property int index: -1
    property var info: ({})
    function refresh() {
        if (!view) return
        index = view.stickyBlock()
        info = index >= 0 ? view.blockInfo(index) : ({})
    }
    Connections {
        target: head.view
        function onScrollChanged() { head.refresh() }
        function onBlocksChanged() { head.refresh() }
    }
    visible: index >= 0
    height: 30
    color: look.bg || "black"
    Accessible.role: Accessible.StaticText
    Accessible.name: visible ? qsTr("Output of %1").arg(info.command || "") : ""

    readonly property bool failed: info.done === true && info.exit > 0
    readonly property color fg: look.fg || "white"
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: head.fg; opacity: head.mono ? 1 : 0.12 }
    // A soft shadow under it, over the lines
    Rectangle {
        visible: !head.mono
        anchors.top: parent.bottom
        width: parent.width; height: 10
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.22) }
            GradientStop { position: 1; color: "transparent" }
        }
    }

    Row {
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 9
        width: parent.width - 28 - back.width
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 14; height: 14
            radius: head.mono ? 0 : 7
            color: head.mono ? head.fg : !head.info.done ? "#2563EB" : head.failed ? "#DC2626" : "#16A34A"
            PathIcon {
                anchors.centerIn: parent; size: 9; lineWidth: 3.4
                color: head.mono ? (head.look.bg || "black") : "white"
                path: !head.info.done ? "M8 5l11 7-11 7z" : head.failed ? "M6 6L18 18 M18 6L6 18" : "M5 12.5l4.5 4.5L19 7.5"
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: "❯"
            color: head.failed ? (head.look.palette ? head.look.palette[1] : "red") : (head.look.palette ? head.look.palette[2] : "green")
            font.family: head.view ? head.view.fontFamily : head.t.monoFont; font.pixelSize: 12.5
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(40, parent.width - 160 - timeText.width)
            elide: Text.ElideRight
            textFormat: Text.PlainText
            text: (head.info.command || "").split("\n")[0]
            color: head.fg
            font.family: head.view ? head.view.fontFamily : head.t.monoFont; font.pixelSize: 12.5; font.weight: Font.DemiBold
        }
        Text {
            id: timeText
            anchors.verticalCenter: parent.verticalCenter
            text: head.info.label || ""
            color: head.fg; opacity: 0.75
            font.family: head.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
    Text {
        id: back
        anchors.right: parent.right; anchors.rightMargin: 18
        anchors.verticalCenter: parent.verticalCenter
        text: qsTr("↑ Go to its start")
        color: head.mono ? head.fg : (head.look.palette ? head.look.palette[4] : "#60A5FA")
        font.family: head.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
        font.underline: backMouse.containsMouse
        MouseArea {
            id: backMouse
            anchors.fill: parent; anchors.margins: -6
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: head.view.showBlock(head.index)
        }
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Go to the start of this command")
    }
}
