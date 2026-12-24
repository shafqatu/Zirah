import QtQuick
import Zirah.Ui
import Zirah.Calculator
import "Look.js" as Look

// Solve, on the computer's LCD: type an equation, get the answer. Linear and
// quadratic equations come with their steps (worked out here, exactly);
// anything else gets the solver's answer, and says so.
Item {
    id: pane
    readonly property var t: Theme.t
    readonly property color ink: Look.ink(t)
    readonly property string family: Look.lcdFont
    readonly property var s: Calc.solution
    readonly property bool current: s.input === field.text
    function faint(k) { return Qt.rgba(ink.r, ink.g, ink.b, k) }
    function use(text) {
        field.text = text
        field.focusField()
    }
    Component.onCompleted: Calc.solve(field.text)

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

            PaneTitle { word: qsTr("Solve, step by step") }

            LcdField {
                id: field
                width: parent.width
                size: Theme.fs(20)
                text: "x^2 − 5x + 6 = 0"
                placeholder: qsTr("An equation, like 2x + 3 = 7")
                name: qsTr("Equation")
                onTextChanged: Calc.solve(field.text)
            }

            Flow {
                width: parent.width
                spacing: 10
                Text {
                    height: Theme.fs(13) + 4
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("Try")
                    color: pane.faint(0.7)
                    font.family: pane.family; font.pixelSize: Theme.fs(13)
                }
                Repeater {
                    model: ["2x + 3 = 7", "x^2 − 5x + 6 = 0", "x^2 = 2", "x^2 + 2x + 5 = 0", "e^x = 5"]
                    delegate: LcdButton {
                        required property string modelData
                        text: modelData
                        size: Theme.fs(13)
                        onClicked: pane.use(modelData)
                    }
                }
            }

            // The steps
            Column {
                width: parent.width
                spacing: 2
                opacity: pane.current ? 1 : 0.5
                visible: !!pane.s.steps && pane.s.steps.length > 0
                Repeater {
                    model: pane.s.steps || []
                    delegate: Item {
                        required property var modelData
                        required property int index
                        width: col.width
                        height: Math.max(math.implicitHeight, why.implicitHeight) + 12
                        Rectangle { visible: index > 0; width: parent.width; height: 1; color: pane.faint(0.18) }
                        Text {
                            x: 2; y: 6 + (math.implicitHeight - implicitHeight) / 2
                            width: 24
                            text: modelData.n
                            color: pane.faint(0.6)
                            font.family: pane.family; font.pixelSize: Theme.fs(13)
                        }
                        Text {
                            id: math
                            x: 32; y: 6
                            width: Math.max(220, col.width * 0.5)
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            text: modelData.math
                            color: pane.ink
                            font.family: pane.family; font.pixelSize: Theme.fs(18)
                        }
                        Text {
                            id: why
                            anchors.left: math.right; anchors.leftMargin: 14
                            anchors.right: parent.right
                            y: 6 + Math.max(0, (Theme.fs(18) - Theme.fs(13)) / 2)
                            wrapMode: Text.Wrap
                            text: modelData.why
                            color: pane.faint(0.7)
                            font.family: pane.family; font.pixelSize: Theme.fs(13)
                        }
                    }
                }
            }

            // The answer, boxed
            Rectangle {
                visible: !!pane.s.answer && !pane.s.error
                opacity: pane.current ? 1 : 0.5
                width: parent.width
                height: answerCol.implicitHeight + 22
                color: "transparent"
                border.width: 2
                border.color: pane.ink
                Column {
                    id: answerCol
                    x: 14; y: 11
                    width: parent.width - 28
                    spacing: 4
                    Text {
                        width: parent.width
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        text: pane.s.answer || ""
                        color: pane.ink
                        font.family: pane.family; font.pixelSize: Theme.fs(20); font.bold: true
                    }
                    Text {
                        visible: !!pane.s.approx
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: pane.s.approx || ""
                        color: pane.faint(0.7)
                        font.family: pane.family; font.pixelSize: Theme.fs(14)
                    }
                }
            }
            Text {
                visible: !!pane.s.error && field.text.trim() !== ""
                width: parent.width
                wrapMode: Text.Wrap
                text: pane.s.error || ""
                color: pane.ink
                font.family: pane.family; font.pixelSize: Theme.fs(14); font.bold: true
            }
            Text {
                visible: !!pane.s.note && !pane.s.error
                width: parent.width
                wrapMode: Text.Wrap
                lineHeight: 1.3
                text: pane.s.note || ""
                color: pane.faint(0.7)
                font.family: pane.family; font.pixelSize: Theme.fs(13)
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                lineHeight: 1.3
                text: qsTr("Steps are shown for linear and quadratic equations, worked out exactly (√2, not 1.414…). Other equations get the solver's answer without steps. Derivatives and integrals go in the worksheet: d/dx x^3, integrate(x^2, 0, 3).")
                color: pane.faint(0.6)
                font.family: pane.family; font.pixelSize: Theme.fs(13)
            }
        }
    }
    LcdScroll { flickable: flick }
}
