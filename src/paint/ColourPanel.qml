import QtQuick
import Zirah.Ui
import Zirah.Paint
import "PaintIcons.js" as Icons

// Colour: a field of lightness and strength for the hue below it, the hex
// code, picking from the picture, and the colours used lately
Column {
    id: panel
    signal pickFromPicture()
    spacing: 8

    // The colour as hue, saturation and value; the hue stays put on greys
    property real hue: 0
    property real sat: 0
    property real val: 0
    property bool own: false            // this panel is changing it
    function take(c) {
        if (own) return
        if (c.hsvSaturation > 0 && c.hsvValue > 0) hue = Math.max(0, c.hsvHue)
        sat = c.hsvSaturation
        val = c.hsvValue
    }
    function push() {
        own = true
        PaintApp.setColour(Qt.hsva(hue, sat, val, 1))
        own = false
    }
    Component.onCompleted: take(PaintApp.colour)
    Connections { target: PaintApp; function onSettingsChanged() { panel.take(PaintApp.colour) } }

    Text {
        text: qsTr("Colour")
        color: Tokens.sideMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }

    // Saturation across, brightness up
    Item {
        id: field
        width: parent.width; height: 104
        Rectangle {
            anchors.fill: parent
            radius: Tokens.boxR
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "#FFFFFF" }
                GradientStop { position: 1; color: Qt.hsva(panel.hue, 1, 1, 1) }
            }
            border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
        }
        Rectangle {
            anchors.fill: parent
            radius: Tokens.boxR
            gradient: Gradient {
                GradientStop { position: 0; color: "transparent" }
                GradientStop { position: 1; color: "#000000" }
            }
        }
        Rectangle {
            x: field.width * panel.sat - 7; y: field.height * (1 - panel.val) - 7
            width: 14; height: 14; radius: 7
            color: PaintApp.colour
            border.width: 2; border.color: "#FFFFFF"
            Rectangle { anchors.fill: parent; anchors.margins: -1; radius: 8; color: "transparent"; border.width: 1; border.color: Qt.rgba(0, 0, 0, 0.5) }
        }
        MouseArea {
            anchors.fill: parent
            function set(e) {
                panel.sat = Math.max(0, Math.min(1, e.x / width))
                panel.val = Math.max(0, Math.min(1, 1 - e.y / height))
                panel.push()
            }
            onPressed: (e) => set(e)
            onPositionChanged: (e) => { if (pressed) set(e) }
            onReleased: PaintApp.useColour(PaintApp.colour)
        }
        Accessible.role: Accessible.ColorChooser
        Accessible.name: qsTr("Colour field")
    }

    // Hue
    Item {
        id: hueStrip
        width: parent.width; height: 12
        Rectangle {
            anchors.fill: parent
            radius: Tokens.round ? 6 : 0
            border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0 / 6; color: "#FF0000" }
                GradientStop { position: 1 / 6; color: "#FFFF00" }
                GradientStop { position: 2 / 6; color: "#00FF00" }
                GradientStop { position: 3 / 6; color: "#00FFFF" }
                GradientStop { position: 4 / 6; color: "#0000FF" }
                GradientStop { position: 5 / 6; color: "#FF00FF" }
                GradientStop { position: 6 / 6; color: "#FF0000" }
            }
        }
        Rectangle {
            x: hueStrip.width * panel.hue - 8; y: -2
            width: 16; height: 16; radius: 8
            color: Qt.hsva(panel.hue, 1, 1, 1)
            border.width: 2; border.color: "#FFFFFF"
            Rectangle { anchors.fill: parent; anchors.margins: -1; radius: 9; color: "transparent"; border.width: 1; border.color: Qt.rgba(0, 0, 0, 0.5) }
        }
        MouseArea {
            id: hueMouse
            anchors.fill: parent; anchors.topMargin: -4; anchors.bottomMargin: -4
            hoverEnabled: true
            function set(e) { panel.hue = Math.max(0, Math.min(0.9999, e.x / width)); panel.push() }
            onPressed: (e) => set(e)
            onPositionChanged: (e) => { if (pressed) set(e) }
            onReleased: PaintApp.useColour(PaintApp.colour)
        }
        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("Hue")
        HoverTip { target: hueStrip; hovered: hueMouse.containsMouse; text: qsTr("Hue") }
    }

    // The colour, its code, and pick from the picture
    Row {
        width: parent.width
        spacing: 8
        Rectangle {
            width: 28; height: 28
            radius: Tokens.boxR
            color: PaintApp.colour
            border.width: 1; border.color: Tokens.mono ? Tokens.ink : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.22)
        }
        Rectangle {
            width: parent.width - 28 - 28 - 16; height: 28
            radius: Tokens.ir
            color: Tokens.fieldBg
            border.width: hex.activeFocus && !Tokens.square ? 2 : 1
            border.color: hex.activeFocus ? Tokens.acc : Tokens.fieldBorder
            TextInput {
                id: hex
                anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8
                verticalAlignment: TextInput.AlignVCenter
                text: PaintApp.colour.toString().toUpperCase()
                color: Tokens.fieldText
                selectionColor: Tokens.acc
                selectedTextColor: "#FFFFFF"
                selectByMouse: true
                font.family: Tokens.mono ? Theme.t.font : "JetBrains Mono"; font.pixelSize: Theme.fs(12)
                Accessible.name: qsTr("Colour code")
                function commit() {
                    const c = PaintApp.parseColour(text)
                    if (c.valid) { PaintApp.setColour(c); PaintApp.useColour(c) }
                    text = Qt.binding(() => PaintApp.colour.toString().toUpperCase())
                }
                onAccepted: { commit(); focus = false }
                onEditingFinished: commit()
                Keys.onEscapePressed: { text = Qt.binding(() => PaintApp.colour.toString().toUpperCase()); focus = false }
            }
        }
        Item {
            id: pickButton
            property string command: "pickFromPicture"
            width: 28; height: 28
            Rectangle {
                anchors.fill: parent
                radius: Tokens.ir
                color: pickMouse.containsMouse ? Qt.tint(Theme.c.sBg, Tokens.hover) : Theme.c.sBg
                border.width: 1; border.color: Theme.c.sBorder
            }
            PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2; path: Icons.picker; color: Theme.c.sText }
            MouseArea { id: pickMouse; anchors.fill: parent; hoverEnabled: true; onClicked: panel.pickFromPicture() }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Pick a colour from the picture")
            HoverTip { target: pickButton; hovered: pickMouse.containsMouse; command: pickButton.command; text: qsTr("Pick a colour from the picture") }
        }
    }

    // Lately used
    Row {
        id: recent
        width: parent.width
        spacing: 5
        Repeater {
            model: PaintApp.recentColours
            delegate: Rectangle {
                id: swatch
                required property var modelData
                width: (recent.width - 5 * 7) / 8; height: 20
                radius: Tokens.boxR
                color: modelData
                border.width: 1; border.color: Tokens.mono ? Tokens.ink : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.22)
                Accessible.role: Accessible.Button
                Accessible.name: modelData
                MouseArea { id: swatchMouse; anchors.fill: parent; hoverEnabled: true; onClicked: PaintApp.setColour(swatch.modelData) }
                HoverTip { target: swatch; hovered: swatchMouse.containsMouse; text: qsTr("Use %1").arg(String(swatch.modelData)) }
            }
        }
    }
}
