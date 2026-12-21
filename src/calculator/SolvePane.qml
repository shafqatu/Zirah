import QtQuick
import Zirah.Ui
import Zirah.Calculator

// Solve: type an equation, get the answer. Linear and quadratic equations
// come with their steps (worked out here, exactly); anything else gets the
// solver's answer, and says so.
Item {
    id: pane
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var s: Calc.solution
    readonly property bool current: s.input === field.text
    function use(text) {
        field.text = text
        field.forceActiveFocus()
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
            width: flick.width
            spacing: 12

            PaneTitle { text: qsTr("Solve, step by step") }

            // The equation, typed in its own large field
            Rectangle {
                width: parent.width
                height: 54
                radius: pane.c.radius
                color: pane.c.card
                border.width: field.activeFocus && !pane.c.square ? 2 : 1
                border.color: field.activeFocus ? pane.c.accent : pane.c.cardBorder
                TextInput {
                    id: field
                    anchors.fill: parent
                    anchors.leftMargin: 16; anchors.rightMargin: 16
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    text: "x^2 − 5x + 6 = 0"
                    color: pane.c.text
                    selectionColor: pane.c.accent
                    selectedTextColor: "#FFFFFF"
                    selectByMouse: true
                    font.family: pane.t.monoFont
                    font.pixelSize: Theme.fs(18)
                    Accessible.name: qsTr("Equation")
                    onTextChanged: Calc.solve(text)
                }
                Text {
                    anchors.fill: field
                    verticalAlignment: Text.AlignVCenter
                    visible: field.text === ""
                    text: qsTr("An equation, like 2x + 3 = 7")
                    color: pane.c.muted
                    font: field.font
                }
            }

            Flow {
                width: parent.width
                spacing: 6
                Text {
                    height: 24
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("Try")
                    color: pane.c.muted
                    font.family: pane.t.font; font.pixelSize: Theme.fs(12)
                }
                Repeater {
                    model: ["2x + 3 = 7", "x^2 − 5x + 6 = 0", "x^2 = 2", "x^2 + 2x + 5 = 0", "e^x = 5"]
                    delegate: Rectangle {
                        required property string modelData
                        width: exampleText.implicitWidth + 16
                        height: 24
                        radius: pane.c.itemRadius
                        color: exampleMouse.containsMouse ? pane.c.hover : pane.c.segBg
                        border.width: pane.c.segBorder === "transparent" ? 0 : 1
                        border.color: pane.c.segBorder
                        Text {
                            id: exampleText
                            anchors.centerIn: parent
                            text: modelData
                            color: pane.c.text
                            font.family: pane.t.monoFont; font.pixelSize: Theme.fs(12)
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData
                        MouseArea { id: exampleMouse; anchors.fill: parent; hoverEnabled: true; onClicked: pane.use(modelData) }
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
                        width: col.width
                        height: Math.max(math.implicitHeight, why.implicitHeight) + 12
                        Text {
                            x: 4; y: 6 + (math.implicitHeight - implicitHeight) / 2
                            width: 22
                            text: modelData.n
                            color: pane.c.muted
                            font.family: pane.t.font; font.pixelSize: Theme.fs(12)
                        }
                        Text {
                            id: math
                            x: 36; y: 6
                            width: Math.max(220, col.width * 0.5)
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            text: modelData.math
                            color: pane.c.text
                            font.family: pane.t.monoFont; font.pixelSize: Theme.fs(16)
                        }
                        Text {
                            id: why
                            anchors.left: math.right; anchors.leftMargin: 14
                            anchors.right: parent.right
                            y: 6 + Math.max(0, (Theme.fs(16) - Theme.fs(12)) / 2)
                            wrapMode: Text.Wrap
                            text: modelData.why
                            color: pane.c.muted
                            font.family: pane.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }

            // The answer
            Rectangle {
                visible: !!pane.s.answer && !pane.s.error
                opacity: pane.current ? 1 : 0.5
                width: parent.width
                height: answerCol.implicitHeight + 24
                radius: pane.c.radius
                color: "transparent"
                border.width: 2
                border.color: pane.c.accent
                Column {
                    id: answerCol
                    x: 16; y: 12
                    width: parent.width - 32
                    spacing: 4
                    Text {
                        width: parent.width
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        text: pane.s.answer || ""
                        color: pane.c.text
                        font.family: pane.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
                    }
                    Text {
                        visible: !!pane.s.approx
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: pane.s.approx || ""
                        color: pane.c.muted
                        font.family: pane.t.font; font.pixelSize: Theme.fs(13)
                    }
                }
            }
            Text {
                visible: !!pane.s.error && field.text.trim() !== ""
                width: parent.width
                wrapMode: Text.Wrap
                text: pane.s.error || ""
                color: pane.c.bad
                font.family: pane.t.font; font.pixelSize: Theme.fs(13)
            }
            Text {
                visible: !!pane.s.note && !pane.s.error
                width: parent.width
                wrapMode: Text.Wrap
                lineHeight: 1.3
                text: pane.s.note || ""
                color: pane.c.muted
                font.family: pane.t.font; font.pixelSize: Theme.fs(12)
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                lineHeight: 1.4
                text: qsTr("Steps are shown for linear and quadratic equations, worked out exactly (√2, not 1.414…). Other equations get the solver's answer without steps. Derivatives and integrals go in the worksheet: d/dx x^3, integrate(x^2, 0, 3).")
                color: pane.c.muted
                font.family: pane.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.rightMargin: -12; height: parent.height }
}
