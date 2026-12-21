import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Pictures
import "PicIcons.js" as Icons
import "WorldMap.js" as World

// Info (board step Info): the name (click to rename), its kind and size, when
// it was taken, the camera's settings as four tiles, the histogram, where it
// was taken on an offline map with Remove location, and Remove all details.
Item {
    id: info
    readonly property var i: PicturesApp.info
    readonly property bool ready: i.ok === true
    signal action(string id)             // a command of the window's list

    Flickable {
        id: flick
        anchors.fill: parent; anchors.margins: 14
        contentHeight: col.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            width: flick.width
            spacing: 10

            // ---- name and kind ----
            Item {
                width: parent.width; height: nameRow.height
                Row {
                    id: nameRow
                    width: parent.width - 22
                    Text { text: info.i.name || PicturesApp.name; elide: Text.ElideMiddle; width: Math.min(implicitWidth, parent.width - suffixText.implicitWidth); font.family: Tokens.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold; color: Tokens.sideText }
                    Text { id: suffixText; text: info.i.suffix || ""; font.family: Tokens.font; font.pixelSize: Theme.fs(15); color: Tokens.sideMuted }
                }
                PillButton { anchors.right: parent.right; anchors.verticalCenter: nameRow.verticalCenter; path: Icons.ic.rename; label: qsTr("Rename (F2)"); command: "rename"; onClicked: info.action(command) }
            }
            Flow {
                width: parent.width; spacing: 5
                Repeater {
                    model: [info.i.kind, info.i.megapixels, info.i.bytesText, info.i.profile].filter((x) => !!x)
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        height: 20; width: chipText.implicitWidth + 14
                        radius: Tokens.square ? 0 : 4
                        color: index === 0 ? (Tokens.mono ? Tokens.ink : Tokens.accSoft) : Tokens.tile
                        border.width: index === 0 ? 0 : 1; border.color: Tokens.ringOff
                        Text { id: chipText; anchors.centerIn: parent; text: modelData; font.family: Tokens.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; color: index === 0 ? (Tokens.mono ? Tokens.paper : Tokens.acc) : Tokens.sideText }
                    }
                }
            }
            Text { visible: !info.ready; text: qsTr("Reading the details…"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideMuted }

            // ---- when, which camera, where it is ----
            Column {
                visible: info.ready
                width: parent.width; spacing: 6
                Repeater {
                    model: [
                        { d: Icons.ic.cal, a: info.i.taken || "", b: info.i.takenLabel || "" },
                        { d: Icons.ic.camera, a: info.i.camera || qsTr("No camera details"), b: info.i.focal || "" },
                        { d: Icons.ic.folder, a: info.i.folderText || "", b: qsTr("%1 of %2").arg(PicturesApp.index + 1).arg(PicturesApp.folder.count) }
                    ]
                    delegate: Row {
                        required property var modelData
                        width: col.width; spacing: 8
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.1; path: modelData.d; color: Tokens.sideMuted }
                        Text { width: parent.width - 22 - rightText.implicitWidth - 8; text: modelData.a; elide: Text.ElideRight; font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideText }
                        Text { id: rightText; text: modelData.b; font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideMuted }
                    }
                }
            }
            // ---- the camera's settings as tiles ----
            Row {
                visible: info.ready && (info.i.exif || []).length > 0
                width: parent.width; spacing: 5
                Repeater {
                    model: info.i.exif || []
                    delegate: Rectangle {
                        required property var modelData
                        width: (col.width - 15) / 4; height: 40
                        radius: Tokens.square ? 0 : 4
                        color: Tokens.tile; border.width: 1; border.color: Tokens.ringOff
                        Column {
                            anchors.centerIn: parent
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.v; font.family: Tokens.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold; color: Tokens.sideText }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.l; font.family: Tokens.font; font.pixelSize: Theme.fs(10); color: Tokens.sideMuted }
                        }
                    }
                }
            }
            Histogram {
                visible: info.ready && (info.i.histogram || []).length > 0
                width: parent.width
                values: info.i.histogram || []
                clipped: info.i.clipped === true
            }

            // ---- where it was taken ----
            Rectangle {
                visible: info.ready && info.i.hasLocation === true
                width: parent.width; height: whereCol.height + 18
                radius: Tokens.ir
                color: Tokens.warnSoft; border.width: 1; border.color: Tokens.warnLine
                Column {
                    id: whereCol
                    x: 10; y: 9; width: parent.width - 20
                    spacing: 7
                    Row {
                        width: parent.width; spacing: 6
                        PathIcon { id: pinIcon; y: 1; size: 14; lineWidth: 2.2; path: Icons.ic.pin; color: Tokens.warnInk }
                        // Wraps in the wider fonts (Mono, Unix)
                        Text { width: parent.width - pinIcon.width - 6; wrapMode: Text.WordWrap; text: qsTr("This picture says where it was taken"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; color: Tokens.warnInk }
                    }
                    // The map, offline: the world's land, zoomed round the pin
                    Rectangle {
                        width: parent.width; height: 74
                        radius: Tokens.square ? 0 : 4
                        clip: true
                        color: Tokens.mono ? Tokens.paper : (Tokens.glass || Tokens.dark) ? Qt.rgba(1, 1, 1, 0.07) : Tokens.unix ? "#B9C3D6" : Tokens.gray ? "#C9CCEB" : "#E3ECF8"
                        border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
                        readonly property real zoom: 3.2
                        readonly property real px: info.i.mapX || 0
                        readonly property real py: info.i.mapY || 0
                        Shape {
                            x: parent.width / 2 - parent.px * parent.zoom
                            y: parent.height / 2 - parent.py * parent.zoom
                            scale: 1
                            transform: Scale { xScale: 3.2; yScale: 3.2 }
                            preferredRendererType: Shape.CurveRenderer
                            ShapePath {
                                strokeWidth: Tokens.mono ? 0.4 : 0
                                strokeColor: Tokens.mono ? Tokens.ink : "transparent"
                                fillColor: Tokens.mono ? Tokens.paper : (Tokens.glass || Tokens.dark) ? Qt.rgba(1, 1, 1, 0.34) : Tokens.unix ? "#8F96A8" : Tokens.gray ? "#9A9A9A" : "#B8C6DA"
                                PathSvg { path: World.land }
                            }
                        }
                        Rectangle { anchors.centerIn: parent; width: 22; height: 22; radius: 11; color: Tokens.warnFill; opacity: 0.25 }
                        Rectangle { anchors.centerIn: parent; width: 10; height: 10; radius: 5; color: Tokens.warnFill; border.width: 2; border.color: "#FFFFFF" }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.WordWrap
                        text: (info.i.latText || "") + ", " + (info.i.lonText || "") + qsTr(", from the camera's GPS. Anyone you send it to can see this.")
                        font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideMuted
                    }
                    Row {
                        width: parent.width; spacing: 6
                        PushButton { property string command: "removeLocation"; width: (parent.width - 6) / 2; text: qsTr("Remove location"); primary: true; fontSize: 12; onClicked: info.action(command) }
                        PushButton { property string command: "showOnMap"; width: (parent.width - 6) / 2; text: qsTr("Show on a map…"); fontSize: 12; onClicked: info.action(command) }
                    }
                }
            }

            // ---- remove everything ----
            Column {
                visible: info.ready
                width: parent.width; spacing: 4
                Item {
                    width: parent.width; height: 22
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; path: Icons.ic.eyeOff; color: Tokens.sideText }
                        Text { text: qsTr("Remove all details…"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; color: Tokens.sideText }
                    }
                    Text {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("all %1 ›").arg(info.i.detailCount || 0)
                        font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideMuted
                        MouseArea { anchors.fill: parent; onClicked: allList.visible = !allList.visible }
                    }
                    MouseArea { width: 160; height: parent.height; onClicked: info.action("removeAllDetails") }
                }
                Text {
                    width: parent.width; wrapMode: Text.WordWrap
                    text: info.i.inPlace ? qsTr("Camera, times, location and the camera's own notes, from this file (the picture itself untouched) or from a copy. Copies you export leave the location out unless you keep it.")
                                         : qsTr("This kind of file can't be changed in place: a copy without them is made beside it. Copies you export leave the location out unless you keep it.")
                    font.family: Tokens.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15; color: Tokens.sideMuted
                }
                Column {
                    id: allList
                    visible: false
                    width: parent.width; spacing: 2
                    Repeater {
                        model: info.i.all || []
                        delegate: Row {
                            required property var modelData
                            width: allList.width; spacing: 6
                            Text { width: parent.width * 0.45; text: modelData.name; elide: Text.ElideRight; font.family: Tokens.font; font.pixelSize: Theme.fs(11); color: Tokens.sideMuted }
                            Text { width: parent.width * 0.55 - 6; text: modelData.value; elide: Text.ElideRight; font.family: Tokens.font; font.pixelSize: Theme.fs(11); color: Tokens.sideText }
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick }
}
