import QtQuick
import Zirah.Ui
import Zirah.Calculator
import "Palette.js" as Palette

// Graph: every worksheet function that can be drawn, over a grid you drag
// and zoom. Under it, what is worked out for the part in view: roots,
// crossings, and the highest and lowest points.
Item {
    id: pane
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var drawn: Calc.functions.filter(f => f.drawable)
    property alias plot: plot

    Item {
        id: header
        width: parent.width
        height: 30
        PaneTitle { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Graph") }
        Row {
            anchors.right: reset.left; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 14
            Repeater {
                model: pane.drawn
                delegate: Row {
                    id: legendItem
                    required property var modelData
                    readonly property int colour: modelData.colour
                    spacing: 6
                    Item {
                        width: 14; height: legendText.height
                        Row {
                            id: legendLine
                            anchors.verticalCenter: parent.verticalCenter
                            readonly property int style: Palette.dash(legendItem.colour)
                            spacing: style === 0 ? 0 : 2
                            Repeater {
                                model: legendLine.style === 0 ? 1 : (legendLine.style === 1 ? 2 : 4)
                                delegate: Rectangle {
                                    width: legendLine.style === 0 ? 14 : (legendLine.style === 1 ? 6 : 2); height: 3
                                    color: Palette.color(legendItem.colour, pane.c, pane.t)
                                }
                            }
                        }
                    }
                    Text {
                        id: legendText
                        text: modelData.name + "(" + modelData.param + ")"
                        color: pane.c.text
                        font.family: pane.t.monoFont; font.pixelSize: Theme.fs(12)
                    }
                }
            }
        }
        PushButton {
            id: reset
            property string command: "resetGraph"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            implicitHeight: 26; fontSize: 12
            text: qsTr("Reset view")
            onClicked: plot.resetView()
        }
    }

    Rectangle {
        id: frame
        anchors.top: header.bottom; anchors.topMargin: 10
        anchors.bottom: facts.top; anchors.bottomMargin: 12
        width: parent.width
        radius: pane.c.itemRadius
        color: pane.c.fieldBg
        border.width: 1
        border.color: pane.c.divider
        clip: true

        Plot {
            id: plot
            anchors.fill: parent
            anchors.margins: 1
            functions: pane.drawn.map(f => ({ name: f.name, color: Palette.color(f.colour, pane.c, pane.t), dash: Palette.dash(f.colour) }))
            // Lighter than the dividers in the classic themes; dotted black in Mono
            gridColor: pane.c.mono ? Theme.t.cText : (pane.t.style === "unix" || pane.t.style === "gray"
                                                  ? Qt.rgba(Qt.color(pane.c.divider).r, Qt.color(pane.c.divider).g, Qt.color(pane.c.divider).b, 0.4)
                                                  : pane.c.divider)
            gridDotted: pane.c.mono
            axisColor: pane.c.muted
            labelColor: pane.c.muted
            markFill: pane.c.fieldBg
            fontFamily: pane.t.font
            fontSize: Theme.fs(11)
            Accessible.role: Accessible.Graphic
            Accessible.name: pane.drawn.length ? qsTr("Graph of %1").arg(pane.drawn.map(f => f.name).join(", ")) : qsTr("Empty graph")
        }
        MouseArea {
            id: drag
            anchors.fill: plot
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.CrossCursor
            property point last
            onPressed: (e) => last = Qt.point(e.x, e.y)
            onPositionChanged: (e) => {
                if (pressed) {
                    plot.pan(e.x - last.x, e.y - last.y)
                    last = Qt.point(e.x, e.y)
                }
                plot.hoverPx = e.x
            }
            onExited: plot.hoverPx = -1
            onDoubleClicked: plot.resetView()
        }
        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            id: wheel
            target: null
            onWheel: (e) => {
                const steps = e.angleDelta.y !== 0 ? e.angleDelta.y : e.pixelDelta.y * 2
                plot.zoomAt(wheel.point.position.x - plot.x, wheel.point.position.y - plot.y, Math.pow(1.0016, -steps))
            }
        }

        // What's under the pointer
        Rectangle {
            id: tip
            visible: plot.hoverPx >= 0 && plot.trace.length > 0 && !drag.pressed
            readonly property real wanted: plot.hoverPx + 14
            x: Math.max(6, wanted + width > frame.width - 6 ? plot.hoverPx - width - 14 : wanted)
            y: 10
            width: tipText.implicitWidth + 16
            height: tipText.implicitHeight + 8
            radius: pane.c.itemRadius
            color: pane.c.text
            Text {
                id: tipText
                anchors.centerIn: parent
                text: "x = " + plot.traceX + plot.trace.map(p => "   " + p.name + " = " + p.value).join("")
                color: pane.c.bg
                font.family: pane.t.monoFont; font.pixelSize: Theme.fs(11)
            }
        }
        Text {
            visible: pane.drawn.length === 0
            anchors.centerIn: parent
            width: Math.min(parent.width - 60, 360)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            lineHeight: 1.3
            text: Calc.functions.length ? qsTr("These functions can't be drawn. The worksheet says why.")
                                        : qsTr("Define a function in the worksheet to draw it here, for example\nf(x) = x^2 − 2")
            color: pane.c.muted
            font.family: pane.t.font; font.pixelSize: Theme.fs(13)
        }
    }

    Flow {
        id: facts
        anchors.bottom: hint.top; anchors.bottomMargin: 10
        width: parent.width
        spacing: 8
        Repeater {
            model: plot.facts
            delegate: Rectangle {
                required property var modelData
                width: factRow.implicitWidth + 20
                height: factRow.implicitHeight + 12
                radius: pane.c.itemRadius
                color: pane.c.card
                border.width: 1
                border.color: pane.c.cardBorder
                Row {
                    id: factRow
                    anchors.centerIn: parent
                    spacing: 6
                    Text { text: modelData.label; color: pane.c.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(12) }
                    Text { text: modelData.value; color: pane.c.text; font.family: pane.t.monoFont; font.pixelSize: Theme.fs(12) }
                }
            }
        }
    }
    Text {
        id: hint
        anchors.bottom: parent.bottom
        width: parent.width
        elide: Text.ElideRight
        text: pane.drawn.length ? qsTr("Worked out for the part in view. Drag to move, scroll to zoom, double-click to reset.") : " "
        color: pane.c.muted
        font.family: pane.t.font; font.pixelSize: Theme.fs(12)
    }
}
