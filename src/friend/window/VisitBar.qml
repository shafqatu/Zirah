import QtQuick
import Zirah.Ui

// A visit as a bar: when the friend pointed, when they had the mouse and when
// it was paused, with the times under it (afterwards in the window, and in
// Security Center › Help from a friend).
Column {
    id: view
    property var visit: ({})
    spacing: 12
    Item {
        id: bar
        width: parent.width; height: 38
        Repeater {
            model: view.visit.spans ?? []
            delegate: Item {
                id: span
                required property var modelData
                readonly property bool paused: modelData.kind === "pause"
                readonly property bool used: modelData.kind === "use"
                readonly property string words: used ? qsTr("Used your mouse") : paused ? qsTr("Paused") : qsTr("Pointed")
                x: Math.round(bar.width * modelData.from); width: Math.max(2, Math.round(bar.width * modelData.to) - x); height: bar.height
                Accessible.role: Accessible.StaticText
                Accessible.name: words
                Rectangle {
                    visible: !span.paused
                    anchors.fill: parent
                    color: span.used ? FriendLook.samFill : FriendLook.hue(FriendLook.teal).faint
                    border.width: FriendLook.mono ? 1 : 0; border.color: FriendLook.ink
                }
                ArtPath { visible: span.paused; d: "M0.75 0.75H" + (span.width - 0.75) + "V" + (span.height - 0.75) + "H0.75Z"; stroke: FriendLook.dashed; line: 1.5; dash: [4, 3.5]; flat: true }
                Text {
                    visible: !span.paused && implicitWidth + 12 <= span.width
                    anchors.centerIn: parent
                    text: span.words
                    color: span.used ? FriendLook.onFill : FriendLook.samInk
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    Accessible.ignored: true
                }
            }
        }
    }
    // The times under it; what stands too close goes a line lower, so they read downwards
    Item {
        id: times
        FontMetrics { id: size; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
        // As tall as these very words: Nastaliq's lines are taller than the font's own
        Text { id: line; visible: false; text: (view.visit.marks ?? []).map((m) => m.text).join(" "); textFormat: Text.PlainText; maximumLineCount: 1; font: size.font }
        readonly property real step: Math.max(size.height, line.implicitHeight)
        readonly property var placed: {
            const marks = view.visit.marks ?? [], W = bar.width, gap = 12, ends = [0, 0, 0]
            if (!marks.length || W < 50) return []
            let out = []
            for (let i = 0; i < marks.length; ++i) {
                const w = Math.ceil(size.advanceWidth(marks[i].text)), x = Math.round(Math.max(0, Math.min(marks[i].at * W, W - w)))
                let row = ends.findIndex((end) => x >= end)
                if (row < 0) {
                    if (i < marks.length - 1) continue
                    // No room left, and how it ended is always said: in place of the one before
                    row = 2
                    out = out.filter((p) => p.row !== 2 || p.end <= x)
                }
                ends[row] = x + w + gap
                out.push({ at: x, row: row, text: marks[i].text, end: ends[row] })
            }
            return out
        }
        width: parent.width
        height: step * placed.reduce((most, p) => Math.max(most, p.row + 1), 1)
        Repeater {
            model: times.placed
            delegate: Text {
                required property var modelData
                x: modelData.at; y: modelData.row * times.step
                text: modelData.text; textFormat: Text.PlainText
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }
}
