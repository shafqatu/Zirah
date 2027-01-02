import QtQuick
import Zirah.Ui

// A panel floating on a window's backdrop (WindowBackdrop), as in USB Maker:
// the sidebar ("side") or the content ("content"). Rounded, with a light edge
// and a soft shadow in the glassy themes; bevelled in the classic ones; a
// black outline and hard shadow in Mono. Children go inside, clipped to it.
Item {
    id: panel
    property string kind: "content"         // content | side
    default property alias content: inner.data
    readonly property var t: Theme.t
    readonly property real radius: t.panelRadius
    // As designed, see-through where the theme is: the backdrop under the
    // panel is the window's own and opaque on the Basic level (a softened
    // copy of the wallpaper there), blurred desktop otherwise
    readonly property color fill: kind === "side" ? t.sideTint : t.cTint

    // Shadow: soft (two offsets) or hard (Mono, Gray Classic)
    Rectangle {
        visible: panel.t.panelShadow !== "transparent" && !panel.t.hardShadow && Qt.color(panel.t.panelShadow).a > 0
        x: 0; y: 4; width: parent.width; height: parent.height
        radius: panel.radius + 2
        color: panel.t.panelShadow
        opacity: 0.6
    }
    Rectangle {
        visible: panel.t.hardShadow === true && panel.t.panelShadow !== "transparent"
        x: 3; y: 3; width: parent.width; height: parent.height
        color: panel.t.panelShadow
    }
    Rectangle {
        id: face
        anchors.fill: parent
        radius: panel.radius
        color: panel.kind === "side" && panel.t.sideGrad.length === 2 ? "transparent" : panel.fill
        gradient: panel.kind === "side" && panel.t.sideGrad.length === 2 ? sideGradient : null
        border.width: 1
        border.color: panel.t.panelBorder
        Gradient {
            id: sideGradient
            GradientStop { position: 0; color: panel.t.sideGrad[0] || "transparent" }
            GradientStop { position: 1; color: panel.t.sideGrad[1] || "transparent" }
        }
    }
    // Glass (0.9.14): a second pane laid on the window's, with its own green
    // edge, lit from above: light along the top, the middle down the sides,
    // dark along the foot
    Item {
        id: edge
        visible: (panel.t.panelEdge || []).length === 3
        anchors.fill: parent
        anchors.margins: 1
        readonly property var e: panel.t.panelEdge || []
        readonly property real r: Math.max(0, panel.radius - 1)
        Rectangle { anchors.fill: parent; radius: edge.r; color: "transparent"; border.width: 2; border.color: edge.e[1] || "transparent" }
        Rectangle { x: edge.r; width: parent.width - 2 * edge.r; height: 2; color: edge.e[0] || "transparent" }
        Rectangle { x: edge.r; y: parent.height - 2; width: parent.width - 2 * edge.r; height: 2; color: edge.e[2] || "transparent" }
        Repeater {
            model: edge.visible ? 2 : 0
            delegate: Rectangle {
                required property int index
                x: index ? edge.width - 2 : 0; y: edge.r
                width: 2; height: edge.height - 2 * edge.r
                gradient: Gradient {
                    GradientStop { position: 0; color: edge.e[0] || "transparent" }
                    GradientStop { position: 0.45; color: edge.e[1] || "transparent" }
                    GradientStop { position: 1; color: edge.e[2] || "transparent" }
                }
            }
        }
    }
    // The sky on the glass, over the paint and under the words (Sheen), kept
    // inside the round corners
    Sheen {
        anchors.margins: 1 + Math.ceil(panel.radius * 0.3)
    }
    // The classic themes' bevel
    Rectangle {
        visible: panel.t.panelBevel === true && panel.t.bevel === true
        anchors.fill: parent; anchors.margins: 1
        color: "transparent"
        border.width: 1; border.color: panel.t.bevelLight
    }
    Item {
        id: inner
        anchors.fill: parent
        anchors.margins: 1
        clip: true
    }
}
