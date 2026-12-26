import QtQuick
import Zirah.Ui
import "Paint.js" as Paint

// Two hands, palms down, with a mark on each finger by fprintd's names
// (canvas board "Fingerprints"): set up (filled, a tick), being picked (a
// ring with a halo), being removed (red), free. With `pickable`, a free or
// set-up finger can be clicked.
Item {
    id: hands
    property bool upright: true        // (the left hand on the left, in every language)
    property var states: ({})          // "right-index-finger": "have" | "pick" | "rm"
    property bool pickable: false
    signal picked(string finger)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property real sc: width / 320
    readonly property real fy: height / 176
    readonly property color fill: c.mono ? "#FFFFFF" : t.dark ? "#3A3A40" : t.style === "unix" ? "#C3C7D2" : t.style === "gray" ? "#EEEEEE" : "#F8FAFC"
    readonly property color line: c.mono ? "#000000" : t.dark ? Qt.rgba(1, 1, 1, 0.35) : (t.style === "unix" || t.style === "gray") ? "#5E6373" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.28)
    readonly property color accent: c.mono ? "#000000" : t.dark ? "#A78BFA" : "#9333EA"
    implicitWidth: 270; implicitHeight: 150

    // The shapes: per hand four fingers, a thumb, then the palm over their roots
    readonly property var parts: {
        const out = []
        for (const left of [true, false]) {
            const mx = (x, w) => left ? x : 320 - x - w
            for (const f of [[22, 66], [45, 46], [68, 36], [91, 46]])
                out.push({ x: mx(f[0], 20), y: f[1], w: 20, h: 122 - f[1], r: 10, rot: 0, ox: 0, oy: 0 })
            const tx = left ? 98 : 320 - 98 - 20
            out.push({ x: tx, y: 88, w: 20, h: 60, r: 10, rot: left ? 36 : -36, ox: 10, oy: 60 })
            out.push({ x: mx(20, 96), y: 96, w: 96, h: 72, r: 26, rot: 0, ox: 0, oy: 0 })
        }
        return out
    }
    readonly property var marks: {
        const out = []
        for (const left of [true, false]) {
            const mx = (x, w) => left ? x : 320 - x - w
            const side = left ? "left-" : "right-"
            const names = ["little", "ring", "middle", "index"]
            const tops = [66, 46, 36, 46], xs = [22, 45, 68, 91]
            for (let i = 0; i < 4; ++i)
                out.push({ id: side + names[i] + "-finger", x: (mx(xs[i], 20) + 10) * sc, y: (tops[i] + 11) * fy })
            const tx = left ? 98 : 320 - 98 - 20, a = (left ? 36 : -36) * Math.PI / 180
            const px = (tx + 10) * sc, py = (88 + 60) * fy, L = (60 - 11) * fy
            out.push({ id: side + "thumb", x: px + L * Math.sin(a), y: py - L * Math.cos(a) })
        }
        return out
    }

    Repeater {
        model: hands.parts
        delegate: Rectangle {
            required property var modelData
            x: modelData.x * hands.sc; y: modelData.y * hands.fy
            width: modelData.w * hands.sc; height: modelData.h * hands.fy
            radius: hands.c.square ? 2 : modelData.r * hands.sc
            color: hands.fill
            border.width: hands.c.mono ? 1.5 : 1.2
            border.color: hands.line
            transform: Rotation { origin.x: modelData.ox * hands.sc; origin.y: modelData.oy * hands.fy; angle: modelData.rot }
            antialiasing: true
        }
    }
    Repeater {
        model: hands.marks
        delegate: Item {
            id: mark
            required property var modelData
            readonly property string st: hands.states[modelData.id] || "free"
            readonly property color bad: hands.c.mono ? "#000000" : hands.c.bad
            x: modelData.x - 12; y: modelData.y - 12
            width: 24; height: 24
            // The halo of the finger being picked or removed
            Rectangle {
                anchors.centerIn: parent
                width: 24; height: 24; radius: 12
                visible: mark.st === "pick" || mark.st === "rm"
                color: mark.st === "rm" ? Paint.alpha(mark.bad, 0.22) : Paint.alpha(hands.accent, 0.28)
            }
            Rectangle {
                anchors.centerIn: parent
                width: 16; height: 16; radius: 8
                color: mark.st === "have" ? hands.accent : mark.st === "rm" ? mark.bad : (markMouse.containsMouse && hands.pickable ? Paint.alpha(hands.accent, 0.2) : "transparent")
                border.width: mark.st === "free" && !(markMouse.containsMouse && hands.pickable) ? 0 : 1.5
                border.color: mark.st === "rm" ? mark.bad : hands.accent
                PathIcon {
                    anchors.centerIn: parent
                    visible: mark.st === "have" || mark.st === "rm"
                    size: 11; lineWidth: 2.6
                    path: mark.st === "rm" ? "M7 7l10 10 M17 7L7 17" : "M5 12.5l4.5 4.5L19 7.5"
                    color: hands.c.mono ? "#FFFFFF" : "#FFFFFF"
                }
            }
            MouseArea {
                id: markMouse
                anchors.fill: parent
                enabled: hands.pickable
                hoverEnabled: true
                cursorShape: hands.pickable ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: hands.picked(mark.modelData.id)
            }
            Accessible.role: hands.pickable ? Accessible.Button : Accessible.Graphic
            Accessible.name: Fingers.fingerLabel(modelData.id) + (mark.st === "have" ? qsTr(", set up") : "")
            // Which finger (and whether it's set up), also when there's nothing to pick
            HoverHandler { id: markHover }
            HoverTip { target: mark; hovered: markHover.hovered; text: Fingers.fingerLabel(mark.modelData.id) + (mark.st === "have" ? qsTr(", set up") : "") }
        }
    }
}
