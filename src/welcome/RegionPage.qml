import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Welcome

// Step 2, Language & region: the language (said in its own words, with the
// formats it brings written out), the keyboard (drawn with its letters) and
// the time zone on the world map, where it's night now. The lists are
// Control Panel's own (Language & Region, Keyboard & Mouse).
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var green: Look.hue("#22C55E")
    readonly property var sm: host ? Welcome.samplesFor(host.formats, host.zone && host.zone.zone ? host.zone.zone : "") : ({})
    readonly property bool keyboardChanges: host && Welcome.session
                                            && (host.keyboard !== Welcome.keyboardNow.layout || host.variant !== (Welcome.keyboardNow.variant || ""))
    property string query: ""
    readonly property var found: query.trim() === "" ? [] : Region.findZones(query).slice(0, 3)

    component Small: Text { color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component CardTitle: Row {
        id: ct
        property string icon: ""
        property string d: ""
        property string text: ""
        property color hue: "#22C55E"
        spacing: 9
        Item {
            width: 30; height: 30
            FxIcon { id: fx; size: 30; iconId: ct.icon }
            IconBox {
                visible: !fx.available
                width: 30; height: 30; iconSize: 16
                path: ct.d
                color: Look.mono ? Look.paper : Look.dk ? Look.alpha(ct.hue, 0.2) : Look.hue(ct.hue).soft
                ink: Look.hue(ct.hue).ink
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: ct.text
            color: page.k.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
        }
    }

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        StepHeader {
            id: header
            width: parent.width
            eyebrow: page.host ? page.host.stepText("region") : ""
            title: qsTr("Language and region")
            sub: qsTr("How this computer speaks, types and tells the time. Apps you open follow it.")
        }

        Row {
            id: topRow
            y: header.height + 16
            width: parent.width
            spacing: 12
            readonly property real half: (width - 12) / 2

            // ---- the language, and its formats written out ----
            Tile {
                width: topRow.half; height: 206
                CardTitle { x: 14; y: 13; icon: "language"; hue: "#22C55E"; text: qsTr("Language"); d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18" }
                Btn {
                    anchors.right: parent.right; anchors.rightMargin: 12; y: 12
                    text: qsTr("Change…")
                    onClicked: page.host.picker.open(qsTr("Language"), page.host.languageList, page.host.language, (v) => page.host.language = v)
                }
                Column {
                    x: 14; y: 54
                    width: parent.width - 28
                    spacing: 1
                    // "British English (United Kingdom)": the language big, where under it
                    readonly property string label: page.host ? page.host.languageName : ""
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: parent.label.replace(/ \(.*\)$/, "")
                        color: page.green.ink
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.DemiBold
                    }
                    Small {
                        width: parent.width
                        text: (/\((.*)\)$/.exec(parent.label) || ["", ""])[1] + qsTr(" · Zirah itself speaks English for now")
                    }
                }
                // The formats: the real thing
                Rectangle {
                    x: 14; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                    width: parent.width - 28; height: 70
                    radius: page.k.rowR
                    color: Look.mono ? Look.paper : Look.dk ? Qt.rgba(1, 1, 1, 0.05) : page.green.wash
                    border.width: 1; border.color: Look.mono ? Look.ink : Look.dk ? Qt.rgba(1, 1, 1, 0.1) : page.green.line
                    Column {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 30 - formatsLink.width
                        spacing: 2
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: page.sm.date || ""
                            color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                        }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: [page.sm.time, page.sm.number, page.sm.money].join("   ")
                            color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: qsTr("Weeks start on %1").arg(page.sm.weekStart || "")
                            color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                    Text {
                        id: formatsLink
                        anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                        text: page.host && !page.host.formatsFollow ? page.host.formatsName : qsTr("Other formats…")
                        color: page.k.acc
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        MouseArea {
                            anchors.fill: parent; anchors.margins: -6
                            cursorShape: Qt.PointingHandCursor
                            onClicked: page.host.picker.open(qsTr("Formats of"), page.host.regionList, page.host.formats,
                                                             (v) => { page.host.formatsFollow = v === page.host.language; page.host.formats = v })
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Choose the formats")
                    }
                }
            }

            // ---- the keyboard, drawn ----
            Tile {
                width: topRow.half; height: 206
                Row {
                    x: 14; y: 13
                    width: parent.width - 28 - kbChange.width - 10
                    spacing: 10
                    CardTitle { id: kbTitle; icon: "input"; hue: "#0EA5E9"; text: qsTr("Keyboard"); d: "M3 7h18v10H3z M7 11h.01 M11 11h.01 M15 11h.01 M8 14h8" }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - kbTitle.width - 10
                        elide: Text.ElideRight
                        text: page.host ? page.host.keyboardName : ""
                        color: Look.hue("#0EA5E9").ink
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                }
                Btn {
                    id: kbChange
                    anchors.right: parent.right; anchors.rightMargin: 12; y: 12
                    text: qsTr("Change…")
                    onClicked: page.host.picker.open(qsTr("Keyboard"), page.host.layoutList, page.host.keyboard, (v) => { page.host.keyboard = v; page.host.variant = "" })
                }
                KeyboardPic {
                    x: 14; y: 54
                    width: parent.width - 28; height: parent.height - y - 12
                    layout: page.host ? page.host.keyboard : "us"
                }
            }
        }

        // ---- the time zone on the map ----
        Tile {
            id: zoneTile
            y: topRow.y + topRow.height + 12
            width: parent.width
            // (all of the map: in a room too short for it the page scrolls)
            height: map.height + 28
            WorldMapView {
                id: map
                x: 14; y: 14
                width: Math.min(470, parent.width * 0.6)
                pins: page.host && page.host.zone && page.host.zone.x >= 0 ? [{ x: page.host.zone.x, y: page.host.zone.y, on: true }] : []
            }
            Column {
                id: zoneCol
                x: map.x + map.width + 18; y: 14
                width: parent.width - x - 14
                spacing: 6
                readonly property var zn: page.host ? page.host.zone : ({})
                CardTitle { icon: ""; hue: "#F59E0B"; text: qsTr("Time zone"); d: "M12 7v5l3 2 M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z" }
                // The place, and the time there now
                Item {
                    width: parent.width; height: 44
                    Column {
                        width: parent.width - clockText.width - 10
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: page.host ? page.host.zoneName : ""
                            color: Look.hue("#F59E0B").ink
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: [zoneCol.zn.country || "", zoneCol.zn.abbreviation || ""].filter(s => s !== "").join(" · ")
                            color: page.k.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    Text {
                        id: clockText
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        text: zoneCol.zn.time || ""
                        color: page.k.text
                        font.family: Theme.t.brandFont || Theme.t.font; font.pixelSize: Theme.fs(28); font.weight: Font.Light
                    }
                }
                Field {
                    id: findField
                    width: parent.width
                    height: 32
                    placeholder: qsTr("Find your city or country")
                    name: qsTr("Find a time zone")
                    onEdited: page.query = text
                    onAccepted: if (page.found.length) { page.host.zone = page.found[0]; text = ""; page.query = "" }
                }
                Repeater {
                    model: page.found
                    delegate: Rectangle {
                        required property var modelData
                        width: parent.width; height: 28
                        radius: page.k.rowR
                        color: hit.containsMouse ? Theme.c.hover : "transparent"
                        Text {
                            x: 8; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 80
                            elide: Text.ElideRight
                            text: modelData.city + (modelData.country ? ", " + modelData.country : "")
                            color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        Text {
                            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                            text: (modelData.day ? "☀ " : "☾ ") + modelData.time
                            color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                        MouseArea {
                            id: hit
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { page.host.zone = modelData; page.query = ""; findField.text = "" }
                        }
                    }
                }
                Small {
                    visible: page.query.trim() === ""
                    width: parent.width
                    text: qsTr("The clock sets itself over the internet once you’re online.")
                }
                Small {
                    visible: page.query.trim() !== "" && page.found.length === 0
                    width: parent.width
                    text: qsTr("No place starts with “%1”.").arg(page.query.trim())
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: page.keyboardChanges ? "M3 7h18v10H3z M7 11h.01 M11 11h.01 M15 11h.01 M8 14h8" : ""
        text: page.keyboardChanges ? qsTr("A new keyboard: Welcome starts again with it, so your password is typed on it.")
                                   : qsTr("The login screen uses this keyboard too.")
        Btn { text: qsTr("Back"); onClicked: page.host.back() }
        Btn { text: qsTr("Continue"); kind: "primary"; pad: 26; onClicked: page.host.next() }
    }
}
