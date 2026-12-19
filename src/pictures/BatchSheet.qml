import QtQuick
import Ferrix.Ui
import Ferrix.Pictures
import "PicIcons.js" as Icons

// Many at once (board step Many at once): the pictures picked in the folder,
// converted together: one kind and quality, one size, new names, the location
// left out, all into a new folder. The originals are never touched.
Item {
    id: sheet
    property var paths: []
    readonly property var ed: PicturesApp.editor
    readonly property var b: ed.batch
    property string kind: "jpeg"
    property int quality: 85
    property int longest: 2048
    property string pattern: ""
    property bool keepDetails: true
    property bool keepLocation: false
    property bool upright: true
    property bool sRGB: true
    signal closed()
    visible: false
    function open(list) {
        paths = list
        pattern = PicturesApp.folder.folderName + " {n}"
        visible = true
        forceActiveFocus()
    }
    Keys.onEscapePressed: if (!b.running) { visible = false; closed() }
    Rectangle { anchors.fill: parent; color: Tokens.mono ? Qt.rgba(1, 1, 1, 0.6) : (Tokens.glass || Tokens.dark) ? Qt.rgba(0, 0, 0, 0.5) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32); MouseArea { anchors.fill: parent } }
    Rectangle {
        id: card
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 820); height: Math.min(parent.height - 40, 560)
        radius: Tokens.r
        color: Theme.t.cBg.a < 1 ? Theme.t.cSolid : Theme.t.cBg
        border.width: 1; border.color: Tokens.popBorder
        // The pictures, with ticks as they're done
        GridView {
            id: grid
            x: 16; y: 16; width: parent.width - 360; height: parent.height - 32
            clip: true
            cellWidth: width / 4; cellHeight: 110
            model: sheet.paths
            delegate: Item {
                required property var modelData
                required property int index
                width: grid.cellWidth; height: grid.cellHeight
                readonly property bool done: index < (sheet.b.done || 0)
                readonly property bool now: sheet.b.running && index === (sheet.b.done || 0)
                Image {
                    x: 4; y: 4; width: parent.width - 8; height: parent.height - 8
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    sourceSize: Qt.size(240, 200)
                    source: "image://thumb/0/" + encodeURIComponent(modelData)
                    opacity: sheet.b.running && !parent.done && !parent.now ? 0.55 : 1
                }
                Rectangle {
                    x: 4; width: parent.width - 8; height: 22; anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                    color: Qt.rgba(0, 0, 0, 0.55)
                    Text { x: 6; width: parent.width - 12; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideMiddle; text: modelData.substring(modelData.lastIndexOf("/") + 1); font.family: Tokens.font; font.pixelSize: Theme.fs(11); color: "#FFFFFF" }
                }
                Rectangle {
                    visible: parent.done
                    anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 9
                    width: 22; height: 22; radius: Tokens.round ? 11 : 0
                    color: Tokens.okFill; border.width: 2; border.color: "#FFFFFF"
                    PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 3.4; path: Icons.ic.check; color: "#FFFFFF" }
                }
            }
        }
        Column {
            x: parent.width - 336; y: 18; width: 318
            spacing: 9
            Text { text: qsTr("Convert %n pictures", "", sheet.paths.length); font.family: Tokens.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold; color: Tokens.text }
            Grid {
                columns: 4; spacing: 5
                Repeater {
                    model: sheet.ed.kinds.filter((k) => k.available && k.id !== "ico")
                    delegate: EditChip {
                        required property var modelData
                        width: (318 - 15) / 4; height: 30; fontSize: 11
                        text: modelData.name
                        on: sheet.kind === modelData.id
                        onClicked: sheet.kind = modelData.id
                    }
                }
            }
            EditSlider { width: parent.width; label: qsTr("Quality"); from: 10; to: 100; value: sheet.quality; onMoved: (v) => sheet.quality = v; visible: (sheet.ed.kinds.find((k) => k.id === sheet.kind) || {}).lossy === true }
            Text { text: qsTr("Longest side"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.muted }
            Row {
                spacing: 5
                Repeater {
                    model: [{ v: 0, t: qsTr("Keep") }, { v: 1600, t: "1600" }, { v: 2048, t: "2048" }, { v: 3840, t: "3840" }]
                    delegate: EditChip { required property var modelData; width: (318 - 15) / 4; height: 30; text: modelData.t; on: sheet.longest === modelData.v; onClicked: sheet.longest = modelData.v }
                }
            }
            Text { text: qsTr("Names ({n} counts, {name} keeps the old name)"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.muted }
            Field { width: parent.width; text: sheet.pattern; name: qsTr("Names"); onEdited: sheet.pattern = text }
            PanelSwitch { width: parent.width; text: qsTr("Leave out where they were taken"); checked: !sheet.keepLocation; onToggled: (on) => sheet.keepLocation = !on }
            PanelSwitch { width: parent.width; text: qsTr("Keep camera details"); checked: sheet.keepDetails; onToggled: (on) => sheet.keepDetails = on }
            PanelSwitch { width: parent.width; text: qsTr("Colours for any screen (sRGB)"); checked: sheet.sRGB; onToggled: (on) => sheet.sRGB = on }
            PanelSwitch { width: parent.width; text: qsTr("Turn them upright, as the camera saw them"); checked: sheet.upright; onToggled: (on) => sheet.upright = on }
            Rectangle {
                visible: sheet.b.running || (sheet.b.done || 0) > 0
                width: parent.width; height: 64
                radius: Tokens.ir; color: Tokens.tile; border.width: 1; border.color: Tokens.ringOff
                Column {
                    x: 10; y: 9; width: parent.width - 20; spacing: 6
                    Text { text: qsTr("%1 of %2 done").arg(sheet.b.done || 0).arg(sheet.b.total || sheet.paths.length); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold; color: Tokens.text }
                    Rectangle { width: parent.width; height: 6; radius: 3; color: Tokens.track; Rectangle { width: parent.width * (sheet.b.done || 0) / Math.max(1, sheet.b.total || 1); height: 6; radius: 3; color: Tokens.accFill } }
                    Text { width: parent.width; elide: Text.ElideMiddle; text: sheet.b.running ? qsTr("The originals aren't touched") : (sheet.b.text || "") + " · " + (sheet.b.folder || ""); font.family: Tokens.font; font.pixelSize: Theme.fs(11); color: Tokens.muted }
                }
            }
        }
        Row {
            anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 18
            spacing: 8
            PushButton { visible: !sheet.b.running; text: (sheet.b.done || 0) > 0 ? qsTr("Close") : qsTr("Cancel"); onClicked: { sheet.visible = false; sheet.closed() } }
            PushButton { visible: !sheet.b.running && (sheet.b.done || 0) > 0; text: qsTr("Show in Files"); onClicked: PicturesApp.showInFiles(sheet.b.folder) }
            PushButton { visible: sheet.b.running; text: qsTr("Stop"); onClicked: sheet.ed.stopBatch() }
            PushButton {
                visible: !sheet.b.running && (sheet.b.done || 0) === 0
                text: qsTr("Convert"); primary: true
                onClicked: sheet.ed.startBatch(sheet.paths, { kind: sheet.kind, quality: sheet.quality, longest: sheet.longest, pattern: sheet.pattern,
                                                              keepDetails: sheet.keepDetails, keepLocation: sheet.keepLocation, sRGB: sheet.sRGB, upright: sheet.upright })
            }
        }
    }
}
