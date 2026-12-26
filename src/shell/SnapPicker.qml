import QtQuick
import Zirah.Ui
import Zirah.Shell

// Snap layouts: halves, quarters, or fill the screen.
// (upright: the left half of the screen is on the left in every language.)
Item {
    id: picker
    property int viewId: 0
    readonly property var t: Theme.t
    width: parent.width
    height: Math.max(86, hint.y + hint.implicitHeight + 4)      // (Urdu's letters are tall)

    component Zone: Rectangle {
        id: zone
        property string slot: ""
        // Where the window goes, in the shortcut sheet's words
        readonly property string name: ({ l: qsTr("Left half"), r: qsTr("Right half"), tl: qsTr("Top left"), tr: qsTr("Top right"),
                                           bl: qsTr("Bottom left"), br: qsTr("Bottom right"), c: qsTr("Fill the screen") })[slot] || ""
        radius: 3
        color: zm.containsMouse ? picker.t.accent : (picker.t.dark ? Qt.rgba(1, 1, 1, 0.3) : Qt.rgba(255 / 255, 255 / 255, 255 / 255, 0.85))
        border.width: picker.t.style === "mono" ? 1 : 0; border.color: "#000000"
        Accessible.role: Accessible.Button
        Accessible.name: name
        MouseArea { id: zm; anchors.fill: parent; hoverEnabled: true; onClicked: { Shell.snapWindow(picker.viewId, slot); Shell.closePanels() } }
        HoverTip { target: zone; hovered: zm.containsMouse; text: zone.name }
    }

    Text { id: title; x: 10; y: 4; text: qsTr("Snap layouts"); color: picker.t.muted; font.family: picker.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium }
    Row {
        id: shapes
        x: 10; y: Math.max(24, title.y + title.implicitHeight + 2)
        spacing: 8
        Rectangle {
            width: 66; height: 44; radius: 6; color: picker.t.tOff
            Grid { property bool upright: true; anchors.fill: parent; anchors.margins: 3; columns: 2; spacing: 3
                Zone { slot: "l"; width: 28.5; height: 38 } Zone { slot: "r"; width: 28.5; height: 38 } }
        }
        Rectangle {
            width: 66; height: 44; radius: 6; color: picker.t.tOff
            Grid { property bool upright: true; anchors.fill: parent; anchors.margins: 3; columns: 2; spacing: 3
                Zone { slot: "tl"; width: 28.5; height: 17.5 } Zone { slot: "tr"; width: 28.5; height: 17.5 }
                Zone { slot: "bl"; width: 28.5; height: 17.5 } Zone { slot: "br"; width: 28.5; height: 17.5 } }
        }
        Rectangle {
            width: 66; height: 44; radius: 6; color: picker.t.tOff
            Zone { slot: "c"; anchors.fill: parent; anchors.margins: 3 }
        }
    }
    Text { id: hint; x: 10; y: shapes.y + 46; width: parent.width - 20; elide: Text.ElideRight; text: qsTr("Or drag a window to an edge"); color: picker.t.muted; font.family: picker.t.font; font.pixelSize: Theme.fs(10) }
}
