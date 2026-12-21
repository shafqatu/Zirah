import QtQuick
import Zirah.Ui
import Zirah.Shell

// The card under the suitcase: since when, until when, and what's at home. It
// names no file and no folder: the numbers are all there is to know here.
Item {
    id: panel
    readonly property var trip: Travel.trip
    width: 340
    height: col.implicitHeight + 34
    focus: true
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Travelling")
    Column {
        id: col
        x: 17; y: 17; width: parent.width - 34
        spacing: 12
        Item {
            width: parent.width; height: Math.max(44, head.implicitHeight)
            IconBox { id: bag; size: 44; path: TravelLook.icons.bag; hue: TravelLook.leather; anchors.verticalCenter: parent.verticalCenter }
            Column {
                id: head
                anchors { left: bag.right; leftMargin: 12; right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: 1
                Line { width: parent.width; text: qsTr("Away since %1").arg(panel.trip.leftText || ""); size: 15.5; font.weight: Font.Bold; color: Theme.t.text }
                Line { width: parent.width; visible: text !== ""; text: panel.trip.backText ? qsTr("Back on %1").arg(panel.trip.backText) : ""; size: 12; color: Theme.t.muted }
            }
        }
        Line { width: parent.width; text: qsTr("These are at home, not on this computer:"); size: 12.5; color: Theme.t.text }
        Rectangle {
            width: parent.width; height: rows.height
            radius: VirusLook.cardR
            color: "transparent"
            border.width: 1; border.color: VirusLook.cardBorder
            Column {
                id: rows
                width: parent.width
                Repeater {
                    model: [{ d: VirusLook.icons.folder, hue: TravelLook.house, title: TravelLook.folders(panel.trip.folders || 0), text: Travel.sizeText(panel.trip.bytes || 0) },
                            { d: TravelLook.icons.key, hue: "#15803D", title: TravelLook.passwords(panel.trip.passwordsHome || 0), text: TravelLook.here(panel.trip.passwordsHere || 0) },
                            { d: VirusLook.icons.people, hue: "#0891B2", title: TravelLook.accounts((panel.trip.accounts || []).length), text: (panel.trip.accounts || []).join(", "), none: !(panel.trip.accounts || []).length }].filter((r) => !r.none)
                    Item {
                        id: row
                        required property var modelData
                        required property int index
                        width: rows.width; height: 47
                        Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: VirusLook.cardBorder }
                        IconBox { id: ib; x: 12; anchors.verticalCenter: parent.verticalCenter; size: 28; path: row.modelData.d; hue: row.modelData.hue }
                        Line { id: what; anchors { left: ib.right; leftMargin: 11; verticalCenter: parent.verticalCenter } text: row.modelData.title; strong: true; color: Theme.t.text; wrapMode: Text.NoWrap }
                        Line { anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter } width: Math.min(implicitWidth, parent.width - what.x - what.width - 22); text: row.modelData.text; size: 12; color: Theme.t.muted; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                    }
                }
            }
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            PushButton { height: 30; text: qsTr("Hide this sign"); onClicked: { Travel.setHidden(true); Shell.closePanels() } }
            PushButton { height: 30; primary: true; text: qsTr("I’m home…"); onClicked: { Shell.closePanels(); Travel.openWindow(["--unpack"]) } }
        }
    }
}
