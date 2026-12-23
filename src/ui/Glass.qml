import QtQuick
import Zirah.Ui

// A panel surface in the current theme: translucent glass, glossy gel,
// beveled classic or flat mono, depending on the theme. kind picks the tokens.
Item {
    id: glass
    property string kind: "pop"      // bar, pop, dock, card, field, tile, menu (solid, for in-app menus)
    property real radius: kind === "bar" ? 0 : (kind === "dock" ? t.dockRadius : (kind === "tile" ? t.tileRadius : t.popRadius))
    property color fill: kind === "menu" ? t.popSolid : kind === "bar" ? t.barBg : (kind === "dock" ? t.dockBg : (kind === "card" ? t.cardBg : (kind === "field" ? t.fieldBg : popFill)))
    // Cards (pop: the top bar's, notifications, the clipboard…) are never
    // clearer than windows (0.9.7): solid where windows show nothing behind
    // them (no blur, or See-through windows at Solid), else at most as clear
    // as a window's glass (Theme.winClear)
    readonly property color popFill: {
        const f = Qt.color(t.popBg), clear = Math.min(1 - f.a, Theme.winClear)
        return clear <= 0 ? t.popSolid : Qt.rgba(f.r, f.g, f.b, 1 - clear)
    }
    property color border: kind === "menu" ? (t.bevel || t.style === "mono" ? t.popBorder : (t.dark ? Qt.rgba(1, 1, 1, 0.25) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.14))) : kind === "bar" ? t.barBorder : (kind === "dock" ? t.dockBorder : (kind === "card" ? t.cardBorder : (kind === "field" ? t.fieldBorder : t.popBorder)))
    property bool shadow: kind === "pop" || kind === "dock" || kind === "menu"
    readonly property var t: Theme.t
    // See-through, 0 (solid) to 1 (clear), as the person set it; -1 keeps the
    // theme's own. The panel's solid colour at that strength replaces the fill
    // (the gel bar's gradient and the hard shadow fade with it).
    property real see: kind === "bar" ? Theme.barSee : (kind === "dock" ? Theme.dockSee : -1)
    readonly property bool seeSet: see >= 0
    readonly property color solid: kind === "bar" ? t.barSolid : (kind === "dock" ? t.dockSolid : t.popSolid)
    readonly property real body: seeSet ? Math.max(0, Math.min(1, 1 - see)) : 1

    // Hard offset shadow for the classic themes; the compositor draws soft ones.
    Rectangle {
        visible: glass.shadow && glass.t.hardShadow
        opacity: glass.body
        x: glass.t.style === "unix" ? 3 : 2; y: x
        width: parent.width; height: parent.height
        radius: glass.radius
        color: glass.t.style === "mono" ? "#000000" : Qt.rgba(0, 0, 0, 0.35)
    }

    // Soft shadow for in-app menus in the modern themes (no compositor blur there)
    Repeater {
        model: glass.kind === "menu" && !glass.t.hardShadow ? 3 : 0
        delegate: Rectangle {
            required property int index
            x: -index; y: 2 + index * 2
            width: glass.width + 2 * index; height: glass.height + index
            radius: glass.radius + index
            color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.07 - index * 0.02)
        }
    }

    Rectangle {
        id: base
        anchors.fill: parent
        radius: glass.radius
        color: glass.seeSet ? Qt.rgba(glass.solid.r, glass.solid.g, glass.solid.b, glass.body) : glass.fill
        border.width: 1
        border.color: glass.border
    }

    // Gel's top bar: a white-to-silver gradient (stays on the Basic level too).
    Rectangle {
        visible: glass.kind === "bar" && glass.t.barGrad.length === 3
        opacity: glass.body
        anchors.fill: parent
        anchors.bottomMargin: 1
        gradient: Gradient {
            GradientStop { position: 0.0; color: glass.t.barGrad[0] || "transparent" }
            GradientStop { position: 0.55; color: glass.t.barGrad[1] || "transparent" }
            GradientStop { position: 1.0; color: glass.t.barGrad[2] || "transparent" }
        }
    }

    // Gloss: a bright top half that fades, like the design's gel and glass.
    Rectangle {
        visible: glass.t.gloss && glass.kind !== "field"
        anchors.fill: parent
        anchors.margins: 1
        radius: Math.max(0, glass.radius - 1)
        gradient: Gradient {
            GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.30) }
            GradientStop { position: 0.46; color: Qt.rgba(1, 1, 1, 0.10) }
            GradientStop { position: 0.54; color: Qt.rgba(1, 1, 1, 0.02) }
            GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0.10) }
        }
    }

    // Bevel: light top/left, dark bottom/right.
    Item {
        visible: glass.t.bevel
        anchors.fill: parent
        anchors.margins: 1
        readonly property int w: glass.t.style === "unix" ? 2 : 1
        Rectangle { anchors { left: parent.left; right: parent.right; top: parent.top } height: parent.w; color: glass.t.bevelLight }
        Rectangle { anchors { left: parent.left; top: parent.top; bottom: parent.bottom } width: parent.w; color: glass.t.bevelLight }
        Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: parent.w; color: glass.t.bevelDark }
        Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: parent.w; color: glass.t.bevelDark }
    }
}
