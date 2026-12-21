import QtQuick
import Zirah.Ui
import Zirah.Calculator

// Programmer: one whole number in hex, decimal, octal and binary; click a
// base to type in it, flip bits, and use AND, OR, XOR, NOT and shifts on 8,
// 16, 32 or 64 bits, signed or unsigned.
Item {
    id: pane
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var bases: [
        { name: "HEX", base: 16, value: Programmer.hex },
        { name: "DEC", base: 10, value: Programmer.dec },
        { name: "OCT", base: 8, value: Programmer.oct },
        { name: "BIN", base: 2, value: Programmer.bin }
    ]
    readonly property string baseName: ({ 16: "HEX", 10: "DEC", 8: "OCT", 2: "BIN" })[Programmer.base]
    Component.onCompleted: if (Calc.demo) { Programmer.base = 16; Programmer.setInput("B6") }

    // The field follows the number unless you are typing in it
    Connections {
        target: Programmer
        function onChanged() { if (field.text !== Programmer.input) field.text = Programmer.input }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        contentHeight: col.height + 8
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
            }
        }
        Column {
            id: col
            width: flick.width
            spacing: 12

            Item {
                width: parent.width
                height: 30
                PaneTitle { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Programmer") }
                Row {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    Segmented {
                        options: [{ label: "8", value: 8 }, { label: "16", value: 16 }, { label: "32", value: 32 }, { label: "64", value: 64 }]
                        current: Programmer.bits
                        onPicked: (v) => Programmer.bits = v
                        Accessible.name: qsTr("Word size in bits")
                    }
                    Segmented {
                        options: [{ label: qsTr("Unsigned"), value: false }, { label: qsTr("Signed", "number"), value: true }]
                        current: Programmer.isSigned
                        onPicked: (v) => Programmer.isSigned = v
                    }
                }
            }

            Grid {
                id: cards
                width: parent.width
                columns: 2
                spacing: 10
                readonly property real cell: (width - spacing) / 2
                Repeater {
                    model: pane.bases
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool chosen: Programmer.base === modelData.base
                        width: cards.cell
                        height: Math.max(66, valueText.implicitHeight + 36)
                        radius: pane.c.radius
                        color: cardMouse.containsMouse && !chosen ? pane.c.hover : pane.c.card
                        border.width: chosen ? 2 : 1
                        border.color: chosen ? pane.c.accent : pane.c.cardBorder
                        Text {
                            x: 14; y: 10
                            text: modelData.name
                            color: pane.c.muted
                            font.family: pane.t.font; font.pixelSize: Theme.fs(11)
                        }
                        Text {
                            id: valueText
                            x: 14; y: 28
                            width: parent.width - 28
                            wrapMode: Text.WrapAnywhere
                            text: modelData.value
                            color: pane.c.text
                            font.family: pane.t.monoFont
                            font.pixelSize: Theme.fs(modelData.value.length > 40 ? 12 : (modelData.value.length > 20 ? 15 : 20))
                        }
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: qsTr("%1: %2").arg(modelData.name).arg(modelData.value)
                        Accessible.checked: chosen
                        MouseArea { id: cardMouse; anchors.fill: parent; hoverEnabled: true; onClicked: { Programmer.base = modelData.base; field.forceActiveFocus() } }
                    }
                }
            }

            // Typing a value, and what is waiting for it
            Column {
                width: parent.width
                spacing: 6
                Text {
                    visible: Programmer.pending !== ""
                    text: Programmer.pending
                    color: pane.c.muted
                    font.family: pane.t.monoFont; font.pixelSize: Theme.fs(13)
                }
                Rectangle {
                    width: parent.width
                    height: 38
                    radius: pane.c.fieldRadius
                    color: pane.c.fieldBg
                    border.width: field.activeFocus && !pane.c.square ? 2 : 1
                    border.color: Programmer.error !== "" ? pane.c.warn : (field.activeFocus ? pane.c.accent : pane.c.fieldBorder)
                    TextInput {
                        id: field
                        anchors.fill: parent
                        anchors.leftMargin: 12; anchors.rightMargin: 12
                        verticalAlignment: TextInput.AlignVCenter
                        clip: true
                        text: Programmer.input
                        color: pane.c.fieldText
                        selectionColor: pane.c.accent
                        selectedTextColor: "#FFFFFF"
                        selectByMouse: true
                        font.family: pane.t.monoFont
                        font.pixelSize: Theme.fs(16)
                        Accessible.name: qsTr("Value in %1").arg(pane.baseName)
                        onTextEdited: Programmer.setInput(text)
                        Keys.onReturnPressed: Programmer.operate("=")
                        Keys.onEnterPressed: Programmer.operate("=")
                    }
                    Text {
                        anchors.fill: field
                        verticalAlignment: Text.AlignVCenter
                        visible: field.text === ""
                        text: Programmer.pending !== "" ? qsTr("The next value, in %1").arg(pane.baseName) : qsTr("A value in %1").arg(pane.baseName)
                        color: pane.c.muted
                        font: field.font
                    }
                }
                Text {
                    visible: Programmer.error !== ""
                    text: Programmer.error
                    color: pane.c.bad
                    font.family: pane.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            Flow {
                width: parent.width
                spacing: 6
                Repeater {
                    model: [
                        { op: "AND", name: qsTr("And") }, { op: "OR", name: qsTr("Or") }, { op: "XOR", name: qsTr("Exclusive or") },
                        { op: "NOT", name: qsTr("Not: flip every bit") }, { op: "<<", name: qsTr("Shift left") }, { op: ">>", name: qsTr("Shift right") },
                        { op: "=", name: qsTr("Equals") }
                    ]
                    delegate: PushButton {
                        required property var modelData
                        width: 54
                        primary: modelData.op === "="
                        text: modelData.op
                        Accessible.name: modelData.name
                        onClicked: { Programmer.operate(modelData.op); field.forceActiveFocus() }
                    }
                }
                PushButton { text: qsTr("Clear"); onClicked: { Programmer.clear(); field.forceActiveFocus() } }
            }

            // The bits, highest first, 16 to a row
            Column {
                width: parent.width
                spacing: 6
                Repeater {
                    model: Math.ceil(Programmer.bits / 16)
                    delegate: Column {
                        id: bitRow
                        required property int index
                        readonly property int highBit: Programmer.bits - 1 - index * 16
                        readonly property int count: Math.min(16, Programmer.bits)
                        width: col.width
                        spacing: 2
                        Row {
                            id: cellsRow
                            spacing: 4
                            readonly property real cell: (col.width - 15 * 4) / 16
                            Repeater {
                                model: bitRow.count
                                delegate: Rectangle {
                                    required property int index
                                    readonly property int bit: bitRow.highBit - index
                                    readonly property bool on: Programmer.bitList[bit] === true
                                    width: cellsRow.cell
                                    height: 30
                                    radius: pane.c.itemRadius
                                    color: on ? pane.c.accent : (bitMouse.containsMouse ? pane.c.hover : "transparent")
                                    border.width: 1
                                    border.color: on ? pane.c.accent : pane.c.divider
                                    Text {
                                        anchors.centerIn: parent
                                        text: parent.on ? "1" : "0"
                                        color: parent.on ? "#FFFFFF" : pane.c.muted
                                        font.family: pane.t.monoFont; font.pixelSize: Theme.fs(12)
                                    }
                                    Accessible.role: Accessible.CheckBox
                                    Accessible.name: qsTr("Bit %1").arg(bit)
                                    Accessible.checked: on
                                    MouseArea { id: bitMouse; anchors.fill: parent; hoverEnabled: true; onClicked: Programmer.toggleBit(bit) }
                                }
                            }
                        }
                        Item {
                            width: parent.width; height: Theme.fs(11) + 2
                            Text { text: bitRow.highBit; color: pane.c.muted; font.family: pane.t.monoFont; font.pixelSize: Theme.fs(10) }
                            Text {
                                x: (col.width - 15 * 4) / 16 * (bitRow.count - 1) + 4 * (bitRow.count - 1)
                                text: bitRow.highBit - bitRow.count + 1
                                color: pane.c.muted
                                font.family: pane.t.monoFont; font.pixelSize: Theme.fs(10)
                            }
                        }
                    }
                }
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("AND, OR, XOR, NOT and shifts on 8, 16, 32 or 64 bits, signed or unsigned. Click a bit to flip it.")
                color: pane.c.muted
                font.family: pane.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.rightMargin: -12; height: parent.height }
}
