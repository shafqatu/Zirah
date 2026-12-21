import QtQuick
import Zirah.Ui

// One of the toolbar's tools (34 × 32), lit while chosen; its name and key
// show after a moment. Tab reaches it; Space or Return presses it. A dot in
// its corner says something is on (sharing); a badge, how many (waiting).
Item {
    id: button
    property string icon: ""
    property string tip: ""
    property string key: ""
    property bool checked: false
    property bool enabled: true
    property int iconSize: 18
    property color dot: "transparent"      // a small light in the corner
    property string badge: ""              // a count over the corner
    property bool tipLeft: false           // its name opens leftwards (at the window's right edge)
    signal clicked()
    activeFocusOnTab: enabled
    Keys.onSpacePressed: clicked()
    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()
    implicitWidth: 34
    implicitHeight: 32
    opacity: enabled ? 1 : 0.4
    Accessible.role: Accessible.Button
    Accessible.name: tip
    Accessible.checkable: true
    Accessible.checked: checked

    Rectangle {
        anchors.fill: parent
        radius: Tokens.btnRadius
        color: button.checked ? Tokens.toolOnBg : (mouse.containsMouse && button.enabled ? Tokens.hover : "transparent")
        border.width: button.activeFocus ? 2 : (button.checked && Tokens.t.bevel ? 1 : 0)
        border.color: button.activeFocus ? Tokens.hi : Tokens.t.divider
    }
    PathIcon {
        anchors.centerIn: parent
        size: button.iconSize
        lineWidth: 2
        path: button.icon
        color: button.checked ? Tokens.toolOnFg : Tokens.toolFg
    }
    Rectangle {
        visible: button.dot.a > 0 && button.badge === ""
        x: parent.width - 11; y: 4
        width: 8; height: 8; radius: 4
        color: button.dot
        border.width: 1.5; border.color: Tokens.t.cBg
    }
    Rectangle {
        visible: button.badge !== ""
        x: parent.width - width + 3; y: -2
        width: Math.max(16, badgeText.implicitWidth + 8); height: 16; radius: 8
        color: Tokens.hi
        Text {
            id: badgeText
            anchors.centerIn: parent
            text: button.badge
            color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: button.enabled
        onClicked: button.clicked()
    }
    // Its name, after a moment
    Glass {
        kind: "menu"
        visible: mouse.containsMouse && tipTimer.done && button.tip !== ""
        z: 100
        x: button.tipLeft ? parent.width - width : Math.round((parent.width - width) / 2); y: parent.height + 6
        width: tipText.implicitWidth + 16; height: tipText.implicitHeight + 8
        Text {
            id: tipText
            anchors.centerIn: parent
            text: button.key ? qsTr("%1 (%2)").arg(button.tip).arg(Tokens.keys(button.key)) : button.tip
            color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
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
