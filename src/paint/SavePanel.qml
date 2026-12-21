import QtQuick
import Zirah.Ui
import Zirah.Paint

// Saving: Paint's own .ora keeps the layers; PNG, JPEG and WebP join them
// into one picture (Paint says so first). Saved in Pictures.
Column {
    id: panel
    property string kind: PaintApp.settings["save.kind"] || "ora"
    property alias name: nameField.text
    signal saveClicked(string name, string kind)
    signal cancelClicked()
    spacing: 12
    function reset(quiet) {
        kind = PaintApp.settings["save.kind"] || "ora"
        nameField.text = PaintApp.baseName
        if (quiet) return
        nameField.input.forceActiveFocus()
        nameField.input.selectAll()
    }

    Text {
        text: qsTr("Saving")
        color: Tokens.sideText; font.family: Tokens.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    Column {
        width: parent.width
        spacing: 6
        Accessible.role: Accessible.RadioButton
        Repeater {
            model: [
                { id: "ora", label: qsTr("Paint picture (.ora)"), sub: qsTr("Keeps the layers; other painting apps open it too") },
                { id: "png", label: qsTr("PNG"), sub: qsTr("One picture; see-through parts stay see-through") },
                { id: "jpeg", label: qsTr("JPEG"), sub: qsTr("Smallest, for photos; the layers are joined") },
                { id: "webp", label: qsTr("WebP"), sub: qsTr("Small and sharp; the layers are joined") }
            ]
            delegate: Item {
                id: choice
                required property var modelData
                readonly property bool on: panel.kind === modelData.id
                readonly property bool usable: modelData.id !== "webp" || PaintApp.canWriteWebp
                width: panel.width
                height: texts.implicitHeight + 18
                opacity: usable ? 1 : 0.45
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.label
                Accessible.checked: on
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.ir
                    color: choice.on ? Tokens.accSoft : (mouse.containsMouse ? Qt.tint(Tokens.tile, Tokens.hover) : Tokens.tile)
                    border.width: choice.on ? 2 : 1
                    border.color: choice.on ? Tokens.ring : Tokens.ringOff
                }
                // The radio: a ring, filled when chosen
                Rectangle {
                    x: 10; y: 10
                    width: 16; height: 16; radius: Tokens.round ? 8 : 0
                    color: choice.on ? Tokens.accFill : "transparent"
                    border.width: choice.on ? 0 : 1.5
                    border.color: Tokens.mono ? Tokens.ink : Tokens.dark ? Qt.rgba(1, 1, 1, 0.4) : Tokens.classic ? "#5E6373" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.3)
                    Rectangle { visible: choice.on; anchors.centerIn: parent; width: 6; height: 6; radius: Tokens.round ? 3 : 0; color: "#FFFFFF" }
                }
                Column {
                    id: texts
                    x: 36; y: 9
                    width: parent.width - 46
                    spacing: 2
                    Text { text: choice.modelData.label; color: Tokens.text; font.family: Tokens.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: choice.usable ? choice.modelData.sub : qsTr("Not on this computer")
                        color: Tokens.muted; font.family: Tokens.font; font.pixelSize: Theme.fs(11); lineHeight: 1.15
                    }
                }
                MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: choice.usable; onClicked: panel.kind = choice.modelData.id }
            }
        }
    }
    Column {
        width: parent.width
        spacing: 4
        Text { text: qsTr("Name"); color: Tokens.sideMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        Field {
            id: nameField
            width: parent.width
            name: qsTr("Name")
            placeholder: qsTr("Name")
            onAccepted: panel.saveClicked(text, panel.kind)
        }
    }
    Text {
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("Pictures are saved in Pictures, and come back with their layers, colours and last brush when you open them again.")
        color: Tokens.sideMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12); lineHeight: 1.25
    }
    Row {
        width: parent.width
        spacing: 8
        PushButton { width: (parent.width - 8) / 2; height: 32; fontSize: 12; text: qsTr("Cancel"); onClicked: panel.cancelClicked() }
        PushButton { width: (parent.width - 8) / 2; height: 32; fontSize: 12; primary: true; text: qsTr("Save"); onClicked: panel.saveClicked(nameField.text, panel.kind) }
    }
}
