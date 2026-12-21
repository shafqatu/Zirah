import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "Paint.js" as Paint

// A page that is designed but not built yet: what it will hold. At the top,
// its icon large in its own colour, plainly marked as coming; under it, each
// thing the page will hold as a numbered tile.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var item: host ? host.current : null
    readonly property color hueColor: item && item.fg ? item.fg : "#64748B"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var plan: item && item.plan ? item.plan : []

    component Glyph: Shape {
        property string d
        property color ink
        property real px: 18
        property real stroke: 2
        width: px; height: px
        preferredRendererType: Shape.CurveRenderer
        ShapePath { scale: Qt.size(px / 24, px / 24); strokeColor: ink; strokeWidth: stroke; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: d } }
    }

    // ---- What it is, and that it's coming --------------------------------------------
    PageHero {
        id: hero
        width: parent.width
        hue: page.hueColor
        padding: 20
        Row {
            width: parent.width
            spacing: 20
            // Its icon, large, on a dashed outline: drawn, not built yet
            Item {
                width: 96; height: 96
                anchors.verticalCenter: parent.verticalCenter
                Rectangle {
                    anchors.fill: parent
                    radius: page.c.square ? 0 : 24
                    color: page.c.mono ? page.c.bg : page.c.card
                    border.width: 1; border.color: page.c.mono ? page.c.text : page.hue.line
                }
                Shape {
                    anchors.fill: parent
                    anchors.margins: 7
                    visible: !page.c.mono
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: page.hue.mid; strokeWidth: 1.2; fillColor: "transparent"; strokeStyle: ShapePath.DashLine; dashPattern: [3, 3]
                        PathSvg { path: page.c.square ? "M0 0 H82 V82 H0 Z" : "M18 0 H64 Q82 0 82 18 V64 Q82 82 64 82 H18 Q0 82 0 64 V18 Q0 0 18 0 Z" }
                    }
                }
                Glyph { anchors.centerIn: parent; px: 48; stroke: 1.6; d: page.item ? page.item.d : ""; ink: page.c.mono ? page.c.text : page.hue.ink }
                Accessible.role: Accessible.Graphic
                Accessible.name: page.item ? page.item.label : ""
            }
            Column {
                width: parent.width - 96 - 20
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Rectangle {
                    width: comingText.implicitWidth + 20; height: 22; radius: page.c.square ? 0 : 11
                    color: page.c.mono ? page.c.bg : Paint.alpha(page.hueColor, 0.14)
                    border.width: 1; border.color: page.c.mono ? page.c.text : page.hue.line
                    Text { id: comingText; anchors.centerIn: parent; text: qsTr("Coming next"); color: page.c.mono ? page.c.text : page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: page.item ? qsTr("%1 is designed, not built yet").arg(page.item.label) : ""
                    color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: page.plan.length === 1 ? qsTr("Its design holds one part, below. It arrives in a coming version of Zirah.")
                                                 : qsTr("Its design holds %1 parts, below. It arrives in a coming version of Zirah.").arg(page.plan.length)
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
    }

    // ---- What this page will hold ----------------------------------------------------
    Text {
        text: qsTr("Designed next: what this page will hold")
        color: page.c.text
        font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    Grid {
        id: tiles
        width: parent.width
        columns: width > 560 ? 2 : 1
        spacing: 10
        Repeater {
            model: page.plan
            delegate: Rectangle {
                id: tile
                required property string modelData
                required property int index
                width: (tiles.width - (tiles.columns - 1) * tiles.spacing) / tiles.columns
                height: Math.max(64, planText.implicitHeight + 28)
                radius: page.c.radius
                color: page.c.mono ? page.c.bg : page.c.card
                border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
                Rectangle {
                    id: number
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    width: 32; height: 32; radius: page.c.square ? 0 : 16
                    color: page.c.mono ? page.c.bg : page.hue.soft
                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                    Text { anchors.centerIn: parent; text: String(tile.index + 1); color: page.c.mono ? page.c.text : page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                }
                Text {
                    id: planText
                    anchors.left: number.right; anchors.leftMargin: 12
                    anchors.right: parent.right; anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    wrapMode: Text.Wrap
                    text: tile.modelData
                    color: page.c.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(13)
                }
            }
        }
    }
}
