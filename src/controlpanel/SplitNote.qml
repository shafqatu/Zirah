import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Sharing & Casting became two pages in 0.9.14, Remote access and Casting,
// and Nearby Share an entry that opens its app: a note at the top of both,
// with the ways to the others, until it's closed (ControlPanel.splitNote:
// not on a fresh install). Nothing was turned on or off by the move.
Rectangle {
    id: note
    property var host
    property string here: "remote"          // remote | casting: the page it's on
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var p: Paint.hue(c.accent, t, c)
    visible: ControlPanel.splitNote
    height: visible ? Math.max(words.implicitHeight, buttons.height) + 24 : 0
    radius: c.square ? 0 : 10
    color: c.mono ? c.bg : p.wash
    border.width: 1
    border.color: c.mono ? c.text : p.line
    Accessible.role: Accessible.Note
    Accessible.name: title.text + ". " + body.text

    PathIcon {
        id: mark
        x: 14; anchors.verticalCenter: parent.verticalCenter
        size: 20; color: note.c.mono ? note.c.text : note.p.ink
        path: "M4 12h11 M11 7.5l4.5 4.5-4.5 4.5 M20 5v14"
    }
    Column {
        id: words
        x: mark.x + mark.width + 12
        anchors.verticalCenter: parent.verticalCenter
        width: buttons.x - x - 14
        spacing: 2
        Text {
            id: title
            width: parent.width; wrapMode: Text.Wrap
            text: note.here === "casting" ? qsTr("Casting has its own page now") : qsTr("Sharing & Casting is now two pages")
            color: note.c.text; font.family: note.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        }
        Text {
            id: body
            width: parent.width; wrapMode: Text.Wrap
            text: note.here === "casting" ? qsTr("It was in Sharing & Casting. Nothing was turned on or off.")
                                          : qsTr("Remote access, here, and Casting. Nearby Share opens from Control Panel too. Nothing was turned on or off.")
            color: note.c.muted; font.family: note.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Row {
        id: buttons
        anchors.right: parent.right; anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
        PushButton {
            anchors.verticalCenter: parent.verticalCenter
            fontSize: 12; padding: 12
            text: note.here === "casting" ? qsTr("Remote access") : qsTr("Casting")
            onClicked: if (note.host) note.host.open(note.here === "casting" ? "remote" : "casting")
        }
        PushButton {
            visible: note.here !== "casting"
            anchors.verticalCenter: parent.verticalCenter
            fontSize: 12; padding: 12
            text: qsTr("Nearby Share") + " ↗"
            onClicked: if (note.host) note.host.open("nearby")
        }
        Rectangle {
            id: closeButton
            anchors.verticalCenter: parent.verticalCenter
            width: 26; height: 26; radius: note.c.square ? 0 : 13
            color: closeMouse.containsMouse ? note.c.hover : "transparent"
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Close this note")
            Accessible.onPressAction: ControlPanel.closeSplitNote()
            Keys.onReturnPressed: ControlPanel.closeSplitNote()
            Keys.onSpacePressed: ControlPanel.closeSplitNote()
            PathIcon { anchors.centerIn: parent; size: 14; color: note.c.muted; path: "M6 6l12 12 M18 6L6 18" }
            MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: ControlPanel.closeSplitNote() }
            HoverTip { target: closeButton; hovered: closeMouse.containsMouse; text: qsTr("Close this note") }
        }
    }
}
