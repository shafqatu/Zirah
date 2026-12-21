import QtQuick
import Zirah.Ui

// A radio button: a ring around a white middle when chosen
Item {
    id: radio
    property bool on: false
    property color fill: Look.k.accFill
    implicitWidth: 18; implicitHeight: 18
    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: radio.on ? radio.fill : "transparent"
        border.width: radio.on ? 0 : 1.5
        border.color: Look.mono ? Look.ink : Look.dk ? Qt.rgba(1, 1, 1, 0.4) : Look.classic ? "#5E6373" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.3)
        Rectangle {
            visible: radio.on
            anchors.centerIn: parent
            width: 8; height: 8; radius: 4
            color: Look.mono ? Look.paper : "#FFFFFF"
        }
    }
}
