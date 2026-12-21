import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Weather

// The week ahead, as on the board: highs and lows as a band with rain under
// each day, then a row a day with the range on one shared scale, rain, wind
// and any warning. Nine days, because that's as far as MET Norway forecasts.
Item {
    id: page
    readonly property var t: Theme.t
    readonly property var ds: Weather.days
    readonly property int n: Math.max(2, ds.length)
    readonly property real lo: ds.length ? Math.min.apply(null, ds.map(d => d.lo)) : 0
    readonly property real hi: ds.length ? Math.max.apply(null, ds.map(d => d.hi)) : 1
    readonly property real range: Math.max(6, hi - lo)
    readonly property real mmMax: Math.max(4, Math.max.apply(null, ds.map(d => d.mm).concat([0])))
    function r1(v) { return Math.round(v * 10) / 10 }

    component Small: Text { color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }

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
            Item {
                width: parent.width; height: 26
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("%1, the next %2 days").arg(Weather.place.name || "").arg(page.ds.length); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                Small { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("MET Norway’s forecast reaches nine days; the last days are less certain") }
            }
            // The band
            Rectangle {
                width: parent.width; height: 228
                radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                Item {
                    id: band
                    x: 10; y: 12; width: parent.width - 20; height: 204
                    function dx(i) { return 30 + i * (width - 60) / (page.n - 1) }
                    function dy(v) { return 44 + (page.hi - v) / page.range * 96 + (page.range - (page.hi - page.lo)) / page.range * 48 }
                    readonly property string hiPath: page.ds.map((d, i) => (i ? "L" : "M") + page.r1(dx(i)) + " " + page.r1(dy(d.hi))).join(" ") || "M0 0"
                    readonly property string loPath: page.ds.map((d, i) => (i ? "L" : "M") + page.r1(dx(i)) + " " + page.r1(dy(d.lo))).join(" ") || "M0 0"
                    readonly property string area: page.ds.length < 2 ? "M0 0"
                        : hiPath + " " + page.ds.slice().reverse().map((d, k) => "L" + page.r1(dx(page.ds.length - 1 - k)) + " " + page.r1(dy(d.lo))).join(" ") + " Z"
                    readonly property string rain: page.ds.map((d, i) => d.mm > 0.05 ? "M" + page.r1(dx(i) - 9) + " 180h18v-" + page.r1(Math.max(3, d.mm / page.mmMax * 24)) + "h-18z" : "").join(" ") || "M0 0"
                    readonly property real zeroY: dy(Weather.units.temp === "F" ? 32 : 0)
                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath { fillColor: "transparent"; strokeColor: Look.line; strokeWidth: 1; startX: 0; startY: 180; PathLine { x: band.width; y: 180 } }
                        ShapePath {
                            fillColor: "transparent"; strokeColor: Theme.c.muted; strokeWidth: 1; strokeStyle: ShapePath.DashLine; dashPattern: [3, 3]
                            startX: 0; startY: band.zeroY; PathLine { x: band.zeroY > 30 && band.zeroY < 178 ? band.width : 0; y: band.zeroY }
                        }
                        ShapePath { fillColor: Look.chart.band; strokeColor: "transparent"; PathSvg { path: band.area } }
                        ShapePath { fillColor: Look.chart.rain; strokeColor: "transparent"; PathSvg { path: band.rain } }
                        ShapePath { fillColor: "transparent"; strokeColor: Look.chart.line; strokeWidth: 2.4; joinStyle: ShapePath.RoundJoin; PathSvg { path: band.hiPath } }
                        ShapePath { fillColor: "transparent"; strokeColor: Look.chart.cold; strokeWidth: 2.4; joinStyle: ShapePath.RoundJoin; strokeStyle: Look.mono ? ShapePath.DashLine : ShapePath.SolidLine; dashPattern: [4, 2]; PathSvg { path: band.loPath } }
                    }
                    Repeater {
                        model: page.ds
                        delegate: Item {
                            required property var modelData
                            required property int index
                            WeatherGlyph { x: band.dx(index) - 12; y: 0; size: 24; kind: modelData.kind || "cloud" }
                            Text { x: band.dx(index) - width / 2; y: band.dy(modelData.hi) - 18; text: modelData.hiText; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                            Text { x: band.dx(index) - width / 2; y: band.dy(modelData.lo) + 5; text: modelData.loText; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            Text { x: band.dx(index) - width / 2; y: 186; text: modelData.label; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: index === 0 ? Font.Bold : Font.Normal }
                        }
                    }
                }
                Accessible.role: Accessible.Chart
                Accessible.name: qsTr("Highs and lows for %1 days").arg(page.ds.length)
            }
            // A row a day
            Rectangle {
                width: parent.width; height: rows.height + 8
                radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                Column {
                    id: rows
                    x: 14; y: 4; width: parent.width - 28
                    Repeater {
                        model: page.ds
                        delegate: Item {
                            id: dayRow
                            required property var modelData
                            required property int index
                            width: rows.width; height: 44
                            Accessible.role: Accessible.ListItem
                            Accessible.name: modelData.label + ": " + modelData.words + ", " + modelData.loText + " to " + modelData.hiText + ", " + modelData.mmText + " " + Weather.rainUnit()
                            Rectangle { visible: dayRow.index > 0; width: parent.width; height: 1; color: Look.line }
                            Text { x: 0; width: 70; anchors.verticalCenter: parent.verticalCenter; text: dayRow.modelData.label; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: dayRow.index === 0 ? Font.Bold : Font.Normal }
                            WeatherGlyph { x: 74; anchors.verticalCenter: parent.verticalCenter; size: 26; kind: dayRow.modelData.kind || "cloud" }
                            Text {
                                x: 112; width: 120; anchors.verticalCenter: parent.verticalCenter
                                text: dayRow.modelData.mm >= 0.1 ? dayRow.modelData.mmText + " " + Weather.rainUnit() + " · " + Math.round(dayRow.modelData.pct) + "%" : qsTr("dry · %1%").arg(Math.round(dayRow.modelData.pct))
                                color: dayRow.modelData.mm >= 0.1 ? Look.chart.rain : Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                            }
                            // the range on one scale for the whole week
                            Item {
                                id: range
                                x: 240; width: parent.width - x - rightCol.width - 70; height: 8
                                anchors.verticalCenter: parent.verticalCenter
                                Text { anchors.right: parent.left; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; text: dayRow.modelData.loText; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                                Rectangle { anchors.fill: parent; radius: Look.square ? 0 : 4; color: Look.mono ? "#FFFFFF" : Look.rgba(Theme.c.text, 0.08); border.width: Look.mono ? 1 : 0; border.color: "#000000" }
                                Rectangle {
                                    x: (dayRow.modelData.lo - page.lo) / page.range * range.width
                                    width: Math.max(8, (dayRow.modelData.hi - dayRow.modelData.lo) / page.range * range.width)
                                    height: parent.height; radius: Look.square ? 0 : 4
                                    gradient: Gradient {
                                        orientation: Gradient.Horizontal
                                        GradientStop { position: 0; color: Look.mono ? "#000000" : "#60A5FA" }
                                        GradientStop { position: 0.5; color: Look.mono ? "#000000" : "#A78BFA" }
                                        GradientStop { position: 1; color: Look.mono ? "#000000" : "#F59E0B" }
                                    }
                                }
                                Rectangle {   // now, on today's bar
                                    visible: dayRow.index === 0
                                    readonly property real v: Weather.hours.length ? Weather.hours[0].temp : NaN
                                    x: (v - page.lo) / page.range * range.width - 6; y: -2
                                    width: 12; height: 12; radius: 6
                                    color: "#FFFFFF"; border.width: 2; border.color: Look.chart.now
                                }
                                Text { anchors.left: parent.right; anchors.leftMargin: 10; anchors.verticalCenter: parent.verticalCenter; text: dayRow.modelData.hiText; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            }
                            Row {
                                id: rightCol
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                spacing: 8
                                Rectangle {
                                    visible: dayRow.modelData.warn === true
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: wt.implicitWidth + 12; height: 20; radius: Look.square ? 0 : 4
                                    color: Look.level("yellow").bg; border.width: Look.mono ? 1 : 0; border.color: "#000000"
                                    Text { id: wt; anchors.centerIn: parent; text: dayRow.modelData.warnText; color: Look.level("yellow").ink; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                                }
                                Row {
                                    width: 70
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 4
                                    PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.wind; size: 12; lineWidth: 2; color: Theme.c.muted }
                                    Text { text: dayRow.modelData.wind + " " + Weather.windUnit(); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }
}
