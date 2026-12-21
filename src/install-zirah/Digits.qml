import QtQuick
import Zirah.Ui

// The one-time code, a box per digit
Row {
    id: digits
    property string code: ""
    property int boxWidth: 44
    property int boxHeight: 58
    property int fontSize: 30
    property color fill: "transparent"
    property color edge: "transparent"
    property color ink: Look.k.text
    property real radius: Look.k.rowR
    spacing: 8
    Accessible.role: Accessible.StaticText
    Accessible.name: code.split("").join(" ")
    Repeater {
        model: digits.code.split("")
        delegate: Rectangle {
            required property string modelData
            width: digits.boxWidth; height: digits.boxHeight
            radius: digits.radius
            color: digits.fill
            border.width: Look.mono ? 1.5 : 1
            border.color: digits.edge
            Text {
                anchors.centerIn: parent
                text: parent.modelData
                color: digits.ink
                font.family: Look.k.mono; font.pixelSize: Theme.fs(digits.fontSize); font.weight: Font.DemiBold
            }
        }
    }
}
