import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// One workflow in the list: its small diagram, name, what starts it, its
// last run and its runs per day this week.
Rectangle {
    id: card
    required property var modelData
    signal opened(string id)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var w: modelData
    height: 170
    radius: Tokens.square ? 0 : 10
    color: c.card
    border.width: hover.containsMouse ? 2 : 1
    border.color: hover.containsMouse ? (Tokens.mono ? Tokens.ink : t.accent) : c.cardBorder
    clip: true

    Rectangle {
        id: top
        width: parent.width; height: 60
        color: Tokens.miniWash(card.w.hue)
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: card.c.divider }
        MiniDiagram { anchors.centerIn: parent; mini: card.w.mini; hue: card.w.hue }
    }
    Column {
        x: 12; y: top.height + 10
        width: parent.width - 24
        spacing: 6
        Row {
            spacing: 8
            Rectangle {
                width: 22; height: 22; radius: Tokens.square ? 0 : 5
                color: Tokens.squareBg(card.w.hue)
                border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
                PathIcon { anchors.centerIn: parent; path: Icons.flow; size: 14; color: Tokens.squareInk(card.w.hue); lineWidth: 2.2 }
            }
            Text { anchors.verticalCenter: parent.verticalCenter; width: card.width - 56; elide: Text.ElideRight; text: card.w.name; color: card.c.text; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; font.family: card.t.font }
        }
        Row {
            spacing: 6
            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: card.w.allowed ? Icons.starter(card.w.starterKind || "start") : Icons.eye; size: 13; color: card.c.muted }
            Text { anchors.verticalCenter: parent.verticalCenter; width: card.width - 44; elide: Text.ElideRight; text: card.w.starter; color: card.c.muted; font.pixelSize: Theme.fs(11.5); font.family: card.t.font }
        }
        Row {
            spacing: 8
            Pill {
                tone: card.w.res === "bad" ? "bad" : card.w.res === "view" ? "warn" : card.w.res === "ok" ? "ok" : "none"
                icon: card.w.res === "bad" ? Icons.warn : card.w.res === "view" ? Icons.eye : card.w.res === "ok" ? Icons.check : ""
                text: card.w.res === "bad" ? qsTr("Didn’t finish") : card.w.res === "view" ? qsTr("View only") : card.w.res === "ok" ? qsTr("Fine", "result") : qsTr("New")
            }
            Text { anchors.verticalCenter: parent.verticalCenter; text: card.w.lastText; color: card.c.muted; font.pixelSize: Theme.fs(11); font.family: card.t.font }
        }
        Rectangle { width: parent.width; height: 1; color: card.c.divider }
        Item {
            width: parent.width; height: 18
            Text { anchors.verticalCenter: parent.verticalCenter; text: card.w.countText; color: card.c.muted; font.pixelSize: Theme.fs(11); font.family: card.t.font }
            Row {
                anchors.right: parent.right; anchors.bottom: parent.bottom
                spacing: 3
                readonly property int peak: Math.max(1, ...card.w.days)
                Repeater {
                    model: card.w.days
                    delegate: Rectangle {
                        required property int modelData
                        anchors.bottom: parent.bottom
                        width: 6; height: modelData ? Math.max(3, modelData / parent.peak * 18) : 2
                        radius: 1
                        color: modelData ? (Tokens.mono ? Tokens.ink : Tokens.dark ? Tokens.mix(card.w.hue, "#FFFFFF", 0.25) : card.w.hue) : Theme.c.divider
                    }
                }
            }
        }
    }
    MouseArea {
        id: hover
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: card.opened(card.w.id)
        Accessible.role: Accessible.Button
        Accessible.name: card.w.name
    }
}
