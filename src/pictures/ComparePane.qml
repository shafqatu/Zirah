import QtQuick
import Zirah.Ui
import Zirah.Pictures
import "PicIcons.js" as Icons

// Compare (board step Compare, C): two to four pictures side by side, zoomed
// and moved together, each with its settings under it. Click one to choose it;
// keep it and send the others to Trash, or keep them all.
Item {
    id: cmp
    property var paths: []
    property int chosen: 0
    property var details: ({})
    signal keepChosen(string path, var others)
    signal keepAll()

    Row {
        id: row
        x: 14; y: 60; width: parent.width - 28; height: parent.height - y - 58
        spacing: 12
        Repeater {
            id: rep
            model: cmp.paths
            delegate: Item {
                id: side
                required property var modelData
                required property int index
                width: (row.width - row.spacing * (cmp.paths.length - 1)) / Math.max(1, cmp.paths.length)
                height: row.height
                property alias view: pv
                Rectangle {
                    anchors.fill: frameBox; anchors.margins: -3
                    visible: side.index === cmp.chosen
                    radius: Tokens.square ? 0 : 10
                    color: "transparent"; border.width: 2; border.color: Tokens.acc
                }
                Rectangle {
                    id: frameBox
                    width: parent.width; height: parent.height - 28
                    radius: Tokens.ir
                    clip: true
                    color: Tokens.stage
                    PictureView {
                        id: pv
                        anchors.fill: parent
                        source: side.modelData
                        // Each zooms and moves the next one; the last moves the first
                        partner: rep.count > 1 ? rep.itemAt((side.index + 1) % rep.count).view : null
                        onClicked: cmp.chosen = side.index
                    }
                    Rectangle {
                        x: 10; y: 10; height: 22; width: zt.implicitWidth + 16
                        radius: Tokens.square ? 0 : 4
                        color: Tokens.hud; border.width: Tokens.mono || Tokens.classic ? 1 : 0; border.color: Tokens.ink
                        Text { id: zt; anchors.centerIn: parent; text: Math.round(pv.zoom * 100) + "%"; font.family: Tokens.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; color: Tokens.hudInk }
                    }
                }
                Row {
                    anchors.bottom: parent.bottom
                    width: parent.width; height: 20
                    spacing: 8
                    Text { text: side.modelData.substring(side.modelData.lastIndexOf("/") + 1); elide: Text.ElideMiddle; width: Math.min(implicitWidth, parent.width * 0.5); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; color: Tokens.stageInk }
                    Text { width: parent.width * 0.5 - 8; elide: Text.ElideRight; text: cmp.details[side.modelData] || ""; font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.stageMuted }
                }
            }
        }
    }
    Row {
        x: 14; anchors.bottom: parent.bottom; anchors.bottomMargin: 14
        width: parent.width - 28; height: 30
        spacing: 8
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            height: 26; width: lockRow.implicitWidth + 20
            radius: Tokens.square ? 0 : 13
            color: Tokens.accSoft; border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
            Row {
                id: lockRow
                anchors.centerIn: parent; spacing: 6
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.6; path: Icons.ic.lock; color: Tokens.acc }
                Text { text: qsTr("Zoom and move together"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; color: Tokens.acc }
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 520
            elide: Text.ElideRight
            text: qsTr("Click the one to keep. Ctrl-click in the strip picks up to four.")
            font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.stageMuted
        }
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 14; anchors.bottom: parent.bottom; anchors.bottomMargin: 14
        spacing: 8
        PushButton { property string command: "keepAll"; text: qsTr("Keep all"); fontSize: 12; onClicked: cmp.keepAll() }
        PushButton {
            property string command: "keepChosen"
            primary: true; fontSize: 12
            text: cmp.paths.length > 2 ? qsTr("Keep the chosen one, the rest to Trash") : qsTr("Keep the chosen one, the other to Trash")
            onClicked: cmp.keepChosen(cmp.paths[cmp.chosen], cmp.paths.filter((p, i) => i !== cmp.chosen))
        }
    }
}
