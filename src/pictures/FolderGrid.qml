import QtQuick
import Zirah.Ui
import Zirah.Pictures
import "PicIcons.js" as Icons

// The whole folder as tiles (board step Folder, G): sorted by date taken,
// badges for the kind, Files' colour tags, Ctrl-click to pick several (to
// compare, convert or print), a double-click or Enter opens one.
FocusScope {
    id: grid
    property var picked: []
    property int thumbRev: 0
    property int tile: 150
    signal opened(int index)
    signal pickToggled(string path)
    signal pickRange(int from, int to)
    signal action(string id)             // a command of the window's list

    Row {
        id: head
        x: 20; y: 62; width: parent.width - 40; height: 26
        spacing: 8
        Text { anchors.verticalCenter: parent.verticalCenter; text: PicturesApp.folder.folderName; font.family: Tokens.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; color: Tokens.stageInk }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("%n pictures", "", PicturesApp.folder.count) + (PicturesApp.folder.videos > 0 ? qsTr(" · %n short clips open in Zirah Video", "", PicturesApp.folder.videos) : "")
            font.family: Tokens.font; font.pixelSize: Theme.fs(13); color: Tokens.stageMuted
        }
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 20; y: 60
        spacing: 6
        Repeater {
            model: [{ id: "taken", t: qsTr("Date taken") }, { id: "name", t: qsTr("Name") }, { id: "size", t: qsTr("Size") }, { id: "kind", t: qsTr("Kind") }]
            delegate: PillButton {
                required property var modelData
                text: modelData.t + (PicturesApp.folder.sortBy === modelData.id ? (PicturesApp.folder.descending ? " ↓" : " ↑") : "")
                command: "sort:" + modelData.id
                on: PicturesApp.folder.sortBy === modelData.id
                onClicked: grid.action(command)
            }
        }
        PillSep {}
        PillButton { path: Icons.ic.zoomOut; label: qsTr("Smaller tiles"); command: "smallerTiles"; onClicked: grid.action(command) }
        PillButton { path: Icons.ic.zoomIn; label: qsTr("Bigger tiles"); command: "biggerTiles"; onClicked: grid.action(command) }
    }

    GridView {
        id: view
        x: 14; y: 96; width: parent.width - 28; height: parent.height - y - (pickBar.visible ? 54 : 8)
        clip: true
        focus: true
        model: PicturesApp.folder
        currentIndex: Math.max(0, PicturesApp.index)
        // Sorted again: keep the current picture in view
        Connections {
            target: PicturesApp.folder
            function onReordered() { Qt.callLater(() => view.positionViewAtIndex(Math.max(0, PicturesApp.index), GridView.Contain)) }
        }
        readonly property int cols: Math.max(1, Math.floor(width / (grid.tile + 12)))
        cellWidth: width / cols
        cellHeight: grid.tile * 0.7 + 30
        cacheBuffer: 800
        keyNavigationEnabled: true
        Keys.onReturnPressed: grid.opened(currentIndex)
        Keys.onSpacePressed: grid.pickToggled(PicturesApp.folder.pathAt(currentIndex))
        delegate: Item {
            id: cell
            required property int index
            required property string path
            required property string name
            required property string badge
            required property string tag
            readonly property bool picked: grid.picked.indexOf(path) >= 0
            readonly property bool current: GridView.isCurrentItem
            width: view.cellWidth; height: view.cellHeight
            Item {
                id: box
                x: 6; y: 4; width: parent.width - 12; height: parent.height - 30
                Rectangle {
                    anchors.fill: parent; anchors.margins: -4
                    visible: cell.picked || (cell.current && view.activeFocus)
                    radius: Tokens.square ? 0 : 10
                    color: "transparent"; border.width: 2; border.color: Tokens.acc
                }
                Rectangle { anchors.fill: parent; radius: Tokens.ir; color: Tokens.track; visible: thumb.status !== Image.Ready }
                Image {
                    id: thumb
                    anchors.fill: parent
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    sourceSize: Qt.size(grid.tile * 2, grid.tile * 1.4)
                    source: "image://thumb/" + grid.thumbRev + "/" + encodeURIComponent(cell.path)
                }
                Rectangle {
                    visible: cell.badge !== ""
                    x: 6; y: parent.height - 24; height: 18; width: b.implicitWidth + 12
                    radius: Tokens.square ? 0 : 4
                    color: Tokens.hud; border.width: Tokens.mono || Tokens.classic ? 1 : 0; border.color: Tokens.ink
                    Text { id: b; anchors.centerIn: parent; text: cell.badge; font.family: Tokens.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold; color: Tokens.hudInk }
                }
                Rectangle {
                    visible: cell.picked
                    anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 6
                    width: 22; height: 22; radius: Tokens.round ? 11 : 0
                    color: Tokens.accFill; border.width: 2; border.color: "#FFFFFF"
                    PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 3.4; path: Icons.ic.check; color: "#FFFFFF" }
                }
            }
            Row {
                x: 6; y: box.y + box.height + 6; width: box.width
                spacing: 5
                Rectangle { visible: cell.tag !== ""; anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: Tokens.round ? 4 : 0; color: Tokens.tagColour(cell.tag) }
                Text { width: parent.width - (cell.tag !== "" ? 13 : 0); text: cell.name; elide: Text.ElideMiddle; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium; color: Tokens.stageInk }
            }
            MouseArea {
                anchors.fill: parent
                onClicked: (m) => {
                    view.currentIndex = cell.index
                    view.forceActiveFocus()
                    if (m.modifiers & Qt.ControlModifier) grid.pickToggled(cell.path)
                    else if (m.modifiers & Qt.ShiftModifier) grid.pickRange(PicturesApp.index, cell.index)
                    else PicturesApp.go(cell.index)
                }
                onDoubleClicked: grid.opened(cell.index)
            }
            Accessible.role: Accessible.ListItem
            Accessible.name: cell.name
        }
    }

    // Pictures picked: what to do with them
    PillBar {
        id: pickBar
        visible: grid.picked.length > 0
        anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 10
        Text { anchors.verticalCenter: parent.verticalCenter; text: "  " + qsTr("%n picked", "", grid.picked.length) + "  "; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; color: Tokens.pillInk }
        PillSep {}
        PillButton { path: Icons.ic.compare; text: qsTr("Compare"); label: qsTr("Compare"); command: "compare"; enabled: grid.picked.length >= 2 && grid.picked.length <= 4; onClicked: grid.action(command) }
        PillButton { path: Icons.ic.export; text: qsTr("Convert…"); label: qsTr("Convert…"); command: "convert"; onClicked: grid.action(command) }
        PillButton { path: Icons.ic.print; text: qsTr("Print…"); label: qsTr("Print…"); command: "print"; onClicked: grid.action(command) }
        PillSep {}
        PillButton { path: Icons.ic.close; label: qsTr("Pick none"); command: "pickNone"; onClicked: grid.action(command) }
    }
}
