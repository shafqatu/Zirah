import QtQuick
import Zirah.Ui
import Zirah.Pictures
import "PicIcons.js" as Icons

// Pictures found by what's in them (board SearchMeaningAround, "Zirah
// Pictures"): say it in the field, or open one of the albums that make
// themselves, from a fixed list of everyday words. Zirah's search looks, on
// this computer (foundphotos.h); nothing is written into the pictures, and no
// one is recognised.
FocusScope {
    id: pane
    signal opened(string title, var paths, string path)
    signal closed()
    property int thumbRev: 0
    readonly property bool album: Found.title !== "" && !Found.words
    readonly property bool ready: Found.state === "ready"
    function enter() { Found.load(); if (Found.words) words.text = Found.title; else words.text = ""; words.forceActiveFocus() }
    function find(text) { words.text = text; asking.stop(); Found.find(text) }

    MouseArea { anchors.fill: parent }   // (nothing behind is pressed through it)

    // ---- the field, and words to try ------------------------------------------------------
    Rectangle {
        id: field
        x: 24; y: 18
        width: parent.width - 48 - closeButton.width - 10; height: 38
        radius: Tokens.square ? 0 : 10
        color: Tokens.fieldBg
        border.width: words.activeFocus ? 2 : 1
        border.color: words.activeFocus ? Tokens.acc : Tokens.fieldBorder
        opacity: pane.ready ? 1 : 0.6
        PathIcon { x: 13; anchors.verticalCenter: parent.verticalCenter; size: 17; lineWidth: 2; path: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20"; color: Tokens.muted }
        TextInput {
            id: words
            x: 40; width: parent.width - x - 40; height: parent.height
            verticalAlignment: TextInput.AlignVCenter
            enabled: pane.ready
            clip: true
            selectByMouse: true
            color: Tokens.fieldText; selectionColor: Tokens.accFill; selectedTextColor: "#FFFFFF"
            font.family: Tokens.font; font.pixelSize: Theme.fs(14)
            Accessible.name: qsTr("Say what’s in the picture")
            onTextEdited: asking.restart()
            onAccepted: { asking.stop(); Found.find(text) }
            Keys.onEscapePressed: (e) => { if (text !== "" || Found.title !== "") { text = ""; Found.back() } else pane.closed() }
            Keys.onDownPressed: found.forceActiveFocus()
            Text {
                visible: words.text === ""
                width: parent.width; elide: Text.ElideRight   // (a hint that doesn't fit is cut short inside its box)
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Say what’s in the picture")
                color: Tokens.muted; font: words.font
            }
        }
        PathIcon {
            id: clearIcon
            visible: words.text !== ""
            anchors.right: parent.right; anchors.rightMargin: 13; anchors.verticalCenter: parent.verticalCenter
            size: 14; lineWidth: 2.2; path: Icons.ic.close; color: Tokens.muted
            MouseArea { id: clearMouse; anchors.fill: parent; anchors.margins: -8; hoverEnabled: true; onClicked: { words.text = ""; Found.back(); words.forceActiveFocus() }
                        Accessible.role: Accessible.Button; Accessible.name: qsTr("Clear") }
            HoverTip { target: clearIcon; hovered: clearMouse.containsMouse; text: qsTr("Clear") }
        }
        // Once the typing stops: half a word means nothing yet
        Timer { id: asking; interval: 500; onTriggered: Found.find(words.text) }
    }
    PillButton {
        id: closeButton
        anchors.right: parent.right; anchors.rightMargin: 24; y: 23
        path: Icons.ic.close; label: qsTr("Back to the picture")
        onClicked: pane.closed()
    }
    // (the ideas go on as many lines as the pane needs)
    Flow {
        id: tries
        x: 24; y: field.y + field.height + 14
        width: pane.width - 48
        height: pane.ready && Found.title === "" ? implicitHeight : 0
        visible: height > 0
        spacing: 8
        Text { height: 26; verticalAlignment: Text.AlignVCenter; text: qsTr("Try"); color: Tokens.stageMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12) }
        Repeater {
            model: [qsTr("a red car"), qsTr("the garden in spring"), qsTr("someone on a bike"), qsTr("a whiteboard full of notes")]
            delegate: Rectangle {
                required property string modelData
                width: tryText.implicitWidth + 22; height: 26
                radius: Tokens.square ? 0 : 13
                color: tryMouse.containsMouse ? Tokens.accSoft : Theme.t.sBg
                border.width: 1; border.color: Theme.t.sBorder
                Text { id: tryText; anchors.centerIn: parent; text: modelData; color: Theme.t.sText; font.family: Tokens.font; font.pixelSize: Theme.fs(12) }
                MouseArea { id: tryMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pane.find(modelData)
                            Accessible.role: Accessible.Button; Accessible.name: modelData }
            }
        }
    }

    // ---- what it found, or the albums -------------------------------------------------------
    Item {
        id: head
        x: 24; y: (tries.visible ? tries.y + tries.height : field.y + field.height) + 16
        width: parent.width - 48; height: 26
        visible: pane.ready
        PillButton { id: backButton; visible: pane.album; path: Icons.ic.prev; label: qsTr("All albums"); onClicked: Found.back() }
        Text {
            id: headText
            x: pane.album ? 38 : 0; anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, parent.width - x - lookedText.implicitWidth - 16); elide: Text.ElideRight
            text: Found.title === "" ? qsTr("Found in your photos") : Found.words ? "“" + Found.title + "”" : Found.title
            color: Tokens.stageInk; font.family: Tokens.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
        }
        Text {
            id: lookedText
            anchors.right: parent.right; anchors.baseline: headText.baseline
            text: Found.title !== "" ? (Found.busy ? qsTr("Looking…") : Found.photos.length === 1 ? qsTr("1 picture") : Found.photos.length ? (Found.words ? qsTr("%n pictures, closest first", "", Found.photos.length) : qsTr("%n pictures", "", Found.total)) : "")
                                     : qsTr("%1 pictures looked at, on this computer").arg(Number(Found.looked).toLocaleString(Qt.locale(), "f", 0))
            color: Tokens.stageMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12)
        }
    }
    Text {
        id: noteText
        x: 24; y: head.y + head.height + 8
        width: parent.width - 48; height: visible ? implicitHeight + 6 : 0
        visible: Found.note !== "" && Found.title !== ""
        wrapMode: Text.Wrap
        text: Found.note
        color: Tokens.stageMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(13)
    }

    // The albums that make themselves: the newest picture on top of two more
    GridView {
        id: albums
        x: 24; y: head.y + head.height + 8
        width: parent.width - 24; height: foot.y - y - 8
        visible: pane.ready && Found.title === ""
        clip: true
        model: Found.albums
        boundsBehavior: Flickable.StopAtBounds
        readonly property int cols: Math.max(2, Math.min(6, Math.round(width / 240)))
        cellWidth: Math.floor(width / cols)
        cellHeight: Math.round((cellWidth - 34) * 0.74) + 48
        keyNavigationEnabled: true
        Keys.onReturnPressed: { const a = Found.albums[currentIndex]; if (a) Found.openAlbum(a.id, a.label) }
        delegate: Item {
            id: tile
            required property var modelData
            required property int index
            width: albums.cellWidth; height: albums.cellHeight
            Item {
                id: stack
                y: 10; width: parent.width - 34; height: parent.height - 48
                // Two more under it
                Repeater {
                    model: [{ off: 8, small: 4, hue: Tokens.dark || Tokens.glass ? "#3F3F46" : "#E2E8F0" }, { off: 4, small: 2, hue: Tokens.dark || Tokens.glass ? "#52525B" : "#CBD5E1" }]
                    delegate: Rectangle {
                        required property var modelData
                        x: modelData.off + modelData.small / 2; y: -modelData.off + modelData.small / 2
                        width: stack.width - modelData.small; height: stack.height - modelData.small
                        radius: Tokens.square ? 0 : 10
                        color: Tokens.mono ? Tokens.paper : modelData.hue
                        border.width: Tokens.mono || Tokens.classic ? 1 : 0; border.color: Tokens.ink
                    }
                }
                Rectangle { anchors.fill: parent; radius: Tokens.square ? 0 : 10; color: Tokens.mono ? Tokens.paper : Tokens.dark || Tokens.glass ? "#3F3F46" : "#CBD5E1" }
                RoundPicture {
                    anchors.fill: parent
                    source: ((tile.modelData.covers || [])[0] || {}).thumb || ""
                    radius: Tokens.square ? 0 : 10
                    edge: Tokens.mono ? Tokens.ink : Tokens.rgba("#0F172A", 0.12)
                }
                Rectangle {
                    visible: tileMouse.containsMouse || (tile.GridView.isCurrentItem && albums.activeFocus)
                    anchors.fill: parent; anchors.margins: -3
                    radius: Tokens.square ? 0 : 13
                    color: "transparent"; border.width: 2; border.color: Tokens.acc
                }
            }
            Row {
                y: stack.y + stack.height + 8
                spacing: 7
                Text { text: tile.modelData.label; color: Tokens.stageInk; font.family: Tokens.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { anchors.baseline: parent.children[0].baseline; text: Number(tile.modelData.files).toLocaleString(Qt.locale(), "f", 0); color: Tokens.stageMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(11.5) }
            }
            MouseArea {
                id: tileMouse
                anchors.fill: parent; hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: Found.openAlbum(tile.modelData.id, tile.modelData.label)
                Accessible.role: Accessible.Button
                Accessible.name: tile.modelData.label
            }
        }
        Text {
            visible: Found.albums.length === 0
            width: parent.width - 24; y: 10; wrapMode: Text.Wrap
            text: qsTr("Albums appear here as your pictures are looked at: the sea, dogs, snow, cakes and more. That happens while the computer rests.")
            color: Tokens.stageMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(13)
        }
    }

    // Found pictures
    GridView {
        id: found
        x: 18; y: noteText.y + noteText.height + (noteText.visible ? 4 : 0)
        width: parent.width - 30; height: foot.y - y - 8
        visible: pane.ready && Found.title !== ""
        clip: true
        model: Found.photos
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 600
        cellWidth: Math.floor(width / Math.max(2, Math.round(width / 190)))
        cellHeight: Math.round((cellWidth - 12) * 0.7) + 30
        keyNavigationEnabled: true
        Keys.onReturnPressed: { const p = Found.photos[currentIndex]; if (p) pane.opened(Found.title, Found.paths(), p.path) }
        Keys.onUpPressed: (e) => { if (currentIndex * cellWidth < width) words.forceActiveFocus(); else e.accepted = false }
        Keys.onEscapePressed: { words.text = ""; Found.back(); words.forceActiveFocus() }
        delegate: Item {
            id: cell
            required property var modelData
            required property int index
            width: found.cellWidth; height: found.cellHeight
            Rectangle {
                visible: cellMouse.containsMouse || (cell.GridView.isCurrentItem && found.activeFocus)
                anchors.fill: picture; anchors.margins: -3
                radius: Tokens.square ? 0 : 11
                color: "transparent"; border.width: 2; border.color: Tokens.acc
            }
            Rectangle { anchors.fill: picture; radius: picture.radius; color: Tokens.track; visible: !picture.ready }
            RoundPicture {
                id: picture
                x: 6; y: 4; width: parent.width - 12; height: parent.height - 30
                source: cell.modelData.thumb || ""
                radius: Tokens.square ? 0 : 8
                edge: Tokens.mono ? Tokens.ink : Tokens.rgba("#0F172A", 0.12)
            }
            Text {
                x: 6; y: picture.y + picture.height + 5; width: picture.width
                text: cell.modelData.name; elide: Text.ElideMiddle
                font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium; color: Tokens.stageInk
            }
            MouseArea {
                id: cellMouse
                anchors.fill: parent; hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: pane.opened(Found.title, Found.paths(), cell.modelData.path)
                Accessible.role: Accessible.ListItem
                Accessible.name: cell.modelData.name
            }
        }
    }

    // ---- it isn't on, or is being fetched ------------------------------------------------------
    Column {
        visible: Found.state !== "" && !pane.ready
        anchors.centerIn: parent
        width: Math.min(420, parent.width - 60)
        spacing: 12
        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 46; lineWidth: 1.5; color: Tokens.stageMuted; path: "M4 5h16v14H4z M4 16l4.500-5 3.500 4 2.500-2.500L20 17 M15 9.500h.01" }
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            text: Found.state === "model" ? qsTr("Getting ready") : Found.state === "none" ? qsTr("Search isn’t answering just now") : qsTr("Find pictures by what’s in them")
            color: Tokens.stageInk; font.family: Tokens.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold
        }
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            text: Found.state === "model" ? qsTr("The part that understands pictures isn’t here yet. Control Panel › Search shows how far it is.")
                : Found.state === "none" ? qsTr("It starts a moment after logging in. Try again soon.")
                : qsTr("“A red car”, “the garden in spring”: this needs search by meaning, with its picture part. It’s off until you turn it on, and works on this computer only.")
            color: Tokens.stageMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(13)
        }
        PushButton {
            anchors.horizontalCenter: parent.horizontalCenter
            primary: true
            text: Found.state === "none" ? qsTr("Try again") : qsTr("Open Control Panel › Search")
            onClicked: Found.state === "none" ? Found.load() : Found.openSettings()
        }
    }

    Row {
        id: foot
        x: 24; anchors.bottom: parent.bottom; anchors.bottomMargin: 14
        visible: pane.ready
        spacing: 8
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.2; path: Icons.ic.eyeOff; color: Tokens.stageMuted }
        Text { text: qsTr("Nothing is written into your photos, and nobody’s face is recognised."); color: Tokens.stageMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(11.5) }
    }
}
