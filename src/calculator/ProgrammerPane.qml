import QtQuick
import Zirah.Ui
import Zirah.Calculator
import "Look.js" as Look

// Programmer (the Bits button), on the computer's LCD: one whole number in
// hex, decimal, octal and binary; click a base to type in it, flip bits, and
// use AND, OR, XOR, NOT and shifts on 8, 16, 32 or 64 bits, signed or unsigned.
Item {
    id: pane
    readonly property var t: Theme.t
    readonly property color ink: Look.ink(t)
    readonly property color glass: Look.glass(t)
    readonly property string family: Look.lcdFont
    function faint(k) { return Qt.rgba(ink.r, ink.g, ink.b, k) }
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
            width: flick.width - 8
            spacing: 14

            Item {
                width: parent.width
                height: 28
                PaneTitle { anchors.verticalCenter: parent.verticalCenter; word: qsTr("Programmer") }
                Row {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 14
                    LcdChoice {
                        options: [{ label: "8", value: 8 }, { label: "16", value: 16 }, { label: "32", value: 32 }, { label: "64", value: 64 }]
                        current: Programmer.bits
                        name: qsTr("Word size in bits")
                        onPicked: (v) => Programmer.bits = v
                    }
                    LcdChoice {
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
                        id: card
                        required property var modelData
                        readonly property bool chosen: Programmer.base === modelData.base
                        width: cards.cell
                        height: Math.max(64, valueText.implicitHeight + 36)
                        color: cardMouse.containsMouse && !chosen ? pane.faint(0.08) : "transparent"
                        border.width: chosen ? 2 : 1
                        border.color: chosen ? pane.ink : pane.faint(0.5)
                        // the chosen base's name inverted, as an LCD marks it
                        Rectangle {
                            x: 8; y: 7
                            width: baseText.implicitWidth + 8; height: baseText.implicitHeight + 2
                            color: card.chosen ? pane.ink : "transparent"
                            Text {
                                id: baseText
                                anchors.centerIn: parent
                                text: modelData.name
                                color: card.chosen ? pane.glass : pane.faint(0.7)
                                font.family: pane.family; font.pixelSize: Theme.fs(12)
                            }
                        }
                        Text {
                            id: valueText
                            x: 12; y: 28
                            width: parent.width - 24
                            wrapMode: Text.WrapAnywhere
                            text: modelData.value
                            color: pane.ink
                            font.family: pane.family
                            font.pixelSize: Theme.fs(modelData.value.length > 40 ? 13 : (modelData.value.length > 20 ? 16 : 22))
                        }
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: qsTr("%1: %2").arg(modelData.name).arg(modelData.value)
                        Accessible.checked: chosen
                        Accessible.onPressAction: { Programmer.base = modelData.base; field.focusField() }
                        MouseArea { id: cardMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { Programmer.base = modelData.base; field.focusField() } }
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
                    color: pane.faint(0.7)
                    font.family: pane.family; font.pixelSize: Theme.fs(14)
                }
                LcdField {
                    id: field
                    width: parent.width
                    size: Theme.fs(18)
                    prompt: pane.baseName + " "
                    text: Programmer.input
                    name: qsTr("Value in %1").arg(pane.baseName)
                    placeholder: Programmer.pending !== "" ? qsTr("The next value, in %1").arg(pane.baseName) : qsTr("A value in %1").arg(pane.baseName)
                    onEdited: Programmer.setInput(field.text)
                    onAccepted: Programmer.operate("=")
                }
                Text {
                    visible: Programmer.error !== ""
                    text: Programmer.error
                    color: pane.ink
                    font.family: pane.family; font.pixelSize: Theme.fs(13); font.bold: true
                }
            }

            Flow {
                width: parent.width
                spacing: 8
                Repeater {
                    model: [
                        { op: "AND", name: qsTr("And") }, { op: "OR", name: qsTr("Or") }, { op: "XOR", name: qsTr("Exclusive or") },
                        { op: "NOT", name: qsTr("Not: flip every bit") }, { op: "<<", name: qsTr("Shift left") }, { op: ">>", name: qsTr("Shift right") },
                        { op: "=", name: qsTr("Equals") }
                    ]
                    delegate: LcdButton {
                        required property var modelData
                        outlined: true
                        width: Math.max(implicitWidth, 54)
                        text: modelData.op
                        name: modelData.name
                        tip: modelData.name + (modelData.op === "=" ? " (Enter)" : "")
                        bold: modelData.op === "="
                        onClicked: { Programmer.operate(modelData.op); field.focusField() }
                    }
                }
                LcdButton { outlined: true; text: qsTr("Clear"); onClicked: { Programmer.clear(); field.focusField() } }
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
                                    height: 28
                                    color: on ? pane.ink : (bitMouse.containsMouse ? pane.faint(0.1) : "transparent")
                                    border.width: 1
                                    border.color: on ? pane.ink : pane.faint(0.45)
                                    Text {
                                        anchors.centerIn: parent
                                        text: parent.on ? "1" : "0"
                                        color: parent.on ? pane.glass : pane.faint(0.6)
                                        font.family: pane.family; font.pixelSize: Theme.fs(14)
                                    }
                                    Accessible.role: Accessible.CheckBox
                                    Accessible.name: qsTr("Bit %1").arg(bit)
                                    Accessible.checked: on
                                    Accessible.onToggleAction: Programmer.toggleBit(bit)
                                    MouseArea { id: bitMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Programmer.toggleBit(bit) }
                                    HoverTip { target: bitMouse; hovered: bitMouse.containsMouse; text: qsTr("Bit %1").arg(bit) }
                                }
                            }
                        }
                        Item {
                            width: parent.width; height: Theme.fs(12) + 2
                            Text { text: bitRow.highBit; color: pane.faint(0.6); font.family: pane.family; font.pixelSize: Theme.fs(12) }
                            Text {
                                x: (col.width - 15 * 4) / 16 * (bitRow.count - 1) + 4 * (bitRow.count - 1)
                                text: bitRow.highBit - bitRow.count + 1
                                color: pane.faint(0.6)
                                font.family: pane.family; font.pixelSize: Theme.fs(12)
                            }
                        }
                    }
                }
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("AND, OR, XOR, NOT and shifts on 8, 16, 32 or 64 bits, signed or unsigned. Click a bit to flip it.")
                color: pane.faint(0.6)
                font.family: pane.family; font.pixelSize: Theme.fs(13)
            }
        }
    }
    LcdScroll { flickable: flick }
}
