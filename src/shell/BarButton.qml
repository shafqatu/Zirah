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
    // Its tip after a short hover: in the strip under the bar (TopBar's tipHost, BarTip.qml)
    HoverTip { target: button; hovered: mouse.containsMouse; text: button.tip }
}
