import QtQuick
import Zirah.Ui
import Zirah.Installer

// A Linux box's tag: its letter on its colour (the badge Lockers puts on its
// apps), D for the Debian apps box, F for the Fedora box.
Rectangle {
    id: tag
    property string letter: "D"
    property color hue: "#BE123C"
    property int size: 20
    property string name: ""            // the box's name: its tip and screen readers' words, when it's on an app's icon
    width: size; height: size
    radius: Theme.c.square ? 0 : Math.round(size * 0.28)
    color: Look.mono ? Look.ink : hue
    border.width: Look.mono ? 1 : 0
    border.color: Look.mono ? Look.paper : "#FFFFFF"
    Text {
        anchors.centerIn: parent
        text: tag.letter
        color: Look.mono ? Look.paper : "#FFFFFF"
        font.family: Theme.t.font; font.weight: Font.Black; font.pixelSize: Math.round(tag.size * 0.58)
    }
    Accessible.role: Accessible.Graphic
    Accessible.name: name
    HoverHandler { id: tagHover; enabled: tag.name !== "" }
    HoverTip { target: tag; hovered: tagHover.hovered; text: tag.name }
}
