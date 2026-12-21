import QtQuick
import Zirah.Ui
import Zirah.Clocks

// Add a city: from the offline places list shared with Zirah Weather
// (GeoNames cities5000, CC BY 4.0, kept on this computer; nothing is looked
// up online), or typed coordinates. Weather's own places come first.
Item {
    id: sheet
    visible: false
    readonly property var t: Theme.t
    property string query: ""
    readonly property var world: Clocks.state.world || []
    readonly property var weather: visible ? ClocksApp.weatherPlaces() : []
    readonly property var found: query.trim() === "" ? [] : ClocksApp.searchPlaces(query, 8)
    readonly property var shown: query.trim() === "" ? weather : found
    function open() { query = ""; visible = true; field.input.forceActiveFocus() }
    function close() { visible = false }
    function has(p) { return world.some(w => (p.id && w.id === p.id) || (w.name === p.name && w.tz === p.tz)) }
    function add(p) {
        if (has(p)) { close(); return }
        const inPanel = world.filter(w => w.panel !== false).length
        const l = world.slice()
        l.push({ id: p.id || 0, name: p.name, admin1: p.admin1 || "", cc: p.cc || "", country: p.country || "", lat: p.lat, lon: p.lon, elev: p.elev, tz: p.tz, panel: inPanel < 3 })
        Clocks.send("setWorld", { places: l })
        close()
    }
    Keys.onEscapePressed: close()
    Rectangle { anchors.fill: parent; color: Look.mono ? Qt.rgba(1, 1, 1, 0.6) : (Look.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32)); MouseArea { anchors.fill: parent; onClicked: sheet.close() } }
    Glass {
        id: box
        kind: "menu"
        anchors.horizontalCenter: parent.horizontalCenter
        y: 80
        width: 520
        height: body.implicitHeight + 36
        MouseArea { anchors.fill: parent }
        Column {
            id: body
            x: 20; y: 18; width: box.width - 40
            spacing: 10
            Text { text: qsTr("Add a city"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
            Field {
                id: field
                width: parent.width; height: 34
                text: sheet.query
                placeholder: qsTr("A town or city, or coordinates like 59.91, 10.75")
                name: qsTr("City")
                onEdited: sheet.query = text
                onAccepted: if (sheet.shown.length > 0) sheet.add(sheet.shown[0])
            }
            Text {
                visible: sheet.query.trim() === "" && sheet.weather.length > 0
                text: qsTr("Your places in Weather")
                color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
            }
            Column {
                width: parent.width
                Repeater {
                    model: sheet.shown
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool added: sheet.has(modelData)
                        width: body.width; height: 40
                        radius: Look.rowR
                        color: rowMouse.containsMouse ? Theme.c.hover : "transparent"
                        readonly property var zn: ClocksApp.zoneAt(modelData.tz, Look.now)
                        PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.pin; size: 16; lineWidth: 2; color: Theme.c.muted }
                        Column {
                            x: 34; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 34 - 110
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.name; color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: modelData.typed ? qsTr("near %1").arg(modelData.near || "") : [modelData.admin1, modelData.country || modelData.cc].filter(x => !!x).join(", ")
                                color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                        Text {
                            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                            text: parent.added ? qsTr("Added") : parent.zn.hm + (parent.zn.dayDiff !== 0 ? " " + Look.dayShort[parent.zn.weekday % 7] : "")
                            color: parent.added ? Look.tone("ok").ink : Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.features: { "tnum": 1 }
                        }
                        MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sheet.add(modelData) }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Add %1").arg(modelData.name)
                    }
                }
                Text {
                    visible: sheet.query.trim() !== "" && sheet.found.length === 0
                    height: 30; verticalAlignment: Text.AlignVCenter
                    text: ClocksApp.placesAvailable ? qsTr("No town by that name. Try the coordinates instead.") : qsTr("The places list isn’t on this computer.")
                    color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Places: GeoNames (CC BY 4.0), kept on this computer. Nothing is looked up online.")
                color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5)
            }
        }
    }
}
