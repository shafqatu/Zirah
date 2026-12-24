import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// Look inside one box of a run (0.9.7): what went in, one card each (a box
// that runs once for each folder has one per folder), the picked one's
// output as it said it, and the details it handed on (exit code, choice…).
Item {
    id: li
    property var box: ({})
    property bool copied: false   // the run took what you copied: what boxes said isn’t kept
    property int picked: -1
    readonly property var items: box.items || []
    readonly property var item: items[picked >= 0 ? picked : firstBad()] || items[0] || ({})
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    function firstBad() { for (let i = 0; i < items.length; ++i) if (!items[i].ok) return i; return 0 }
    function ms(v) { return v < 1000 ? qsTr("%1 s").arg((v / 1000).toFixed(1)) : v < 60000 ? qsTr("%1 s").arg((v / 1000).toFixed(v < 10000 ? 1 : 0)) : qsTr("%1 min").arg(Math.round(v / 60000)) }
    function detailText(d) {
        const out = []
        for (const k in (d || {})) out.push(k + " " + d[k])
        return out.join(" · ")
    }
    onBoxChanged: picked = -1

    Text {
        id: none
        visible: li.items.length === 0
        width: parent.width; wrapMode: Text.Wrap
        text: (li.box.notes || []).length ? li.box.notes.join("\n") : qsTr("Nothing to look at in this box for this run.")
        color: li.c.muted; font.pixelSize: Theme.fs(12); font.family: li.t.font
    }
    // One card for each thing that went in
    Flickable {
        id: cards
        visible: li.items.length > 0
        width: parent.width; height: 54
        contentWidth: cardRow.width
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalFlick
        Row {
            id: cardRow
            spacing: 8
            Repeater {
                model: li.items
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    readonly property bool on: li.item === modelData
                    width: Math.max(130, Math.min(200, (li.width - (li.items.length - 1) * 8) / Math.min(3, li.items.length))); height: 52
                    radius: Tokens.square ? 0 : 8
                    color: modelData.ok ? li.c.card : Tokens.soft("bad")
                    border.width: on ? 2 : 1
                    border.color: on ? (modelData.ok ? (Tokens.mono ? Tokens.ink : li.t.accent) : Tokens.bad) : (modelData.ok ? li.c.cardBorder : Tokens.rgba("#DC2626", 0.4))
                    Row {
                        x: 9; y: 8
                        width: parent.width - 18
                        spacing: 6
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; path: modelData.ok ? Icons.check : Icons.warn; size: 13; lineWidth: 2.4; color: Tokens.toneInk(modelData.ok ? "ok" : "bad") }
                        Text { anchors.verticalCenter: parent.verticalCenter; width: parent.width - 60; elide: Text.ElideMiddle; text: modelData.in || ""; color: li.c.text; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: li.t.monoFont }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: li.ms(modelData.ms || 0); color: li.c.muted; font.pixelSize: Theme.fs(11); font.family: li.t.font }
                    }
                    Text {
                        x: 9; y: 29; width: parent.width - 18; elide: Text.ElideRight
                        text: modelData.ok ? ((modelData.out || []).length ? qsTr("Gave %1").arg(modelData.out.join(", ")) : (li.detailText(modelData.details) || qsTr("Done")))
                                           : (modelData.why || qsTr("Didn’t work"))
                        color: modelData.ok ? li.c.muted : Tokens.toneInk("bad"); font.pixelSize: Theme.fs(11); font.family: li.t.font
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: li.picked = parent.index }
                }
            }
        }
    }
    // What it said, as it ran
    Rectangle {
        id: log
        visible: li.items.length > 0
        y: cards.height + 10
        width: parent.width; height: parent.height - y
        radius: Tokens.square ? 0 : 8
        color: Tokens.mono ? Tokens.paper : "#111318"
        border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
        Flickable {
            id: logFlick
            anchors.fill: parent; anchors.margins: 12
            anchors.bottomMargin: whyBar.visible ? whyBar.height + 16 : 12
            contentHeight: logText.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            TextEdit {
                id: logText
                width: logFlick.width
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                textFormat: TextEdit.PlainText
                text: (li.item.log || "") !== "" ? li.item.log
                      : li.copied ? qsTr("This run took what you copied, so what the boxes said isn’t kept.") : qsTr("It said nothing.")
                color: Tokens.mono ? Tokens.ink : "#E5E7EB"
                font.pixelSize: Theme.fs(11.5); font.family: li.t.monoFont
            }
        }
        // The line that says why, in red, at the bottom
        Rectangle {
            id: whyBar
            visible: (li.item.why || "") !== ""
            anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right; anchors.margins: 6
            height: whyText.implicitHeight + 10
            radius: Tokens.square ? 0 : 5
            color: Tokens.mono ? Tokens.paper : Qt.rgba(220 / 255, 38 / 255, 38 / 255, 0.22)
            border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
            Text { id: whyText; x: 8; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 16; wrapMode: Text.Wrap; text: li.item.why || ""; color: Tokens.mono ? Tokens.ink : "#FCA5A5"; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.family: li.t.monoFont }
        }
    }
}
