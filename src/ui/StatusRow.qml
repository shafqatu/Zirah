import QtQuick
import QtQuick.Shapes
import "barmodel.js" as BarModel

// The top bar's status items (see barmodel.js for what shows in each style).
// The shell feeds it live facts (StatusArea.qml); Control Panel feeds it
// samples for the style previews. The bar keeps hidden copies with
// measureOnly set to find the fullest level that fits; those lay out text
// but draw nothing.
Row {
    id: area
    property var input: ({})
    property int level: 0
    property bool measureOnly: false
    signal act(string action)
    readonly property var t: Theme.t
    readonly property var built: BarModel.build(Object.assign({}, input, {
        level: level, themeStyle: t.style, night: t.night === true, ink: input.ink || String(t.barText), white: "#FFFFFF"
    }))
    readonly property var sz: built.z
    readonly property var pal: built.palette
    readonly property bool square: t.style === "unix" || t.style === "gray"
    readonly property bool mono: t.style === "mono"
    spacing: 0

    readonly property bool night: t.night === true
    // ---- capsule looks, per theme ----
    function capColor(g) {
        if (g.kind === "solid") return mono ? (night ? "#FFFFFF" : "#000000") : g.hue
        // Dark versions: capsules made for a dark bar
        if (night) {
            if (mono) return "#000000"
            if (t.style === "gray") return g.kind === "island" ? "#2A2A2A" : "#333333"
            if (t.style === "unix") return g.kind === "island" ? "#2A2F3A" : "#343946"
            return g.kind === "island" ? Qt.rgba(1, 1, 1, 0.1) : Qt.alpha(g.hue, 0.2)
        }
        if (g.kind === "island") {
            return mono ? "#FFFFFF" : t.style === "gray" ? "#E3E3E3" : t.style === "unix" ? "#A9ADBA"
                 : t.style === "glass" && t.dark ? Qt.rgba(1, 1, 1, 0.14) : t.style === "gel" ? "#EEF2F8" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06)
        }
        if (mono) return "#FFFFFF"
        if (t.style === "gray") return "#E3E3E3"
        if (t.style === "unix") return "#A9ADBA"
        return Qt.alpha(g.hue, pal.tint)
    }
    function capBorder(g) {
        if (mono) return night ? "#FFFFFF" : "#000000"
        if (night) {
            if (square) return t.style === "gray" ? "#000000" : "#0E1014"
            if (g.kind === "solid") return "transparent"
            return g.kind === "island" ? Qt.rgba(1, 1, 1, 0.18) : Qt.alpha(g.hue, 0.45)
        }
        if (square) return t.style === "gray" ? "#808080" : "#6E7280"
        if (g.kind === "solid") return "transparent"
        if (t.style === "glass" && t.dark) return g.kind === "island" ? Qt.rgba(1, 1, 1, 0.3) : Qt.alpha(g.hue, 0.4)
        if (t.style === "gel") return g.kind === "island" ? "#A9B1BD" : Qt.alpha(g.hue, 0.4)
        return "transparent"
    }
    function capRadius() { return square ? 0 : mono ? 3 : sz.cap / 2 }

    // The items that open `action` ("quick": the network, sound and battery
    // signs; "clock", "power"), as one box in the row: those next to each other
    function cellRect(action) {
        let l = 1e9, r = -1, top = 0, high = 0
        for (let i = 0; i < groups.count; ++i) {
            const g = groups.itemAt(i)
            if (!g) continue
            for (const c of g.cells()) {
                if (c.action !== action) { if (r > 0 && action === "quick") break; continue }
                const p = c.item.mapToItem(area, 0, 0)
                l = Math.min(l, p.x); r = Math.max(r, p.x + c.item.width); top = p.y; high = c.item.height
            }
        }
        return r > 0 ? Qt.rect(l, top, r - l, high) : null
    }

    // The item a point along the row belongs to ("bell", "net"…; barmodel.js tags each cell), or ""
    function itemAt(x) {
        for (let i = 0; i < groups.count; ++i) {
            const g = groups.itemAt(i)
            if (!g) continue
            for (const c of g.cells()) {
                const p = c.item.mapToItem(area, 0, 0)
                if (x >= p.x - 2 && x < p.x + c.item.width + 2) return c.item.modelData.item || ""
            }
        }
        return ""
    }

    Repeater {
        id: groups
        model: area.built.groups
        delegate: Item {
            id: grp
            required property var modelData
            required property int index
            readonly property var g: modelData
            function cells() { const l = []; for (let i = 0; i < cellList.count; ++i) { const c = cellList.itemAt(i); if (c) l.push({ item: c, action: c.modelData.action }) } return l }
            readonly property bool isPlain: g.kind === "plain"
            readonly property int padH: isPlain ? 0 : (g.kind === "island" ? 6 : 4)
            readonly property int ml: index === 0 ? 0 : (isPlain ? 4 : 5)
            implicitWidth: inner.implicitWidth + padH * 2 + ml
            implicitHeight: area.sz.cap
            width: implicitWidth
            height: implicitHeight
            Rectangle {
                visible: !grp.isPlain && !area.measureOnly
                x: grp.ml
                width: inner.implicitWidth + grp.padH * 2
                height: area.sz.cap
                radius: area.capRadius()
                // (a group may bring its own colours: the AI light's lit capsule)
                color: grp.g.bg !== undefined ? grp.g.bg : area.capColor(grp.g)
                border.width: (grp.g.border !== undefined ? grp.g.border : area.capBorder(grp.g)) === "transparent" ? 0 : 1
                border.color: grp.g.border !== undefined ? grp.g.border : area.capBorder(grp.g)
                // Gel's capsules are glossy: lighter at the top
                Rectangle {
                    visible: area.t.style === "gel" && grp.g.kind !== "island"
                    anchors.fill: parent; anchors.margins: 1
                    radius: Math.max(0, parent.radius - 1)
                    gradient: Gradient {
                        GradientStop { position: 0; color: Qt.rgba(1, 1, 1, grp.g.kind === "solid" ? 0.45 : 0.85) }
                        GradientStop { position: 0.55; color: Qt.rgba(1, 1, 1, 0) }
                    }
                }
            }
            Row {
                id: inner
                x: grp.ml + grp.padH
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Repeater {
                    id: cellList
                    model: grp.g.cells
                    delegate: Cell { inCapsule: !grp.isPlain }
                }
            }
        }
    }

    component Cell: Item {
        id: cell
        required property var modelData
        property bool inCapsule: false
        readonly property var c: modelData
        readonly property bool clickable: !area.measureOnly && c.action !== ""
        readonly property int meterH: area.sz.h - 16
        implicitWidth: row.implicitWidth + c.pad * 2
        implicitHeight: area.sz.cap
        width: implicitWidth
        height: implicitHeight
        Accessible.role: Accessible.Button
        Accessible.name: c.tip

        // A quiet highlight on hover, like the bar's other buttons
        Rectangle {
            visible: cell.clickable && mouse.containsMouse
            anchors.fill: parent
            radius: area.square || area.mono ? 0 : (cell.inCapsule ? height / 2 : 6)
            color: area.t.hover
        }
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 4
            BarIcon {
                visible: cell.c.parts.length > 0
                anchors.verticalCenter: parent.verticalCenter
                parts: cell.c.parts
                size: cell.c.size
                measureOnly: area.measureOnly
            }
            Rectangle {
                visible: cell.c.cal
                anchors.verticalCenter: parent.verticalCenter
                width: area.sz.icon - 2; height: area.sz.icon - 1
                radius: area.mono || area.square ? 0 : 3
                color: "#FFFFFF"
                border.width: 1
                border.color: area.mono || area.square ? "#000000" : Qt.rgba(0, 0, 0, 0.18)
                clip: true
                Rectangle { width: parent.width; height: Math.round(parent.height * 0.3); color: area.pal.cal }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: Math.round(parent.height * 0.3)
                    height: parent.height - y
                    verticalAlignment: Text.AlignVCenter
                    text: Say.digits(cell.c.day); color: "#111111"
                    font.family: area.t.font; font.pixelSize: area.sz.small; font.weight: Font.Bold
                }
            }
            Text {
                visible: cell.c.label !== ""
                anchors.verticalCenter: parent.verticalCenter
                text: cell.c.label; color: area.t.barText; opacity: 0.72
                font.family: area.t.font; font.pixelSize: Theme.fs(area.sz.small); font.weight: Font.Bold; font.letterSpacing: 0.4
            }
            Row {
                visible: cell.c.bars.length > 0
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Repeater {
                    model: cell.c.bars
                    delegate: Rectangle {
                        required property var modelData
                        width: 4; height: cell.meterH
                        radius: area.mono || area.square ? 0 : 2
                        color: area.mono ? "#FFFFFF" : Qt.alpha(area.t.barText, 0.19)
                        border.width: area.mono ? 1 : 0; border.color: "#000000"
                        clip: true
                        Rectangle {
                            anchors.bottom: parent.bottom; width: parent.width
                            height: Math.max(2, Math.round(parent.height * modelData.v / 100))
                            color: modelData.c
                        }
                    }
                }
            }
            Item {
                visible: cell.c.graph !== null
                anchors.verticalCenter: parent.verticalCenter
                width: 30; height: cell.meterH
                Rectangle {
                    anchors.fill: parent
                    visible: !area.measureOnly
                    radius: area.mono || area.square ? 0 : 2
                    color: area.mono ? "#FFFFFF" : Qt.alpha(area.t.barText, 0.08)
                    border.width: area.mono ? 1 : 0; border.color: "#000000"
                }
                Loader {
                    active: parent.visible && !area.measureOnly
                    sourceComponent: Shape {
                        preferredRendererType: Shape.CurveRenderer
                        id: graph
                        width: 30; height: cell.meterH
                        readonly property var hist: cell.c.graph ? cell.c.graph.hist : []
                        readonly property color ink: cell.c.graph ? cell.c.graph.c : "transparent"
                        readonly property var pts: {
                            const n = hist.length, out = []
                            for (let i = 0; i < n; ++i)
                                out.push(Qt.point(n > 1 ? i * width / (n - 1) : width, height - 1 - hist[i] / 100 * (height - 2)))
                            return out
                        }
                        readonly property var area2: pts.length ? pts.concat([Qt.point(width, height), Qt.point(pts[0].x, height)]) : []
                        ShapePath {
                            strokeColor: "transparent"
                            fillColor: area.mono ? "transparent" : Qt.alpha(graph.ink, 0.2)
                            PathPolyline { path: graph.area2 }
                        }
                        ShapePath {
                            strokeColor: graph.ink; strokeWidth: 1.4; fillColor: "transparent"
                            joinStyle: ShapePath.RoundJoin; capStyle: ShapePath.RoundCap
                            PathPolyline { path: graph.pts }
                        }
                    }
                }
            }
            // Paler words before the text (the date beside the time)
            Text {
                visible: cell.c.lead !== ""
                anchors.verticalCenter: parent.verticalCenter
                rightPadding: 3
                text: Say.digits(cell.c.lead)
                color: cell.c.fg; opacity: area.mono ? 1 : 0.72
                font.family: area.t.font; font.pixelSize: Theme.fs(area.sz.font)
                font.features: { "tnum": 1 }
            }
            Text {
                visible: cell.c.text !== ""
                anchors.verticalCenter: parent.verticalCenter
                text: Say.digits(cell.c.text)
                color: cell.c.fg
                font.family: area.t.font; font.pixelSize: Theme.fs(area.sz.font)
                font.weight: cell.c.bold ? Font.DemiBold : Font.Medium
                font.features: { "tnum": 1 }
            }
        }
        // Counts: a small badge at the top right
        Rectangle {
            visible: cell.c.badge !== "" || cell.c.badgeDot
            x: parent.width - width + 1
            y: 1
            width: cell.c.badgeDot ? 8 : Math.max(13, badgeText.implicitWidth + 6)
            height: cell.c.badgeDot ? 8 : 13
            radius: area.mono || area.square ? 2 : height / 2
            color: area.mono ? "#000000" : cell.c.badgeColor
            border.width: 1
            border.color: area.mono ? "#FFFFFF" : area.t.barSolid
            Text {
                id: badgeText
                anchors.centerIn: parent
                visible: !cell.c.badgeDot
                text: Say.digits(String(cell.c.badge)); color: "#FFFFFF"
                font.family: area.t.font; font.pixelSize: 10; font.weight: Font.Bold
            }
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            enabled: cell.clickable
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: area.act(cell.c.action)
        }
        // Its words (the same as a screen reader's) after a short hover: on the
        // shell's bar in the strip under it (BarTip.qml), else below it
        HoverTip { target: cell; hovered: mouse.containsMouse; text: cell.c.tip }
    }
}
