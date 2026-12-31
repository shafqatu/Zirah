import QtQuick
import Zirah.Ui
import Zirah.TaskManager
import "Tm.js" as Tm

// The five live cards: Processor, Memory, Network, Graphics and Power, each
// with its last two minutes, its total and the busiest thing named. A click
// sorts the list by it ("Sorting the list"); a second click turns it round.
// In a narrow window, where a card's name and number don't both fit on its
// first line, every card puts the number on a line of its own under the name.
Row {
    id: cards
    property var sorting: ({})        // card id → is it the list's sort now
    property bool up: false
    signal picked(string id)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tok: Tm.x(t, c)
    readonly property var icons: ({ cpu: Tm.glyphs.cpu, mem: Tm.glyphs.mem, net: Tm.glyphs.net, gpu: Tm.glyphs.gpu, power: Tm.glyphs.bolt })
    spacing: t.panelGap
    readonly property bool stacked: {
        for (let i = 0; i < cardRepeater.count; i++) {
            const it = cardRepeater.itemAt(i)
            if (it && it.crowded) return true
        }
        return false
    }
    height: stacked ? 142 : 116

    Repeater {
        id: cardRepeater
        model: Monitor.cards
        delegate: Item {
            id: card
            required property var modelData
            required property int index
            readonly property bool on: cards.sorting[modelData.id] === true
            readonly property var rc: Tm.res(modelData.id, cards.t)
            width: (cards.width - cards.spacing * 4) / 5
            // its name and number side by side need more than the card has
            readonly property bool crowded: ic.width + 7 + lab.implicitWidth + 8 + val.implicitWidth > width - 22
            height: cards.height
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Sort the list by %1").arg(modelData.label) + ". " + modelData.label + " " + modelData.value
                             + ", " + modelData.busiestLabel + ": " + modelData.busiestName
            Accessible.checked: on
            Keys.onReturnPressed: cards.picked(modelData.id)
            Keys.onSpacePressed: cards.picked(modelData.id)

            // the ring that says it sorts the list
            Rectangle {
                visible: card.on || card.activeFocus
                anchors.fill: parent; anchors.margins: -2
                radius: cards.t.panelRadius + 2
                color: "transparent"
                border.width: 2
                border.color: cards.c.mono ? cards.c.text : cards.c.accent
            }
            Panel {
                anchors.fill: parent
                Rectangle { anchors.fill: parent; color: mouse.containsMouse ? cards.c.hover : "transparent" }
                Column {
                    x: 11; y: 9
                    width: parent.width - 22
                    spacing: 6
                    Item {
                        id: head
                        width: parent.width; height: cards.stacked ? 50 : 24
                        PathIcon { id: ic; y: (24 - height) / 2; size: 16; lineWidth: 2; path: cards.icons[card.modelData.id] || ""; color: card.rc.ink }
                        Text {
                            id: lab
                            x: ic.width + 7
                            y: (24 - height) / 2
                            width: Math.max(0, Math.min(implicitWidth, head.width - x - (cards.stacked ? 0 : val.width + 8)))
                            elide: Text.ElideRight
                            text: card.modelData.label
                            color: cards.c.text
                            font.family: cards.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold
                        }
                        Text {
                            id: val
                            // (on the first line at the right, or under the name)
                            x: cards.stacked ? 0 : head.width - width
                            y: cards.stacked ? 24 + (26 - height) / 2 : (24 - height) / 2
                            width: Math.min(implicitWidth, head.width)
                            elide: Text.ElideRight
                            text: card.modelData.value
                            color: cards.c.text
                            font.family: cards.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.Bold
                            font.features: { "tnum": 1 }
                        }
                    }
                    Item {
                        width: parent.width; height: 30
                        Graph {
                            anchors.fill: parent
                            grid: false; lineWidth: 1.6; capacity: 60
                            values: card.modelData.history
                            max: card.modelData.max
                            color: card.rc.line
                            fillColor: card.rc.fill
                        }
                        Rectangle {   // "Sorting the list"
                            visible: card.on
                            // under the swap note when the two don't fit side by side
                            id: sortChip
                            y: swapNote.visible && width + swapNote.width + 6 > parent.width ? swapNote.height + 1 : -2
                            // (its words cut short when the card is narrower than they are)
                            height: 17; width: Math.min(4 + 10 + 3 + Math.ceil(sortWords.advanceWidth) + 1 + 6, parent.width)
                            radius: cards.c.square ? 0 : 4
                            color: cards.tok.onChip
                            TextMetrics { id: sortWords; text: sortText.text; font: sortText.font }
                            Row {
                                x: 4; anchors.verticalCenter: parent.verticalCenter
                                spacing: 3
                                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 10; lineWidth: 3; path: cards.up ? Tm.glyphs.chevU : Tm.glyphs.chevD; color: cards.tok.onChipInk }
                                Text {
                                    id: sortText
                                    width: Math.max(0, Math.min(Math.ceil(sortWords.advanceWidth) + 1, sortChip.width - 4 - 10 - 3 - 6))
                                    elide: Text.ElideRight
                                    text: qsTr("Sorting the list"); color: cards.tok.onChipInk; font.family: cards.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold
                                }
                            }
                        }
                        Rectangle {   // the memory's swap: "Swap 0.4 of 38 GB"
                            id: swapNote
                            visible: card.modelData.note !== ""
                            anchors.right: parent.right
                            y: -2
                            // (as wide as its words, into the card's margin at the left if need be, then cut short)
                            height: noteText.implicitHeight + 2; width: Math.min(noteText.implicitWidth + 8, parent.width + 8)
                            radius: cards.c.square ? 0 : 4
                            color: cards.t.cTint        // (the card's own, over the graph)
                            Text {
                                id: noteText
                                anchors.centerIn: parent
                                width: Math.min(implicitWidth, swapNote.width - 8)
                                elide: Text.ElideRight
                                text: card.modelData.note
                                color: cards.c.muted
                                font.family: cards.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                            }
                        }
                    }
                    Column {
                        width: parent.width
                        spacing: 1
                        Item {
                            width: parent.width; height: busyLab.implicitHeight
                            Text {
                                id: busyLab
                                width: Math.max(0, parent.width - busyVal.implicitWidth - 6)
                                elide: Text.ElideRight
                                text: card.modelData.busiestLabel
                                color: cards.c.muted
                                font.family: cards.t.font; font.pixelSize: Theme.fs(11)
                            }
                            Text {
                                id: busyVal
                                anchors.right: parent.right
                                text: card.modelData.busiestValue
                                color: cards.c.text
                                font.family: cards.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                            }
                        }
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: card.modelData.busiestName
                            color: cards.c.text
                            font.family: cards.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        }
                    }
                }
            }
            MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: cards.picked(card.modelData.id) }
            HoverTip { target: card; hovered: mouse.containsMouse; text: card.modelData.tip + "\n" + qsTr("Click to sort the list by it") }
        }
    }
}
