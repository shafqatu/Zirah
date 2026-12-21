import QtQuick
import Zirah.Ui

// A round avatar with the person's initials.
Rectangle {
    id: avatar
    property string name: ""
    property int size: 84
    property color ring: "transparent"
    readonly property var t: Theme.t
    width: size; height: size; radius: size / 2
    color: t.accent
    border.width: 3
    border.color: ring

    function initials(n) {
        let out = ""
        for (const part of n.split(" ").filter(p => p.length)) { out += part[0].toUpperCase(); if (out.length === 2) break }
        return out
    }
    Text {
        anchors.centerIn: parent
        text: avatar.initials(avatar.name)
        color: avatar.t.onAccent
        font.family: avatar.t.font
        font.pixelSize: avatar.size / 3
        font.weight: Font.DemiBold
    }
}
