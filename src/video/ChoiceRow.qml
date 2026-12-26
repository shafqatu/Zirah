import QtQuick
import Zirah.Ui
import Zirah.Video

// A row of choices filling the panel's width, one picked (Bottom · Higher ·
// Top, 0° · 90° …). options: [{label, value}] or strings.
Row {
    id: cr
    property var options: []
    property var current
    property real itemHeight: 28
    property bool multi: false          // each one on or off by itself (`current` is then a list)
    property real fontSize: options.length > 4 ? 11 : 12
    signal picked(var value)
    width: parent ? parent.width : 200
    spacing: allFit ? 5 : 3
    // Equal shares while every word fits in one. When one doesn't (Fill in
    // French or German), short words keep the room they need and long ones
    // share what's left, their letters a little smaller before any is cut.
    readonly property real share: (width - 5 * Math.max(0, options.length - 1)) / Math.max(1, options.length)
    readonly property real room: width - 3 * Math.max(0, options.length - 1)    // when they don't all fit
    readonly property var needs: {
        const list = []
        for (let i = 0; i < chips.count; ++i) list.push(chips.itemAt(i) ? chips.itemAt(i).need : 0)
        return list
    }
    readonly property real allNeed: needs.reduce((a, b) => a + b, 0)
    readonly property bool allFit: needs.every((n) => n <= share)
    // the most any one chip gets when they don't all fit
    readonly property real cap: {
        const sorted = needs.slice().sort((a, b) => a - b)
        let left = room
        for (let i = 0; i < sorted.length; ++i) {
            const even = left / (sorted.length - i)
            if (sorted[i] > even) return even
            left -= sorted[i]
        }
        return room
    }
    function widthFor(need) {
        if (allFit || allNeed <= 0) return share
        return allNeed <= room ? need + (room - allNeed) / Math.max(1, options.length) : Math.min(need, cap)
    }
    Repeater {
        id: chips
        model: cr.options
        delegate: Rectangle {
            id: chip
            required property var modelData
            readonly property var value: typeof modelData === "string" ? modelData : modelData.value
            readonly property string label: typeof modelData === "string" ? modelData : modelData.label
            readonly property bool on: cr.multi ? (cr.current || []).indexOf(value) >= 0 : value === cr.current
            readonly property real need: wordsWidth.advanceWidth + 8
            TextMetrics { id: wordsWidth; text: chip.label; font.family: Theme.t.font; font.pixelSize: Theme.fs(cr.fontSize); font.weight: Font.DemiBold }
            width: cr.widthFor(need)
            height: cr.itemHeight
            radius: Tokens.smallR
            color: on ? (Tokens.mono ? "#000000" : Tokens.sideAccentSoft) : (mouse.containsMouse ? Theme.t.sideHover : Tokens.sideCard)
            border.width: 1
            border.color: on ? Tokens.sideAccent : Tokens.sideCardBorder
            Text {
                id: words
                anchors.centerIn: parent
                width: parent.width - 4
                horizontalAlignment: Text.AlignHCenter
                fontSizeMode: Text.HorizontalFit; minimumPixelSize: Math.floor(Theme.fs(cr.fontSize) * 0.75)
                elide: Text.ElideRight
                text: chip.label
                color: chip.on ? (Tokens.mono ? "#FFFFFF" : Tokens.sideAccent) : Tokens.sideText
                font.family: Theme.t.font; font.pixelSize: Theme.fs(cr.fontSize); font.weight: chip.on ? Font.DemiBold : Font.Normal
            }
            MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: cr.picked(chip.value) }
            Accessible.role: Accessible.RadioButton
            Accessible.name: chip.label
            Accessible.checked: chip.on
        }
    }
}
