import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Weather

// An official warning, as on the board: its level, area and hours, the
// issuer's own words, and the source with its issue time and link (as
// MeteoAlarm's terms ask); the next 48 hours of wind with the warning's
// hours shaded; what each level does here; where warnings come from.
Item {
    id: page
    readonly property var t: Theme.t
    readonly property var list: Weather.warnings
    property int shown: 0
    readonly property var w: list.length ? list[Math.min(shown, list.length - 1)] : ({})
    readonly property var lv: Look.level(w.level || "yellow")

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

            // More than one: pick which
            Row {
                visible: page.list.length > 1
                spacing: 6
                Repeater {
                    model: page.list
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        readonly property var l: Look.level(modelData.level)
                        width: tx.implicitWidth + 22; height: 26; radius: Look.square ? 0 : 13
                        color: index === page.shown ? l.fill : Look.card
                        border.width: 1; border.color: Look.mono ? "#000000" : (index === page.shown ? "transparent" : Look.cardBorder)
                        Text { id: tx; anchors.centerIn: parent; text: modelData.levelName + " · " + (modelData.event || ""); color: index === page.shown ? parent.l.on : Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.shown = index }
                    }
                }
            }

            // The warning itself
            Rectangle {
                width: parent.width
                height: heroCol.implicitHeight + 28
                radius: Look.heroR
                color: page.lv.bg
                border.width: Look.mono ? 2 : 0; border.color: "#000000"
                Accessible.role: Accessible.AlertMessage
                Accessible.name: (page.w.levelName || "") + " " + qsTr("warning") + ": " + (page.w.headline || "")
                Rectangle {
                    x: 16; y: 16; width: 52; height: 52; radius: Look.ir
                    color: page.lv.fill; border.width: Look.mono ? 2 : 0; border.color: "#000000"
                    PathIcon { anchors.centerIn: parent; path: (page.w.event || "").toLowerCase().indexOf("wind") >= 0 || (page.w.event || "").toLowerCase().indexOf("gale") >= 0 ? Look.icons.wind : Look.icons.warn; size: 26; lineWidth: 2.2; color: page.lv.on }
                }
                Column {
                    id: heroCol
                    x: 84; y: 14; width: parent.width - 100
                    spacing: 5
                    Row {
                        spacing: 8
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: lvT.implicitWidth + 12; height: 18; radius: Look.square ? 0 : 4
                            color: page.lv.fill; border.width: Look.mono ? 1 : 0; border.color: "#000000"
                            Text { id: lvT; anchors.centerIn: parent; text: page.w.levelName || ""; color: page.lv.on; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
                        }
                        Text {
                            width: Math.min(implicitWidth, heroCol.width - 80)
                            elide: Text.ElideRight
                            text: (page.w.event || "") + (page.w.area ? ": " + page.w.area : "")
                            color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                        }
                    }
                    Text {
                        text: page.w.from ? qsTr("%1 to %2").arg(page.w.from).arg(page.w.to || qsTr("until further notice")) : ""
                        color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        visible: text !== ""
                        text: page.w.description || page.w.headline || ""
                        color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.15
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        visible: text !== ""
                        text: page.w.instruction || ""
                        color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.italic: true; lineHeight: 1.15
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        textFormat: Text.StyledText
                        linkColor: Look.link
                        text: qsTr("Issued by %1 on %2 · from %3 · %4")
                            .arg(page.w.issuer || "").arg(page.w.sentText || "").arg(page.w.sourceName || "")
                            .arg("<a href=\"" + (page.w.link || "") + "\">" + (page.w.linkText || "") + "</a>")
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                        onLinkActivated: (url) => Weather.openLink(url)
                    }
                }
            }

            // The next 48 hours of gusts, the warning's hours shaded
            Rectangle {
                id: gustCard
                width: parent.width; height: 250
                radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                readonly property var ws: Weather.wind48
                readonly property real t0: ws.length ? ws[0].t : 0
                readonly property real most: Math.max(14, Math.max.apply(null, ws.map(x => x.gust).concat([0])) * 1.15)
                function gx(i) { return 10 + i * (gArea.width - 20) / Math.max(1, ws.length - 1) }
                function tAt(ms) { return gx((ms - t0) / 3600000) }
                function gy(v) { return 184 - v / most * 164 }
                Row {
                    x: 14; y: 12; spacing: 10
                    Text { text: qsTr("Gusts, the next 48 hours"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Small { anchors.baseline: parent.children[0].baseline; text: qsTr("the warning’s hours shaded; the forecast is for %1 itself, the warning for its area").arg(Weather.place.name || "") }
                }
                Item {
                    id: gArea
                    x: 14; y: 40; width: parent.width - 28; height: 200
                    readonly property real a: page.w.onset ? Math.max(0, gustCard.tAt(page.w.onset)) : 0
                    readonly property real b: page.w.expires ? Math.min(width, gustCard.tAt(page.w.expires)) : width
                    Rectangle { visible: !!page.w.onset && gArea.b > gArea.a; x: gArea.a; y: 4; width: gArea.b - gArea.a; height: 180; color: page.lv.shade }
                    Text { visible: !!page.w.onset && gArea.b > gArea.a; x: (gArea.a + gArea.b) / 2 - width / 2; y: 8; text: qsTr("the warning"); color: page.lv.ink; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath { fillColor: "transparent"; strokeColor: Look.line; strokeWidth: 1; startX: 0; startY: 184; PathLine { x: gArea.width; y: 184 } }
                        ShapePath {
                            fillColor: Look.mono ? "transparent" : Look.rgba(Look.chart.wind, 0.12); strokeColor: "transparent"
                            PathSvg { path: gustCard.ws.length < 2 ? "M0 0" : "M" + gustCard.ws.map((x, i) => gustCard.gx(i).toFixed(1) + " " + gustCard.gy(x.gust).toFixed(1)).join(" L") + " L" + gustCard.gx(gustCard.ws.length - 1).toFixed(1) + " 184 L" + gustCard.gx(0).toFixed(1) + " 184 Z" }
                        }
                        ShapePath {
                            fillColor: "transparent"; strokeColor: Look.chart.wind; strokeWidth: 2.4; joinStyle: ShapePath.RoundJoin
                            PathSvg { path: gustCard.ws.length < 2 ? "M0 0" : "M" + gustCard.ws.map((x, i) => gustCard.gx(i).toFixed(1) + " " + gustCard.gy(x.gust).toFixed(1)).join(" L") }
                        }
                    }
                    Repeater {
                        model: gustCard.ws.length
                        delegate: Text {
                            required property int index
                            visible: index % 6 === 0
                            x: gustCard.gx(index) - width / 2; y: 188
                            text: index === 0 ? qsTr("Now") : Weather.clock(gustCard.ws[index].t)
                            color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                        }
                    }
                }
            }

            // What each level does, and where warnings come from
            Row {
                id: lvRow
                width: parent.width
                spacing: 12
                readonly property real cw: (width - 3 * spacing) / 4
                Repeater {
                    model: [{ name: "yellow", title: qsTr("Yellow"), text: qsTr("Shown here and in the clock panel’s list. No banner.") },
                            { name: "orange", title: qsTr("Orange"), text: qsTr("A banner, even in Do Not Disturb. Never a sound.") },
                            { name: "red", title: qsTr("Red"), text: qsTr("A banner that stays until you close it. Never a sound.") }]
                    delegate: Rectangle {
                        required property var modelData
                        width: lvRow.cw; height: 112
                        radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                        Column {
                            x: 12; y: 12; width: parent.width - 24; spacing: 6
                            Row {
                                spacing: 6
                                Rectangle { width: 22; height: 12; anchors.verticalCenter: parent.verticalCenter; color: Look.level(modelData.name).fill; border.width: Look.mono ? 1 : 0; border.color: "#000000" }
                                Text { text: modelData.title; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            }
                            Small { width: parent.width; wrapMode: Text.Wrap; text: modelData.text }
                        }
                    }
                }
                Rectangle {
                    width: lvRow.cw; height: 112
                    radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                    Column {
                        x: 12; y: 10; width: parent.width - 24; spacing: 3
                        Text { text: qsTr("Where warnings come from"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Small { width: parent.width; wrapMode: Text.Wrap; font.pixelSize: Theme.fs(10.5); text: qsTr("Europe: EUMETNET – MeteoAlarm, one feed per country. United States: the National Weather Service, asked for the state only. Elsewhere: no free official source yet, and Weather says so.") }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }
}
