import QtQuick

// The calculator's moulded body: a plastic or metal shell with a light rim
// along its top and a soft shadow on the window's backdrop. Mono and the
// classic looks get a hard shadow instead, as their own panels do.
Item {
    id: b
    property var pal
    property real radius: pal.square ? (pal.mono ? 10 : 0) : 20
    property bool brushed: false
    default property alias content: inner.data
    Rectangle {   // shadow
        visible: !b.pal.mono && !b.pal.bevel
        y: 6; width: parent.width; height: parent.height
        radius: b.radius + 2
        color: Qt.rgba(0, 0, 0, b.pal.dark ? 0.5 : 0.22)
    }
    Rectangle {   // Mono and the classic looks: a hard shadow
        visible: b.pal.mono || b.pal.bevel
        x: 4; y: 4; width: parent.width; height: parent.height
        radius: b.radius
        color: b.pal.mono ? b.pal.edge : Qt.rgba(0, 0, 0, 0.35)
    }
    Rectangle {
        id: shell
        anchors.fill: parent
        radius: b.radius
        border.width: b.pal.mono ? 2 : 1
        border.color: b.pal.edge
        gradient: Gradient {
            GradientStop { position: 0; color: b.pal.body1 }
            GradientStop { position: 1; color: b.pal.body2 }
        }
        // the rim: light along the top edge
        Rectangle {
            visible: !b.pal.mono
            anchors.fill: parent; anchors.margins: 1
            radius: Math.max(0, b.radius - 1)
            color: "transparent"
            border.width: b.pal.bevel ? 2 : 1
            border.color: b.pal.bevel ? b.pal.rim : Qt.rgba(1, 1, 1, b.pal.dark ? 0.10 : 0.7)
        }
        // brushed metal: fine lines
        Item {
            visible: b.brushed && !b.pal.mono && !b.pal.bevel
            anchors.fill: parent; anchors.margins: 2
            clip: true
            Column {
                spacing: 2
                Repeater {
                    model: b.brushed ? Math.max(0, Math.floor(shell.height / 3)) : 0
                    delegate: Rectangle {
                        required property int index
                        width: shell.width - 4; height: 1
                        color: Qt.rgba(1, 1, 1, index % 3 === 0 ? 0.06 : 0.025)
                    }
                }
            }
        }
        Item { id: inner; anchors.fill: parent }
    }
}
