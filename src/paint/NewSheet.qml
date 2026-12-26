import QtQuick
import Zirah.Ui
import Zirah.Paint
import "PaintIcons.js" as Icons

// A new picture: sizes shown as pictures (the clipboard's picture is one of
// them), width and height with the shape kept, and a white, see-through or
// coloured background
Item {
    id: sheet
    signal made()
    signal closed()
    visible: false
    z: 60
    property int chosen: 0
    property int w: 1920
    property int h: 1080
    property bool keepShape: true
    property string ground: "white"
    readonly property var sizes: {
        const list = [{ label: qsTr("Screen"), w: 1920, h: 1080 }, { label: qsTr("A4 paper"), w: 2480, h: 3508 },
                      { label: qsTr("Square"), w: 2048, h: 2048 }, { label: qsTr("Phone"), w: 1080, h: 2400 }]
        const cb = PaintApp.clipboardSize
        list.push({ label: qsTr("Clipboard"), w: cb.width > 0 ? cb.width : 0, h: cb.height > 0 ? cb.height : 0, clipboard: true })
        return list
    }
    function open() {
        choose(PaintApp.clipboardSize.width > 0 && chosen === 4 ? 4 : 0)
        ground = "white"
        visible = true
        card.forceActiveFocus()
    }
    function close() { if (visible) { visible = false; closed() } }
    function choose(i) {
        const s = sizes[i]
        if (!s || s.w <= 0) return
        chosen = i
        w = s.w
        h = s.h
        widthInput.text = w
        heightInput.text = h
    }
    function make() {
        PaintApp.newPicture(w, h, ground)
        visible = false
        made()
    }

    // The picture dims behind (a dither in the one-bit theme)
    Rectangle {
        anchors.fill: parent
        color: Tokens.mono ? "transparent" : Tokens.dark ? Qt.rgba(0, 0, 0, 0.5) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.35)
        Image {
            visible: Tokens.mono
            anchors.fill: parent
            fillMode: Image.Tile
            source: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAYAAACp8Z5+AAAAEklEQVR42mNgYGCIYiAWYFcJAB6AALUEJHcJAAAAAElFTkSuQmCC"
        }
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onClicked: sheet.close(); onWheel: (wh) => wh.accepted = true }
    }

    PopCard {
        id: card
        width: Math.min(560, sheet.width - 32)
        x: Math.round((sheet.width - width) / 2)
        y: Math.max(12, Math.round((sheet.height - height) / 2))
        radius: Tokens.heroR
        padding: 18
        focus: true
        Keys.onEscapePressed: sheet.close()
        Keys.onReturnPressed: sheet.make()
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("New picture")

        Column {
            width: card.innerWidth
            spacing: 14

            Row {
                spacing: 10
                Item {
                    width: 36; height: 36
                    FxIcon { id: mark; anchors.fill: parent; size: 36; iconId: "paint" }
                    Image {
                        visible: !mark.available
                        anchors.fill: parent
                        sourceSize: Qt.size(72, 72)
                        source: "image://paint/icon/" + mark.themeKey
                    }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("New picture")
                    color: Tokens.popText; font.family: Tokens.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
            }

            Row {
                spacing: 8
                Accessible.role: Accessible.RadioButton
                Repeater {
                    model: sheet.sizes
                    delegate: Tile {
                        id: st
                        required property var modelData
                        required property int index
                        readonly property bool usable: modelData.w > 0
                        readonly property real sc: usable ? 50 / Math.max(modelData.w, modelData.h) : 0
                        width: (card.innerWidth - 32) / 5; height: 110
                        padding: 4
                        showLabel: false
                        label: modelData.label
                        on: sheet.chosen === index
                        opacity: usable ? 1 : 0.5
                        onClicked: sheet.choose(index)
                        content: Column {
                            width: st.width - 8
                            y: 4
                            spacing: 4
                            Item {
                                width: parent.width; height: 58
                                Rectangle {
                                    visible: !Tokens.mono
                                    anchors.centerIn: parent; anchors.verticalCenterOffset: 1
                                    width: page.width + 2; height: page.height + 2
                                    color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.12)
                                }
                                Rectangle {
                                    visible: Tokens.mono
                                    x: page.x + 2; y: page.y + 2; width: page.width; height: page.height
                                    color: Tokens.ink
                                }
                                Rectangle {
                                    id: page
                                    anchors.centerIn: parent
                                    width: st.usable ? Math.round(st.modelData.w * st.sc) : 44
                                    height: st.usable ? Math.round(st.modelData.h * st.sc) : 30
                                    color: "#FFFFFF"
                                    border.width: 1; border.color: Tokens.mono ? Tokens.ink : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.2)
                                }
                            }
                            Text {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                text: st.modelData.label
                                color: st.nameColor; font.family: Tokens.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                            }
                            Text {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                text: st.usable ? st.modelData.w + " × " + st.modelData.h : qsTr("Nothing copied")
                                color: Tokens.popMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(10)
                            }
                        }
                    }
                }
            }

            Item {
                width: parent.width; height: 50
                component NumberField: Column {
                    id: nf
                    property string label: ""
                    property alias input: input
                    signal edited(int value)
                    spacing: 4
                    Text { text: nf.label; color: Tokens.popMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12) }
                    Rectangle {
                        width: 92; height: 30
                        radius: Tokens.ir
                        color: Tokens.fieldBg
                        border.width: input.activeFocus && !Tokens.square ? 2 : 1
                        border.color: input.activeFocus ? Tokens.acc : Tokens.fieldBorder
                        Row {
                            x: 9; anchors.verticalCenter: parent.verticalCenter
                            spacing: 4
                            TextInput {
                                id: input
                                width: Math.max(24, contentWidth)
                                color: Tokens.fieldText
                                font.family: Tokens.font; font.pixelSize: Theme.fs(13)
                                validator: NumberValidator { bottom: 1; top: 16384 }
                                selectByMouse: true
                                onTextEdited: if (acceptableInput) nf.edited(parseInt(text))
                                Accessible.name: nf.label
                            }
                            Text { text: qsTr("px"); color: Tokens.fieldText; font.family: Tokens.font; font.pixelSize: Theme.fs(13) }
                        }
                    }
                }
                NumberField {
                    id: widthField
                    label: qsTr("Width")
                    onEdited: (v) => {
                        if (sheet.keepShape && sheet.w > 0) { sheet.h = Math.max(1, Math.round(v * sheet.h / sheet.w)); heightInput.text = sheet.h }
                        sheet.w = v
                        sheet.chosen = -1
                    }
                }
                Item {
                    id: link
                    x: widthField.width + 6; y: 20
                    width: 22; height: 30
                    PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2; path: sheet.keepShape ? Icons.linkShape : Icons.unlinkShape; color: sheet.keepShape ? Tokens.acc : Tokens.popMuted }
                    MouseArea { id: linkMouse; anchors.fill: parent; hoverEnabled: true; onClicked: sheet.keepShape = !sheet.keepShape }
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: qsTr("Keep the shape")
                    Accessible.checked: sheet.keepShape
                    HoverTip { target: link; hovered: linkMouse.containsMouse; text: qsTr("Keep the shape") }
                }
                NumberField {
                    id: heightField
                    x: link.x + link.width + 6
                    label: qsTr("Height")
                    onEdited: (v) => {
                        if (sheet.keepShape && sheet.h > 0) { sheet.w = Math.max(1, Math.round(v * sheet.w / sheet.h)); widthInput.text = sheet.w }
                        sheet.h = v
                        sheet.chosen = -1
                    }
                }
                Row {
                    anchors.right: parent.right; anchors.bottom: parent.bottom
                    spacing: 6
                    Accessible.role: Accessible.RadioButton
                    Repeater {
                        model: [{ id: "white", label: qsTr("White") }, { id: "clear", label: qsTr("See-through") }, { id: "colour", label: qsTr("Colour") }]
                        delegate: Column {
                            id: gc
                            required property var modelData
                            readonly property bool on: sheet.ground === modelData.id
                            spacing: 3
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.label
                            Accessible.checked: on
                            Item {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 34; height: 26
                                Image {
                                    visible: gc.modelData.id === "clear"
                                    anchors.fill: parent; anchors.margins: 1
                                    fillMode: Image.Tile
                                    source: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAgAAAAICAIAAABLbSncAAAAGklEQVR4nGN4+vw1HP1HAgxUlEDmICuiogQATjG2gUQGKkgAAAAASUVORK5CYII="
                                }
                                Rectangle {
                                    anchors.fill: parent
                                    radius: Tokens.boxR
                                    color: gc.modelData.id === "white" ? "#FFFFFF" : gc.modelData.id === "colour" ? (Tokens.mono ? Tokens.ink : PaintApp.colour) : "transparent"
                                    border.width: gc.on ? 2 : 1
                                    border.color: gc.on ? Tokens.ring : Tokens.ringOff
                                }
                                MouseArea { anchors.fill: parent; onClicked: sheet.ground = gc.modelData.id }
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: gc.modelData.label
                                color: gc.on ? Tokens.acc : Tokens.popText; font.family: Tokens.font; font.pixelSize: Theme.fs(10.5)
                            }
                        }
                    }
                }
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                PushButton { height: 34; text: qsTr("Cancel"); onClicked: sheet.close() }
                PushButton { height: 34; padding: 18; primary: true; text: qsTr("Make it"); onClicked: sheet.make() }
            }
        }
    }
    property alias widthInput: widthField.input
    property alias heightInput: heightField.input
}
