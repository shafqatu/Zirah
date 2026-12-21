import QtQuick
import Zirah.Ui
import "Paint.js" as Paint

// The card at the top of a page, in the page's own colour (as on the canvas
// boards): a pale wash on light pages, or deep with white text (`deep`). Its
// content is laid out by the page; the card sizes itself to it.
Rectangle {
    id: hero
    property color hue: "#6366F1"
    property bool deep: false
    property real padding: 16
    default property alias content: inner.data
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var p: Paint.hue(hue, t, c)
    readonly property var d: Paint.deep(hue, t, c)
    readonly property color text: deep ? d.text : c.text
    readonly property color muted: deep ? d.muted : c.muted
    implicitHeight: inner.childrenRect.height + 2 * padding
    radius: c.square ? 0 : 12
    clip: true
    border.width: deep && !c.mono ? 0 : 1
    border.color: deep ? c.text : p.border
    gradient: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0; color: hero.deep ? hero.d.a : hero.p.washA }
        GradientStop { position: 0.55; color: hero.deep ? Paint.mix(hero.d.a, hero.d.b, 0.6) : hero.p.washB }
        GradientStop { position: 1; color: hero.deep ? hero.d.b : hero.p.washC }
    }
    // The classic themes' bevel
    Rectangle {
        visible: hero.t.bevel === true && !hero.deep
        anchors.fill: parent; anchors.margins: 1
        color: "transparent"; border.width: 1; border.color: hero.t.bevelLight
        opacity: 0.8
    }
    Item {
        id: inner
        x: hero.padding; y: hero.padding
        width: hero.width - 2 * hero.padding
        height: childrenRect.height
    }
}
