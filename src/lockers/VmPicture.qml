import QtQuick
import Zirah.Ui
import Zirah.Lockers

// A virtual machine's screen, small: the live picture while it runs (QEMU's
// screendump every few seconds), its last screen when stopped (dimmed), or
// a drawn stand-in in its system's colours before it ever ran.
Rectangle {
    id: pic
    property string source: ""             // file URL of the picture
    property string look: "linux"          // win, linux, console, zirah
    property bool dim: false
    property real r: Look.square ? 0 : 6
    radius: r
    clip: true
    color: Look.mono ? Look.paper : "#0B0F14"
    border.width: Look.mono ? 1 : 0
    border.color: Look.ink

    // The stand-in: the board's drawn screens
    readonly property var stand: ({
        win: { a: "#38BDF8", b: "#1E3A8A", rects: [[14, 12, 54, 58, "#F8FAFC"], [14, 12, 54, 7, "#E2E8F0"], [18, 24, 30, 3, "#CBD5E1"], [18, 30, 40, 3, "#CBD5E1"],
                                                     [56, 40, 32, 40, "#FFFFFF"], [0, 92, 100, 8, "#D6E4F5"], [2, 94, 4, 4, "#2563EB"], [8, 94, 4, 4, "#F59E0B"], [14, 94, 4, 4, "#16A34A"]] },
        linux: { a: "#9A3412", b: "#4C1D95", rects: [[0, 0, 100, 5, "#18181B"], [0, 5, 6, 95, "#3F1D2A"], [16, 14, 46, 52, "#FAFAF9"], [16, 14, 46, 7, "#E7E5E4"],
                                                       [29, 25, 6, 8, "#F59E0B"], [38, 25, 6, 8, "#F59E0B"], [47, 25, 6, 8, "#38BDF8"], [48, 42, 42, 42, "#1C1917"], [51, 50, 24, 2.5, "#4ADE80"], [51, 56, 32, 2.5, "#A8A29E"]] },
        console: { a: "#0B0F14", b: "#0B0F14", rects: [[5, 8, 62, 3, "#64748B"], [5, 16, 48, 3, "#64748B"], [5, 24, 70, 3, "#64748B"], [5, 32, 40, 3, "#64748B"], [5, 40, 55, 3, "#64748B"], [5, 48, 12, 3, "#4ADE80"]] },
        zirah: { a: "#E3EBF7", b: "#C7D7F2", rects: [[0, 0, 100, 5, "#F4F7FC"], [22, 14, 56, 56, "#FBFCFE"], [25, 22, 14, 44, "#EEF2F7"], [36, 86, 28, 9, "#E8EEF8"]] }
    })[look] || ({ a: "#1E293B", b: "#1E293B", rects: [] })

    Rectangle {
        anchors.fill: parent
        visible: pic.source === ""
        gradient: Look.mono ? null : grad
        color: Look.mono ? Look.paper : pic.stand.a
        Gradient { id: grad; orientation: Gradient.Vertical; GradientStop { position: 0; color: pic.stand.a } GradientStop { position: 1; color: pic.stand.b } }
        Repeater {
            model: pic.stand.rects
            Rectangle {
                required property var modelData
                required property int index
                x: modelData[0] / 100 * pic.width; y: modelData[1] / 100 * pic.height
                width: modelData[2] / 100 * pic.width; height: Math.max(1, modelData[3] / 100 * pic.height)
                radius: Look.square ? 0 : 1.5
                color: Look.mono ? (index % 3 === 2 ? Look.ink : Look.paper) : modelData[4]
                border.width: Look.mono ? 1 : 0
                border.color: Look.ink
            }
        }
    }
    Image {
        anchors.fill: parent
        visible: pic.source !== ""
        source: pic.source
        cache: false
        asynchronous: true
        fillMode: Image.PreserveAspectCrop
        verticalAlignment: Image.AlignTop   // a text console's lines, a desktop's top bar
        smooth: true
        mipmap: true
    }
    Rectangle {
        anchors.fill: parent
        visible: pic.dim
        color: Look.mono ? "transparent" : Qt.rgba(0.06, 0.09, 0.16, 0.45)
    }
}
