import QtQuick
import Zirah.Ui

// A dark chip with white words, readable on any screen: sizes, names, hints.
// swatch: a colour square before the words (the colour picker's chip).
Rectangle {
    id: pill
    property alias text: label.text
    property real fontSize: 12
    property bool code: false          // numbers and codes in the monospaced face
    property bool bold: false
    property int padding: 8
    property color swatch: "transparent"
    property bool showSwatch: false
    implicitWidth: label.implicitWidth + 2 * padding + (showSwatch ? 22 - 4 : 0)
    implicitHeight: 22
    width: implicitWidth
    height: implicitHeight
    radius: Look.chipR
    color: Look.chipBg

    Rectangle {
        visible: pill.showSwatch
        x: 4
        anchors.verticalCenter: parent.verticalCenter
        width: 16; height: 16
        radius: Look.chipR
        color: pill.swatch
        border.width: 1
        border.color: Look.chipText
    }
    Text {
        id: label
        x: pill.padding + (pill.showSwatch ? 22 - 4 : 0)
        anchors.verticalCenter: parent.verticalCenter
        color: Look.chipText
        font.family: pill.code ? Look.code : Theme.t.font
        font.pixelSize: Theme.fs(pill.fontSize)
        font.weight: pill.bold ? Font.DemiBold : Font.Normal
        font.features: { "tnum": 1 }
    }
}
