import QtQuick
import Zirah.Ui

// A small picture of a Windows program's window for Software's Windows apps:
// in Zirah's frame (the theme's own title bar and buttons, as Zirah draws
// every app's) or in the frame it brings itself. Inside, a hint of the
// program: text with line numbers, a list of files, a terminal, a pixel game,
// a picture being painted. Drawn, not typed: at this size words are only lines.
Item {
    id: wf
    property bool zirah: true
    property string title: ""
    property string iconSource: ""
    property string appKey: title
    property string kind: "text"        // text | list | terminal | game | paint
    property bool active: true
    property bool shadow: true
    property real soft: 0               // 0–1: how blurred (a program blown up to twice its size)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    readonly property real bar: Math.max(9, Math.round(height * 0.14))
    readonly property real r: zirah && !c.square ? Math.min(7, Math.max(3, Math.round(width / 28))) : 0
    // The program's own colours (they don't follow the theme), black and white in Mono
    readonly property color paper: "#FFFFFF"
    readonly property color chrome: mono ? "#FFFFFF" : "#F3F3F3"
    readonly property color ink: mono ? "#000000" : "#1F2937"
    readonly property color faint: mono ? "#000000" : "#CBD5E1"

    Rectangle {
        visible: wf.shadow && !wf.mono && !wf.c.square
        x: 2; y: 3; width: parent.width; height: parent.height
        radius: wf.r
        color: Qt.rgba(0, 0, 0, wf.t.dark ? 0.35 : 0.14)
    }
    Rectangle {
        id: body
        anchors.fill: parent
        radius: wf.r
        clip: true
        color: wf.paper
        border.width: 1
        border.color: wf.mono ? "#000000" : wf.zirah ? Qt.rgba(0, 0, 0, 0.18) : (wf.active ? "#0078D4" : "#9CA3AF")

        // ---- the title bar ----
        // Zirah's: the theme's window colour, its title in the middle, its buttons on the right
        Rectangle {
            id: zirahBar
            visible: wf.zirah
            width: parent.width; height: wf.bar
            radius: wf.r
            color: wf.mono ? "#FFFFFF" : wf.t.winSolid
            gradient: graded && !wf.mono ? barGradient : null
            readonly property bool graded: !!wf.t.winGrad && wf.t.winGrad.length > 1
            Gradient { id: barGradient
                       GradientStop { position: 0; color: zirahBar.graded ? wf.t.winGrad[0] : "transparent" }
                       GradientStop { position: 1; color: zirahBar.graded ? wf.t.winGrad[wf.t.winGrad.length - 1] : "transparent" } }
            Rectangle { y: parent.height - wf.r; width: parent.width; height: wf.r; color: parent.color; visible: wf.r > 0 && !(zirahBar.graded && !wf.mono) }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: wf.mono ? "#000000" : Qt.rgba(0, 0, 0, 0.12) }
            Text {
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.width - 2 * buttons.width - 12)
                elide: Text.ElideRight
                text: wf.title
                visible: wf.bar >= 12
                color: wf.mono ? "#000000" : wf.t.winText
                font.family: wf.t.font; font.pixelSize: Math.max(7, Math.round(wf.bar * 0.52)); font.weight: Font.DemiBold
            }
            Row {
                id: buttons
                anchors.right: parent.right; anchors.rightMargin: Math.round(wf.bar * 0.35)
                anchors.verticalCenter: parent.verticalCenter
                readonly property real s: Math.max(4, Math.round(wf.bar * 0.42))
                spacing: Math.max(2, Math.round(s * 0.45))
                Repeater {
                    model: 3
                    Rectangle {
                        width: buttons.s; height: buttons.s
                        radius: wf.t.wbShape === "circle" ? width / 2 : wf.t.wbShape === "rounded" ? Math.min(2, width / 3) : 0
                        readonly property var fill: wf.active ? wf.t.wbFill : wf.t.wbFillOff
                        color: wf.mono ? "#FFFFFF" : fill[fill.length > 2 ? 1 : 0]
                        border.width: wf.mono || (wf.t.wbBorder && wf.t.wbBorder !== "transparent") ? 1 : 0
                        border.color: wf.mono ? "#000000" : (wf.t.wbBorder || "transparent")
                    }
                }
            }
        }
        // Its own: white, its icon and title on the left, minimise, maximise and close on the right
        Item {
            visible: !wf.zirah
            width: parent.width; height: wf.bar
            Rectangle { anchors.fill: parent; color: "#FFFFFF" }
            WinIcon {
                id: ownIcon
                x: Math.round(wf.bar * 0.3); anchors.verticalCenter: parent.verticalCenter
                size: Math.max(6, Math.round(wf.bar * 0.6))
                source: wf.iconSource; name: wf.title; key: wf.appKey
            }
            Text {
                anchors.left: ownIcon.right; anchors.leftMargin: 3
                anchors.verticalCenter: parent.verticalCenter
                visible: wf.bar >= 12
                width: parent.width - x - 3 * wf.bar
                elide: Text.ElideRight
                text: wf.title
                color: "#111111"
                font.family: wf.t.font; font.pixelSize: Math.max(7, Math.round(wf.bar * 0.5))
            }
            Row {
                anchors.right: parent.right
                height: parent.height
                Repeater {
                    model: ["min", "max", "close"]
                    Item {
                        required property string modelData
                        width: Math.round(wf.bar * 1.15); height: parent.height
                        Rectangle {   // —
                            visible: parent.modelData === "min"
                            anchors.centerIn: parent; width: wf.bar * 0.36; height: 1; color: "#111111"
                        }
                        Rectangle {   // ▢
                            visible: parent.modelData === "max"
                            anchors.centerIn: parent; width: wf.bar * 0.32; height: width
                            color: "transparent"; border.width: 1; border.color: "#111111"
                        }
                        Repeater {    // ✕
                            model: parent.modelData === "close" ? [45, -45] : []
                            Rectangle { required property int modelData; anchors.centerIn: parent; width: wf.bar * 0.44; height: 1; color: "#111111"; rotation: modelData; antialiasing: true }
                        }
                    }
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: wf.mono ? "#000000" : "#E5E7EB" }
        }

        // ---- the program ----
        Item {
            id: inside
            y: wf.bar; width: parent.width; height: parent.height - wf.bar
            readonly property real u: Math.max(2, Math.round(height / 16))     // one "line"
            layer.enabled: wf.soft > 0
            layer.smooth: true
            layer.textureSize: Qt.size(Math.max(1, width / (1 + wf.soft * 1.6)), Math.max(1, height / (1 + wf.soft * 1.6)))
            Rectangle { anchors.fill: parent; color: wf.paper }

            // Its menu bar: File Edit View … as short grey words
            Rectangle {
                id: menu
                visible: wf.kind !== "game"
                width: parent.width; height: inside.u * 2
                color: wf.chrome
                Row {
                    x: inside.u; anchors.verticalCenter: parent.verticalCenter
                    spacing: inside.u * 1.2
                    Repeater {
                        model: [3, 3.4, 3, 4, 2.6]
                        Rectangle { required property real modelData; width: inside.u * modelData; height: Math.max(1, inside.u * 0.55); radius: height / 2; color: wf.mono ? "#000000" : "#6B7280" }
                    }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: wf.mono ? "#000000" : "#E5E7EB" }
            }

            // Text: a gutter of line numbers and lines of code in a few colours
            Item {
                visible: wf.kind === "text"
                y: menu.height; width: parent.width; height: parent.height - menu.height
                Rectangle { width: inside.u * 2.6; height: parent.height; color: wf.mono ? "#FFFFFF" : "#F1F5F9"
                            Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: wf.mono ? "#000000" : "#E2E8F0" } }
                Column {
                    x: inside.u * 0.7; y: inside.u * 0.6
                    spacing: inside.u * 0.55
                    Repeater {
                        model: 12
                        Rectangle { width: inside.u * 1.1; height: Math.max(1, inside.u * 0.5); color: wf.mono ? "#000000" : "#94A3B8" }
                    }
                }
                Column {
                    x: inside.u * 3.4; y: inside.u * 0.6
                    spacing: inside.u * 0.55
                    Repeater {
                        model: [[2, 6, "#7C3AED", 5, "#0F172A"], [4, 9, "#0F172A", 0, ""], [4, 4, "#2563EB", 7, "#059669"], [6, 11, "#0F172A", 0, ""],
                                [4, 3, "#DC2626", 0, ""], [2, 1, "#0F172A", 0, ""], [0, 0, "", 0, ""], [2, 7, "#7C3AED", 6, "#0F172A"],
                                [4, 12, "#0F172A", 0, ""], [4, 5, "#2563EB", 4, "#059669"], [2, 1, "#0F172A", 0, ""], [0, 0, "", 0, ""]]
                        Row {
                            required property var modelData
                            x: inside.u * modelData[0] * 0.5
                            height: Math.max(1, inside.u * 0.5)
                            spacing: inside.u * 0.6
                            Rectangle { width: inside.u * modelData[1]; height: parent.height; color: wf.mono ? "#000000" : modelData[2] || "transparent"; visible: modelData[1] > 0 }
                            Rectangle { width: inside.u * modelData[3]; height: parent.height; color: wf.mono ? "#000000" : modelData[4] || "transparent"; visible: modelData[3] > 0 }
                        }
                    }
                }
            }

            // A list of files: a toolbar of big buttons, then rows with folder marks
            Item {
                visible: wf.kind === "list"
                y: menu.height; width: parent.width; height: parent.height - menu.height
                Row {
                    x: inside.u; y: inside.u * 0.6
                    spacing: inside.u * 0.9
                    Repeater {
                        model: ["#16A34A", "#DC2626", "#2563EB", "#2563EB", "#64748B", "#64748B"]
                        Rectangle { required property string modelData; width: inside.u * 2.2; height: inside.u * 2.2; radius: wf.mono ? 0 : 2
                                    color: wf.mono ? "#FFFFFF" : modelData; border.width: wf.mono ? 1 : 0; border.color: "#000000"; opacity: wf.mono ? 1 : 0.85 }
                    }
                }
                Column {
                    x: inside.u; y: inside.u * 3.6
                    width: parent.width - 2 * inside.u
                    spacing: inside.u * 0.5
                    Repeater {
                        model: [9, 7, 11, 6, 8, 10]
                        Row {
                            required property int index
                            required property int modelData
                            spacing: inside.u * 0.6
                            height: inside.u * 1.1
                            Rectangle { width: inside.u * 1.3; height: inside.u * 1.05; radius: wf.mono ? 0 : 1; color: wf.mono ? "#FFFFFF" : (index < 2 ? "#F59E0B" : "#94A3B8"); border.width: wf.mono ? 1 : 0; border.color: "#000000" }
                            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: inside.u * modelData; height: Math.max(1, inside.u * 0.5); color: wf.ink; opacity: wf.mono ? 1 : 0.65 }
                        }
                    }
                }
            }

            // A terminal: black, green and white lines
            Rectangle {
                visible: wf.kind === "terminal"
                y: menu.height; width: parent.width; height: parent.height - menu.height
                color: wf.mono ? "#FFFFFF" : "#0B0F14"
                border.width: wf.mono ? 1 : 0; border.color: "#000000"
                Column {
                    x: inside.u; y: inside.u
                    spacing: inside.u * 0.6
                    Repeater {
                        model: [[10, "#4ADE80"], [14, "#E5E7EB"], [7, "#E5E7EB"], [12, "#4ADE80"], [3, "#E5E7EB"]]
                        Rectangle { required property var modelData; width: inside.u * modelData[0]; height: Math.max(1, inside.u * 0.55); color: wf.mono ? "#000000" : modelData[1] }
                    }
                }
            }

            // A game: a sky, hills, a little hero (pixels, so it's an old one)
            Item {
                visible: wf.kind === "game"
                anchors.fill: parent
                Rectangle { anchors.fill: parent; color: wf.mono ? "#FFFFFF" : "#1E3A5F" }
                Repeater {
                    model: [[0.1, 0.2], [0.35, 0.12], [0.62, 0.25], [0.85, 0.1], [0.5, 0.33]]
                    Rectangle { required property var modelData; x: inside.width * modelData[0]; y: inside.height * modelData[1]; width: inside.u * 0.5; height: width; color: wf.mono ? "#000000" : "#FDE68A" }
                }
                Rectangle { y: parent.height * 0.68; width: parent.width; height: parent.height * 0.32; color: wf.mono ? "#FFFFFF" : "#65A30D"; border.width: wf.mono ? 1 : 0; border.color: "#000000" }
                Rectangle { x: parent.width * 0.55; y: parent.height * 0.52; width: parent.width * 0.3; height: parent.height * 0.18; color: wf.mono ? "#000000" : "#4D7C0F" }
                Grid {
                    x: parent.width * 0.22; y: parent.height * 0.68 - height
                    columns: 3
                    Repeater {
                        model: [0, 1, 0, 1, 1, 1, 1, 0, 1]
                        Rectangle { required property int modelData; width: inside.u * 0.9; height: width; color: modelData ? (wf.mono ? "#000000" : "#F43F5E") : "transparent" }
                    }
                }
            }

            // Painting: tools on the left, a picture in the middle, colours on the right
            Item {
                visible: wf.kind === "paint"
                y: menu.height; width: parent.width; height: parent.height - menu.height
                Rectangle { anchors.fill: parent; color: wf.mono ? "#FFFFFF" : "#E2E8F0" }
                Column {
                    x: inside.u * 0.6; y: inside.u * 0.6
                    spacing: inside.u * 0.5
                    Repeater { model: 5; Rectangle { width: inside.u * 1.6; height: width; radius: wf.mono ? 0 : 2; color: wf.mono ? "#FFFFFF" : "#94A3B8"; border.width: wf.mono ? 1 : 0; border.color: "#000000" } }
                }
                Rectangle {
                    x: inside.u * 3; y: inside.u * 0.9
                    width: parent.width - inside.u * 7; height: parent.height - inside.u * 1.8
                    color: "#FFFFFF"
                    border.width: 1; border.color: wf.mono ? "#000000" : "#CBD5E1"
                    clip: true
                    Rectangle { x: parent.width * 0.12; y: parent.height * 0.18; width: parent.width * 0.42; height: width; radius: width / 2; color: wf.mono ? "#000000" : "#F59E0B" }
                    Rectangle { x: parent.width * 0.4; y: parent.height * 0.45; width: parent.width * 0.55; height: parent.height * 0.5; color: wf.mono ? "#FFFFFF" : "#38BDF8"; border.width: wf.mono ? 1 : 0; border.color: "#000000"; rotation: -8 }
                }
                Column {
                    anchors.right: parent.right; anchors.rightMargin: inside.u * 0.6; y: inside.u * 0.6
                    spacing: inside.u * 0.4
                    Repeater { model: ["#DC2626", "#F59E0B", "#16A34A", "#2563EB", "#7C3AED"]
                               Rectangle { required property string modelData; width: inside.u * 1.6; height: inside.u * 1.2; color: wf.mono ? "#FFFFFF" : modelData; border.width: wf.mono ? 1 : 0; border.color: "#000000" } }
                }
            }
        }
    }
    Accessible.ignored: true
}
