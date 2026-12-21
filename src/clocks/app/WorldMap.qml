import QtQuick
import Zirah.Ui
import Zirah.Clocks
import "Sun.js" as Sun
import "WorldLand.js" as Land

// The world with tonight's night side and a pin for each city (board "World
// clocks"): land from Natural Earth (public domain), the night worked out
// here from the sun's place, refreshed every minute. Mono hatches the night.
Item {
    id: map
    property var pins: []        // [{name, lat, lon, label, home}]
    property double now: Look.now
    readonly property real sx: width / Land.width
    readonly property real sy: height / Land.height
    function xOf(lon) { return (lon + 180) * 1.25 * sx }
    function yOf(lat) { return (102.5 - 1.25 * lat) * sy }

    Rectangle { anchors.fill: parent; color: Look.sea; radius: Look.cardR; border.width: 1; border.color: Look.cardBorder }
    Canvas {
        id: canvas
        anchors.fill: parent
        anchors.margins: 1
        renderStrategy: Canvas.Cooperative
        property double minute: Math.floor(map.now / 60000)
        onMinuteChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        Connections { target: Theme; function onTChanged() { canvas.requestPaint() } }
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const w = width, h = height
            // Land
            ctx.save()
            ctx.scale(w / Land.width, h / Land.height)
            ctx.path = Land.land
            ctx.fillStyle = String(Look.land)
            ctx.fill()
            if (Look.mono) { ctx.lineWidth = 0.6; ctx.strokeStyle = "#000000"; ctx.stroke() }
            ctx.restore()
            // Night
            const n = Sun.nightPolygon(map.now, w, h, Land.top, Land.bottom)
            ctx.beginPath()
            ctx.moveTo(0, n.top ? 0 : h)
            for (let i = 0; i < n.points.length; i++) ctx.lineTo(n.points[i].x, n.points[i].y)
            ctx.lineTo(w, n.top ? 0 : h)
            ctx.closePath()
            if (Look.mono) {
                ctx.save()
                ctx.clip()
                ctx.strokeStyle = "#000000"; ctx.lineWidth = 1
                ctx.beginPath()
                for (let x = -h; x < w; x += 5) { ctx.moveTo(x, h); ctx.lineTo(x + h, 0) }
                ctx.stroke()
                ctx.restore()
            } else {
                ctx.fillStyle = String(Look.nightFill)
                ctx.fill()
            }
        }
    }
    // The cities
    Repeater {
        model: map.pins
        delegate: Item {
            id: pin
            required property var modelData
            readonly property real px: map.xOf(modelData.lon)
            readonly property real py: Math.max(6, Math.min(map.height - 6, map.yOf(modelData.lat)))
            readonly property bool leftSide: px > map.width - tag.width - 24
            Rectangle {
                width: 10; height: 10; radius: Look.square ? 0 : 5
                x: pin.px - 5; y: pin.py - 5
                color: Look.mono ? (pin.modelData.home ? "#000000" : "#FFFFFF") : (pin.modelData.home ? "#F59E0B" : Look.accentFill)
                border.width: 2; border.color: Look.mono ? "#000000" : "#FFFFFF"
            }
            Rectangle {
                id: tag
                x: pin.leftSide ? pin.px - width - 9 : pin.px + 9
                y: pin.py - height / 2 - (pin.modelData.up ? 12 : 0)
                width: tagText.implicitWidth + 14; height: 20
                radius: Look.square ? 0 : 6
                color: Look.dark ? "#2C2C30" : (Look.unix ? "#C3C7D2" : Theme.t.popSolid || "#FFFFFF")
                border.width: 1; border.color: Look.mono ? "#000000" : Look.cardBorder
                Text {
                    id: tagText
                    anchors.centerIn: parent
                    textFormat: Text.StyledText
                    text: "<b>" + pin.modelData.name + "</b>  " + pin.modelData.label
                    color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                }
            }
        }
    }
    Text {
        anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 6
        text: qsTr("Night side at %1 · map: Natural Earth").arg(Look.hm(map.now))
        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(9.5)
    }
}
