import QtQuick

// A small light on the case, with its printed name (BUSY)
Row {
    id: led
    property bool on: false
    property string label: ""
    property color colour: "#F59E0B"
    property var pal
    property string family: "Inter"
    spacing: 6
    Accessible.role: Accessible.Indicator
    Accessible.name: label
    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: 8; height: 8; radius: led.pal.square && !led.pal.mono ? 0 : 4
        color: led.pal.mono ? (led.on ? led.pal.edge : led.pal.body1) : (led.on ? led.colour : Qt.darker(led.colour, 3))
        border.width: 1; border.color: led.pal.mono ? led.pal.edge : Qt.rgba(0, 0, 0, 0.4)
        Rectangle {
            visible: led.on && !led.pal.mono
            anchors.centerIn: parent
            width: 16; height: 16; radius: 8
            color: Qt.rgba(led.colour.r, led.colour.g, led.colour.b, 0.25)
        }
    }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: led.label
        color: led.pal.print
        font.family: led.family; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 1.2
    }
}
