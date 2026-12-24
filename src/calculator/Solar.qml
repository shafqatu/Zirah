import QtQuick

// A solar cell strip, as printed on the top of a classic calculator
Rectangle {
    id: s
    property bool mono: false
    property int cells: 4
    implicitWidth: 74; implicitHeight: 16
    radius: 2
    color: mono ? "#000000" : "#3B2A22"
    border.width: 1; border.color: mono ? "#000000" : "#1A120D"
    Accessible.ignored: true
    Row {
        anchors.fill: parent; anchors.margins: 2
        spacing: 1
        Repeater {
            model: s.cells
            delegate: Rectangle {
                width: (s.width - 4 - (s.cells - 1)) / s.cells; height: s.height - 4
                gradient: Gradient {
                    GradientStop { position: 0; color: s.mono ? "#333333" : "#6B4A3A" }
                    GradientStop { position: 1; color: s.mono ? "#111111" : "#4A3127" }
                }
            }
        }
    }
}
