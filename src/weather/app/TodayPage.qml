import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.Weather

// Today, as on the board: now in the sky card, the next 24 hours in one
// chart, and wind, humidity, pressure and the sun on your skin as small
// pictures. Offline: a note with the forecast's age above it all.
Item {
    id: page
    signal showWarning()
    signal showRain()
    readonly property var t: Theme.t
    readonly property var now: Weather.now
    readonly property var st: Weather.status

    component Tile: Rectangle {
        radius: Look.ir
        color: Look.card
        border.width: 1; border.color: Look.cardBorder
        opacity: page.st.offline ? 0.75 : 1
    }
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

            // Offline, or old
            Rectangle {
                visible: page.st.offline === true
                width: parent.width; height: offRow.implicitHeight + 20
                radius: Look.ir
                color: Look.tone("warn").soft
                border.width: Look.mono ? 2 : 1; border.color: Look.tone("warn").line
                Row {
                    id: offRow
                    x: 14; y: 10; width: parent.width - 28
                    spacing: 10
                    PathIcon { path: Look.icons.offline; size: 18; lineWidth: 2; color: Look.tone("warn").ink }
                    Column {
                        width: parent.width - 28
                        Text { text: qsTr("No internet: this is the forecast from %1, %2 ago").arg(page.st.fetchedText).arg(page.st.ageText); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; width: parent.width; wrapMode: Text.Wrap }
                        Small { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Kept on this computer for up to nine days, always with its age. Hours already past are greyed. It refreshes by itself when you’re back online.") }
                    }
                }
            }

            SkyCard {
                width: parent.width
                dim: page.st.offline === true
                onWarningClicked: page.showWarning()
            }

            // The next 24 hours
            Tile {
                width: parent.width
                height: chartCol.implicitHeight + 24
                Column {
                    id: chartCol
                    x: 14; y: 12; width: parent.width - 28
                    spacing: 8
                    Item {
                        width: parent.width; height: 20
                        Text { text: qsTr("Next 24 hours"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Row {
                            anchors.right: parent.right
                            spacing: 14
                            Row { spacing: 5; Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 14; height: 3; color: Look.chart.line } Small { text: qsTr("Temperature") } }
                            Row { spacing: 5; Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; color: Look.chart.rain } Small { text: qsTr("Rain, %1").arg(Weather.rainUnit()) } }
                            Row { spacing: 5; Small { text: "%"; font.weight: Font.Bold } Small { text: qsTr("Chance of rain") } }
                        }
                    }
                    HoursChart {
                        width: parent.width
                        height: implicitHeight
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.showRain() }
                    }
                }
            }

            // Wind, humidity, pressure, UV
            Row {
                id: tiles
                width: parent.width
                spacing: 12
                readonly property real tw: (width - 3 * spacing) / 4
                // Wind: a compass with where it blows to
                Tile {
                    width: tiles.tw; height: 150
                    Item {
                        id: dial
                        property bool upright: true      // (east on the right, in every language)
                        x: 14; anchors.verticalCenter: parent.verticalCenter
                        width: 62; height: 62
                        Rectangle { anchors.fill: parent; radius: 31; color: "transparent"; border.width: 1.5; border.color: Look.mono ? "#000000" : Look.rgba(Theme.c.text, 0.35) }
                        Repeater {
                            model: 4
                            delegate: Rectangle { required property int index; width: 1.5; height: 5; color: Theme.c.muted; x: dial.width / 2 - 0.75; y: 2; transform: Rotation { origin.x: 0.75; origin.y: dial.height / 2 - 2; angle: index * 90 } }
                        }
                        PathIcon {
                            visible: page.now.hasDir === true
                            anchors.centerIn: parent
                            size: 34; lineWidth: 2
                            path: Look.icons.arrow
                            color: Theme.c.text
                            rotation: ((page.now.dir || 0) + 180) % 360
                        }
                    }
                    Column {
                        anchors.left: dial.right; anchors.leftMargin: 12; anchors.right: parent.right; anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        Small { text: qsTr("Wind") }
                        Row {
                            spacing: 4
                            Text { text: page.now.wind || "–"; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
                            Text { anchors.baseline: parent.children[0].baseline; text: Weather.windUnit(); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        }
                        Small { width: parent.width; wrapMode: Text.Wrap; text: (page.now.from ? qsTr("from the %1").arg(page.now.from) : "") + (page.now.gust && page.now.gust !== "–" ? " · " + qsTr("gusts %1").arg(page.now.gust) : "") }
                    }
                }
                // Humidity: a ring
                Tile {
                    width: tiles.tw; height: 150
                    Shape {
                        id: ring
                        x: 14; anchors.verticalCenter: parent.verticalCenter
                        width: 60; height: 60
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath { fillColor: "transparent"; strokeColor: Look.mono ? Qt.rgba(0, 0, 0, 0.2) : Look.rgba(Look.chart.rain, 0.2); strokeWidth: 7
                            PathAngleArc { centerX: 30; centerY: 30; radiusX: 24; radiusY: 24; startAngle: 0; sweepAngle: 360 } }
                        ShapePath { fillColor: "transparent"; strokeColor: Look.chart.rain; strokeWidth: 7; capStyle: ShapePath.FlatCap
                            PathAngleArc { centerX: 30; centerY: 30; radiusX: 24; radiusY: 24; startAngle: -90; sweepAngle: 360 * (page.now.humFrac || 0) } }
                    }
                    Column {
                        anchors.left: ring.right; anchors.leftMargin: 12; anchors.right: parent.right; anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        Small { text: qsTr("Humidity") }
                        Text { text: (page.now.hum || "–") + "%"; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
                        Small { text: qsTr("dew point %1").arg(page.now.dew || "–") }
                    }
                }
                // Pressure: the number, which way, and the next 18 hours
                Tile {
                    width: tiles.tw; height: 150
                    Column {
                        x: 14; y: 20; width: parent.width - 28
                        spacing: 4
                        Small { text: qsTr("Air pressure") }
                        Row {
                            spacing: 5
                            Text { id: presT; text: page.now.pres || "–"; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
                            Small { anchors.baseline: presT.baseline; text: qsTr("hPa") + (page.now.trend ? ", " + ({ rising: qsTr("rising"), falling: qsTr("falling"), steady: qsTr("steady") })[page.now.trend] : "") }
                        }
                        Shape {
                            id: presLine
                            width: parent.width; height: 40
                            preferredRendererType: Shape.CurveRenderer
                            readonly property var v: page.now.presLine || []
                            readonly property real lo: v.length ? Math.min.apply(null, v) : 0
                            readonly property real hi: v.length ? Math.max.apply(null, v) : 1
                            ShapePath {
                                fillColor: "transparent"; strokeColor: Theme.c.text; strokeWidth: 1.8; joinStyle: ShapePath.RoundJoin
                                PathSvg {
                                    path: {
                                        const v = presLine.v
                                        if (v.length < 2) return "M0 0"
                                        const r = Math.max(2, presLine.hi - presLine.lo)
                                        return "M" + v.map((p, i) => (4 + i * (presLine.width - 8) / (v.length - 1)).toFixed(1) + " " + (4 + (presLine.hi - p) / r * 32).toFixed(1)).join(" L")
                                    }
                                }
                            }
                        }
                    }
                }
                // UV
                Tile {
                    width: tiles.tw; height: 150
                    readonly property real uvMax: page.now.uvMax || 0
                    Column {
                        x: 14; y: 26; width: parent.width - 28
                        spacing: 6
                        Small { text: qsTr("Sun on your skin (UV)") }
                        Row {
                            spacing: 6
                            Text { id: uvT; text: page.now.uv || "0"; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
                            Small {
                                anchors.baseline: uvT.baseline
                                readonly property real m: parent.parent.parent.uvMax
                                text: m < 3 ? qsTr("low all day") : m < 6 ? qsTr("moderate at midday (%1)").arg(Math.round(m)) : m < 8 ? qsTr("high at midday (%1)").arg(Math.round(m)) : qsTr("very high at midday (%1)").arg(Math.round(m))
                            }
                        }
                        Row {
                            spacing: 3
                            Repeater {
                                model: ["#22C55E", "#EAB308", "#F97316", "#DC2626", "#7C3AED"]
                                delegate: Rectangle {
                                    required property var modelData
                                    required property int index
                                    readonly property int band: { const m = page.now.uvMax || 0; return m < 3 ? 0 : m < 6 ? 1 : m < 8 ? 2 : m < 11 ? 3 : 4 }
                                    width: (parent.parent.width - 12) / 5; height: 7
                                    radius: Look.square ? 0 : 3
                                    color: Look.mono ? (index === band ? "#000000" : "#FFFFFF") : (index === band ? modelData : Look.rgba(modelData, 0.22))
                                    border.width: Look.mono ? 1 : 0; border.color: "#000000"
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
}
