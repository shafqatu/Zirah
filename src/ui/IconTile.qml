import QtQuick
import Zirah.Ui

// A line icon on its tile, painted the theme's way: pastel in Frosted,
// tinted glass with a glossy top in Glass, a glossy gel drop in Gel, a
// bevelled grey tile in Unix Classic, an outlined grey one in Gray Classic
// and one-bit black and white in Mono. fg and bg are the Frosted colours,
// from which the other themes paint theirs: from the item's own colour, which
// is fg, or bg when the line is the light one (Console's light line on a dark
// tile), so no theme paints a light line on a light tile.
Item {
    id: tile
    property string path: ""
    property string fg: "#334155"
    property string bg: "#F1F5F9"
    property int size: 48
    readonly property var t: Theme.t
    readonly property string style: t.style
    readonly property bool small: size < 30

    function mix(a, b, amount) {
        function p(h) { return [1, 3, 5].map(i => parseInt(h.slice(i, i + 2), 16)) }
        const x = p(a), y = p(b)
        return "#" + x.map((v, i) => ("0" + Math.round(v + (y[i] - v) * amount).toString(16)).slice(-2)).join("")
    }
    function lightness(h) { return 0.2126 * parseInt(h.slice(1, 3), 16) + 0.7152 * parseInt(h.slice(3, 5), 16) + 0.0722 * parseInt(h.slice(5, 7), 16) }
    readonly property string ink: lightness(fg) > lightness(bg) ? bg : fg
    width: size; height: size

    readonly property real radius: {
        const k = size / 48
        switch (style) {
        case "glass": return small ? 5 : 11 * k
        case "gel": return small ? 6 : 14 * k
        case "unix": case "mono": return 0
        case "gray": return small ? 0 : 2
        default: return small ? 6 : 11 * k
        }
    }
    readonly property color glyph: {
        switch (style) {
        case "glass": case "gel": return "#FFFFFF"
        case "unix": return tile.mix(ink, "#000000", 0.2)
        case "gray": return tile.mix(ink, "#000000", 0.15)
        case "mono": return "#000000"
        default: return fg
        }
    }

    Rectangle {
        id: face
        anchors.fill: parent
        radius: tile.radius
        border.width: tile.style === "unix" ? 0 : 1
        border.color: {
            switch (tile.style) {
            case "glass": return Qt.rgba(1, 1, 1, 0.35)
            case "gel": return Qt.rgba(0, 0, 0, 0.18)
            case "gray": case "mono": return "#000000"
            default: return tile.t.tileBorder
            }
        }
        gradient: Gradient {
            GradientStop { position: 0; color: tile.style === "glass" ? tile.mix(tile.ink, "#FFFFFF", 0.35)
                                              : tile.style === "gel" ? tile.mix(tile.ink, "#FFFFFF", 0.55)
                                              : tile.style === "unix" ? "#B4B8C5" : tile.style === "gray" ? "#FFFFFF"
                                              : tile.style === "mono" ? "#FFFFFF" : tile.bg }
            GradientStop { position: 0.55; color: tile.style === "glass" ? tile.mix(tile.ink, "#FFFFFF", 0.15)
                                                 : tile.style === "gel" ? tile.mix(tile.ink, "#FFFFFF", 0.15)
                                                 : tile.style === "unix" ? "#B4B8C5" : tile.style === "gray" ? "#E6E6E6"
                                                 : tile.style === "mono" ? "#FFFFFF" : tile.bg }
            GradientStop { position: 1; color: tile.style === "glass" ? tile.ink
                                              : tile.style === "gel" ? tile.mix(tile.ink, "#000000", 0.15)
                                              : tile.style === "unix" ? "#B4B8C5" : tile.style === "gray" ? "#D4D4D4"
                                              : tile.style === "mono" ? "#FFFFFF" : tile.bg }
        }
        // Gloss on the top half (Glass, Gel)
        Rectangle {
            visible: tile.style === "glass" || tile.style === "gel"
            x: 1; y: 1; width: parent.width - 2; height: parent.height / 2 - 1
            radius: Math.max(0, tile.radius - 1)
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.rgba(1, 1, 1, tile.style === "gel" ? 0.7 : 0.35) }
                GradientStop { position: 1; color: Qt.rgba(1, 1, 1, tile.style === "gel" ? 0.12 : 0.05) }
            }
        }
        // Gray Classic: a white inner edge inside the black outline
        Rectangle {
            visible: tile.style === "gray" && !tile.small
            anchors.fill: parent; anchors.margins: 1
            color: "transparent"; border.width: 1; border.color: "#FFFFFF"
        }
        // Unix Classic: a two-pixel bevel, light at the top left
        Item {
            visible: tile.style === "unix"
            anchors.fill: parent
            readonly property int w: tile.small ? 1 : 2
            Rectangle { width: parent.width; height: parent.w; color: "#E6E8EE" }
            Rectangle { width: parent.w; height: parent.height; color: "#E6E8EE" }
            Rectangle { y: parent.height - parent.w; width: parent.width; height: parent.w; color: "#5E6373" }
            Rectangle { x: parent.width - parent.w; width: parent.w; height: parent.height; color: "#5E6373" }
        }
    }
    PathIcon {
        anchors.centerIn: parent
        size: Math.round(tile.size * (tile.small ? 0.64 : 0.54))
        lineWidth: tile.small ? 2 : 1.8
        path: tile.path
        color: tile.glyph
    }
}
