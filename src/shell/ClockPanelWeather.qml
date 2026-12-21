import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// The clock panel's weather (the design's board "Clocks and Weather",
// Desktop › Clock panel): at the top, your first place's weather now, today's
// high and low, the next 12 hours as a small chart, and a warning's row.
// A click opens Zirah Weather. Hidden until a place is picked.
Rectangle {
    id: block
    readonly property var t: Theme.t
    readonly property var w: Weather.panel
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray" || mono
    readonly property bool dark: t.dark === true || t.style === "glass"
    readonly property color hue: "#0369A1"
    visible: w.has === true && w.loaded === true
    width: parent ? parent.width : 0
    height: visible ? col.implicitHeight + 20 : 0
    radius: square ? 0 : 10
    color: mono ? "#FFFFFF" : Qt.rgba(hue.r, hue.g, hue.b, dark ? 0.22 : 0.08)
    border.width: 1
    border.color: mono ? "#000000" : Qt.rgba(hue.r, hue.g, hue.b, dark ? 0.4 : 0.22)
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Weather in %1: %2, %3. Open Weather").arg(w.name || "").arg(w.temp || "").arg(w.words || "")

    readonly property bool open: Shell.openPanel === "clock"
    onOpenChanged: if (open) Weather.looked()

    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { Shell.closePanels(); Weather.openApp("") } }

    Column {
        id: col
        x: 10; y: 10; width: parent.width - 20
        spacing: 8
        Row {
            width: parent.width
            spacing: 8
            WeatherGlyph { anchors.verticalCenter: parent.verticalCenter; size: 34; kind: block.w.kind || "cloud" }
            Text { anchors.verticalCenter: parent.verticalCenter; text: block.w.temp || ""; color: block.t.text; font.family: block.t.font; font.pixelSize: Theme.fs(24); font.weight: Font.DemiBold }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 34 - tempW.width - openW.width - 30
                Text { width: parent.width; elide: Text.ElideRight; text: (block.w.words || "") + " · " + (block.w.name || ""); color: block.t.text; font.family: block.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: qsTr("H %1 L %2").arg(block.w.hi || "").arg(block.w.lo || "") + (block.w.age ? " · " + block.w.age : "")
                    color: block.w.offline ? (block.mono ? "#000000" : "#B45309") : block.t.muted; font.family: block.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            Text { id: tempW; visible: false; text: block.w.temp || ""; font.pixelSize: Theme.fs(24) }
            Text { id: openW; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Open Weather"); color: block.mono ? "#000000" : (block.dark ? "#60A5FA" : "#2563EB"); font.family: block.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.underline: block.mono }
        }
        // A warning
        Rectangle {
            visible: !!block.w.warning
            readonly property string lv: block.w.warning ? block.w.warning.level : "yellow"
            readonly property color fill: block.mono ? (lv === "red" ? "#000000" : "#FFFFFF") : ({ yellow: "#FACC15", orange: "#F97316", red: "#DC2626" })[lv] || "#FACC15"
            readonly property color ink: block.mono ? (lv === "red" ? "#FFFFFF" : "#000000") : lv === "yellow" ? "#422006" : "#FFFFFF"
            width: parent.width; height: 24
            radius: block.square ? 0 : 6
            color: fill
            border.width: block.mono ? 2 : 0; border.color: "#000000"
            Row {
                x: 8; anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                PathIcon { anchors.verticalCenter: parent.verticalCenter; path: "M12 3.5l9.5 16.5h-19z M12 10v4.5 M12 17.5v.01"; size: 13; lineWidth: 2.2; color: parent.parent.ink }
                Text { text: block.w.warning ? block.w.warning.short : ""; color: parent.parent.ink; font.family: block.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; elide: Text.ElideRight; width: col.width - 40 }
            }
        }
        // The next 12 hours: temperature as a line, rain as bars
        Item {
            id: strip
            width: parent.width; height: 54
            readonly property var hs: block.w.hours || []
            readonly property int n: Math.max(2, hs.length)
            readonly property var temps: hs.map(h => h.temp).filter(v => isFinite(v))
            readonly property real lo: temps.length ? Math.min.apply(null, temps) : 0
            readonly property real hi: temps.length ? Math.max.apply(null, temps) : 1
            readonly property real rng: Math.max(3, hi - lo)
            readonly property real mmMax: Math.max(1, Math.max.apply(null, hs.map(h => h.mm).concat([0])))
            function px(i) { return 6 + i * (width - 12) / (n - 1) }
            function ty(v) { return 6 + (hi - v) / rng * 20 }
            readonly property color line: block.mono ? "#000000" : block.dark ? "#FBBF24" : "#EA580C"
            readonly property color rain: block.mono ? "#000000" : block.dark ? "#60A5FA" : "#3B82F6"
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    fillColor: strip.rain; strokeColor: "transparent"
                    PathSvg { path: strip.hs.map((h, i) => h.mm > 0.05 ? "M" + (strip.px(i) - 3).toFixed(1) + " 40h6v-" + Math.max(1.5, h.mm / strip.mmMax * 12).toFixed(1) + "h-6z" : "").join(" ") || "M0 0" }
                }
                ShapePath {
                    fillColor: "transparent"; strokeColor: strip.line; strokeWidth: 2; joinStyle: ShapePath.RoundJoin
                    PathSvg { path: strip.hs.length < 2 ? "M0 0" : "M" + strip.hs.map((h, i) => strip.px(i).toFixed(1) + " " + strip.ty(h.temp).toFixed(1)).join(" L") }
                }
                ShapePath { fillColor: "transparent"; strokeColor: block.mono ? "#000000" : Qt.rgba(0.5, 0.5, 0.5, 0.35); strokeWidth: 1; startX: 0; startY: 40; PathLine { x: strip.width; y: 40 } }
            }
            Repeater {
                model: strip.hs.length
                delegate: Text {
                    required property int index
                    visible: index % 3 === 0
                    x: Math.max(0, Math.min(strip.width - width, strip.px(index) - width / 2)); y: 42
                    text: strip.hs[index].label
                    color: block.t.muted; font.family: block.t.font; font.pixelSize: Theme.fs(10)
                }
            }
        }
    }
}
