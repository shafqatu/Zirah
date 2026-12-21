import QtQuick
import Zirah.Ui
import Zirah.Widgets

// Weather: now at your first place in Zirah Weather, today's highest and
// lowest, and the next five hours. From Weather's cache: never online itself.
Widget {
    id: w
    title: qsTr("Weather")
    width: 270
    height: 150
    reads: ["weather"]
    onClicked: ZirahFeeds.open("zirah/weather")

    Weather { id: wx }

    readonly property bool hasPlace: ZirahFeeds.weatherPlace
    readonly property bool hasForecast: wx.now !== undefined && wx.now !== null && (wx.hours || []).length > 0

    // 21°, −3°, in the person's digits
    function deg(v) {
        if (v === undefined || v === null || isNaN(v)) return "–"
        return (v < 0 ? "\u2212" : "") + Say.number(Math.abs(Math.round(v))) + "°"
    }

    Item {
        width: w.width - 32
        height: w.height - 28
        LayoutMirroring.enabled: Look.rtl
        LayoutMirroring.childrenInherit: true

        // Now: the picture, the temperature, the place and the sky
        Row {
            anchors.left: parent.left
            visible: w.hasPlace
            spacing: 10
            WeatherGlyph {
                anchors.verticalCenter: parent.verticalCenter
                size: 44
                kind: wx.glyph || "cloud"
                onDark: Look.dark || Look.glass
                visible: w.hasForecast
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                large: true
                text: w.deg(wx.now)
                visible: w.hasForecast
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                Label { anchors.left: parent.left; small: true; bold: true; text: wx.place || "" }
                Label {
                    anchors.left: parent.left
                    small: true
                    muted: true
                    // "Clear · 24° / 11°" (the two numbers kept in their order in a right-to-left line)
                    text: w.hasForecast ? (wx.sky || "") + (wx.high !== undefined ? " · \u2066" + w.deg(wx.high) + " / " + w.deg(wx.low) + "\u2069" : "")
                                        : qsTr("No forecast yet")
                }
            }
        }

        // The next five hours
        Row {
            visible: w.hasPlace && w.hasForecast
            anchors.bottom: parent.bottom
            width: parent.width
            Repeater {
                model: (wx.hours || []).slice(0, 5)
                Column {
                    required property var modelData
                    width: parent.width / 5
                    spacing: 2
                    Label { anchors.horizontalCenter: parent.horizontalCenter; small: true; muted: true; text: modelData.hour }
                    Label { anchors.horizontalCenter: parent.horizontalCenter; small: true; bold: true; text: w.deg(modelData.temp) }
                }
            }
        }

        // No place picked in Zirah Weather yet
        Column {
            visible: !w.hasPlace
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            spacing: 4
            WeatherGlyph { anchors.left: parent.left; size: 36; kind: "partly"; onDark: Look.dark || Look.glass }
            Label { width: parent.width; bold: true; wrapMode: Text.Wrap; text: qsTr("No place yet") }
            Label { width: parent.width; small: true; muted: true; wrapMode: Text.Wrap; text: qsTr("Pick one in Zirah Weather and it shows here.") }
        }
    }
}
