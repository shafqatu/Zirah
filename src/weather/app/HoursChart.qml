import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Weather

// The next 24 hours in one chart, as on the board's Today: the pictures, the
// temperature as a line, rain as bars, the chance of rain under each third
// hour, the night shaded; offline, the hours already gone shaded too.
Item {
    id: chart
    readonly property var t: Theme.t
    readonly property var hs: Weather.hours
    readonly property int n: Math.max(2, hs.length)
    readonly property real w: width
    readonly property real base: 168          // the rain bars' floor
    implicitHeight: 212
    Accessible.role: Accessible.Chart
    Accessible.name: qsTr("The next 24 hours: %1").arg(Weather.summary)

    function px(i) { return 15 + i * (w - 30) / (n - 1) }
    readonly property var temps: hs.map(h => h.temp).filter(v => isFinite(v))
    readonly property real tMin: temps.length ? Math.min.apply(null, temps) : 0
    readonly property real tMax: temps.length ? Math.max.apply(null, temps) : 1
    readonly property real span: Math.max(4, tMax - tMin)
    function ty(v) { return 104 - (v - tMin) / span * 64 + (span - (tMax - tMin)) / span * 32 }
    readonly property real mmMax: Math.max(1.2, Math.max.apply(null, hs.map(h => h.mm || 0).concat([0])))
    function r1(v) { return Math.round(v * 10) / 10 }

    readonly property string linePath: {
        let d = ""
        hs.forEach((h, i) => { if (isFinite(h.temp)) d += (d === "" ? "M" : " L") + r1(px(i)) + " " + r1(ty(h.temp)) })
        return d || "M0 0"
    }
    readonly property string areaPath: linePath === "M0 0" ? "M0 0" : linePath + " L" + r1(px(n - 1)) + " 108 L" + r1(px(0)) + " 108 Z"
    readonly property string dotsPath: {
        let d = ""
        hs.forEach((h, i) => { if (i % 3 === 0 && isFinite(h.temp)) d += "M" + r1(px(i) - 3) + " " + r1(ty(h.temp)) + "a3 3 0 1 0 6 0a3 3 0 1 0-6 0z " })
        return d || "M0 0"
    }
    readonly property string rainPath: {
        let d = ""
        const bw = Math.max(6, Math.min(14, (w - 30) / n * 0.6))
        hs.forEach((h, i) => { if (h.mm > 0.02) { const hh = r1(Math.max(1.5, h.mm / mmMax * 40)); d += "M" + r1(px(i) - bw / 2) + " " + base + "h" + bw + "v-" + hh + "h-" + bw + "z " } })
        return d || "M0 0"
    }
    // Night: each run of dark hours as one band
    readonly property var nights: {
        const out = []
        let a = -1
        for (let i = 0; i <= hs.length; ++i) {
            const dark = i < hs.length && hs[i].night
            if (dark && a < 0) a = i
            if (!dark && a >= 0) { out.push({ x: px(Math.max(0, a - 0.5)), x2: px(Math.min(n - 1, i - 0.5)) }); a = -1 }
        }
        return out
    }
    readonly property real pastTo: { let k = 0; hs.forEach((h, i) => { if (h.past) k = i + 1 }); return k }

    // Night and hours gone
    Repeater {
        model: chart.nights
        delegate: Rectangle { required property var modelData; x: modelData.x; y: 24; width: modelData.x2 - modelData.x; height: chart.base - 24; color: Look.chart.night
            border.width: Look.mono ? 1 : 0; border.color: Look.mono ? Qt.rgba(0, 0, 0, 0.3) : "transparent" }
    }
    Rectangle { visible: chart.pastTo > 0; x: 0; y: 22; width: chart.px(chart.pastTo - 0.5); height: chart.base - 20; color: Look.chart.past }
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath { fillColor: "transparent"; strokeColor: Look.line; strokeWidth: 1; startX: 0; startY: chart.base; PathLine { x: chart.w; y: chart.base } }
        ShapePath { fillColor: Look.chart.area; strokeColor: "transparent"; PathSvg { path: chart.areaPath } }
        ShapePath { fillColor: Look.chart.rain; strokeColor: "transparent"; PathSvg { path: chart.rainPath } }
        ShapePath { fillColor: "transparent"; strokeColor: Look.chart.line; strokeWidth: 2.4; joinStyle: ShapePath.RoundJoin; capStyle: ShapePath.RoundCap; PathSvg { path: chart.linePath } }
        ShapePath { fillColor: Look.mono ? "#FFFFFF" : Look.chart.line; strokeColor: Look.mono ? "#000000" : "transparent"; strokeWidth: 1.2; PathSvg { path: chart.dotsPath } }
        ShapePath {   // now
            fillColor: "transparent"; strokeColor: Look.chart.now; strokeWidth: 1.4
            strokeStyle: ShapePath.DashLine; dashPattern: [2, 2]
            startX: chart.px(0); startY: 24
            PathLine { x: chart.px(0); y: chart.base }
        }
    }
    // Pictures every second hour
    Repeater {
        model: chart.hs.length
        delegate: WeatherGlyph {
            required property int index
            visible: index % 2 === 0
            x: chart.px(index) - 11; y: 0
            size: 22
            kind: chart.hs[index].kind || "cloud"
        }
    }
    // Temperatures every third hour
    Repeater {
        model: chart.hs.length
        delegate: Text {
            required property int index
            visible: index % 3 === 0 && isFinite(chart.hs[index].temp)
            x: chart.px(index) - width / 2; y: chart.ty(chart.hs[index].temp) - 21
            text: chart.hs[index].tempText
            color: Theme.c.text; font.family: chart.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
        }
    }
    // Chance of rain and the hour
    Repeater {
        model: chart.hs.length
        delegate: Column {
            required property int index
            readonly property var h: chart.hs[index]
            visible: index % 3 === 0
            x: chart.px(index) - width / 2; y: chart.base + 6
            width: 40
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: h.pct >= 0 ? Math.round(h.pct) + "%" : ""; color: h.pct >= 60 ? Look.chart.rain : Theme.c.muted; font.family: chart.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: h.label; color: Theme.c.muted; font.family: chart.t.font; font.pixelSize: Theme.fs(10.5); font.weight: index === 0 ? Font.Bold : Font.Normal }
        }
    }
}
