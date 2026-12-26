import QtQuick
import Zirah.Ui
import Zirah.Weather

// Weather's settings, as on the board: the one source said plainly; where
// warnings come from; when it asks for a new forecast; metered networks; the
// top bar; units (from Language & Region until changed here).
Item {
    id: sheet
    visible: false
    readonly property var t: Theme.t
    readonly property var s: Weather.settings
    readonly property var u: Weather.units
    function open() { visible = true; forceActiveFocus() }
    function close() { visible = false }
    Keys.onEscapePressed: close()

    component Small: Text { color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
    component Head: Text { color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
    component ChipT: Rectangle {
        property string text
        property string kind: "info"
        property string icon: Look.icons.clock
        width: cRow.implicitWidth + 16; height: 22; radius: Look.square ? 0 : 11
        color: Look.tone(kind).soft
        border.width: Look.mono ? 1 : 0; border.color: "#000000"
        Row {
            id: cRow
            anchors.centerIn: parent; spacing: 5
            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: parent.parent.icon; size: 11; lineWidth: 2.2; color: Look.tone(parent.parent.kind).ink }
            Text { text: parent.parent.text; color: Look.tone(parent.parent.kind).ink; font.family: sheet.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
        }
    }

    Rectangle { anchors.fill: parent; color: Look.mono ? Qt.rgba(1, 1, 1, 0.6) : (Look.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32)); MouseArea { anchors.fill: parent; onClicked: sheet.close() } }
    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(640, parent.width - 60)
        height: Math.min(parent.height - 40, body.implicitHeight + 36)
        MouseArea { anchors.fill: parent }
        Flickable {
            id: flick
            anchors.fill: parent
            contentHeight: body.implicitHeight + 36
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: body
                x: 20; y: 18; width: flick.width - 40
                spacing: 12
                Row {
                    spacing: 12
                    FxIcon { iconId: "weather"; size: 40 }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Weather settings"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                }
                // The source
                Rectangle {
                    width: parent.width; height: srcCol.implicitHeight + 24
                    radius: Look.ir
                    color: Look.mono ? "#FFFFFF" : Look.rgba(Look.deep, Look.dark ? 0.14 : 0.06)
                    border.width: Look.mono ? 2 : 1; border.color: Look.mono ? "#000000" : Look.rgba(Look.dark ? "#60A5FA" : Theme.c.accent, 0.45)
                    Row {
                        x: 12; y: 12; width: parent.width - 24
                        spacing: 10
                        Rectangle {
                            width: 32; height: 32; radius: Look.ir
                            color: Look.mono ? "#000000" : Look.deep
                            PathIcon { anchors.centerIn: parent; path: Look.icons.cloud; size: 18; lineWidth: 2; color: "#FFFFFF" }
                        }
                        Column {
                            id: srcCol
                            width: parent.width - 42
                            spacing: 5
                            Head { text: qsTr("Forecasts: MET Norway") }
                            Small { width: parent.width; wrapMode: Text.Wrap; text: qsTr("The Norwegian Meteorological Institute’s free forecast for anywhere in the world, nine days ahead. No account, no key. Their data, CC BY 4.0.") }
                            Flow {
                                width: parent.width; spacing: 6
                                ChipT { text: qsTr("Nordic places: every 30 to 60 min") }
                                ChipT { text: qsTr("Elsewhere: every 3 hours, as MET updates") }
                                ChipT { kind: "ok"; icon: Look.icons.check; text: qsTr("Never before the answer’s “Expires” time") }
                            }
                        }
                    }
                }
                Small {
                    width: parent.width; wrapMode: Text.Wrap
                    textFormat: Text.StyledText
                    text: "<b>" + qsTr("Warnings:") + "</b> " + qsTr("EUMETNET – MeteoAlarm for about 38 European countries (asked for the country only), the US National Weather Service for places in the US (asked for the state). Elsewhere Weather says there’s no source yet.")
                }
                // When it asks
                Head { text: qsTr("When it asks for a new forecast") }
                Row {
                    width: parent.width
                    spacing: 10
                    Repeater {
                        model: [{ v: "use", title: qsTr("While the computer is in use"), text: qsTr("Keeps the top bar fresh. Nothing is asked while it sleeps, sits locked for an hour, or nobody is logged in.") },
                                { v: "look", title: qsTr("Only when I look"), text: qsTr("When Weather or the clock panel opens. The top bar shows the last forecast with its age.") }]
                        delegate: Rectangle {
                            required property var modelData
                            readonly property bool on: sheet.s.when === modelData.v
                            width: (parent.width - 10) / 2; height: 92
                            radius: Look.ir
                            color: on ? Look.accentSoft : Look.tile
                            border.width: on ? (Look.mono ? 2 : 1) : 1; border.color: on ? (Look.mono ? "#000000" : Look.rgba(Theme.c.accent, 0.5)) : Look.cardBorder
                            Rectangle {
                                x: 12; y: 12; width: 14; height: 14; radius: 7
                                color: "transparent"; border.width: 1.5; border.color: parent.on ? Look.accentFill : Theme.c.muted
                                Rectangle { anchors.centerIn: parent; visible: parent.parent.on; width: 7; height: 7; radius: 3.5; color: Look.accentFill }
                            }
                            Column {
                                x: 34; y: 10; width: parent.width - 46; spacing: 3
                                Head { width: parent.width; wrapMode: Text.Wrap; text: modelData.title; font.pixelSize: Theme.fs(12) }
                                Small { width: parent.width; wrapMode: Text.Wrap; font.pixelSize: Theme.fs(11); text: modelData.text }
                            }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: Weather.setSetting("when", modelData.v) }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.title
                            Accessible.checked: on
                        }
                    }
                }
                // Switches
                Repeater {
                    model: [{ k: "askLess", title: qsTr("Ask less on metered networks"), text: qsTr("Every 3 hours, and only for your first place."), on: sheet.s.askLess === true },
                            { k: "topBar", title: qsTr("Show the weather in the top bar"), text: qsTr("A small picture and the temperature beside the clock (also in Control Panel › Desktop & Dock)."), on: Weather.topBar }]
                    delegate: Item {
                        required property var modelData
                        width: body.width; height: 40
                        Column {
                            width: parent.width - 60; anchors.verticalCenter: parent.verticalCenter
                            Head { text: modelData.title }
                            Small { text: modelData.text; width: parent.width; elide: Text.ElideRight }
                        }
                        Toggle {
                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            checked: modelData.on
                            name: modelData.title
                            onToggled: (on) => { if (modelData.k === "topBar") Weather.setTopBar(on); else Weather.setSetting(modelData.k, on) }
                        }
                    }
                }
                // Units
                Small {
                    textFormat: Text.StyledText
                    text: "<b>" + qsTr("Units") + "</b> " + (sheet.u.region ? qsTr("from Language & Region (%1) until you change them here").arg(sheet.u.region) : qsTr("from Language & Region until you change them here"))
                }
                Repeater {
                    model: [{ k: "temp", name: qsTr("Temperature"), opts: [{ label: "°C", value: "C" }, { label: "°F", value: "F" }] },
                            { k: "wind", name: qsTr("Wind"), opts: [{ label: qsTr("m/s"), value: "ms" }, { label: qsTr("km/h"), value: "kmh" }, { label: qsTr("mph"), value: "mph" }, { label: qsTr("Beaufort"), value: "bft" }] },
                            { k: "rain", name: qsTr("Rain"), opts: [{ label: qsTr("mm"), value: "mm" }, { label: qsTr("in"), value: "in" }] }]
                    delegate: Item {
                        required property var modelData
                        width: body.width; height: 30
                        Text { anchors.verticalCenter: parent.verticalCenter; width: 120; text: modelData.name; color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                        Segmented {
                            x: 120; anchors.verticalCenter: parent.verticalCenter
                            options: modelData.opts
                            current: sheet.u[modelData.k]
                            fontSize: 12
                            onPicked: (v) => Weather.setSetting(modelData.k, v)
                        }
                    }
                }
                Item {
                    width: parent.width; height: 34
                    IconBtn { anchors.right: parent.right; primary: true; text: qsTr("Done"); tip: qsTr("Done") + " (Esc)"; onClicked: sheet.close() }
                }
            }
        }
    }
}
