import QtQuick
import Zirah.Ui

// A two-way slide switch on the case (RAD | DEG): click it, or either word
Row {
    id: sw
    property var pal
    property string a: "RAD"
    property string b: "DEG"
    property bool second: false
    property string family: "Inter"
    property string name: ""
    property string tip: ""              // what a click on the switch does now
    signal toggled(bool second)
    spacing: 6
    Accessible.role: Accessible.CheckBox
    Accessible.name: name
    Accessible.checkable: true
    Accessible.checked: second
    Accessible.onToggleAction: sw.toggled(!sw.second)
    Accessible.onPressAction: sw.toggled(!sw.second)
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: sw.a
        color: sw.pal.print
        opacity: sw.second ? 0.7 : 1
        font.family: sw.family; font.pixelSize: 10; font.weight: sw.second ? Font.Normal : Font.Bold; font.letterSpacing: 1
        MouseArea { anchors.fill: parent; anchors.margins: -4; onClicked: sw.toggled(false) }
    }
    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: 40; height: 16; radius: sw.pal.square ? 0 : 8
        color: sw.pal.mono ? sw.pal.body1 : Qt.rgba(0, 0, 0, 0.35)
        border.width: 1; border.color: sw.pal.mono ? sw.pal.edge : Qt.rgba(0, 0, 0, 0.4)
        Rectangle {
            x: sw.second ? parent.width - width - 2 : 2; y: 2
            width: 18; height: 12; radius: sw.pal.square ? 0 : 6
            color: sw.pal.mono ? sw.pal.edge : sw.pal.digit.top
            border.width: 1; border.color: sw.pal.digit.side
            Behavior on x { NumberAnimation { duration: 120 } }
        }
        MouseArea { id: switchMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sw.toggled(!sw.second) }
        HoverTip { target: sw; hovered: switchMouse.containsMouse && sw.tip !== ""; text: sw.tip }
    }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: sw.b
        color: sw.pal.print
        opacity: sw.second ? 1 : 0.7
        font.family: sw.family; font.pixelSize: 10; font.weight: sw.second ? Font.Bold : Font.Normal; font.letterSpacing: 1
        MouseArea { anchors.fill: parent; anchors.margins: -4; onClicked: sw.toggled(true) }
    }
}
