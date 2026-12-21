import QtQuick
import Zirah.Ui
import Zirah.Paint
import "PaintIcons.js" as Icons

// Open a picture, drawn by Paint itself: places along the top, the folder's
// folders and pictures (newest first, as thumbnails), Open or Cancel
Item {
    id: sheet
    signal chosen(string path)
    signal closed()
    visible: false
    z: 60
    property string folder: ""
    property var entries: []
    property int current: -1
    function open() {
        folder = PaintApp.settings.lastFolder || PaintApp.picturesFolder
        load()
        visible = true
        grid.forceActiveFocus()
    }
    function load() {
        entries = PaintApp.listFolder(folder)
        current = entries.findIndex((e) => !e.folder)
        grid.positionViewAtBeginning()
    }
    function close() { if (visible) { visible = false; closed() } }
    function activate(i) {
        const e = entries[i]
        if (!e) return
        if (e.folder) { folder = e.path; load(); return }
        visible = false
        PaintApp.set("lastFolder", folder)
        chosen(e.path)
    }
    function up() {
        const parent = PaintApp.folderOf(folder)
        if (parent && parent !== folder) { folder = parent; load() }
    }

    Rectangle {
        anchors.fill: parent
        color: Tokens.mono ? "transparent" : Tokens.dark ? Qt.rgba(0, 0, 0, 0.5) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.35)
        Image {
            visible: Tokens.mono
            anchors.fill: parent
            fillMode: Image.Tile
            source: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAYAAACp8Z5+AAAAEklEQVR42mNgYGCIYiAWYFcJAB6AALUEJHcJAAAAAElFTkSuQmCC"
        }
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onClicked: sheet.close(); onWheel: (wh) => wh.accepted = true }
    }

    PopCard {
        id: card
        width: Math.min(620, sheet.width - 32)
        x: Math.round((sheet.width - width) / 2)
        y: Math.max(12, Math.round((sheet.height - height) / 2))
        radius: Tokens.heroR
        padding: 18
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Open a picture")

        Column {
            width: card.innerWidth
            spacing: 12
            Text {
                text: qsTr("Open a picture")
                color: Tokens.popText; font.family: Tokens.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            // Places
            Flow {
                width: parent.width
                spacing: 6
                Repeater {
                    model: PaintApp.places()
                    delegate: BarPill {
                        required property var modelData
                        label: modelData.name
                        on: sheet.folder === modelData.path
                        onClicked: { sheet.folder = modelData.path; sheet.load() }
                    }
                }
            }
            Row {
                width: parent.width
                spacing: 8
                IconButton { width: 26; height: 26; iconSize: 15; path: Icons.folderUp; label: qsTr("Up a folder"); color: Tokens.popText; onClicked: sheet.up() }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 40
                    elide: Text.ElideLeft
                    text: sheet.folder
                    color: Tokens.popMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12)
                }
            }
            GridView {
                id: grid
                width: parent.width
                height: Math.min(330, Math.max(130, sheet.height - 260))
                clip: true
                cellWidth: Math.floor(width / Math.max(1, Math.floor(width / 116)))
                cellHeight: 108
                boundsBehavior: Flickable.StopAtBounds
                model: sheet.entries
                currentIndex: sheet.current
                keyNavigationEnabled: true
                onCurrentIndexChanged: sheet.current = currentIndex
                Keys.onReturnPressed: sheet.activate(sheet.current)
                Keys.onEscapePressed: sheet.close()
                Keys.onBackPressed: sheet.up()
                delegate: Item {
                    id: cell
                    required property var modelData
                    required property int index
                    width: grid.cellWidth; height: grid.cellHeight
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name
                    Accessible.selected: sheet.current === index
                    Rectangle {
                        anchors.fill: parent; anchors.margins: 3
                        radius: Tokens.tileR
                        color: sheet.current === cell.index ? Tokens.accSoft : (cellMouse.containsMouse ? Tokens.hover : "transparent")
                        border.width: sheet.current === cell.index ? 2 : 0
                        border.color: Tokens.ring
                    }
                    Item {
                        x: 10; y: 8
                        width: parent.width - 20; height: 66
                        PathIcon {
                            visible: cell.modelData.folder
                            anchors.centerIn: parent
                            size: 44; lineWidth: 1.4
                            path: Icons.folder
                            color: Tokens.acc
                        }
                        Image {
                            visible: !cell.modelData.folder
                            anchors.centerIn: parent
                            width: parent.width; height: parent.height
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            sourceSize: Qt.size(200, 132)
                            source: cell.modelData.folder ? "" : "image://paintfile/" + encodeURIComponent(cell.modelData.path)
                        }
                    }
                    Text {
                        x: 6; y: 80
                        width: parent.width - 12
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideMiddle
                        text: cell.modelData.name
                        color: sheet.current === cell.index ? Tokens.acc : Tokens.popText
                        font.family: Tokens.font; font.pixelSize: Theme.fs(11.5)
                    }
                    MouseArea {
                        id: cellMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: { sheet.current = cell.index; grid.forceActiveFocus() }
                        onDoubleClicked: sheet.activate(cell.index)
                    }
                }
                Text {
                    visible: grid.count === 0
                    anchors.centerIn: parent
                    text: qsTr("No pictures here.")
                    color: Tokens.popMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12)
                }
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                PushButton { height: 34; text: qsTr("Cancel"); onClicked: sheet.close() }
                PushButton {
                    height: 34; padding: 18; primary: true
                    text: sheet.entries[sheet.current] && sheet.entries[sheet.current].folder ? qsTr("Go in") : qsTr("Open")
                    enabled: sheet.current >= 0
                    onClicked: sheet.activate(sheet.current)
                }
            }
        }
    }
}
