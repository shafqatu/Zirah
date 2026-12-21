import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Installer

// What an app in a box can reach, as a picture: the box in the middle with
// the app in it, what it reaches on the left (ticked, joined to it) and
// what it can't on the right (crossed off).
Item {
    id: walls
    property string icon: ""
    property string letter: "D"
    property color hue: "#BE123C"
    property string boxName: ""
    property string inside: ""
    // [{ title, sub }]
    property var reach: []
    property var walled: []
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property real itemW: Math.min(164, (width - roomW - 2 * 20) / 2)
    readonly property real roomW: 118
    readonly property real roomH: 132
    readonly property real rowH: 52
    implicitHeight: 3 * rowH + 8
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("It can reach: %1. It can’t reach: %2.").arg(reach.map(r => r.title).join(", ")).arg(walled.map(r => r.title).join(", "))

    readonly property real roomX: (width - roomW) / 2
    readonly property real roomY: (height - roomH) / 2

    // The joins
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: Look.mono ? Look.ink : Look.alpha(Look.ok, 0.7)
            strokeWidth: 1.5
            fillColor: "transparent"
            strokeStyle: ShapePath.DashLine
            dashPattern: [3, 3]
            PathSvg {
                path: [0, 1, 2].map(i => {
                    const y = 4 + i * walls.rowH + walls.rowH / 2 - 2
                    const ry = walls.roomY + 26 + i * 40
                    return "M" + walls.itemW + " " + y + " C" + (walls.itemW + 18) + " " + y + " " + (walls.roomX - 18) + " " + ry + " " + walls.roomX + " " + ry
                }).join(" ")
            }
        }
        ShapePath {
            strokeColor: Look.mono ? Look.ink : Look.alpha(Look.bad, 0.55)
            strokeWidth: 1.5
            fillColor: "transparent"
            strokeStyle: ShapePath.DashLine
            dashPattern: [3, 3]
            PathSvg {
                path: [0, 1, 2].map(i => {
                    const y = 4 + i * walls.rowH + walls.rowH / 2 - 2
                    const ry = walls.roomY + 26 + i * 40
                    const x2 = walls.width - walls.itemW
                    return "M" + (walls.roomX + walls.roomW) + " " + ry + " C" + (walls.roomX + walls.roomW + 18) + " " + ry + " " + (x2 - 18) + " " + y + " " + x2 + " " + y
                }).join(" ")
            }
        }
    }
    // The crosses on the right
    Repeater {
        model: 3
        delegate: PathIcon {
            required property int index
            x: walls.roomX + walls.roomW + 5
            y: walls.roomY + 26 + index * 40 - 6
            size: 12; lineWidth: 2.4
            path: Look.icons.cross
            color: Look.bad
        }
    }

    // The box, with the app in it
    Rectangle {
        x: walls.roomX; y: walls.roomY
        width: walls.roomW; height: walls.roomH
        radius: walls.c.square ? 0 : 14
        color: Look.mono ? Look.paper : walls.c.card
        border.width: 2; border.color: Look.mono ? Look.ink : Look.alpha(walls.hue, 0.7)
        Rectangle {
            visible: !Look.mono
            anchors.fill: parent; anchors.margins: 4
            radius: walls.c.square ? 0 : 11
            color: Look.alpha(walls.hue, walls.t.dark ? 0.12 : 0.05)
        }
        Item {
            id: appSlot
            anchors.horizontalCenter: parent.horizontalCenter
            y: 16
            width: 48; height: 48
            PackageIcon { anchors.fill: parent; size: 48; source: walls.icon }
            BoxTag { x: 48 - 15; y: 48 - 15; size: 19; letter: walls.letter; hue: walls.hue; border.width: 1.5; border.color: walls.t.dark ? "#26262A" : "#FFFFFF" }
        }
        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 70
            width: parent.width - 12
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; lineHeight: 0.95; text: walls.boxName; color: walls.c.text; font.family: walls.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: walls.inside; color: walls.c.muted; font.family: walls.t.font; font.pixelSize: Theme.fs(10.5) }
        }
    }

    component Tag: Rectangle {
        id: tag
        property var item: ({})
        property bool ok: true
        width: walls.itemW; height: walls.rowH - 8
        radius: walls.c.square ? 0 : 8
        color: walls.c.card
        border.width: 1; border.color: walls.c.cardBorder
        Rectangle {
            x: 7; anchors.verticalCenter: parent.verticalCenter
            width: 18; height: 18; radius: walls.c.square ? 0 : 9
            color: Look.mono ? Look.paper : Look.alpha(tag.ok ? Look.ok : Look.bad, 0.14)
            border.width: Look.mono ? 1 : 0; border.color: Look.ink
            PathIcon { anchors.centerIn: parent; size: 11; lineWidth: 2.6; path: tag.ok ? Look.icons.check : Look.icons.cross; color: tag.ok ? Look.ok : Look.bad }
        }
        Column {
            x: 30; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 35
            Text { width: parent.width; elide: Text.ElideRight; text: tag.item.title || ""; color: walls.c.text; font.family: walls.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
            Text { width: parent.width; elide: Text.ElideRight; text: tag.item.sub || ""; color: walls.c.muted; font.family: walls.t.font; font.pixelSize: Theme.fs(10.5) }
        }
    }
    Repeater {
        model: walls.reach
        delegate: Tag { required property var modelData; required property int index; x: 0; y: 4 + index * walls.rowH; item: modelData; ok: true }
    }
    Repeater {
        model: walls.walled
        delegate: Tag { required property var modelData; required property int index; x: walls.width - walls.itemW; y: 4 + index * walls.rowH; item: modelData; ok: false }
    }
}
