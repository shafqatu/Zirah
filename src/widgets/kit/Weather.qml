import QtQuick

// Zirah's weather for the person's place, from the host (needs reads:
// ["weather"]): place, now (°), sky (words), high, low, glyph (a Zirah.Ui
// WeatherGlyph kind: sun, partly, cloud, rain, snow, sleet, fog, thunder,
// night, nightCloud), hours ([{ hour: "18", temp: 20, glyph }], the next five).
QtObject {
    readonly property var _w: WidgetFeed.weather || ({})
    readonly property bool known: _w.place !== undefined
    readonly property string place: String(_w.place || "")
    readonly property real now: Number(_w.now) || 0
    readonly property string sky: String(_w.sky || "")
    readonly property real high: Number(_w.high) || 0
    readonly property real low: Number(_w.low) || 0
    readonly property string glyph: String(_w.glyph || "")
    readonly property var hours: {
        const out = []
        const h = _w.hours
        if (h) for (let i = 0; i < h.length && out.length < 5; ++i) {
            const x = h[i] || {}
            out.push({ hour: String(x.hour || ""), temp: Number(x.temp) || 0, glyph: String(x.glyph || "") })
        }
        return out
    }
}
