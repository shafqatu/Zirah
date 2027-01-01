import QtQuick
import Zirah.Ui
import Zirah.Pictures

// The folder's other pictures under the stage (board step Picture): where you
// are ("7 of 24"), how they're sorted, and the pictures, the current one ringed.
// In Compare, Ctrl-click picks more.
Item {
    id: strip
    property var picked: []                 // Compare: the paths picked
    property int thumbRev: 0
    signal pickToggled(string path)
    height: 80

    Column {
        id: label
        x: 12; anchors.verticalCenter: parent.verticalCenter
        width: 84
        spacing: 1
        // (words longer than the column are cut short, not under the first picture)
        Text {
            width: parent.width; elide: Text.ElideRight
            text: strip.picked.length > 1 ? qsTr("%n picked", "", strip.picked.length)
                                          : qsTr("%1 of %2").arg(PicturesApp.index + 1).arg(PicturesApp.folder.count)
            font.family: Tokens.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold; color: Tokens.sideText
        }
        Text { width: parent.width; text: PicturesApp.folder.folderName; elide: Text.ElideRight; font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideMuted }
        Text {
            width: parent.width; elide: Text.ElideRight
            text: ({ taken: qsTr("by date taken"), name: qsTr("by name"), modified: qsTr("by date changed"), size: qsTr("by size"), kind: qsTr("by kind") })[PicturesApp.folder.sortBy] || ""
            font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideMuted
        }
    }
    ListView {
        id: list
        anchors.left: label.right; anchors.leftMargin: 8; anchors.right: parent.right; anchors.rightMargin: 10
        height: parent.height
        orientation: ListView.Horizontal
        spacing: 8
        clip: true
        model: PicturesApp.folder
        currentIndex: PicturesApp.index
        // Sorted again (the dates taken arrive after the folder opens): the index may be
        // the same number, so the view wouldn't move by itself
        Connections {
            target: PicturesApp.folder
            function onReordered() { Qt.callLater(() => { if (PicturesApp.index >= 0) list.positionViewAtIndex(PicturesApp.index, ListView.Center) }) }
        }
        // The window changed size (opening, full screen and back): centre the current
        // picture again. When the strip first lines up it has no width yet, so the
        // pictures before it would stay scrolled off.
        onWidthChanged: Qt.callLater(() => { if (PicturesApp.index >= 0) list.positionViewAtIndex(PicturesApp.index, ListView.Center) })
        highlightRangeMode: ListView.ApplyRange
        preferredHighlightBegin: width / 2 - 40; preferredHighlightEnd: width / 2 + 40
        highlightMoveDuration: Theme.reduceMotion ? 0 : 200
        cacheBuffer: 600
        delegate: Item {
            id: cell
            required property int index
            required property string path
            required property string badge
            required property string tag
            readonly property bool current: index === PicturesApp.index
            readonly property bool picked: strip.picked.indexOf(path) >= 0
            width: 70; height: list.height
            Rectangle {
                x: -3; y: (parent.height - 54) / 2 - 3; width: 76; height: 60
                visible: cell.current || cell.picked
                radius: Tokens.square ? 0 : 7
                color: "transparent"; border.width: 2; border.color: Tokens.acc
            }
            Image {
                id: thumb
                y: (parent.height - 54) / 2
                width: 70; height: 54
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                sourceSize: Qt.size(140, 108)
                source: "image://thumb/" + strip.thumbRev + "/" + encodeURIComponent(cell.path)
                opacity: cell.current || cell.picked ? 1 : 0.85
                Rectangle { anchors.fill: parent; visible: thumb.status !== Image.Ready; color: Tokens.track }
            }
            Rectangle {
                visible: cell.badge !== ""
                x: 3; y: thumb.y + thumb.height - 15
                width: badgeText.implicitWidth + 8; height: 13
                radius: Tokens.square ? 0 : 3
                color: Qt.rgba(0, 0, 0, 0.62)
                Text { id: badgeText; anchors.centerIn: parent; text: cell.badge; font.family: Tokens.font; font.pixelSize: Theme.fs(9); font.weight: Font.Bold; color: "#FFFFFF" }
            }
            Rectangle {
                visible: cell.tag !== ""
                x: parent.width - 11; y: thumb.y + 4; width: 8; height: 8; radius: Tokens.round ? 4 : 0
                color: Tokens.tagColour(cell.tag); border.width: 1; border.color: "#FFFFFF"
            }
            MouseArea {
                id: cellMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: (m) => {
                    if (m.modifiers & Qt.ControlModifier) strip.pickToggled(cell.path)
                    else PicturesApp.go(cell.index)
                }
            }
            // Its name, after a moment
            HoverTip { target: thumb; hovered: cellMouse.containsMouse; text: cell.path.substring(cell.path.lastIndexOf("/") + 1) }
            Accessible.role: Accessible.ListItem
            Accessible.name: cell.path.substring(cell.path.lastIndexOf("/") + 1)
        }
        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => list.flick((e.angleDelta.y + e.angleDelta.x) * 8, 0)
        }
    }
}
