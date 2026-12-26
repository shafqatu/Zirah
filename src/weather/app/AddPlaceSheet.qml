import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Weather
import "worldmap.js" as World

// Adding a place, as on the board: typing searches the towns kept on this
// computer (GeoNames' cities5000), never online and never a place guessed
// from the internet address; typed coordinates work too. Beside the list, a
// map and exactly what Weather will send for the chosen place.
Item {
    id: sheet
    visible: false
    signal added(string text)
    property alias query: field.text
    property var results: []
    property int picked: 0
    readonly property var chosen: results.length ? results[Math.min(picked, results.length - 1)] : null
    readonly property var send: chosen ? Weather.willSend(chosen) : ({})
    readonly property var t: Theme.t

    function open() { query = ""; results = []; picked = 0; visible = true; field.input.forceActiveFocus() }
    function close() { visible = false }
    function add() {
        if (!chosen || chosen.added) return
        const why = Weather.addPlace(chosen)
        close()
        sheet.added(why)
    }
    onQueryChanged: { results = query.trim() === "" ? [] : Weather.search(query); picked = 0 }

    Keys.onEscapePressed: close()

    Rectangle { anchors.fill: parent; color: Look.mono ? Qt.rgba(1, 1, 1, 0.6) : (Look.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32)); MouseArea { anchors.fill: parent; onClicked: sheet.close() } }
    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(760, parent.width - 60)
        height: Math.min(parent.height - 60, 560)
        MouseArea { anchors.fill: parent }
        Row {
            x: 20; y: 18
            spacing: 12
            Rectangle {
                width: 40; height: 40; radius: Look.ir
                color: Look.mono ? "#FFFFFF" : Look.rgba(Look.deep, Look.dark ? 0.3 : 0.12)
                border.width: Look.mono ? 1 : 0; border.color: "#000000"
                WeatherGlyph { anchors.centerIn: parent; size: 28; kind: "partly" }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                Text { text: qsTr("Add a place"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                Text { text: qsTr("Picked from a list kept on this computer. Typing here looks nothing up online."); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
            }
        }
        // The search and the list
        Column {
            id: listCol
            x: 20; y: 74
            width: parent.width * 0.52 - 20
            spacing: 6
            Item {
                width: parent.width; height: 34
                Field {
                    id: field
                    anchors.fill: parent
                    placeholder: qsTr("A town, or coordinates like 59.91, 10.75")
                    name: qsTr("Search for a place")
                    onAccepted: sheet.add()
                    input.Keys.onDownPressed: sheet.picked = Math.min(sheet.results.length - 1, sheet.picked + 1)
                    input.Keys.onUpPressed: sheet.picked = Math.max(0, sheet.picked - 1)
                    input.Keys.onEscapePressed: sheet.close()
                }
            }
            Text {
                visible: !Weather.placesAvailable
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("This computer’s list of places is missing; coordinates still work.")
                color: Look.tone("warn").ink; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
            }
            Repeater {
                model: sheet.results
                delegate: Rectangle {
                    id: res
                    required property var modelData
                    required property int index
                    readonly property bool on: index === sheet.picked
                    width: listCol.width; height: 48
                    radius: Look.rowR
                    color: on ? Look.selBg : (rm.containsMouse ? Theme.c.hover : "transparent")
                    readonly property color fg: on ? Look.selFg : Theme.c.text
                    readonly property color sub: on ? Look.selFg : Theme.c.muted
                    PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.pin; size: 14; lineWidth: 2; color: res.sub }
                    Column {
                        x: 30; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - popText.width - 16
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: res.modelData.name + (res.modelData.added ? "  ✓" : "")
                            color: res.fg; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: [res.modelData.admin1, res.modelData.country].filter(s => !!s).join(", ") + (res.modelData.there ? " · " + res.modelData.there : "")
                            color: res.sub; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    Text {
                        id: popText
                        anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                        text: res.modelData.typed ? qsTr("typed") : Number(res.modelData.pop || 0).toLocaleString(Qt.locale("en_US"), "f", 0)
                        color: res.sub; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                    }
                    MouseArea { id: rm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sheet.picked = res.index; onDoubleClicked: sheet.add() }
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name + ", " + (modelData.country || "")
                }
            }
            Text {
                visible: sheet.query.trim() !== "" && sheet.results.length === 0
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Nothing on the list starts with “%1”. Towns of fewer than 5,000 people aren’t on it: type the place’s coordinates instead.").arg(sheet.query.trim())
                color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        // The map and what will be sent
        Column {
            x: listCol.x + listCol.width + 20; y: 74
            width: parent.width - x - 20
            spacing: 10
            Rectangle {
                id: mapBox
                width: parent.width; height: width * 175 / 450
                radius: Look.ir
                color: Look.mono ? "#FFFFFF" : Look.dark ? Qt.rgba(1, 1, 1, 0.05) : Look.unix ? "#B9C3D6" : Look.gray ? "#C9CCEB" : "#E3ECF8"
                border.width: 1; border.color: Look.mono ? "#000000" : Look.cardBorder
                clip: true
                readonly property real k: width / 450
                Shape {
                    preferredRendererType: Shape.CurveRenderer
                    anchors.fill: parent
                    ShapePath {
                        fillColor: Look.mono ? "#FFFFFF" : Look.dark ? Qt.rgba(1, 1, 1, 0.3) : Look.unix ? "#8F96A8" : Look.gray ? "#9A9A9A" : "#B8C6DA"
                        strokeColor: Look.mono ? "#000000" : "transparent"; strokeWidth: Look.mono ? 0.6 : 0
                        scale: Qt.size(mapBox.k, mapBox.k)
                        PathSvg { path: World.land }
                    }
                }
                Rectangle {
                    visible: sheet.chosen !== null
                    x: (sheet.chosen ? World.x(sheet.chosen.lon) : 0) * mapBox.k - 6; y: (sheet.chosen ? World.y(sheet.chosen.lat) : 0) * mapBox.k - 6
                    width: 12; height: 12; radius: 6
                    color: Look.mono ? "#000000" : "#F59E0B"; border.width: 2; border.color: "#FFFFFF"
                }
            }
            Rectangle {
                width: parent.width; height: sendCol.implicitHeight + 20
                radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                Column {
                    id: sendCol
                    x: 12; y: 10; width: parent.width - 24
                    spacing: 7
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: sheet.chosen ? qsTr("What Weather will send for %1").arg(sheet.chosen.name) : qsTr("What Weather will send")
                        color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    Repeater {
                        model: [
                            { d: Look.icons.pin, a: sheet.chosen ? sheet.send.lat + ", " + sheet.send.lon : "–", b: qsTr("the place’s centre, rounded to about 1 km"), mono: true, ok: true },
                            { d: "M3 19l6-9 4 5 3-3 5 7z", a: sheet.send.elev || qsTr("no height"), b: sheet.send.elev ? qsTr("its height, so the temperature comes out right") : qsTr("MET Norway uses its own map's height"), mono: false, ok: true },
                            { d: Look.icons.code, a: Weather.userAgent.split(" ")[0], b: qsTr("the app’s name, the same on every computer"), mono: true, ok: true },
                            { d: Look.icons.cross, a: qsTr("Never:"), b: qsTr("your account, your address, or a place guessed from your internet address"), mono: false, ok: false }]
                        delegate: Row {
                            required property var modelData
                            width: sendCol.width
                            spacing: 8
                            PathIcon { y: 1; path: modelData.d; size: 13; lineWidth: 2; color: modelData.ok ? Look.tone("ok").ink : Look.tone("bad").ink }
                            Text {
                                width: parent.width - 21; wrapMode: Text.Wrap
                                textFormat: Text.StyledText
                                text: "<b>" + modelData.a + "</b> <font color=\"" + Theme.c.muted + "\">" + modelData.b + "</font>"
                                color: Theme.c.text; font.family: modelData.mono ? (sheet.t.monoFont || "monospace") : sheet.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                    }
                }
            }
        }
        // The list's source, and the buttons
        Text {
            x: 20; anchors.bottom: parent.bottom; anchors.bottomMargin: 22
            width: parent.width - 260; wrapMode: Text.Wrap
            text: qsTr("Places: GeoNames (CC BY 4.0), every town of 5,000 people or more, about 70,000 of them") + (Weather.placesDate ? qsTr(" (list of %1)").arg(Weather.placesDate) : "") + "."
            color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 20
            anchors.bottom: parent.bottom; anchors.bottomMargin: 16
            spacing: 8
            IconBtn { text: qsTr("Cancel"); tip: qsTr("Cancel") + " (Esc)"; onClicked: sheet.close() }
            IconBtn {
                primary: true; icon: "plus"
                enabled: sheet.chosen !== null && !sheet.chosen.added
                text: sheet.chosen ? (sheet.chosen.added ? qsTr("%1 is added").arg(sheet.chosen.name) : qsTr("Add %1").arg(sheet.chosen.typed ? qsTr("this place") : sheet.chosen.name)) : qsTr("Add")
                onClicked: sheet.add()
            }
        }
    }
}
