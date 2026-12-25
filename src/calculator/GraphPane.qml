import QtQuick
import Zirah.Ui
import Zirah.Calculator
import "Palette.js" as Palette
import "Look.js" as Look

// Graph, on the computer's LCD: every worksheet function that can be drawn,
// in the LCD's ink (or its chosen line colour), over a dotted grid you drag
// and zoom. Above it the values under the pointer; under it what is worked
// out for the part in view: roots, crossings, the highest and lowest points.
Item {
    id: pane
    readonly property var t: Theme.t
    readonly property color ink: Look.ink(t)
    readonly property bool mono: t.style === "mono"
    readonly property string family: Look.lcdFont
    readonly property var drawn: Calc.functions.filter(f => f.drawable)
    property alias plot: plot
    function faint(k) { return Qt.rgba(ink.r, ink.g, ink.b, k) }
    function chosen(name) { return Calc.sheetColours[name] || "" }
    function colourWord(name) {
        return ({ red: qsTr("red"), blue: qsTr("blue"), green: qsTr("green"), orange: qsTr("orange", "colour"), purple: qsTr("purple") })[name] || name
    }

    Item {
        id: header
        width: parent.width
        // (The names of the lines go under the title when they don't fit beside
        // it: Finnish at Larger text ran them over GRAPH, 25 Dec 2026)
        readonly property bool twoRows: title.implicitWidth + legend.width + reset.width + 2 * 18 > width
        height: twoRows ? 26 + 24 : 26
        PaneTitle { id: title; y: Math.round((26 - height) / 2); word: qsTr("Graph") }
        Row {
            id: legend
            x: header.twoRows ? 0 : reset.x - 18 - width
            y: header.twoRows ? 26 + Math.round((24 - height) / 2) : Math.round((26 - height) / 2)
            spacing: 18
            Repeater {
                model: pane.drawn
                delegate: Row {
                    id: legendItem
                    required property var modelData
                    readonly property int style: Palette.dash(modelData.colour, pane.chosen(modelData.name), pane.mono)
                    readonly property color lineInk: Palette.color(modelData.colour, pane.chosen(modelData.name), pane.ink, pane.mono)
                    spacing: 6
                    Accessible.role: Accessible.StaticText
                    Accessible.name: modelData.name + "(" + modelData.param + ")"
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: legendItem.style === 0 ? 0 : 3
                        Repeater {
                            model: legendItem.style === 0 ? 1 : (legendItem.style === 1 ? 3 : 6)
                            delegate: Rectangle { width: legendItem.style === 0 ? 22 : (legendItem.style === 1 ? 6 : 2); height: 3; color: legendItem.lineInk }
                        }
                    }
                    Text {
                        // (and its colour's word, when it has one: "g(x) red")
                        readonly property string colour: pane.mono ? "" : pane.chosen(modelData.name)
                        text: modelData.name + "(" + modelData.param + ")" + (colour !== "" ? " " + pane.colourWord(colour) : "")
                        color: pane.ink
                        font.family: pane.family; font.pixelSize: Theme.fs(14)
                    }
                }
            }
        }
        LcdButton {
            id: reset
            property string command: "resetGraph"
            anchors.right: parent.right
            y: Math.round((26 - height) / 2)
            text: " " + qsTr("Reset view") + " "
            name: qsTr("Reset view")
            onClicked: plot.resetView()
        }
    }

    Item {
        id: frame
        anchors.top: header.bottom; anchors.topMargin: 8
        anchors.bottom: factsArea.top; anchors.bottomMargin: 8
        width: parent.width
        clip: true

        Plot {
            id: plot
            anchors.fill: parent
            functions: pane.drawn.map(f => ({ name: f.name, color: Palette.color(f.colour, pane.chosen(f.name), pane.ink, pane.mono),
                                              dash: Palette.dash(f.colour, pane.chosen(f.name), pane.mono) }))
            gridColor: pane.faint(0.38)
            gridStyle: 2
            axisColor: pane.faint(0.9)
            labelColor: pane.faint(0.8)
            inkColor: pane.ink
            noColour: pane.mono
            markFill: Look.glass(pane.t)
            fontFamily: pane.family
            fontSize: Theme.fs(13)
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

        // What's under the pointer, written in the corner as the LCD would
        Text {
            visible: plot.hoverPx >= 0 && plot.trace.length > 0 && !drag.pressed
            anchors.right: parent.right; anchors.rightMargin: 4
            y: 6
            text: "x " + plot.traceX + plot.trace.map(p => "   " + p.name + " " + p.value).join("")
            color: pane.ink
            font.family: pane.family; font.pixelSize: Theme.fs(14)
        }
        // Nothing to draw: the words go in the largest of the four parts the axes
        // cut the graph into, clear of the axes and their numbers (they were
        // written across the x axis, 24 Dec 2026), on a patch of the LCD's glass
        FontMetrics { id: tickType; font.family: pane.family; font.pixelSize: Theme.fs(13) }
        Item {
            id: emptySpot
            visible: pane.drawn.length === 0
            // Where Plot draws the axes and their numbers (plot.cpp, "Axes with their ticks")
            readonly property real ax: (0 - plot.xMin) / (plot.xMax - plot.xMin) * plot.width
            readonly property real ay: (1 - (0 - plot.yMin) / (plot.yMax - plot.yMin)) * plot.height
            readonly property real labelX: Math.max(4, Math.min(ax + 8, plot.width - 60))
            readonly property real labelY: Math.max(3, Math.min(ay + 7, plot.height - tickType.height - 3))
            readonly property rect spot: {
                const w = plot.width, h = plot.height, gap = 8
                const cols = [[0, Math.min(ax, labelX) - gap], [Math.max(ax, labelX + tickType.advanceWidth("−0.00")) + gap, w]]
                const rows = [[0, Math.min(ay, labelY) - gap], [Math.max(ay, labelY + tickType.height) + gap, h]]
                let best = Qt.rect(0, 0, w, h), most = -1
                for (const r of rows)
                    for (const c of cols) {
                        const cw = c[1] - c[0], rh = r[1] - r[0]
                        if (cw > 0 && rh > 0 && cw * rh > most) { most = cw * rh; best = Qt.rect(c[0], r[0], cw, rh) }
                    }
                return best
            }
            x: spot.x; y: spot.y; width: spot.width; height: spot.height
            Rectangle {
                anchors.centerIn: emptyNote
                width: emptyNote.width + 24; height: emptyNote.height + 16
                radius: 4
                color: Look.glass(pane.t)
            }
            Text {
                id: emptyNote
                anchors.centerIn: parent
                width: Math.max(140, Math.min(parent.width - 48, 380))
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                lineHeight: 1.3
                text: Calc.functions.length ? qsTr("These functions can't be drawn. The worksheet says why.")
                                            : qsTr("Define a function in the worksheet to draw it here, for example\nf(x) = x^2 − 2")
                color: pane.ink
                font.family: pane.family; font.pixelSize: Theme.fs(14)
            }
        }
    }

    // What's worked out for the part in view, in two columns
    Item {
        id: factsArea
        anchors.bottom: parent.bottom
        width: parent.width
        height: pane.drawn.length ? factsGrid.height + hint.height + 18 : 0
        visible: pane.drawn.length > 0
        Rectangle { width: parent.width; height: 1; color: pane.faint(0.4) }
        Grid {
            id: factsGrid
            y: 10
            width: parent.width
            columns: 2
            columnSpacing: 30; rowSpacing: 5
            Repeater {
                model: plot.facts
                delegate: Text {
                    required property var modelData
                    width: (factsGrid.width - factsGrid.columnSpacing) / 2
                    // (two lines for a long list of roots, and only then cut)
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    text: modelData.label + (modelData.label.endsWith("=") ? " " : ": ") + modelData.value
                    color: pane.ink
                    font.family: pane.family; font.pixelSize: Theme.fs(13)
                }
            }
        }
        // (on as many lines as it needs: at 1040 wide it was cut at "double-click
        // to r…", 25 Dec 2026, and German and Finnish are longer still)
        Text {
            id: hint
            anchors.bottom: parent.bottom
            width: parent.width
            wrapMode: Text.WordWrap
            text: qsTr("Worked out for the part in view. Drag to move, scroll to zoom, double-click to reset.")
            color: pane.faint(0.55)
            font.family: pane.family; font.pixelSize: Theme.fs(12)
        }
    }
}
