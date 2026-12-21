import QtQuick
import Zirah.Ui

// One tool on the rail: the design's 40 × 34 button with a line icon,
// filled with the sidebar's selection colour while it's the tool.
Item {
    id: button
    property string icon: ""
    property string tip: ""
    property string key: ""
    property bool on: false
    signal clicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    implicitWidth: 40
    implicitHeight: 34
    activeFocusOnTab: true
    Accessible.role: Accessible.RadioButton
    Accessible.name: tip
    Accessible.checkable: true
    Accessible.checked: on
    Keys.onSpacePressed: clicked()
    Keys.onReturnPressed: clicked()

    Rectangle {
        id: face
        anchors.fill: parent
        radius: button.c.square ? 0 : 6
        readonly property bool graded: button.on && button.t.selGrad.length === 2
        readonly property color flat: button.on ? button.t.selBg
                                    : (mouse.pressed ? button.t.press : (mouse.containsMouse ? button.t.sideHover : "transparent"))
        gradient: Gradient {
            GradientStop { position: 0; color: face.graded ? button.t.selGrad[0] : face.flat }
            GradientStop { position: 1; color: face.graded ? button.t.selGrad[1] : face.flat }
        }
        border.width: button.activeFocus ? 2 : 0
        border.color: button.t.style === "mono" ? button.t.sideText : button.c.accent
    }
    PathIcon {
        anchors.centerIn: parent
        size: 18
        lineWidth: 2
        path: button.icon
        color: button.on ? button.t.selText : button.t.sideText
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: button.clicked()
    }
    // The tool's name and key, after a moment
    Glass {
        kind: "menu"
        visible: mouse.containsMouse && tipTimer.done && button.tip !== ""
        z: 50
        x: parent.width + 8; y: (parent.height - height) / 2
        width: tipRow.implicitWidth + 18; height: tipRow.implicitHeight + 10
        Row {
            id: tipRow
            anchors.centerIn: parent
            spacing: 10
            Text {
                text: button.tip
                color: button.t.text; font.family: button.t.font; font.pixelSize: Theme.fs(12)
            }
            Text {
                visible: button.key !== ""
                text: button.key
                color: button.t.muted; font.family: button.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }
    Timer {
        id: tipTimer
        property bool done: false
        interval: 600
        running: mouse.containsMouse
        onRunningChanged: if (!running) done = false
        onTriggered: done = true
    }
}
