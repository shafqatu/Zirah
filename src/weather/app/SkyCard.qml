import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Weather

// "Now", as on the board's Today: a sky-coloured card with the picture, the
// temperature, the words, the next hours in a sentence, a warning's pill, and
// the sun's path today with sunrise, daylight and sunset (worked out here).
Rectangle {
    id: card
    signal warningClicked()
    property bool dim: false            // offline: the last forecast, greyed a little
    readonly property var t: Theme.t
    readonly property var now: Weather.now
    readonly property var sky: Look.sky(now.kind || "cloud")
    readonly property var sun: Weather.sun
    readonly property var warn: Weather.warnings.length ? Weather.warnings[0] : null
    implicitHeight: 196
    radius: Look.heroR
    border.width: Look.mono ? 1 : (sky.border === "transparent" ? 0 : 1)
    border.color: sky.border
    gradient: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0; color: card.sky.a }
        GradientStop { position: 1; color: card.sky.b }
    }
    Rectangle {   // Mono's hard shadow
        visible: Look.mono
        z: -1; x: 3; y: 3; width: parent.width; height: parent.height
        color: "#000000"
    }
    opacity: dim ? 0.62 : 1
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Now in %1: %2, %3. %4").arg(Weather.place.name || "").arg(now.temp || "").arg(now.words || "").arg(Weather.summary)

    WeatherGlyph {
        x: 24; anchors.verticalCenter: parent.verticalCenter
        size: 104
        kind: card.now.kind || "cloud"
        onDark: card.sky.onDark
    }
    Column {
        x: 150; y: 20
        width: parent.width - x - sunBox.width - 30
        spacing: 2
        Text {
            text: (card.now.where || "") + " · " + (card.dim ? qsTr("as of %1").arg(card.now.time) : qsTr("now, %1").arg(card.now.time))
            color: card.sky.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            width: parent.width; elide: Text.ElideRight
        }
        Row {
            id: nowRow
            width: parent.width
            spacing: 14
            Text {
                id: tempText
                text: card.now.temp || ""
                color: card.sky.text; font.family: card.t.font; font.pixelSize: Theme.fs(58); font.weight: Font.Normal
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 6
                // (cut short before the sun's path at the right)
                width: Math.max(0, nowRow.width - tempText.width - 14)
                Text { width: parent.width; elide: Text.ElideRight; text: card.now.words || ""; color: card.sky.text; font.family: card.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: qsTr("Feels like %1 · H %2 L %3").arg(card.now.feels || "").arg(card.now.hi || "").arg(card.now.lo || "")
                    color: card.sky.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            text: Weather.summary
            color: card.sky.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
            lineHeight: 1.1
        }
        Item { width: 1; height: 6 }
        Rectangle {
            visible: card.warn !== null && !card.dim
            readonly property var lv: Look.level(card.warn ? card.warn.level : "yellow")
            height: 24
            radius: Look.square ? 0 : 12
            color: lv.fill
            border.width: Look.mono ? 2 : 0; border.color: "#000000"
            width: Math.min(warnRow.implicitWidth + 20, parent.width)
            Row {
                id: warnRow
                anchors.centerIn: parent
                spacing: 6
                PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.warn; size: 13; lineWidth: 2.2; color: parent.parent.lv.on }
                TextMetrics { id: warnWords; text: warnText.text; font: warnText.font }
                Text { id: warnText; width: Math.max(0, Math.min(Math.ceil(warnWords.advanceWidth) + 1, warnRow.parent.parent.width - 20 - 19)); elide: Text.ElideRight; text: card.warn ? card.warn.short : ""; color: parent.parent.lv.on; font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: card.warningClicked() }
            Accessible.role: Accessible.Button
            Accessible.name: card.warn ? card.warn.short : ""
        }
    }

    // The sun's path today
    Item {
        id: sunBox
        width: 262; height: 150
        anchors.right: parent.right; anchors.rightMargin: 18
        anchors.verticalCenter: parent.verticalCenter
        readonly property real f: Math.max(0, Math.min(1, card.sun.frac ?? -1))
        readonly property bool up: (card.sun.frac ?? -1) >= 0 && (card.sun.frac ?? 2) <= 1
        readonly property real sx: 130 - 114 * Math.cos(Math.PI * f)
        readonly property real sy: 114 - 92 * Math.sin(Math.PI * f)
        readonly property color amber: Look.mono ? "#000000" : "#FBBF24"
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {   // the horizon
                strokeColor: Look.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.45); strokeWidth: 1.2; fillColor: "transparent"
                startX: 6; startY: 114
                PathLine { x: 254; y: 114 }
            }
            ShapePath {   // the whole day's path
                strokeColor: Look.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.5); strokeWidth: 1.6; fillColor: "transparent"
                strokeStyle: ShapePath.DashLine; dashPattern: [2, 3]
                startX: 16; startY: 114
                PathArc { x: 244; y: 114; radiusX: 114; radiusY: 92 }
            }
            ShapePath {   // so far
                strokeColor: sunBox.amber; strokeWidth: 2.6; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                startX: 16; startY: 114
                PathArc { x: sunBox.sx; y: sunBox.sy; radiusX: 114; radiusY: 92 }
            }
        }
        Rectangle {
            visible: sunBox.up
            x: sunBox.sx - 9; y: sunBox.sy - 9; width: 18; height: 18; radius: 9
            color: Look.mono ? "#FFFFFF" : "#FBBF24"
            border.width: 2; border.color: Look.mono ? "#000000" : "#FFFFFF"
        }
        Repeater {
            model: [{ x: 0, a: card.sun.riseText || "–", b: qsTr("sunrise"), al: Text.AlignLeft },
                    { x: 1, a: card.sun.daylight || "", b: card.sun.polarDay || card.sun.polarNight ? "" : qsTr("of daylight"), al: Text.AlignHCenter },
                    { x: 2, a: card.sun.setText || "–", b: qsTr("sunset"), al: Text.AlignRight }]
            delegate: Column {
                required property var modelData
                y: 120
                // (a third of the arc each, so the three never meet: longer words,
                // German's "Sonnenuntergang", get smaller letters, then are cut short)
                width: Math.min(110, (sunBox.width - 12) / 3)
                x: modelData.x === 0 ? 0 : modelData.x === 1 ? (sunBox.width - width) / 2 : sunBox.width - width
                Text { width: parent.width; horizontalAlignment: modelData.al; text: modelData.a; color: card.sky.text; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                       fontSizeMode: Text.HorizontalFit; minimumPixelSize: Math.round(Theme.fs(9)); elide: Text.ElideRight }
                Text { width: parent.width; horizontalAlignment: modelData.al; text: modelData.b; color: card.sky.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11)
                       fontSizeMode: Text.HorizontalFit; minimumPixelSize: Math.round(Theme.fs(8.5)); elide: Text.ElideRight }
            }
        }
    }
}
