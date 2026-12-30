import QtQuick
import Zirah.Ui
import Zirah.Terminal

// "Which box does this folder use?", the card under the title bar's box
// button: a tile for "As usual" and one for each Linux box, and a shell
// inside one, in this folder. Left and Right move, Enter chooses.
Glass {
    id: card
    kind: "menu"
    property string directory: ""
    signal openInside(string box)
    signal closeRequested()
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    property var here: BoxFolders.here(directory)
    readonly property var tiles: [{ name: "", label: qsTr("As usual"), sub: qsTr("the box you chose for each command") }]
        .concat(BoxFolders.boxes.slice().sort((a, b) => a.name.localeCompare(b.name)).map(b => ({ name: b.name, label: b.name, sub: b.system || qsTr("Linux box"), letter: b.letter, hue: b.hue })))
    readonly property string inside: here.box || (BoxFolders.boxes.length ? BoxFolders.boxes[0].name : "")
    property int current: -1
    property real room: 408         // (the window's width less its edges: a narrow window gets a narrower card)
    width: Math.min(408, room)
    height: body.implicitHeight + 30

    Connections { target: BoxFolders; function onChanged() { card.here = BoxFolders.here(card.directory) } }
    function wash(c, a) { const k = Qt.color(c); return Qt.rgba(k.r, k.g, k.b, a) }
    function choose(i) {
        if (i < 0 || i >= tiles.length || here.why) return
        BoxFolders.use(directory, tiles[i].name)
    }
    Keys.onEscapePressed: closeRequested()
    Keys.onLeftPressed: current = Math.max(0, current - 1)
    Keys.onRightPressed: current = Math.min(tiles.length - 1, current + 1)
    Keys.onUpPressed: current = Math.max(0, current - 3)
    Keys.onDownPressed: current = Math.min(tiles.length - 1, current + 3)
    Keys.onReturnPressed: choose(current)
    Keys.onEnterPressed: choose(current)
    Keys.onSpacePressed: choose(current)
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Which box does this folder use?")

    // (a click on the card isn't one outside it)
    MouseArea { anchors.fill: parent }
    Column {
        id: body
        x: 16; y: 15
        width: parent.width - 32
        spacing: 11
        Column {
            width: parent.width
            spacing: 2
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Which box does this folder use?")
                color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
            }
            Text {
                width: parent.width; elide: Text.ElideMiddle
                text: card.here.why ? card.here.shown : qsTr("%1 and the folders in it").arg(card.here.shown)
                color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Grid {
            id: grid
            width: parent.width
            columns: 3
            spacing: 8
            opacity: card.here.why ? 0.45 : 1
            // All as tall as the one with the most words
            readonly property real tall: { let m = 102; for (let i = 0; i < tileRep.count; ++i) { const it = tileRep.itemAt(i); if (it) m = Math.max(m, it.need) } return m }
            Repeater {
                id: tileRep
                model: card.tiles
                Rectangle {
                    id: tile
                    required property var modelData
                    required property int index
                    readonly property bool on: (card.here.box || "") === modelData.name
                    width: (body.width - 16) / 3
                    readonly property real need: inner.implicitHeight + 20
                    height: grid.tall
                    radius: card.square ? 0 : 8
                    color: on ? (card.mono ? "#FFFFFF" : card.wash(card.t.accent, 0.14)) : tileMouse.containsMouse && !card.here.why ? card.t.hover : "transparent"
                    border.width: on ? 2 : 1
                    border.color: on ? (card.mono ? "#000000" : card.t.accent) : card.wash(card.t.text, card.mono ? 0.6 : 0.16)
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.label
                    Accessible.checked: on
                    Column {
                        id: inner
                        anchors.centerIn: parent
                        width: parent.width - 16
                        spacing: 6
                        Row {
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: -10
                            // As usual: the first few of them, one over the other
                            Repeater {
                                model: tile.modelData.name !== "" ? [tile.modelData] : BoxFolders.boxes.slice(0, 3)
                                BoxTile { required property var modelData; letter: modelData.letter; hue: modelData.hue }
                            }
                        }
                        Text {
                            width: parent.width; elide: Text.ElideRight; horizontalAlignment: Text.AlignHCenter
                            text: tile.modelData.label
                            color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter; maximumLineCount: 3; elide: Text.ElideRight
                            text: tile.modelData.sub
                            color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(10.5)
                        }
                    }
                    Rectangle {
                        visible: card.current === tile.index
                        anchors.fill: parent; anchors.margins: -3
                        color: "transparent"; radius: parent.radius + (card.square ? 0 : 3)
                        border.width: 1.5; border.color: card.mono ? "#000000" : card.t.accent
                    }
                    MouseArea { id: tileMouse; anchors.fill: parent; hoverEnabled: true; onClicked: { card.current = -1; card.choose(tile.index) } }
                }
            }
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: card.here.why ? card.here.why
                : card.here.box ? qsTr("What Zirah doesn’t have itself, like gcc or make, comes from %1 here. Zirah’s own commands, like git, stay Zirah’s.").arg(card.here.box)
                : qsTr("What Zirah doesn’t have itself, like gcc or make, comes from the box you chose for it. Choose one here and it answers in this folder first.")
            color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15
        }
        Rectangle { width: parent.width; height: 1; color: card.wash(card.t.text, card.mono ? 1 : 0.14) }
        Item {
            width: parent.width
            height: Math.max(openText.implicitHeight, openButton.height)
            Text {
                id: openText
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - openButton.width - 12; wrapMode: Text.Wrap
                text: card.here.why ? qsTr("A whole terminal inside %1").arg(card.inside) : qsTr("A whole terminal inside %1, in this folder").arg(card.inside)
                color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(12)
            }
            PushButton {
                id: openButton
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                fontSize: 12.5; text: qsTr("Open")
                onClicked: card.openInside(card.inside)
            }
        }
        Text {
            text: qsTr("Which box answers which command: Lockers")
            // Unix Classic's accent is too faint on its own grey: underlined instead, as in Mono
            readonly property bool plain: card.mono || card.t.style === "unix"
            color: plain ? card.t.text : card.t.accent
            font.family: card.t.font; font.pixelSize: Theme.fs(12); font.underline: linkMouse.containsMouse || plain
            MouseArea {
                id: linkMouse
                anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: { BoxFolders.openLockers(); card.closeRequested() }
            }
        }
    }
}
