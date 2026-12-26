import QtQuick
import Zirah.Ui

Text {
    id: link
    property string tip: ""        // a link with keys: its tip names them
    signal clicked()
    color: WeekLook.accent
    font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
    font.underline: mouse.containsMouse || activeFocus
    activeFocusOnTab: true
    Accessible.role: Accessible.Link
    Accessible.name: text
    Accessible.onPressAction: link.clicked()
    Keys.onReturnPressed: link.clicked()
    Keys.onSpacePressed: link.clicked()
    MouseArea { id: mouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: link.clicked() }
    HoverTip { target: link; hovered: mouse.containsMouse && link.tip !== ""; text: link.tip }
}
