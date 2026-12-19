import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.Weather

// Rain and wind, as on the board: the next 90 minutes from radar (MET
// Nowcast, Norway, Sweden, Finland and Denmark only; elsewhere it's left
// out, not faked), then 24 hours of rain with its chance, and of wind with
// its gusts and where it blows.
Item {
    id: page
    readonly property var t: Theme.t
    readonly property var hs: Weather.hours
    readonly property var nc: Weather.nowcast
    readonly property int n: Math.max(2, hs.length)
    function r1(v) { return Math.round(v * 10) / 10 }

    component Small: Text { color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }

    // A 24-hour chart: soft shapes, a main shape, labels and arrows
    component Chart: Rectangle {
        id: ch
        property string title
        property string sub
        property string legend
        property string soft: "M0 0"
        property color softFill
        property string main: "M0 0"
        property color mainFill: "transparent"
        property color mainLine: "transparent"
        property real mainW: 0
        property real guide: -1
        property string guideText
        property var labels: []
        property var arrows: []
        readonly property real cw: width - 28
        function px(i) { return 15 + i * (cw - 30) / (page.n - 1) }
        width: parent ? parent.width : 0
        height: 236
        radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
        Accessible.role: Accessible.Chart
        Accessible.name: title + ": " + sub
        Text { id: chTitle; x: 14; y: 12; text: ch.title; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
        Small { id: chLegend; anchors.right: parent.right; anchors.rightMargin: 14; anchors.baseline: chTitle.baseline; text: ch.legend }
        Small {
            anchors.left: chTitle.right; anchors.leftMargin: 10; anchors.baseline: chTitle.baseline
            width: chLegend.x - x - 16
            elide: Text.ElideRight
            text: ch.sub
        }
        Item {
            id: area
            x: 14; y: 42; width: ch.cw; height: 176
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath { fillColor: "transparent"; strokeColor: Look.line; strokeWidth: 1; startX: 0; startY: 150; PathLine { x: area.width; y: 150 } }
                ShapePath {
                    fillColor: "transparent"; strokeColor: Look.line; strokeWidth: 1; strokeStyle: ShapePath.DashLine; dashPattern: [3, 3]
                    startX: 0; startY: ch.guide; PathLine { x: ch.guide >= 0 ? area.width : 0; y: ch.guide }
                }
                ShapePath { fillColor: ch.softFill; strokeColor: Look.mono ? "#000000" : "transparent"; strokeWidth: Look.mono ? 1 : 0; PathSvg { path: ch.soft } }
                ShapePath { fillColor: ch.mainFill; strokeColor: ch.mainLine; strokeWidth: ch.mainW; joinStyle: ShapePath.RoundJoin; capStyle: ShapePath.RoundCap; PathSvg { path: ch.main } }
            }
            Repeater {
                model: ch.arrows
                delegate: PathIcon {
                    required property var modelData
                    property bool upright: true      // (east on the right, in every language)
                    x: modelData.x - 8; y: -2; size: 16; lineWidth: 1.8
                    path: Look.icons.arrow; color: Theme.c.text
                    rotation: modelData.r
                }
            }
            Repeater {
                model: ch.labels
                delegate: Text {
                    required property var modelData
                    x: modelData.x - width / 2; y: modelData.y
                    text: modelData.t
                    color: modelData.ink || Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: modelData.w || Font.Normal
                }
            }
            Text { visible: ch.guide >= 0; anchors.right: parent.right; y: ch.guide - 15; text: ch.guideText; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
        }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.height + 20
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            x: 20; width: flick.width - 40
            spacing: 12

            // The next 90 minutes, from radar
            Rectangle {
                id: ncCard
                visible: page.nc.covered === true
                readonly property var sky: Look.sky("rain")
                width: parent.width; height: 112
                radius: Look.heroR
                border.width: Look.mono ? 1 : 0; border.color: sky.border
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: ncCard.sky.a }
                    GradientStop { position: 1; color: ncCard.sky.b }
                }
                Column {
                    x: 18; anchors.verticalCenter: parent.verticalCenter
                    width: 250
                    spacing: 3
                    Text { text: qsTr("Next 90 minutes, from radar"); color: ncCard.sky.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: page.nc.ok ? page.nc.sentence : qsTr("The radar’s picture isn’t here yet")
                        color: ncCard.sky.text; font.family: page.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("MET Nowcast: Norway, Sweden, Finland and Denmark only"); color: ncCard.sky.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                }
                Item {
                    id: ncBars
                    x: 290; y: 16; width: parent.width - x - 18; height: 80
                    readonly property var bars: page.nc.bars || []
                    readonly property real most: Math.max(0.8, page.nc.most || 0)
                    Row {
                        anchors.bottom: parent.bottom; anchors.bottomMargin: 16
                        spacing: 3
                        Repeater {
                            model: ncBars.bars
                            delegate: Rectangle {
                                required property var modelData
                                width: Math.max(4, (ncBars.width - 17 * 3) / 18); height: Math.max(1.5, modelData / ncBars.most * 58)
                                anchors.bottom: parent.bottom
                                color: Look.mono ? "#000000" : "#7DD3FC"
                            }
                        }
                    }
                    Repeater {
                        model: [{ f: 0, t: qsTr("Now") }, { f: 1 / 3, t: qsTr("+30 min") }, { f: 2 / 3, t: qsTr("+60 min") }, { f: 1, t: qsTr("+90 min") }]
                        delegate: Text {
                            required property var modelData
                            x: Math.min(ncBars.width - width, Math.max(0, modelData.f * ncBars.width - width / 2)); y: ncBars.height - 14
                            text: modelData.t; color: Look.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.8); font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                        }
                    }
                }
            }

            // Rain: chance shaded, amount as bars
            Chart {
                id: rainChart
                readonly property real mmMax: Math.max(1.2, Math.max.apply(null, page.hs.map(h => h.mm).concat([0])))
                function ry(p) { return 150 - p / 100 * 130 }
                function my(mm) { return mm / mmMax * 110 }
                title: qsTr("Rain, next 24 hours")
                sub: Weather.summary
                legend: qsTr("bars: %1 · shading: chance").arg(Weather.rainUnit())
                softFill: Look.chart.rainSoft
                soft: page.hs.map((h, i) => h.pct > 0 ? "M" + page.r1(px(i) - 12) + " 150V" + page.r1(ry(h.pct)) + "h24V150z" : "").join(" ") || "M0 0"
                main: page.hs.map((h, i) => h.mm > 0.02 ? "M" + page.r1(px(i) - 7) + " 150v-" + page.r1(Math.max(1.5, my(h.mm))) + "h14V150z" : "").join(" ") || "M0 0"
                mainFill: Look.chart.rain
                guide: ry(50)
                guideText: qsTr("50% chance")
                labels: page.hs.map((h, i) => ({ i: i, h: h })).filter(o => o.i % 3 === 0).map(o => ({ x: px(o.i), y: 156, t: o.h.label, w: o.i === 0 ? Font.Bold : Font.Normal }))
                        .concat(page.hs.map((h, i) => ({ i: i, h: h })).filter(o => o.h.mm >= 0.3 && o.i % 2 === 0).map(o => ({ x: px(o.i), y: 150 - my(o.h.mm) - 15, t: o.h.mmText, w: Font.Bold, ink: Look.chart.rain })))
            }

            // Wind: gusts as a band over the wind's line, arrows where it blows
            Chart {
                readonly property real most: Math.max(12, Math.max.apply(null, page.hs.map(h => h.gust).concat([0])) * 1.15)
                function wy(v) { return 150 - v / most * 120 }
                readonly property string windPts: page.hs.map((h, i) => page.r1(px(i)) + " " + page.r1(wy(h.wind))).join(" L")
                readonly property string gustPts: page.hs.map((h, i) => page.r1(px(i)) + " " + page.r1(wy(h.gust))).join(" L")
                title: qsTr("Wind, next 24 hours")
                sub: {
                    let k = 0
                    page.hs.forEach((h, i) => { if (h.gust > page.hs[k].gust) k = i })
                    return page.hs.length ? qsTr("Strongest about %1: %2 %3, gusts to %4").arg(page.hs[k].label === qsTr("Now") ? qsTr("now") : page.hs[k].label + ":00").arg(page.hs[k].windText).arg(Weather.windUnit()).arg(page.hs[k].gustText) : ""
                }
                legend: qsTr("line: wind · band: gusts · arrows: where it blows")
                softFill: Look.chart.gust
                soft: page.hs.length < 2 ? "M0 0" : "M" + gustPts + " L" + page.hs.slice().reverse().map((h, k) => page.r1(px(page.hs.length - 1 - k)) + " " + page.r1(wy(h.wind))).join(" L") + " Z"
                main: page.hs.length < 2 ? "M0 0" : "M" + windPts
                mainLine: Look.chart.wind
                mainW: 2.6
                guide: wy(10)
                guideText: Weather.wind(10) + " " + Weather.windUnit()
                arrows: page.hs.map((h, i) => ({ i: i, h: h })).filter(o => o.i % 2 === 0 && o.h.dir >= 0).map(o => ({ x: px(o.i), r: (o.h.dir + 180) % 360 }))
                labels: page.hs.map((h, i) => ({ i: i, h: h })).filter(o => o.i % 3 === 0).map(o => ({ x: px(o.i), y: 156, t: o.h.label, w: o.i === 0 ? Font.Bold : Font.Normal }))
                        .concat(page.hs.map((h, i) => ({ i: i, h: h })).filter(o => o.i % 3 === 0).map(o => ({ x: px(o.i), y: wy(o.h.gust) - 16, t: o.h.windText + " (" + o.h.gustText + ")", w: Font.DemiBold, ink: Theme.c.text })))
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }
}
