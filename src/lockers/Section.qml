import QtQuick
import Zirah.Ui

// A card on a form: a small coloured title with its icon, an optional link
// on the right ("+ Add a port"), and the rows below.
Rectangle {
    id: sec
    property string title: ""
    property string icon: ""
    property string more: ""
    signal moreClicked(Item anchor)
    default property alias content: col.data
    width: parent ? parent.width : 400
    height: col.implicitHeight + 40
    radius: Look.ir
    color: Look.card
    border.width: 1
    border.color: Look.cardBorder
    readonly property color ink: Look.mono ? Look.ink : (Look.dark ? Qt.rgba(244 / 255, 244 / 255, 245 / 255, 0.8) : Look.heroOf("#4F46E5").ink)

    Row {
        x: 12; y: 10
        spacing: 7
        PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[sec.icon] || ""; size: 14; lineWidth: 2.2; color: sec.ink }
        Text { text: sec.title; color: sec.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
    }
    Text {
        id: link
        visible: sec.more !== ""
        anchors.right: parent.right; anchors.rightMargin: 12
        y: 10
        text: sec.more
        color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Medium
        MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: sec.moreClicked(link) }
        Accessible.role: Accessible.Button
        Accessible.name: sec.more
    }
    Column {
        id: col
        x: 12; y: 32
        width: parent.width - 24
        spacing: 7
    }
}
