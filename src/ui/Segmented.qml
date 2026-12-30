import QtQuick
import Zirah.Ui

// A row of choices where one is picked (effects, dock position, text size…).
// options: strings, or { label, value } (a picture's label also a { name } for
// screen readers; a tip: { tip } words or the { command } it runs, whose menu
// name and keys the window's tipOf gives). In place of a label, { icon } is a
// line icon (PathIcon's path), drawn at 14 px with the apps' 1.5-px line.
// Given less width than it needs (width: Math.min(implicitWidth, room)), the
// choices lose their padding first, down to 10, then their words are cut short
// (a tip has each whole).
Rectangle {
    id: seg
    property var options: []
    property var current
    property int itemHeight: 26
    property real fontSize: 12           // real: pages ask for 12.5 (an int refused it, and the page failed to load)
    property bool enabled: true
    signal picked(var value)
    readonly property var c: Theme.c
    // The words' widths, measured apart (the choices' own widths follow the room)
    FontMetrics { id: metrics; font.family: Theme.t.font; font.pixelSize: Theme.fs(seg.fontSize); font.weight: Font.Medium }
    readonly property var wordWidths: options.map(o => {
        const icon = typeof o === "string" ? "" : (o.icon || "")
        return icon !== "" ? -1 : Math.ceil(metrics.advanceWidth(typeof o === "string" ? o : (o.label || "")))
    })
    readonly property int wordCount: wordWidths.filter(w => w >= 0).length
    readonly property real words: wordWidths.reduce((a, w) => a + Math.max(0, w), 0)
    readonly property real icons: (wordWidths.length - wordCount) * 36
    implicitWidth: icons + words + wordCount * 24 + 4
    // short of room: the padding of each worded choice, then how much of its words show
    readonly property real pad: wordCount === 0 || width >= implicitWidth ? 24 : Math.max(10, 24 - (implicitWidth - width) / wordCount)
    readonly property real wordScale: words <= 0 ? 1 : Math.max(0, Math.min(1, (width - 4 - icons - wordCount * pad) / words))
    implicitHeight: itemHeight + 4
    radius: c.segRadius
    color: c.segBg
    border.width: c.segBorder === "transparent" ? 0 : 1
    border.color: c.segBorder
    opacity: enabled ? 1 : 0.5
    Accessible.role: Accessible.PageTabList

    Row {
        id: row
        x: 2; y: 2
        Repeater {
            model: seg.options
            delegate: Rectangle {
                id: choice
                required property var modelData
                readonly property string label: typeof modelData === "string" ? modelData : (modelData.label || "")
                readonly property string icon: typeof modelData === "string" ? "" : (modelData.icon || "")
                readonly property var value: typeof modelData === "string" ? modelData : modelData.value
                readonly property bool on: value === seg.current
                readonly property string tip: typeof modelData === "string" ? "" : modelData.tip || ""
                readonly property string command: typeof modelData === "string" ? "" : modelData.command || ""
                required property int index
                readonly property real wordsW: Math.floor(Math.max(0, seg.wordWidths[index] || 0) * seg.wordScale)
                width: icon !== "" ? 36 : wordsW + seg.pad
                readonly property bool cut: text.truncated
                height: seg.itemHeight
                radius: seg.c.segRadius
                color: on ? seg.c.segSelBg : (mouse.containsMouse && seg.enabled ? seg.c.hover : "transparent")
                border.width: on && Theme.t.bevel ? 1 : 0
                border.color: seg.c.segBorder
                Accessible.role: Accessible.RadioButton
                Accessible.name: typeof modelData !== "string" && modelData.name ? modelData.name : label
                Accessible.checked: on
                PathIcon {
                    visible: choice.icon !== ""
                    anchors.centerIn: parent
                    size: 14; lineWidth: 36 / 14
                    path: choice.icon
                    color: choice.on ? seg.c.segSelText : seg.c.segText
                }
                Text {
                    id: text
                    visible: choice.icon === ""
                    anchors.centerIn: parent
                    width: choice.wordsW + 1
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    text: choice.label
                    color: choice.on ? seg.c.segSelText : seg.c.segText
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(seg.fontSize); font.weight: Font.Medium
                }
                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: seg.enabled
                    onClicked: if (!choice.on) seg.picked(choice.value)
                }
                HoverTip { target: choice; hovered: mouse.containsMouse; command: choice.command; text: choice.tip !== "" ? choice.tip : (choice.cut ? choice.label : "") }
            }
        }
    }
}
