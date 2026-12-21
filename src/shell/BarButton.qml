import QtQuick
import Zirah.Ui

// A top-bar button: a quiet rounded highlight on hover, filled while its panel is open.
Item {
    id: button
    property bool active: false
    property bool quiet: false            // no highlight: the content draws its own hover and pressed looks
    readonly property bool hovered: mouse.containsMouse
    property string tip: ""
    default property alias content: inner.data
    signal clicked()
    readonly property var t: Theme.t
    implicitHeight: 24
    implicitWidth: inner.implicitWidth + 2 * (inner.children.length > 1 ? 9 : 8)

    Rectangle {
        anchors.fill: parent
        radius: button.t.style === "unix" || button.t.style === "gray" || button.t.style === "mono" ? 0 : 6
        color: button.quiet ? "transparent" : button.active ? button.t.press : (mouse.containsMouse ? button.t.hover : "transparent")
        Behavior on color { ColorAnimation { duration: Theme.durFast } }
    }
    Row {
        id: inner
        anchors.centerIn: parent
        spacing: 6
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        onClicked: button.clicked()
    }
    // Tooltip after a short hover, below the button.
    Rectangle {
        visible: mouse.containsMouse && button.tip !== "" && tipTimer.done
        anchors.top: parent.bottom; anchors.topMargin: 6
        anchors.horizontalCenter: parent.horizontalCenter
        width: tipText.implicitWidth + 16; height: 22
        radius: button.t.popRadius > 0 ? 5 : 0
        color: button.t.popSolid; border.width: 1; border.color: button.t.popBorder
        Text { id: tipText; anchors.centerIn: parent; text: button.tip; color: button.t.text; font.family: button.t.font; font.pixelSize: Theme.fs(11) }
    }
    Timer { id: tipTimer; property bool done: false; interval: 700; running: mouse.containsMouse; onTriggered: done = true; onRunningChanged: if (!running) done = false }
}
