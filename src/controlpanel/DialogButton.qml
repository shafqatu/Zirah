import QtQuick
import Zirah.Ui

// A button in a dialog: the theme's own button colours (a dialog is drawn in
// the theme's pop-up colours, dark glass in Glass, where the page's buttons
// would be white), reachable with Tab and pressed with Return or Space.
FButton {
    id: button
    activeFocusOnTab: enabled
    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.onPressAction: if (button.enabled) button.clicked()
    Keys.onReturnPressed: if (button.enabled) button.clicked()
    Keys.onEnterPressed: if (button.enabled) button.clicked()
    Keys.onSpacePressed: if (button.enabled) button.clicked()

    Rectangle {   // keyboard focus
        visible: button.activeFocus
        anchors.fill: parent
        anchors.margins: -3
        radius: Theme.t.pRadius + 3
        color: "transparent"
        border.width: 2
        border.color: Theme.t.accent
    }
}
