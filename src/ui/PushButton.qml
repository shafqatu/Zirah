import QtQuick
import Zirah.Ui

// A button on an app's page: primary (the theme's main action), secondary,
// or danger. Sized like the design's page buttons.
Item {
    id: button
    property string text: ""
    property bool primary: false
    property bool danger: false
    property bool enabled: true
    property real fontSize: 13           // real: pages ask for 12.5 (an int refused it, and the page failed to load)
    property int padding: 14
    property string icon: ""             // a line icon before the text (PathIcon's path), or none
    signal clicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    // Its words' full width, measured apart: the label's own implicitWidth can
    // follow its width once it's cut short, which would loop
    TextMetrics { id: words; text: button.text; font: label.font }
    readonly property real wordsWidth: Math.ceil(words.advanceWidth)
    implicitWidth: wordsWidth + (icon !== "" ? 21 : 0) + 2 * padding
    implicitHeight: 30
    opacity: enabled ? 1 : 0.45
    Accessible.role: Accessible.Button
    Accessible.name: text
    // No Accessible.onPressAction, on purpose: any program of the person's can
    // send accessibility actions (AT-SPI), and the shell's security cards
    // (Allow, Give, Turn away) must be answered by a real click. Screen
    // readers press buttons with the keyboard (Space, Return) instead.
    activeFocusOnTab: enabled
    Keys.onSpacePressed: clicked()
    Keys.onReturnPressed: clicked()

    Rectangle {
        anchors.fill: parent
        radius: button.primary ? button.t.pRadius : Math.min(button.t.pRadius, 7)
        border.width: button.primary ? (button.t.pBorder === "transparent" ? 0 : 1) : 1
        border.color: button.danger ? button.c.bad : (button.primary ? button.t.pBorder : button.c.sBorder)
        gradient: Gradient {
            GradientStop { position: 0; color: button.danger ? button.c.bad : (button.primary ? button.t.pBg : button.c.sBg) }
            GradientStop { position: 1; color: button.danger ? button.c.bad : (button.primary ? button.t.pBg2 : button.c.sBg2) }
        }
        Rectangle {
            anchors.fill: parent; radius: parent.radius
            color: mouse.pressed ? Qt.rgba(0, 0, 0, 0.12) : (mouse.containsMouse ? (button.primary || button.danger ? Qt.rgba(1, 1, 1, 0.14) : button.c.hover) : "transparent")
        }
        Rectangle {   // keyboard focus
            visible: button.activeFocus
            anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3
            color: "transparent"; border.width: 2; border.color: button.c.accent
        }
    }
    PathIcon {
        visible: button.icon !== ""
        anchors.verticalCenter: parent.verticalCenter
        x: (button.width - label.width - 21) / 2
        size: 15; lineWidth: 2
        path: button.icon
        color: label.color
    }
    Text {
        id: label
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: button.icon !== "" ? 10.5 : 0
        // A button made narrower than its words (a row with little room) cuts
        // them short ("…", the tip shows them whole) instead of writing past its edges
        width: Math.max(0, Math.min(button.wordsWidth + 1, button.width - 2 * Math.min(button.padding, 8) - (button.icon !== "" ? 21 : 0)))
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        text: button.text
        // (white on red; black on Mono's white in the dark)
        color: button.danger ? (Qt.lighter(button.c.bad, 1).hslLightness > 0.9 ? "#000000" : "#FFFFFF") : (button.primary ? button.t.pText : button.c.sText)
        font.family: button.t.font; font.pixelSize: Theme.fs(button.fontSize)
        font.weight: button.primary ? Font.DemiBold : Font.Normal
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: button.enabled; onClicked: button.clicked() }
}
