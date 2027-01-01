import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Clocks
import "Sun.js" as Sun

// The next 24 hours as a dial on the alarms' deep card (board "Alarms"):
// midnight at the top, the night shaded from sunset to sunrise where you are,
// a hand for now, a dot for each alarm (the next one bigger, in amber) and
// today's daylight in the middle.
Item {
    id: dial
    property bool upright: true      // (clocks go round clockwise in every language)
    property var deep: Look.deepOf(Look.alarmHue)
    property double now: Look.now
    property var alarms: []          // [{at (ms), main}]
    property var place: ({})         // {name, lat, lon}
    width: 196; height: 196
    readonly property real cx: width / 2
    readonly property real r: width * 0.41
    readonly property var sun: place && place.lat !== undefined ? Sun.times(now, place.lat, place.lon) : ({})
    function hoursOf(ms) { const d = new Date(ms); return d.getHours() + d.getMinutes() / 60 }
    function angleOf(h) { return h * 15 - 90 }
    function pt(h, rad) { const a = angleOf(h) * Math.PI / 180; return Qt.point(cx + rad * Math.cos(a), cx + rad * Math.sin(a)) }

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        // The track
        ShapePath {
            strokeColor: dial.deep.track; strokeWidth: 14; fillColor: "transparent"; capStyle: ShapePath.FlatCap
            PathAngleArc { centerX: dial.cx; centerY: dial.cx; radiusX: dial.r; radiusY: dial.r; startAngle: 0; sweepAngle: 360 }
        }
        // The night: sunset to sunrise
        ShapePath {
            strokeColor: Look.mono ? Qt.rgba(1, 1, 1, 0.6) : Qt.rgba(0, 0, 0, 0.38)
            strokeWidth: 14; fillColor: "transparent"; capStyle: ShapePath.FlatCap
            strokeStyle: Look.mono ? ShapePath.DashLine : ShapePath.SolidLine
            dashPattern: [0.4, 0.4]
            PathAngleArc {
                readonly property real setH: dial.sun.set ? dial.hoursOf(dial.sun.set) : 18
                readonly property real riseH: dial.sun.rise ? dial.hoursOf(dial.sun.rise) : 6
                centerX: dial.cx; centerY: dial.cx; radiusX: dial.r; radiusY: dial.r
                startAngle: dial.angleOf(setH)
                sweepAngle: dial.sun.polar === "day" ? 0 : dial.sun.polar === "night" ? 360 : ((riseH - setH + 24) % 24) * 15
            }
        }
    }
    // Hour ticks
    Repeater {
        model: 24
        delegate: Rectangle {
            required property int index
            readonly property bool big: index % 6 === 0
            width: big ? 2 : 1; height: big ? 8 : 5
            color: dial.deep.muted; opacity: big ? 0.9 : 0.6
            x: dial.cx - width / 2; y: dial.cx - dial.r + 9
            transform: Rotation { origin.x: width / 2; origin.y: dial.r - 9; angle: index * 15 }
        }
    }
    // 00, 06, 12, 18
    Repeater {
        model: [0, 6, 12, 18]
        delegate: Text {
            required property var modelData
            readonly property point p: dial.pt(modelData, dial.r - 26)
            x: p.x - width / 2; y: p.y - height / 2
            text: Look.two(modelData)
            color: dial.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Medium
        }
    }
    // Now
    Rectangle {
        width: 3; height: 26; radius: 1.5
        color: dial.deep.text
        x: dial.cx - 1.5; y: dial.cx - dial.r - 12
        transform: Rotation { origin.x: 1.5; origin.y: dial.r + 12; angle: dial.hoursOf(dial.now) * 15 }
    }
    Text {
        readonly property point p: dial.pt(dial.hoursOf(dial.now), dial.r - 26)
        visible: Math.abs(dial.hoursOf(dial.now) % 6) > 0.9 && Math.abs(dial.hoursOf(dial.now) % 6) < 5.1
        x: p.x - width / 2; y: p.y - height / 2
        text: qsTr("now"); color: dial.deep.text
        font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold
    }
    // The alarms in the next 24 hours
    Repeater {
        model: dial.alarms
        delegate: Rectangle {
            required property var modelData
            readonly property point p: dial.pt(dial.hoursOf(modelData.at), dial.r)
            width: modelData.main ? 16 : 10; height: width; radius: Look.square ? 0 : width / 2
            x: p.x - width / 2; y: p.y - height / 2
            color: modelData.main ? (Look.mono ? "#FFFFFF" : "#FBBF24") : "#FFFFFF"
            border.width: modelData.main ? 2 : 0
            border.color: Look.mono ? "#000000" : "#FFFFFF"
        }
    }
    // Today's daylight in the middle (when Clocks knows where "here" is)
    Column {
        visible: dial.place && dial.place.lat !== undefined
        anchors.centerIn: parent
        spacing: 1
        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; path: Look.icons.sun; size: 14; color: dial.deep.muted; lineWidth: 2 }
        // (between the 18 and the 06, however long the times: "12:59 PM – 7:16 PM"
        // and Arabic's "١٢:٥٩ م" are wider than 24-hour times, and go on two lines,
        // each time kept whole)
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(implicitWidth, 2 * (dial.r - 26 - 14))
            wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
            text: dial.sun.rise ? Look.hm(dial.sun.rise).replace(/ /g, "\u00a0") + " – " + Look.hm(dial.sun.set).replace(/ /g, "\u00a0")
                                : dial.sun.polar === "day" ? qsTr("Sun all day") : qsTr("No sun today")
            color: dial.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(implicitWidth, 2 * (dial.r - 20))
            elide: Text.ElideRight; horizontalAlignment: Text.AlignHCenter
            visible: !!dial.place.name
            text: qsTr("daylight in %1").arg(dial.place.name || "")
            color: dial.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
        }
    }
}
