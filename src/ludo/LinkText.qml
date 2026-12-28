import QtQuick
import Zirah.Ui

// A word that does something, in the look's link colour
Text {
    id: lt
    signal clicked()
    property real size: 12.5
    font.family: Theme.t.font
    font.pixelSize: Theme.fs(size)
    font.weight: Font.DemiBold
    font.underline: ma.containsMouse || activeFocus
    color: Theme.c.mono ? Theme.c.text : Theme.c.accent
    activeFocusOnTab: true
    Accessible.role: Accessible.Link
    Accessible.name: text
    Accessible.onPressAction: lt.clicked()
    Keys.onReturnPressed: lt.clicked()
    Keys.onSpacePressed: lt.clicked()
    MouseArea {
        id: ma
        anchors.fill: parent
        anchors.margins: -4
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: lt.clicked()
    }
}
