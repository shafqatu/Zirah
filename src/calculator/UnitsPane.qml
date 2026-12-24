import QtQuick
import Zirah.Ui
import Zirah.Calculator
import "Look.js" as Look

// Units and constants, on the computer's LCD: convert anything with "to",
// examples to start from, physical constants, and currency rates, which are
// only downloaded when you ask (and say how old they are).
Item {
    id: pane
    readonly property var t: Theme.t
    readonly property color ink: Look.ink(t)
    readonly property string family: Look.lcdFont
    readonly property var conv: Calc.conversion
    readonly property bool current: conv.input === field.text
    signal toast(string text)
    function faint(k) { return Qt.rgba(ink.r, ink.g, ink.b, k) }
    function use(text) {
        field.text = text
        field.focusField()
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
            width: flick.width - 8
            spacing: 12

            PaneTitle { word: qsTr("Units and constants") }

            LcdField {
                id: field
                width: parent.width
                size: Theme.fs(17)
                placeholder: qsTr("Convert, like 5 ft 11 in to cm")
                name: qsTr("Convert")
                onTextChanged: Calc.convert(field.text)
            }
            Column {
                visible: field.text.trim() !== ""
                width: parent.width
                spacing: 4
                opacity: pane.current ? 1 : 0.5
                Text {
                    width: parent.width
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    text: pane.conv.error ? pane.conv.error : (pane.conv.result ? "= " + pane.conv.result : "…")
                    color: pane.ink
                    font.family: pane.family
                    font.pixelSize: pane.conv.error ? Theme.fs(14) : Theme.fs(24)
                    font.bold: true
                }
                Text {
                    visible: !!pane.conv.note && !pane.conv.error
                    text: pane.conv.note || ""
                    color: pane.faint(0.7)
                    font.family: pane.family; font.pixelSize: Theme.fs(13)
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
                        height: exampleCol.implicitHeight + 18
                        color: exampleMouse.containsMouse ? pane.faint(0.1) : "transparent"
                        border.width: 1
                        border.color: pane.faint(0.6)
                        Column {
                            id: exampleCol
                            x: 10; y: 9
                            width: parent.width - 20
                            spacing: 3
                            Text { text: Calc.caps(modelData.kind); color: pane.faint(0.65); font.family: pane.family; font.pixelSize: Theme.fs(12) }
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.from; color: pane.ink; font.family: pane.family; font.pixelSize: Theme.fs(14) }
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                text: modelData.to ? "= " + modelData.to : "—"
                                color: pane.ink
                                font.family: pane.family; font.pixelSize: Theme.fs(18); font.bold: true
                            }
                        }
                        activeFocusOnTab: true
                        Keys.onSpacePressed: pane.use(modelData.expr)
                        Keys.onReturnPressed: pane.use(modelData.expr)
                        Rectangle { visible: parent.activeFocus; anchors.bottom: parent.bottom; width: parent.width; height: 2; color: pane.ink }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Try %1").arg(modelData.from)
                        Accessible.onPressAction: pane.use(modelData.expr)
                        MouseArea { id: exampleMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pane.use(modelData.expr) }
                    }
                }
            }

            Item { width: 1; height: 2 }
            PaneTitle { word: qsTr("Constants") }
            Column {
                width: parent.width
                Repeater {
                    model: Calc.constants
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        width: parent.width
                        height: Theme.fs(14) + 14
                        color: constMouse.containsMouse ? pane.faint(0.1) : "transparent"
                        Rectangle { visible: index > 0; width: parent.width; height: 1; color: pane.faint(0.2) }
                        Text {
                            id: constTitle
                            x: 4; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width * 0.4
                            elide: Text.ElideRight
                            text: modelData.title
                            color: pane.ink
                            font.family: pane.family; font.pixelSize: Theme.fs(14)
                        }
                        Text {
                            anchors.left: constTitle.right; anchors.leftMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            width: 64
                            text: modelData.symbol
                            color: pane.faint(0.7)
                            font.family: pane.family; font.pixelSize: Theme.fs(14)
                        }
                        Text {
                            anchors.right: parent.right; anchors.rightMargin: 4
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width * 0.6 - 90
                            horizontalAlignment: Text.AlignRight
                            elide: Text.ElideLeft
                            text: modelData.value
                            color: pane.ink
                            font.family: pane.family; font.pixelSize: Theme.fs(14)
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.title
                        Accessible.onPressAction: pane.use(modelData.symbol)
                        MouseArea { id: constMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pane.use(modelData.symbol) }
                    }
                }
            }

            Item { width: 1; height: 2 }
            PaneTitle { word: qsTr("Currency rates") }
            Item {
                width: parent.width
                height: Math.max(ratesText.height, ratesButton.height)
                Column {
                    id: ratesText
                    width: parent.width - ratesButton.width - 16
                    spacing: 3
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: Calc.rates.date ? qsTr("Rates from %1").arg(Calc.rates.date) : qsTr("No rates yet")
                        color: pane.ink
                        font.family: pane.family; font.pixelSize: Theme.fs(14); font.bold: true
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: (Calc.rates.days > 1 ? qsTr("%1 days old. ").arg(Calc.rates.days) : (Calc.rates.days === 1 ? qsTr("A day old. ") : qsTr("Up to date. ")))
                              + qsTr("New rates are only downloaded when you press Update, from the European Central Bank and three other public rate sites.")
                        color: pane.faint(0.7)
                        font.family: pane.family; font.pixelSize: Theme.fs(13)
                    }
                }
                LcdButton {
                    id: ratesButton
                    property string command: "updateRates"
                    anchors.right: parent.right
                    enabled: !Calc.updatingRates && Calc.rates.canFetch !== false
                    outlined: true
                    text: Calc.updatingRates ? qsTr("Updating…") : qsTr("Update currency rates")
                    size: Theme.fs(13)
                    onClicked: Calc.updateRates()
                }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                lineHeight: 1.3
                text: qsTr("Thousands of units and physical constants, mixed freely in any calculation, in the worksheet too.")
                color: pane.faint(0.6)
                font.family: pane.family; font.pixelSize: Theme.fs(13)
            }
        }
    }
    LcdScroll { flickable: flick }
}
