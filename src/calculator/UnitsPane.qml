import QtQuick
import Zirah.Ui
import Zirah.Calculator

// Units and constants: convert anything with "to", examples to start from,
// physical constants, and currency rates, which are only downloaded when you
// ask (and say how old they are).
Item {
    id: pane
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var conv: Calc.conversion
    readonly property bool current: conv.input === field.text
    signal toast(string text)
    function use(text) {
        field.text = text
        field.forceActiveFocus()
    }

    Connections {
        target: Calc
        function onRatesUpdated(ok, message) { pane.toast(ok ? qsTr("Currency rates updated") : message) }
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

            PaneTitle { text: qsTr("Units and constants") }

            Rectangle {
                width: parent.width
                height: 40
                radius: pane.c.fieldRadius
                color: pane.c.fieldBg
                border.width: field.activeFocus && !pane.c.square ? 2 : 1
                border.color: field.activeFocus ? pane.c.accent : pane.c.fieldBorder
                TextInput {
                    id: field
                    anchors.fill: parent
                    anchors.leftMargin: 12; anchors.rightMargin: 12
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    color: pane.c.fieldText
                    selectionColor: pane.c.accent
                    selectedTextColor: "#FFFFFF"
                    selectByMouse: true
                    font.family: pane.t.monoFont
                    font.pixelSize: Theme.fs(14)
                    Accessible.name: qsTr("Convert")
                    onTextChanged: Calc.convert(text)
                }
                Text {
                    anchors.fill: field
                    verticalAlignment: Text.AlignVCenter
                    visible: field.text === ""
                    text: qsTr("Convert, like 5 ft 11 in to cm")
                    elide: Text.ElideRight
                    color: pane.c.muted
                    font: field.font
                }
            }
            Column {
                visible: field.text.trim() !== ""
                width: parent.width
                spacing: 4
                opacity: pane.current ? 1 : 0.5
                Text {
                    width: parent.width
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    text: pane.conv.error ? pane.conv.error : (pane.conv.result || "…")
                    color: pane.conv.error ? pane.c.bad : pane.c.text
                    font.family: pane.t.font
                    font.pixelSize: pane.conv.error ? Theme.fs(13) : Theme.fs(22)
                    font.weight: pane.conv.error ? Font.Normal : Font.DemiBold
                }
                Text {
                    visible: !!pane.conv.note && !pane.conv.error
                    text: pane.conv.note || ""
                    color: pane.c.muted
                    font.family: pane.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            Grid {
                id: examples
                width: parent.width
                columns: 2
                spacing: 10
                readonly property real cell: (width - spacing) / 2
                Repeater {
                    model: Calc.unitExamples
                    delegate: Rectangle {
                        required property var modelData
                        width: examples.cell
                        height: exampleCol.implicitHeight + 24
                        radius: pane.c.radius
                        color: exampleMouse.containsMouse ? pane.c.hover : pane.c.card
                        border.width: 1
                        border.color: pane.c.cardBorder
                        Column {
                            id: exampleCol
                            x: 14; y: 12
                            width: parent.width - 28
                            spacing: 4
                            Text { text: modelData.kind; color: pane.c.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(11) }
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.from; color: pane.c.text; font.family: pane.t.monoFont; font.pixelSize: Theme.fs(13) }
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                text: modelData.to || "—"
                                color: pane.c.text
                                font.family: pane.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
                            }
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Try %1").arg(modelData.from)
                        MouseArea { id: exampleMouse; anchors.fill: parent; hoverEnabled: true; onClicked: pane.use(modelData.expr) }
                    }
                }
            }

            Item { width: 1; height: 2 }
            PaneTitle { text: qsTr("Constants") }
            Card {
                width: parent.width
                Repeater {
                    model: Calc.constants
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        width: parent.width
                        height: 34
                        color: constMouse.containsMouse ? pane.c.hover : "transparent"
                        radius: pane.c.radius
                        Text {
                            id: constTitle
                            x: 14; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width * 0.38
                            elide: Text.ElideRight
                            text: modelData.title
                            color: pane.c.text
                            font.family: pane.t.font; font.pixelSize: Theme.fs(13)
                        }
                        Text {
                            anchors.left: constTitle.right; anchors.leftMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            width: 64
                            text: modelData.symbol
                            color: pane.c.muted
                            font.family: pane.t.monoFont; font.pixelSize: Theme.fs(12)
                        }
                        Text {
                            anchors.right: parent.right; anchors.rightMargin: 14
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width * 0.62 - 100
                            horizontalAlignment: Text.AlignRight
                            elide: Text.ElideLeft
                            text: modelData.value
                            color: pane.c.text
                            font.family: pane.t.monoFont; font.pixelSize: Theme.fs(12)
                        }
                        Rectangle { visible: index > 0; width: parent.width; height: 1; color: pane.c.divider }
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.title
                        MouseArea { id: constMouse; anchors.fill: parent; hoverEnabled: true; onClicked: pane.use(modelData.symbol) }
                    }
                }
            }

            Item { width: 1; height: 2 }
            PaneTitle { text: qsTr("Currency rates") }
            Card {
                width: parent.width
                SettingRow {
                    divider: false
                    title: Calc.rates.date ? qsTr("Rates from %1").arg(Calc.rates.date) : qsTr("No rates yet")
                    subtitle: (Calc.rates.days > 1 ? qsTr("%1 days old. ").arg(Calc.rates.days) : (Calc.rates.days === 1 ? qsTr("A day old. ") : qsTr("Up to date. ")))
                              + qsTr("New rates are only downloaded when you press Update, from the European Central Bank and three other public rate sites.")
                    PushButton {
                        property string command: "updateRates"
                        primary: true
                        enabled: !Calc.updatingRates && Calc.rates.canFetch !== false
                        text: Calc.updatingRates ? qsTr("Updating…") : qsTr("Update currency rates")
                        onClicked: Calc.updateRates()
                    }
                }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                lineHeight: 1.4
                text: qsTr("Thousands of units and physical constants, mixed freely in any calculation, in the worksheet too.")
                color: pane.c.muted
                font.family: pane.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.rightMargin: -12; height: parent.height }
}
