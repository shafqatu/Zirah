import QtQuick
import Zirah.Ui
import Zirah.Store

// One sidebar row: a coloured icon box, the label and a count (the updates'
// count is filled with the accent), or a small heading.
Item {
    id: row
    property var entry: ({})
    property bool on: false
    signal clicked()
    readonly property var t: Theme.t
    readonly property bool head: entry.head !== undefined
    height: head ? 26 : 30

    Text {
        visible: row.head
        x: 10; anchors.bottom: parent.bottom; anchors.bottomMargin: 4
        text: row.entry.head || ""
        color: row.t.sideMuted; font.family: row.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
    }
    Rectangle {
        visible: !row.head
        anchors.fill: parent
        radius: Look.rowR
        color: row.on ? (Look.glass ? Qt.rgba(1, 1, 1, 0.16) : row.t.selBg) : (hover.containsMouse ? row.t.sideHover : "transparent")
        Rectangle {
            id: iconBox
            x: 8; anchors.verticalCenter: parent.verticalCenter
            width: 21; height: 21
            radius: Look.square ? 0 : 5
            visible: !row.entry.plain
            readonly property color hue: row.entry.hue || "#64748B"
            color: Look.mono ? (row.on ? row.t.selText : "transparent") : (Look.dark ? Look.rgba(hue, 0.22) : Look.mix(hue, "#FFFFFF", 0.86))
            border.width: Look.mono ? 1 : 0
            border.color: Look.mono ? (row.on ? row.t.selText : row.t.sideText) : "transparent"
            PathIcon {
                anchors.centerIn: parent
                path: Look.icons[row.entry.icon || "apps"]
                size: 13; lineWidth: 2.3
                color: Look.mono ? (row.on ? row.t.selBg : row.t.sideText) : (Look.dark ? Look.mix(iconBox.hue, "#FFFFFF", 0.45) : iconBox.hue)
            }
        }
        PathIcon {
            visible: !!row.entry.plain
            x: 9; anchors.verticalCenter: parent.verticalCenter
            path: Look.icons[row.entry.icon || "gear"]
            size: 18; lineWidth: 2
            color: row.on ? row.t.selText : row.t.sideText
        }
        Text {
            anchors.left: parent.left; anchors.leftMargin: 38
            anchors.right: countPill.left; anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            text: row.entry.label || ""
            elide: Text.ElideRight
            color: row.on ? row.t.selText : row.t.sideText
            font.family: row.t.font; font.pixelSize: Theme.fs(12.5); font.weight: row.on ? Font.DemiBold : Font.Normal
        }
        Rectangle {
            id: countPill
            readonly property string count: row.entry.count !== undefined ? String(row.entry.count) : ""
            visible: count !== ""
            anchors.right: parent.right; anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(18, countText.implicitWidth + 12); height: 18
            radius: Look.square ? 0 : 9
            color: row.entry.hot ? (Look.mono && row.on ? "#FFFFFF" : Look.accentFill)
                                 : (Look.mono ? "#FFFFFF" : (Look.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.07)))
            border.width: Look.mono && !row.entry.hot ? 1 : 0
            border.color: "#000000"
            Text {
                id: countText
                anchors.centerIn: parent
                text: countPill.count
                color: row.entry.hot ? (Look.mono && row.on ? "#000000" : "#FFFFFF") : (row.on ? row.t.selText : row.t.sideMuted)
                font.family: row.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
            }
        }
        MouseArea {
            id: hover
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: row.clicked()
        }
        Accessible.role: Accessible.Button
        Accessible.name: row.entry.label || ""
    }
}
