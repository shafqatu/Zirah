import QtQuick
import QtQuick.Effects
import Zirah.Ui

// A Windows app's own icon (the program's, 256 px where it has one), as
// Software and its page show it; a Zirah letter tile in a colour from its
// name when the picture isn't there (yet). Mono shows it in black and white
// and Unix Classic in muted colours, as AppIcon does.
Item {
    id: wi
    property string source: ""       // an absolute path, or ""
    property string name: ""
    property string key: name        // what the tile's colour comes from (the app's id)
    property int size: 32
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool drawn: picture.status === Image.Ready
    width: size; height: size

    // Zirah's hues, not the program's (as Web Apps' letter tiles)
    function hueOf(id) {
        const hues = ["#0F766E", "#B45309", "#6D28D9", "#BE185D", "#475569", "#047857", "#4F46E5", "#0369A1", "#C2410C", "#1D4ED8"]
        let h = 0
        for (let i = 0; i < id.length; ++i) h = (h * 31 + id.charCodeAt(i)) % 9973
        return hues[h % hues.length]
    }
    readonly property string letter: {
        const m = (name || "?").match(/[A-Za-z0-9]/)
        return (m ? m[0] : "?").toUpperCase()
    }

    Image {
        id: picture
        anchors.fill: parent
        visible: wi.drawn
        source: wi.source.startsWith("/") ? "file://" + wi.source : ""
        sourceSize: Qt.size(wi.size * 2, wi.size * 2)
        fillMode: Image.PreserveAspectFit
        smooth: true
        asynchronous: true
        readonly property bool toned: wi.t.style === "mono" || wi.t.style === "unix"
        layer.enabled: toned && visible
        layer.effect: MultiEffect {
            saturation: wi.t.style === "mono" ? -1 : -0.45
            contrast: wi.t.style === "mono" ? 0.55 : 0
        }
    }
    Rectangle {
        visible: !wi.drawn
        anchors.fill: parent
        radius: wi.c.square ? 0 : Math.round(wi.size * 0.24)
        color: wi.c.mono ? "#FFFFFF" : wi.hueOf(wi.key)
        border.width: wi.c.mono ? Math.max(1, Math.round(wi.size / 24)) : 0
        border.color: "#000000"
        // A little window in the corner: a program, not a site
        Rectangle {
            visible: wi.size >= 28
            x: parent.width * 0.62; y: parent.height * 0.62
            width: parent.width * 0.26; height: parent.height * 0.22
            radius: wi.c.square ? 0 : 2
            color: "transparent"
            border.width: Math.max(1, wi.size / 40)
            border.color: wi.c.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.75)
            Rectangle { width: parent.width; height: Math.max(1, parent.height * 0.3); color: parent.border.color }
        }
        Text {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -wi.size * 0.03
            anchors.horizontalCenterOffset: wi.size >= 28 ? -wi.size * 0.06 : 0
            text: wi.letter
            color: wi.c.mono ? "#000000" : "#FFFFFF"
            font.family: wi.t.font; font.pixelSize: Math.round(wi.size * 0.5); font.weight: Font.Bold
        }
    }
    Accessible.role: Accessible.Graphic
    Accessible.name: name
}
