import QtQuick
import Zirah.Ui
import "DiaryLook.js" as Look

// One steel locker door: a day an app can go back to (closed, with the
// version on its plate), the picked one standing open with the app inside, or
// an empty place for a day it wasn't used. The board LockerRewind.
Item {
    id: door
    property string mode: "closed"       // closed, open, empty
    property string plate: ""
    property var app: ({})
    property int icon: 44
    property bool small: false
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var s: Look.steel(t, c)
    readonly property real round: c.square ? 0 : 6

    component Plate: Rectangle {
        visible: door.plate !== ""
        width: Math.min(plateText.implicitWidth + (door.small ? 16 : 18), door.width - 10); height: plateText.implicitHeight + (door.small ? 4 : 6)
        radius: door.round
        color: door.s.plate
        border.width: door.s.plateEdge === "transparent" ? 0 : 1; border.color: door.s.plateEdge
        Text { id: plateText; anchors.centerIn: parent; width: Math.min(implicitWidth, parent.width - 8); elide: Text.ElideRight; textFormat: Text.PlainText; text: door.plate; color: door.s.plateInk; font.family: door.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
    }

    // Nobody home that day
    Canvas {
        visible: door.mode === "empty"
        anchors.fill: parent
        readonly property var key: [door.c.muted, door.round, width, height, visible]
        onKeyChanged: requestPaint()
        onPaint: {
            const x = getContext("2d")
            x.reset()
            x.strokeStyle = door.c.mono ? door.c.text : door.c.muted
            x.globalAlpha = door.c.mono ? 1 : 0.6
            x.lineWidth = 1.2
            x.setLineDash([4, 4])
            x.beginPath(); x.roundedRect(1, 1, width - 2, height - 2, door.round, door.round); x.stroke()
        }
        Text { anchors.centerIn: parent; width: parent.width - 8; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: qsTr("No locker"); color: door.c.muted; font.family: door.t.font; font.pixelSize: Theme.fs(12) }
    }

    Rectangle {
        visible: door.mode === "closed"
        anchors.fill: parent
        radius: door.round
        gradient: Gradient { GradientStop { position: 0; color: door.s.face } GradientStop { position: 1; color: door.s.face2 } }
        border.width: door.s.width; border.color: door.s.edge
        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 12
            spacing: 5
            Repeater { model: 3; delegate: Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: Math.min(34, door.width * 0.36); height: 3; color: door.s.slot } }
            Item { width: 1; height: door.small ? 6 : 8 }
            Plate { anchors.horizontalCenter: parent.horizontalCenter }
        }
        Rectangle { visible: !door.small; anchors.right: parent.right; anchors.rightMargin: 10; y: parent.height * 0.62; width: 6; height: 24; radius: door.c.square ? 0 : 3; color: door.s.slot }
    }

    Rectangle {
        visible: door.mode === "open"
        anchors.fill: parent
        radius: door.round
        color: door.s.inside
        border.width: door.s.width; border.color: door.s.edge
        clip: true
        // The door itself, swung open on its hinge
        Canvas {
            x: 0; y: 0
            width: 14; height: parent.height
            readonly property var key: [door.s.face, door.s.edge, height, visible]
            onKeyChanged: requestPaint()
            onPaint: {
                const x = getContext("2d")
                x.reset()
                x.beginPath(); x.moveTo(0, 0); x.lineTo(13, 6); x.lineTo(13, height - 2); x.lineTo(0, height); x.closePath()
                x.fillStyle = door.s.face2; x.fill()
                x.strokeStyle = door.s.edge; x.lineWidth = door.s.width; x.stroke()
            }
        }
        Column {
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: 4
            spacing: door.small ? 7 : 8
            DiaryIcon { anchors.horizontalCenter: parent.horizontalCenter; size: Math.min(door.icon, door.width * 0.5); app: door.app }
            Plate { anchors.horizontalCenter: parent.horizontalCenter }
        }
    }
}
