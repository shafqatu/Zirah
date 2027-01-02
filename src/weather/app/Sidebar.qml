import QtQuick
import Zirah.Ui
import Zirah.Weather

// The sidebar, as on the board: the app, your places with their weather now
// (a dot when a warning covers one), "Add a place", and where the forecast
// comes from with when it was last asked for.
Item {
    id: side
    signal addPlace()
    signal showWarning()
    signal command(string id)          // a place's menu: here, moveUp, moveDown, removePlace (Main.qml's run)
    readonly property var t: Theme.t
    readonly property var st: Weather.status

    // The places, scrolling above the card in a window too short for them all (a
    // small screen at 150 %: 960 × 566 between the top bar and the bottom, or many places)
    Flickable {
        id: placesFlick
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.bottom: srcCard.top; anchors.bottomMargin: 4
        contentWidth: width
        contentHeight: topCol.implicitHeight + 10
        clip: contentHeight > height + 0.5
        interactive: contentHeight > height + 0.5
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: topCol
            x: 10; y: 10; width: placesFlick.width - 20
            spacing: 2

            Row {
                spacing: 10
                leftPadding: 4; topPadding: 4; bottomPadding: 10
                FxIcon { iconId: "weather"; size: 40; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Text { text: qsTr("Zirah Weather"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                    Text { text: qsTr("Forecasts, no account"); color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
            Text {
                visible: Weather.places.length > 0
                leftPadding: 8; topPadding: 4; bottomPadding: 4
                text: qsTr("Places")
                color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            }
            Repeater {
                model: Weather.places
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool on: index === Weather.current
                    readonly property color fg: on ? Look.selFg : side.t.sideText
                    readonly property color sub: on ? Look.selFg : side.t.sideMuted
                    width: topCol.width; height: 52
                    radius: Look.rowR
                    color: on ? Look.selBg : (mouse.containsMouse ? side.t.sideHover : "transparent")
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name + ", " + (modelData.temp || "") + ", " + modelData.line + (modelData.warn ? ", " + qsTr("a warning") : "")
                    WeatherGlyph {
                        x: 8; anchors.verticalCenter: parent.verticalCenter
                        size: 30
                        visible: row.modelData.kind !== ""
                        kind: row.modelData.kind || "cloud"
                        onDark: row.on ? (Look.mono || Look.dark) : Look.dark
                    }
                    Column {
                        x: 47; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - tempCol.width - 14
                        spacing: 1
                        Row {
                            spacing: 5
                            Text { text: row.modelData.name; color: row.fg; font.family: side.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; elide: Text.ElideRight; width: Math.min(implicitWidth, row.width - 140) }
                            PathIcon { visible: row.modelData.here === true; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.home; size: 11; lineWidth: 2.4; color: row.fg }
                            Rectangle {
                                id: warnDot
                                visible: !!row.modelData.warn
                                anchors.verticalCenter: parent.verticalCenter
                                width: 8; height: 8; radius: Look.square ? 0 : 4
                                color: Look.mono ? "#000000" : Look.level(row.modelData.warn || "yellow").fill
                                border.width: 1; border.color: Look.mono ? "#FFFFFF" : (Look.dark ? "#18181B" : "#FFFFFF")
                            }
                        }
                        Text { width: parent.width; text: row.modelData.line; color: row.sub; font.family: side.t.font; font.pixelSize: Theme.fs(11); elide: Text.ElideRight }
                    }
                    Column {
                        id: tempCol
                        anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                        Text { anchors.right: parent.right; text: row.modelData.temp || ""; color: row.fg; font.family: side.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
                        Text { anchors.right: parent.right; text: row.modelData.hilo || ""; color: row.sub; font.family: side.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                    MouseArea {
                        id: mouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: (e) => {
                            Weather.select(row.index)
                            if (e.button === Qt.RightButton) menu.openFor(row.index, row.modelData, row)
                            else if (row.modelData.warn && row.on) side.showWarning()
                        }
                    }
                    // The warning's dot (the row's own mouse, over the dot)
                    HoverTip {
                        target: warnDot
                        hovered: warnDot.visible && mouse.containsMouse && warnDot.contains(warnDot.mapFromItem(mouse, mouse.mouseX, mouse.mouseY))
                        text: qsTr("Warning")
                    }
                }
            }
            Item {
                id: addRow
                width: topCol.width; height: 32
                Row {
                    x: 8; anchors.verticalCenter: parent.verticalCenter
                    spacing: 9
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.plus; size: 14; lineWidth: 2.2; color: Look.link }
                    Text { text: qsTr("Add a place"); color: Look.link; font.family: side.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                }
                MouseArea { id: addMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: side.addPlace() }
                HoverTip { target: addRow; hovered: addMouse.containsMouse; command: "addPlace"; text: qsTr("Add a place") }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Add a place")
            }
        }
    }
    ScrollBar {
        flickable: placesFlick
        anchors.right: parent.right; anchors.rightMargin: 1
        anchors.top: placesFlick.top; anchors.topMargin: 6; anchors.bottom: placesFlick.bottom
    }

    // Where this comes from
    Rectangle {
        id: srcCard
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.margins: 10
        height: srcCol.implicitHeight + 22
        radius: Look.ir
        color: Look.tile
        border.width: 1; border.color: Look.cardBorder
        Column {
            id: srcCol
            x: 12; y: 11; width: parent.width - 24
            spacing: 6
            Text { text: qsTr("Where this comes from"); color: Theme.c.text; font.family: side.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Repeater {
                model: [{ d: Look.icons.cloud, a: qsTr("Forecast:"), b: qsTr("MET Norway, CC BY 4.0"), url: "https://api.met.no/doc/License" },
                        { d: Look.icons.warn, a: qsTr("Warnings:"), b: qsTr("EUMETNET – MeteoAlarm; in the US the National Weather Service"), url: "https://meteoalarm.org" },
                        { d: Look.icons.sun, a: qsTr("Sunrise, sunset:"), b: qsTr("worked out here"), url: "" },
                        { d: Look.icons.pin, a: qsTr("Places:"), b: qsTr("GeoNames, CC BY 4.0"), url: "https://www.geonames.org" }]
                delegate: Row {
                    required property var modelData
                    width: srcCol.width
                    spacing: 7
                    PathIcon { y: 1; path: modelData.d; size: 12; lineWidth: 2.2; color: Theme.c.text }
                    Text {
                        width: parent.width - 19
                        wrapMode: Text.Wrap
                        textFormat: Text.StyledText
                        text: "<b>" + modelData.a + "</b> <font color=\"" + Theme.c.muted + "\">" + modelData.b + "</font>"
                        color: Theme.c.text; font.family: side.t.font; font.pixelSize: Theme.fs(11); lineHeight: 1.15
                        MouseArea { anchors.fill: parent; enabled: modelData.url !== ""; cursorShape: Qt.PointingHandCursor; onClicked: Weather.openLink(modelData.url) }
                    }
                }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                visible: text !== ""
                text: side.st.offline ? qsTr("Offline · the forecast is from %1").arg(side.st.fetchedText)
                      : side.st.loaded ? qsTr("Updated %1 · asks again after %2").arg(side.st.fetchedText).arg(side.st.expiresText) + (side.st.metered ? " · " + qsTr("metered network") : "")
                      : ""
                color: side.st.offline ? Look.tone("warn").ink : Theme.c.muted
                font.family: side.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
            }
        }
    }

    // A place's menu: Here, order, remove
    ContextMenu {
        id: ctx
        z: 90
        property int index: -1
        // (the row is the current place by now: a right-click selects it)
        onChosen: (id) => side.command(id)
    }
    QtObject {
        id: menu
        function openFor(index, m, item) {
            const p = item.mapToItem(side, item.width - 40, item.height / 2)
            ctx.index = index
            ctx.openAt(p.x, p.y, [
                { id: "here", label: qsTr("This is where I am (“Here”)"), enabled: !m.here, icon: Look.icons.home },
                { id: "moveUp", label: qsTr("Move up"), enabled: index > 0, icon: Look.icons.up },
                { id: "moveDown", label: qsTr("Move down"), enabled: index < Weather.places.length - 1, icon: Look.icons.down },
                { separator: true },
                { id: "removePlace", label: qsTr("Remove %1").arg(m.name), danger: true, icon: Look.icons.trash }
            ])
        }
    }
}
