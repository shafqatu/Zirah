import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Welcome

// The install stick's step 2, Language & keyboard: the only questions before
// installing (or trying). The language from the whole list, the keyboard
// with a place to try it, and the time zone (guessed from the language's
// country while this computer's clock knows nothing better). All of it goes
// to the computer with Zirah, so its first start won't ask again. A new
// keyboard starts this screen again with it (as in the usual Language step).
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property bool trying: !!host && host.intent === "try"
    property string query: ""
    readonly property var languages: {
        const q = page.query.trim().toLowerCase()
        const all = page.host ? page.host.languageList : []
        return q === "" ? all : all.filter(o => o.label.toLowerCase().indexOf(q) >= 0 || (o.sub || "").toLowerCase().indexOf(q) >= 0)
    }
    property bool zoneOpen: false
    property string zoneQuery: ""
    readonly property var zonesFound: zoneQuery.trim() === "" ? [] : Region.findZones(zoneQuery).slice(0, 3)
    readonly property bool keyboardChanges: host && Welcome.session
                                            && (host.keyboard !== Welcome.keyboardNow.layout || host.variant !== (Welcome.keyboardNow.variant || ""))

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        StepHeader {
            id: header
            width: parent.width
            eyebrow: page.host ? page.host.stepText("stickregion") : ""
            title: qsTr("Language and keyboard")
            sub: page.trying ? qsTr("For the desktop you try. Should you install Zirah from there, they go with it to the computer.")
                             : qsTr("For the installer, and carried over to the computer: when Zirah first starts from its own disk, it won’t ask again.")
        }

        Row {
            id: body
            y: header.height + 18
            width: parent.width
            // (down to the footer, or as tall as the keyboard and time zone need: on a
            // screen too short for them the page scrolls)
            height: Math.max(rightCol.implicitHeight, page.height - y - 18 - 47)
            spacing: 16
            readonly property real leftWidth: (width - 16) * 1.1 / 2.1

            // ---- the language: the whole list ----
            Tile {
                big: true
                width: body.leftWidth; height: parent.height
                Field {
                    id: langFind
                    x: 14; y: 14
                    width: parent.width - 28; height: 34
                    placeholder: qsTr("Search languages")
                    name: qsTr("Search languages")
                    onEdited: page.query = text
                    onAccepted: if (page.languages.length) page.host.pickLanguage(page.languages[0].value)
                }
                ListView {
                    id: langList
                    x: 14; y: langFind.y + langFind.height + 8
                    width: parent.width - 28; height: parent.height - y - 10
                    clip: true
                    spacing: 2
                    model: page.languages
                    boundsBehavior: Flickable.StopAtBounds
                    // The language picked in view (after Welcome has put back what was
                    // picked before it started again in that language, and once the
                    // list has its height), until the person scrolls it themselves
                    property bool scrolled: false
                    function showPicked() {
                        if (scrolled || !page.host) return
                        const i = page.languages.findIndex(o => o.value === page.host.language)
                        if (i >= 0) positionViewAtIndex(i, ListView.Center)
                    }
                    Component.onCompleted: Qt.callLater(showPicked)
                    onHeightChanged: Qt.callLater(showPicked)
                    onMovementStarted: scrolled = true
                    delegate: Rectangle {
                        id: lang
                        required property var modelData
                        readonly property bool on: !!page.host && page.host.language === modelData.value
                        width: ListView.view.width; height: 34
                        radius: Look.square ? 0 : 7
                        color: on ? Theme.c.selBg : langMouse.containsMouse ? Theme.c.hover : "transparent"
                        readonly property color ink: on ? Theme.c.selText : page.k.text
                        Text {
                            x: 12; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - langSub.implicitWidth - 46
                            elide: Text.ElideRight
                            text: lang.modelData.label
                            color: lang.ink
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Medium
                        }
                        // The language's name in English, without the country
                        Text {
                            id: langSub
                            anchors.right: tick.left; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                            text: (lang.modelData.sub || "").split(" · ")[0].replace(/ \(.*\)$/, "")
                            color: lang.ink
                            opacity: 0.75
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                        PathIcon {
                            id: tick
                            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                            visible: lang.on
                            width: visible ? 15 : 0
                            size: 15; lineWidth: 2.4
                            path: "M5 12.5l4.5 4.5L19 7.5"
                            color: Look.classic || Look.mono || Look.gel ? Theme.c.selText : page.k.acc
                        }
                        MouseArea { id: langMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.host.pickLanguage(lang.modelData.value) }
                        Accessible.role: Accessible.ListItem
                        Accessible.name: lang.modelData.label
                        Accessible.selected: lang.on
                    }
                }
            }

            Column {
                id: rightCol
                width: body.width - body.leftWidth - 16; height: parent.height
                spacing: 14

                // ---- the keyboard, and a place to try it ----
                Tile {
                    id: kbTile
                    big: true
                    width: parent.width
                    height: 52 + 132 + 12 + 34 + 16
                    Text { x: 16; y: 18; text: qsTr("Keyboard"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Rectangle {
                        anchors.right: parent.right; anchors.rightMargin: 14; y: 12
                        width: kbRow.implicitWidth + 22; height: 30
                        radius: Look.square ? 0 : Look.k.chipR
                        color: kbMouse.containsMouse ? Theme.c.hover : (Look.mono ? Look.paper : page.k.tile)
                        border.width: 1; border.color: Look.mono ? Look.ink : page.k.tileBorder
                        Row {
                            id: kbRow
                            anchors.centerIn: parent
                            spacing: 6
                            Text { anchors.verticalCenter: parent.verticalCenter; text: page.host ? page.host.keyboardName : ""; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: "M6 9l6 6 6-6"; color: page.k.text }
                        }
                        MouseArea {
                            id: kbMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: page.host.picker.open(qsTr("Keyboard"), page.host.layoutList, page.host.keyboard, (v) => { page.host.keyboard = v; page.host.variant = "" })
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Change the keyboard")
                    }
                    KeyboardPic {
                        x: 14; y: 52
                        width: parent.width - 28; height: 132
                        layout: page.host ? page.host.keyboard : "us"
                    }
                    Field {
                        x: 14; anchors.bottom: parent.bottom; anchors.bottomMargin: 14
                        width: parent.width - 28; height: 34
                        placeholder: page.keyboardChanges ? qsTr("Try it once Continue starts this screen with it") : qsTr("Try typing here")
                        name: qsTr("Try typing here")
                    }
                }

                // ---- the time zone ----
                Tile {
                    id: zoneTile
                    big: true
                    width: parent.width
                    height: zoneCol.implicitHeight + 30
                    Column {
                        id: zoneCol
                        x: 16; y: 15
                        width: parent.width - 32
                        spacing: 7
                        readonly property var zn: page.host ? page.host.zone : ({})
                        Text { text: qsTr("Time zone"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                        Row {
                            width: parent.width
                            spacing: 8
                            PathIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                size: 16; lineWidth: 1.9
                                path: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.4 2.5 3.6 5.5 3.6 9s-1.2 6.5-3.6 9 M12 3c-2.4 2.5-3.6 5.5-3.6 9s1.2 6.5 3.6 9"
                                color: page.k.muted
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 24 - changeZone.width - 8
                                elide: Text.ElideRight
                                text: [zoneCol.zn && zoneCol.zn.zone ? zoneCol.zn.zone : qsTr("UTC"), zoneCol.zn && zoneCol.zn.time ? zoneCol.zn.time : ""].filter(s => s !== "").join(" · ")
                                color: page.k.text
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5)
                            }
                            Text {
                                id: changeZone
                                anchors.verticalCenter: parent.verticalCenter
                                text: page.zoneOpen ? qsTr("Done") : qsTr("Change")
                                color: page.k.acc
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                                MouseArea {
                                    anchors.fill: parent; anchors.margins: -6
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: { page.zoneOpen = !page.zoneOpen; page.zoneQuery = ""; if (page.zoneOpen) zoneFind.input.forceActiveFocus() }
                                }
                                Accessible.role: Accessible.Button
                                Accessible.name: qsTr("Change the time zone")
                            }
                        }
                        Field {
                            id: zoneFind
                            visible: page.zoneOpen
                            width: parent.width; height: 32
                            placeholder: qsTr("Find your city or country")
                            name: qsTr("Find a time zone")
                            onEdited: page.zoneQuery = text
                            onAccepted: if (page.zonesFound.length) { page.host.zone = page.zonesFound[0]; page.host.zonePicked = true; page.zoneOpen = false }
                        }
                        Repeater {
                            model: page.zoneOpen ? page.zonesFound : []
                            delegate: Rectangle {
                                required property var modelData
                                width: zoneCol.width; height: 28
                                radius: page.k.rowR
                                color: hit.containsMouse ? Theme.c.hover : "transparent"
                                Text {
                                    x: 8; anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 70
                                    elide: Text.ElideRight
                                    text: modelData.city + (modelData.country ? ", " + modelData.country : "")
                                    color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                                }
                                Text {
                                    anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.time
                                    color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                }
                                MouseArea {
                                    id: hit
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: { page.host.zone = modelData; page.host.zonePicked = true; page.zoneOpen = false }
                                }
                            }
                        }
                        Text {
                            visible: !page.zoneOpen
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: page.host && page.host.zonePicked ? qsTr("Picked by you; it goes with the rest.")
                                : page.host && page.host.zoneGuessed ? qsTr("Guessed from the language; it goes with the rest.")
                                : qsTr("From this computer’s clock; it goes with the rest.")
                            color: page.k.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: page.keyboardChanges ? "M3 7h18v10H3z M7 11h.01 M11 11h.01 M15 11h.01 M8 14h8" : "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v5 M12 8h.01"
        text: Welcome.error !== "" ? Welcome.error
              : page.keyboardChanges ? qsTr("A new keyboard: this screen starts again with it, so everything after is typed on it.")
              : page.trying ? qsTr("Nothing on this computer changes while you try.")
              : qsTr("Nothing on this computer changes yet: Install Zirah asks where, next.")
        Btn { text: qsTr("Back"); enabled: Welcome.state === "" && !Welcome.installerRunning; onClicked: page.host.step = "choice" }
        Btn {
            text: Welcome.state === "guest" ? qsTr("Getting it ready…") : page.trying ? qsTr("Try Zirah") : qsTr("Continue")
            kind: "primary"; pad: 26
            enabled: Welcome.state === "" && !Welcome.installerRunning
            onClicked: page.host.next()
        }
    }
}
