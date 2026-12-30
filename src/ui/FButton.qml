import QtQuick
import Zirah.Ui

// A themed button. primary: the accent-filled action; otherwise the secondary look.
Item {
    id: button
    property string text: ""
    property bool primary: false
    property bool danger: false
    property bool enabled: true
    property int padding: 14
    property alias font: label.font
    signal clicked()
    readonly property var t: Theme.t

    // Its words' full width, measured apart: the label's own implicitWidth can
    // follow its width once it's cut short, which would loop
    TextMetrics { id: words; text: button.text; font: label.font }
    implicitWidth: Math.ceil(words.advanceWidth) + padding * 2
    implicitHeight: 32
    opacity: enabled ? 1 : 0.5

    Rectangle {
        id: face
        anchors.fill: parent
        radius: button.t.pRadius
        border.width: button.primary ? (button.t.pBorder === "transparent" ? 0 : 1) : 1
        border.color: button.primary ? button.t.pBorder : button.t.sBorder
        gradient: Gradient {
            GradientStop { position: 0; color: button.danger ? button.t.danger : (button.primary ? button.t.pBg : button.t.sBg) }
            GradientStop { position: 1; color: button.danger ? button.t.danger : (button.primary ? button.t.pBg2 : button.t.sBg2) }
        }
        Rectangle { anchors.fill: parent; radius: parent.radius; color: mouse.pressed ? Qt.rgba(0, 0, 0, 0.12) : (mouse.containsMouse ? Qt.rgba(1, 1, 1, 0.12) : "transparent") }
        Rectangle {   // classic ring around a default button
            visible: button.primary && button.t.bevel
            anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3
            color: "transparent"; border.width: 1; border.color: button.t.text
        }
    }
    Text {
        id: label
        anchors.centerIn: parent
        // A button made narrower than its words cuts them short ("…") instead
        // of writing past its edges
        width: Math.max(0, Math.min(Math.ceil(words.advanceWidth) + 1, button.width - 2 * Math.min(button.padding, 8)))
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        text: button.text
        // On the danger colour: white, unless it's very light (Mono's danger
        // is black, and its pText is black too)
        readonly property color dangerInk: {
            const d = Qt.color(button.t.danger)
            return 0.299 * d.r + 0.587 * d.g + 0.114 * d.b > 0.72 ? "#111111" : "#FFFFFF"
        }
        color: button.danger ? dangerInk : button.primary ? button.t.pText : button.t.sText
        font.family: button.t.font
        font.pixelSize: Theme.fs(13)
        font.weight: Font.DemiBold
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: button.enabled; onClicked: button.clicked() }
}
