import QtQuick
import Zirah.Ui

// A link in the text ("Block for Firefox", "Clear it any time"): the
// accent's colour, underlined under the pointer or with keyboard focus.
Text {
    id: link
    signal activated()
    color: Look.link
    font.family: Theme.t.font
    font.pixelSize: Theme.fs(12)
    font.underline: mouse.containsMouse || activeFocus
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.onPressAction: link.activated()
    Keys.onSpacePressed: activated()
    Keys.onReturnPressed: activated()
    Keys.onEnterPressed: activated()
    Rectangle {   // keyboard focus
        visible: link.activeFocus
        anchors.fill: parent; anchors.margins: -3
        radius: Look.square ? 0 : 4
        color: "transparent"; border.width: 2; border.color: Look.link
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: link.activated()
    }
}
