import QtQuick
import Zirah.Ui

// A button on the AI pages, as the boards draw them: the page's own
// (primary, secondary, danger) with a line icon before the words, and the two
// on a deep card (`deepCard`: white, or `ghost`: an outline in the card's white).
Item {
    id: button
    property string text: ""
    property string icon: ""
    property bool primary: false
    property bool danger: false
    property bool deepCard: false
    property bool ghost: false
    property var deep: null                  // Paint.deep(…), for the deep card's words
    property bool enabled: true
    property real fontSize: 13
    property int padding: 14
    signal clicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color ink: deepCard ? (ghost ? "#FFFFFF" : (c.mono ? c.text : deep ? deep.b : c.text))
                                : danger ? "#FFFFFF" : primary ? t.pText : c.sText
    implicitWidth: row.implicitWidth + 2 * padding
    implicitHeight: 30
    opacity: enabled ? 1 : 0.45
    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.onPressAction: if (enabled) clicked()
    activeFocusOnTab: enabled
    Keys.onSpacePressed: if (enabled) clicked()
    Keys.onReturnPressed: if (enabled) clicked()

    Rectangle {
        anchors.fill: parent
        radius: button.primary ? button.t.pRadius : Math.min(button.t.pRadius, 7)
        border.width: button.deepCard ? (button.ghost ? 1 : (button.c.mono ? 2 : 0))
                    : button.primary ? (button.t.pBorder === "transparent" ? 0 : 1) : 1
        border.color: button.deepCard ? (button.c.mono ? button.c.bg : Qt.rgba(1, 1, 1, 0.6))
                    : button.danger ? button.c.bad : (button.primary ? button.t.pBorder : button.c.sBorder)
        gradient: Gradient {
            GradientStop { position: 0; color: button.deepCard ? (button.ghost ? "transparent" : (button.c.mono ? button.c.bg : "#FFFFFF"))
                                               : button.danger ? button.c.bad : (button.primary ? button.t.pBg : button.c.sBg) }
            GradientStop { position: 1; color: button.deepCard ? (button.ghost ? "transparent" : (button.c.mono ? button.c.bg : "#FFFFFF"))
                                               : button.danger ? button.c.bad : (button.primary ? button.t.pBg2 : button.c.sBg2) }
        }
        Rectangle {
            anchors.fill: parent; radius: parent.radius
            color: mouse.pressed ? Qt.rgba(0, 0, 0, 0.12)
                 : mouse.containsMouse ? (button.primary || button.danger || button.ghost ? Qt.rgba(1, 1, 1, 0.14) : button.c.hover) : "transparent"
        }
        Rectangle {   // keyboard focus
            visible: button.activeFocus
            anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3
            color: "transparent"; border.width: 2; border.color: button.deepCard ? "#FFFFFF" : button.c.accent
        }
    }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 7
        PathIcon {
            visible: button.icon !== ""
            anchors.verticalCenter: parent.verticalCenter
            size: 14; lineWidth: 2.2
            path: button.icon
            color: button.ink
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: button.text
            color: button.ink
            font.family: button.t.font; font.pixelSize: Theme.fs(button.fontSize)
            font.weight: button.primary || button.deepCard || button.danger ? Font.DemiBold : Font.Medium
        }
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: button.enabled; cursorShape: Qt.PointingHandCursor; onClicked: button.clicked() }
}
