import QtQuick
import QtQuick.Window

// Zirah Doctor's icon (board DoctorIcon): the professor as a doctor, white
// coat, stethoscope and head mirror (branding/professor/doctor), on a teal
// tile the way each theme draws its tiles: Frosted's soft mint, Glass's deep
// teal with its shine, Gel's round sweet, Unix Classic's bevelled square;
// Gray Classic and Mono show him alone. His upper body from 64 pixels, his
// head below (pick P6), in pen and ink in Mono.
//
//   DoctorIcon { size: 48 }
Item {
    id: icon
    property int size: 48
    property int maxSize: size
    // Off: his picture isn't read (AppIcon has one for every app)
    property bool wanted: true
    readonly property var t: Theme.t
    readonly property string look: t.style
    readonly property bool mono: look === "mono"
    readonly property bool bare: look === "gray" || mono
    // True when his picture is installed (AppIcon falls back to a drawing without it)
    readonly property bool available: picture.status === Image.Ready
    width: size; height: size

    // Each theme's tile (inset, corner, colours), as on the board
    readonly property real inset: bare ? 0 : look === "gel" ? 0.03 : 0.0625
    readonly property real corner: look === "gel" ? 0.5 : look === "unix" ? 0 : 0.25
    readonly property int line: size < 160 ? 1 : 2
    readonly property int bevel: Math.max(1, Math.round(size * 3 / 64))

    Rectangle {   // the shadow under the tile
        visible: !icon.bare && icon.look !== "unix" && icon.size >= 32
        x: tile.x; y: tile.y + Math.max(1, Math.round(icon.size * 0.03))
        width: tile.width; height: tile.height; radius: tile.radius
        color: icon.look === "frosted" ? Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.16) : Qt.rgba(0, 0, 0, 0.28)
        opacity: 0.8
    }
    Rectangle {
        id: tile
        visible: !icon.bare
        x: Math.round(icon.size * icon.inset); y: x
        width: icon.size - 2 * x; height: width
        radius: width * icon.corner
        clip: true
        border.width: icon.line
        border.color: icon.look === "frosted" ? Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.10)
                    : icon.look === "glass" ? Qt.rgba(1, 1, 1, 0.45)
                    : icon.look === "gel" ? "#0A5D55" : "#2A2D38"
        gradient: icon.look === "unix" ? null : (icon.look === "gel" ? gelFill : icon.look === "glass" ? glassFill : frostedFill)
        color: "#B4B8C5"
        Gradient { id: frostedFill; GradientStop { position: 0; color: "#DDF7F1" } GradientStop { position: 1; color: "#9BDACC" } }
        Gradient { id: glassFill; GradientStop { position: 0; color: "#22B3A4" } GradientStop { position: 1; color: "#0B524B" } }
        Gradient { id: gelFill; GradientStop { position: 0; color: "#9AF2E5" } GradientStop { position: 0.52; color: "#1DB5A5" } GradientStop { position: 1; color: "#0A6A61" } }
        Rectangle {   // Glass and Gel: the shine on the top
            visible: icon.look === "glass" || icon.look === "gel"
            x: parent.width * 0.04; y: parent.height * 0.03
            width: parent.width * 0.92; height: parent.height * 0.42
            radius: icon.look === "gel" ? width / 2 : parent.radius * 0.88
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.rgba(1, 1, 1, icon.look === "gel" ? 0.8 : 0.5) }
                GradientStop { position: 1; color: Qt.rgba(1, 1, 1, icon.look === "gel" ? 0 : 0.04) }
            }
        }
        Item {   // Unix Classic: the bevel
            visible: icon.look === "unix"
            anchors.fill: parent; anchors.margins: icon.line
            Rectangle { anchors { left: parent.left; right: parent.right; top: parent.top } height: icon.bevel; color: "#E6E8EE" }
            Rectangle { anchors { left: parent.left; top: parent.top; bottom: parent.bottom } width: icon.bevel; color: "#E6E8EE" }
            Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: icon.bevel; color: "#5E6373" }
            Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: icon.bevel; color: "#5E6373" }
        }
    }
    Image {
        id: picture
        // His picture: on the tile as drawn, or the whole square without one
        readonly property real px: icon.look === "gel" ? 0.06 : icon.look === "unix" ? 0.05 : 0.04
        readonly property real py: icon.look === "gel" ? 0.10 : 0.09
        readonly property real pw: icon.look === "gel" ? 0.88 : icon.look === "unix" ? 0.90 : 0.92
        x: icon.bare ? 0 : tile.x + tile.width * px
        y: icon.bare ? 0 : tile.y + tile.height * py
        width: icon.bare ? icon.size : tile.width * pw; height: width
        readonly property int want: Math.max(icon.size, icon.maxSize) * Math.max(1, Screen.devicePixelRatio)
        readonly property bool head: icon.size <= 48
        readonly property int file: head ? (want <= 32 ? 32 : want <= 48 ? 48 : want <= 64 ? 64 : 256)
                                         : (want <= 64 ? 64 : want <= 256 ? 256 : 512)
        source: !icon.wanted ? "" : "file:///usr/share/zirah/professor/doctor/icon-" + (head ? "head-" : "bust-") + (icon.mono ? "pen" : "ink") + "-" + file + ".webp"
        sourceSize: Qt.size(want, want)
        fillMode: Image.PreserveAspectFit
        smooth: true; mipmap: true
        // (The pen pictures are black lines on white paper: on Mono's black
        // night they show as a white card, as the professor does everywhere)
    }
}
