import QtQuick
import Zirah.Ui

// One saved password: its letter, name and user, and what it's for.
PlainCard {
    id: card
    property var what: ({})
    property bool here: true
    signal sent()
    readonly property var use: TravelLook.use(what.use)
    activeFocusOnTab: true
    border.width: activeFocus ? 2 : 1
    border.color: activeFocus ? VirusLook.accent : VirusLook.cardBorder
    Accessible.role: Accessible.Button
    Accessible.name: (what.title || what.site || "") + ", " + (what.username || "")
    Accessible.description: here ? qsTr("Leave it at home") : qsTr("Bring it along")
    Keys.onSpacePressed: card.sent()
    Keys.onReturnPressed: card.sent()
    Rectangle {
        id: letter
        x: 12; anchors.verticalCenter: parent.verticalCenter
        width: 34; height: 34; radius: VirusLook.boxR
        color: TravelLook.fill(card.use.hue)
        Line { anchors.centerIn: parent; text: String(card.what.title || card.what.site || "?").charAt(0).toUpperCase(); size: 16; font.weight: Font.Bold; color: VirusLook.mono ? VirusLook.paper : "#FFFFFF" }
    }
    TwoLines {
        anchors { left: letter.right; leftMargin: 12; right: why.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
        title: card.what.title || card.what.site || ""; text: card.what.username || ""
        titleSize: 13; textSize: 11.5; one: true
    }
    Line { id: why; anchors { right: move.left; rightMargin: 6; verticalCenter: parent.verticalCenter } text: card.what.kind === "passkey" ? qsTr("Passkey") : card.use.text; size: 11.5; soft: true }
    Rectangle {
        id: move
        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
        width: 26; height: 26; radius: VirusLook.square ? 0 : 13
        color: mouse.containsMouse ? Theme.c.hover : "transparent"
        PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.6; path: card.here ? VirusLook.icons.cross : TravelLook.icons.plus; color: mouse.containsMouse ? Theme.c.text : Theme.c.muted }
        // (the card takes the hover: the pointer over the × or +)
        readonly property bool over: mouse.containsMouse && mouse.mouseX >= move.x - 4
        HoverTip { target: move; hovered: move.over; text: card.here ? qsTr("Leave it at home") : qsTr("Bring it along") }
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: card.sent() }
}
