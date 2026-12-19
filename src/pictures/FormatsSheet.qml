import QtQuick
import Ferrix.Ui
import Ferrix.Pictures
import "PicIcons.js" as Icons

// What Ferrix Pictures opens and saves, and the walls round it (board step
// Formats): the kinds in groups (bold ones it can also save as), and what the
// app may and may not touch.
Item {
    id: sheet
    signal closed()
    visible: false
    function open() { groups = PicturesApp.formats(); visible = true; forceActiveFocus() }
    property var groups: []
    Keys.onEscapePressed: { visible = false; closed() }
    Rectangle { anchors.fill: parent; color: Tokens.mono ? Qt.rgba(1, 1, 1, 0.6) : (Tokens.glass || Tokens.dark) ? Qt.rgba(0, 0, 0, 0.5) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32); MouseArea { anchors.fill: parent; onClicked: { sheet.visible = false; sheet.closed() } } }
    Rectangle {
        id: card
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 960); height: Math.min(parent.height - 40, 640)
        radius: Tokens.r
        color: Theme.t.cBg.a < 1 ? Theme.t.cSolid : Theme.t.cBg
        border.width: 1; border.color: Tokens.popBorder
        MouseArea { anchors.fill: parent }
        Row {
            anchors.fill: parent; anchors.margins: 18
            spacing: 18
            Column {
                width: parent.width - 300; spacing: 12
                Row {
                    spacing: 10
                    Text { text: qsTr("Every picture you're likely to meet"); font.family: Tokens.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold; color: Tokens.text }
                    Text { anchors.baseline: parent.children[0].baseline; text: qsTr("Opens all of these. Bold ones it can also save as."); font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.muted }
                }
                Grid {
                    columns: 2; spacing: 10
                    Repeater {
                        model: sheet.groups
                        delegate: Rectangle {
                            required property var modelData
                            width: (card.width - 36 - 300 - 18 - 10) / 2; height: groupCol.height + 22
                            radius: Tokens.ir
                            color: Tokens.hueSoft(modelData.hue)
                            border.width: 1; border.color: Tokens.hueLine(modelData.hue)
                            Column {
                                id: groupCol
                                x: 11; y: 11; width: parent.width - 22; spacing: 8
                                Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 24; height: 24; radius: Tokens.square ? 0 : 4
                                        color: Tokens.mono ? Tokens.ink : modelData.hue
                                        PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.3; path: Icons.ic[modelData.icon] || Icons.ic.image; color: "#FFFFFF" }
                                    }
                                    Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.title; font.family: Tokens.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold; color: Tokens.text }
                                }
                                Text { width: parent.width; wrapMode: Text.WordWrap; text: modelData.note; font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.muted }
                                Flow {
                                    width: parent.width; spacing: 5
                                    Repeater {
                                        model: modelData.kinds
                                        delegate: Rectangle {
                                            required property var modelData
                                            height: 22; width: kt.implicitWidth + 14
                                            radius: Tokens.square ? 0 : 4
                                            color: modelData.saves ? (Tokens.mono ? Tokens.ink : Tokens.accSoft) : Tokens.tile
                                            border.width: 1; border.color: modelData.saves ? Tokens.acc : Tokens.ringOff
                                            Text { id: kt; anchors.centerIn: parent; text: modelData.name; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: modelData.saves ? Font.Bold : Font.Medium; color: modelData.saves ? (Tokens.mono ? Tokens.paper : Tokens.acc) : Tokens.text }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.WordWrap
                    text: qsTr("Not openable: pictures locked by another app. Layered files (PSD, XCF, Krita) show their flattened picture; Paint or their own app edits the layers.")
                    font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.muted
                }
            }
            Rectangle {
                width: 282; height: parent.height
                radius: Tokens.ir
                color: Tokens.mono ? Tokens.paper : Theme.t.sideSolid
                border.width: 1; border.color: Tokens.ringOff
                Column {
                    x: 12; y: 12; width: parent.width - 24; spacing: 8
                    Text { text: qsTr("Walls round every picture"); font.family: Tokens.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold; color: Tokens.sideText }
                    Text { width: parent.width; wrapMode: Text.WordWrap; text: qsTr("A picture from the internet can be built to attack the program reading it, so Ferrix Pictures reads pictures behind an AppArmor profile, like Ferrix Reader."); font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideMuted }
                    Repeater {
                        model: [
                            { ok: true, d: Icons.ic.folder, t: qsTr("Your pictures, documents and drives"), x: qsTr("Reads and saves them, as you") },
                            { ok: false, d: Icons.ic.netOff, t: qsTr("No network at all"), x: qsTr("Nothing in a picture can call home. Show on a map hands the place to your browser, after you click.") },
                            { ok: false, d: Icons.ic.key, t: qsTr("Not your keys or passwords"), x: qsTr("~/.ssh, ~/.gnupg, the keyring and browser data stay shut") },
                            { ok: false, d: Icons.ic.prog, t: qsTr("Starts no programs"), x: qsTr("Open with goes through Ferrix's launcher") },
                            { ok: true, d: Icons.ic.grid, t: qsTr("Files' previews too"), x: qsTr("HEIC, raw, PSD and the other rarer kinds are read for Files by this same walled reader") }
                        ]
                        delegate: Rectangle {
                            required property var modelData
                            width: parent.width; height: wallCol.height + 14
                            radius: Tokens.ir
                            color: modelData.ok ? Tokens.okSoft : Tokens.badSoft
                            border.width: 1; border.color: Tokens.mono ? Tokens.ink : modelData.ok ? Qt.rgba(0.09, 0.64, 0.29, 0.4) : Qt.rgba(0.86, 0.15, 0.15, 0.4)
                            Rectangle {
                                x: 8; y: 8; width: 22; height: 22; radius: Tokens.square ? 0 : 4
                                color: modelData.ok ? Tokens.okFill : (Tokens.mono ? Tokens.ink : Tokens.badInk)
                                PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.3; path: modelData.d; color: "#FFFFFF" }
                            }
                            Column {
                                id: wallCol
                                x: 38; y: 7; width: parent.width - 46; spacing: 1
                                Text { width: parent.width; wrapMode: Text.WordWrap; text: modelData.t; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; color: Tokens.sideText }
                                Text { width: parent.width; wrapMode: Text.WordWrap; text: modelData.x; font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideMuted }
                            }
                        }
                    }
                }
            }
        }
        PillButton { anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 8; path: Icons.ic.close; label: qsTr("Close"); onClicked: { sheet.visible = false; sheet.closed() } }
    }
}
