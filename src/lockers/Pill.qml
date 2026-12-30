import QtQuick
import Zirah.Ui

// A small rounded label: an icon and a few words, in a status colour.
Rectangle {
    id: pill
    property string text: ""
    property string icon: ""
    property string tone: "none"          // ok, warn, bad, info, none
    property real fontSize: 11
    property bool strong: false
    readonly property var colors: Look.tone(tone)
    // Its words measured apart: given less width, they're cut short, not the icon
    TextMetrics { id: words; text: label.text; font: label.font }
    readonly property real iconRoom: icon !== "" ? Math.round(fontSize * 1.1) + 5 : 0
    readonly property bool cut: label.truncated
    implicitWidth: Math.ceil(words.advanceWidth) + iconRoom + 14
    implicitHeight: Math.round(fontSize * 1.9)
    radius: Look.pillR
    color: colors.soft
    border.width: Look.mono ? 1 : 0
    border.color: Look.ink
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 5
        PathIcon {
            visible: pill.icon !== ""
            anchors.verticalCenter: parent.verticalCenter
            path: Look.icons[pill.icon] || pill.icon
            size: Math.round(pill.fontSize * 1.1)
            lineWidth: 2.4
            color: pill.colors.ink
        }
        Text {
            id: label
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, Math.min(Math.ceil(words.advanceWidth) + 1, pill.width - 14 - pill.iconRoom))
            elide: Text.ElideRight
            text: pill.text
            color: pill.colors.ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(pill.fontSize); font.weight: pill.strong ? Font.DemiBold : Font.Normal
        }
    }
}
