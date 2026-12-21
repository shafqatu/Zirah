import QtQuick
import Zirah.Ui
import Zirah.Store

// The labels apps carry: Proprietary (its source isn't shared) and Community
// (anyone can publish it; Flathub checked how it's built, not who made it).
Rectangle {
    id: label
    property string kind: "prop"      // prop, community, checked
    property real fontSize: 11
    readonly property var info: ({
        prop: { text: qsTr("Proprietary"), icon: "copyright" },
        community: { text: qsTr("Community"), icon: "people" },
        checked: { text: qsTr("Checked publisher"), icon: "checked" }
    })[kind]
    readonly property color ink: kind === "community" ? Look.tone("warn").ink : (kind === "checked" ? Look.accent : Theme.c.text)
    implicitWidth: row.implicitWidth + 14
    implicitHeight: Math.round(fontSize * 1.9)
    radius: Look.pillR
    color: Look.mono ? Look.paper : (kind === "community" ? Look.tone("warn").soft : (kind === "checked" ? Look.accentSoft : (Look.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(1, 1, 1, 0.7))))
    border.width: 1
    border.color: Look.mono ? Look.ink : (kind === "prop" ? Look.cardBorder : "transparent")
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 5
        PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[label.info.icon]; size: Math.round(label.fontSize * 1.05); lineWidth: 2.3; color: label.ink }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: label.info.text
            color: label.ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(label.fontSize); font.weight: Font.DemiBold
        }
    }
}
