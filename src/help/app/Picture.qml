import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Help
import "CpItems.js" as CpItems

// A picture of the place a step is about ("at" in help/pages/Pages.js), drawn
// in the person's own look and text size, with his pen's mark on it. Drawn,
// not photographed: it's right in every look, and nothing in it can be pressed.
//
// The desktop and its panels are drawn 900 wide and shown large enough to
// read, around the marked thing; windows are drawn 680 wide and shown whole.
Rectangle {
    id: pic
    property var at: null
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool keys: at !== null && at.keys !== undefined
    readonly property bool windowed: at !== null && (at.cp !== undefined || at.page !== undefined || at.files !== undefined || at.app !== undefined)
    readonly property real deskW: windowed ? 680 : 900
    readonly property real deskH: windowed ? 462 : 600
    readonly property real k: windowed ? Math.max(width / deskW, height / deskH) : Math.max(width / deskW, height / deskH, 0.74)
    property Item marked: null
    property rect spot: Qt.rect(0, 0, 0, 0)     // the marked thing, in the desk's own measure
    readonly property string markKind: !at ? "ring" : at.snap ? "arrow" : at.start !== undefined && !at.hit ? "line" : "ring"
    color: t.wall
    border.width: 0
    enabled: false
    clip: true

    Accessible.role: Accessible.Graphic
    Accessible.name: keys ? qsTr("Picture: %1").arg(at.keys.join(qsTr(" and "))) : qsTr("A picture of the screen, with the place circled")

    function tag(item) { marked = item; settle.restart() }
    // The words on the real thing, as the program shows them: its own
    // translation of them (the pages keep them in English, as the guide finds them).
    // "Type@@lettering: font, size, spacing, cursor" is a word the program
    // shows with that note (Terminal's Type tab, a noun), so it has its own
    // translation: the note goes with it, as in the translations' own keys
    function shown(words) {
        if (!words) return ""
        const i = words.indexOf("@@")
        return i < 0 ? qsTranslate("help", words) : qsTranslate("help", words.slice(0, i), words.slice(i + 2))
    }
    function find() {
        if (!marked || !desk.item) { spot = Qt.rect(0, 0, 0, 0); return }
        const p = marked.mapToItem(desk, 0, 0)
        // (an arrow starts in the window's title, not along all of it)
        spot = Qt.rect(p.x, p.y, marked.width, marked.height)
    }
    onAtChanged: { marked = null; spot = Qt.rect(0, 0, 0, 0); desk.fresh() }
    onTChanged: settle.restart()
    Timer { id: settle; interval: 30; onTriggered: pic.find() }

    Loader {
        id: desk
        function fresh() { sourceComponent = null; sourceComponent = pic.at && !pic.keys ? scene : null }
        Component.onCompleted: fresh()
        width: pic.deskW; height: pic.deskH
        transformOrigin: Item.TopLeft
        scale: pic.k
        // Around the marked thing, never past the desk's edge
        function shift(middle, room, size) { return Math.round(Math.min(0, Math.max(room - size * pic.k, room / 2 - middle * pic.k))) }
        x: pic.spot.width > 0 ? shift(pic.markKind === "arrow" ? 350 : pic.spot.x + pic.spot.width / 2, pic.width, pic.deskW) : shift(pic.deskW / 2, pic.width, pic.deskW)
        y: pic.spot.width > 0 && !pic.windowed ? shift(pic.markKind === "arrow" ? 230 : pic.spot.y + pic.spot.height / 2, pic.height, pic.deskH) : 0
    }
    InkMark {
        id: mark
        roomW: pic.width; roomH: pic.height
        size: 0.72
        kind: pic.markKind
        target: pic.spot.width > 0 ? Qt.rect(desk.x + pic.spot.x * pic.k, desk.y + pic.spot.y * pic.k, pic.spot.width * pic.k, pic.spot.height * pic.k) : Qt.rect(0, 0, 0, 0)
    }
    // Keys
    Rectangle {
        visible: pic.keys
        anchors.fill: parent
        color: pic.t.sideSolid
        Row {
            anchors.centerIn: parent
            spacing: 14
            Repeater {
                model: pic.keys ? pic.at.keys : []
                Row {
                    required property string modelData
                    required property int index
                    spacing: 14
                    // (at.apart: one after the other, as Ctrl twice, so no "+")
                    Text { visible: parent.index > 0 && !pic.at.apart; anchors.verticalCenter: parent.verticalCenter; text: "+"; color: pic.t.sideText; font.family: pic.t.font; font.pixelSize: Theme.fs(22) }
                    KeyCap { text: parent.modelData; size: 24 }
                }
            }
        }
    }
    Rectangle { anchors.fill: parent; color: "transparent"; border.width: 1; border.color: pic.c.mono ? pic.c.text : pic.t.winOutline; z: 5 }

    // ---- the pieces ----
    readonly property string findIcon: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 0 0 0-13 M15.5 15.5L20 20"
    component Words: Text { color: pic.c.text; font.family: pic.t.font; font.pixelSize: Theme.fs(13.5); elide: Text.ElideRight }
    component Cell: Item {
        id: cell
        property string what: ""
        height: 28; y: 3
        Component.onCompleted: if (pic.at && pic.at.bar === what) pic.tag(cell)
    }
    component BarWords: Text { color: pic.t.barText; font.family: pic.t.font; font.pixelSize: Theme.fs(13); anchors.verticalCenter: parent.verticalCenter }
    component Pop: Rectangle {
        color: pic.t.popSolid; radius: pic.t.popRadius; border.width: 1; border.color: pic.t.winOutline
        Rectangle { z: -1; x: pic.t.hardShadow ? 3 : 0; y: pic.t.hardShadow ? 3 : 5; width: parent.width; height: parent.height; radius: parent.radius; color: pic.t.shadow }
    }

    Component {
        id: scene
        Item {
            id: all
            readonly property var at: pic.at
            Wallpaper { anchors.fill: parent }

            // ---- windows ----
            Loader {
                active: pic.windowed
                x: 26; y: 46; width: parent.width - 52; height: parent.height - 62
                sourceComponent: all.at.cp !== undefined ? cpScene : all.at.page !== undefined ? pageScene : all.at.files !== undefined ? filesScene : appScene
            }
            Loader {
                active: all.at.snap !== undefined
                anchors.fill: parent
                sourceComponent: snapScene
            }
            Loader {
                active: typeof all.at.over === "string"
                anchors.fill: parent
                sourceComponent: overScene
            }

            // ---- the top bar ----
            Rectangle {
                id: bar
                width: parent.width; height: 34
                color: pic.t.barSolid
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: pic.t.barBorder }
                Cell { what: "start"; x: 6; width: 32; LauncherMark { anchors.centerIn: parent; size: 20 } }
                Cell { what: "over"; x: 42; width: 32
                    PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 1.7; color: pic.t.barText; path: "M3 4.5h11.3v8.3H3z M9.8 11.3H21v8.200H9.8z" } }
                // Since 0.9.7 nothing of an app is on the top bar: its name and menus are in its own row
                Row {
                    anchors.right: parent.right; anchors.rightMargin: 6
                    height: parent.height
                    spacing: 10
                    Cell { what: "face"; width: 36; visible: him.status === Image.Ready && Appearance.prefs["professor.show"] !== false
                        Image { id: him; anchors.centerIn: parent; width: 28; height: 28; sourceSize: Qt.size(96, 96); smooth: true; mipmap: true
                            source: "file:///usr/share/zirah/professor/face-" + (pic.t.style === "mono" ? "pen" : "ink") + ".webp" } }
                    Cell { what: "signs"; width: 92
                        Row {
                            anchors.centerIn: parent; spacing: 11
                            Repeater { model: [all.icons.wifi, all.icons.sound, all.icons.battery]
                                PathIcon { required property string modelData; size: 17; lineWidth: 1.9; color: pic.t.barText; path: modelData } }
                        } }
                    Cell { what: "clock"; width: clock.implicitWidth + 16; BarWords { id: clock; x: 8; text: Qt.formatTime(new Date(), "hh:mm") } }
                    Cell { what: "power"; width: 32; PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 1.9; color: pic.t.barText; path: "M12 4v8 M7 6.8a7.5 7.5 0 1 0 10 0" } }
                }
            }
            readonly property var icons: ({
                wifi: "M3 9.5a13 13 0 0 1 18 0 M6.5 13.2a8 8 0 0 1 11 0 M12 17.5v.01",
                sound: "M4 9.5v5h3.5L12 18.5v-13L7.5 9.5z M15.5 9a4.5 4.5 0 0 1 0 6 M18 6.5a8 8 0 0 1 0 11",
                battery: "M3 8h15v8H3z M21 11v2 M5.5 10.5v3 M8.5 10.5v3 M11.5 10.5v3",
                "Wi-Fi": "M3 9.5a13 13 0 0 1 18 0 M6.5 13.2a8 8 0 0 1 11 0 M12 17.5v.01",
                "Bluetooth": "M7 8l10 8l-5 4V4l5 4L7 16",
                "VPN": "M12 3l8 3v6c0 4.5-3.4 7.6-8 9c-4.600-1.400-8-4.500-8-9V6z",
                "Hotspot": "M12 11v10 M8.500 14a5 5 0 1 1 7 0 M5.500 17a9 9 0 1 1 13 0",
                "Do Not Disturb": "M6 16V11a6 6 0 0 1 12 0v5l1.500 2h-15z M10.500 20.500h3 M4 4l16 16",
                "Night light": "M19 14.500A7.500 7.500 0 0 1 9.500 5A7.500 7.500 0 1 0 19 14.500",
                "Nearby Share": "M12 4v11 M8 8l4-4l4 4 M5 14v6h14v-6",
                "Cast": "M4 8V5h16v14h-6 M4 12a7 7 0 0 1 7 7 M4 16a3 3 0 0 1 3 3 M4 19.500v.01",
                "Block all network": "M12 3a9 9 0 1 0 0 18a9 9 0 0 0 0-18 M5.600 5.600l12.800 12.800"
            })

            // ---- the dock ----
            Rectangle {
                visible: !pic.windowed && typeof all.at.over !== "string"
                anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 10
                width: tiles.width + 20; height: 60
                radius: pic.t.dockRadius
                color: pic.t.dockSolid
                border.width: 1; border.color: pic.t.dockBorder
                Row {
                    id: tiles
                    anchors.centerIn: parent
                    spacing: 9
                    Repeater {
                        model: {
                            const l = ["org.zirah.Files", "firefox-esr", "org.zirah.Mail", "org.zirah.Calendar", "org.zirah.Notes", "org.zirah.Office", "org.zirah.Pictures", "org.zirah.Store", "org.zirah.ControlPanel"]
                            const d = all.at.dock || ""
                            if (d !== "" && d !== "trash" && d !== "all" && !l.includes(d)) l[3] = d
                            return l.concat(["allapps", "trash"])
                        }
                        Item {
                            id: tile
                            required property string modelData
                            width: 44; height: 44
                            TopicIcon { size: 44; icon: tile.modelData }
                            Component.onCompleted: if (all.at.dock === (modelData === "allapps" ? "all" : modelData)) pic.tag(tile)
                        }
                    }
                }
            }

            // ---- the start menu ----
            Loader {
                active: all.at.start !== undefined
                x: 12; y: 46
                sourceComponent: Pop {
                    width: 430; height: hits.y + hits.height + 14
                    Rectangle {
                        id: box
                        x: 14; y: 14; width: parent.width - 28; height: 42
                        radius: pic.c.fieldRadius; color: pic.t.fieldBg; border.width: 2; border.color: pic.t.accent
                        PathIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; size: 17; lineWidth: 2; color: pic.t.muted; path: pic.findIcon }
                        Text { x: 38; anchors.verticalCenter: parent.verticalCenter; text: all.at.start; color: pic.t.fieldText; font.family: pic.t.font; font.pixelSize: Theme.fs(16) }
                        Component.onCompleted: if (!all.at.hit) pic.tag(box)
                    }
                    Column {
                        id: hits
                        x: 14; y: 66; width: parent.width - 28
                        spacing: 4
                        Rectangle {
                            id: hit
                            visible: !!all.at.hit
                            width: parent.width; height: 54
                            radius: pic.c.itemRadius; color: pic.t.hover
                            TopicIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 36; icon: all.at.icon || "" }
                            Text { x: 60; width: parent.width - 70; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: pic.shown(all.at.hit); color: pic.t.text; font.family: pic.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                            Component.onCompleted: if (all.at.hit) pic.tag(hit)
                        }
                        // Fainter: more of what it found
                        Repeater {
                            model: all.at.hit ? 2 : 0
                            Item {
                                required property int index
                                width: hits.width; height: 44
                                Rectangle { x: 12; y: 6; width: 32; height: 32; radius: pic.c.square ? 0 : 8; color: pic.t.hover }
                                Rectangle { x: 60; y: 13; width: 150 - parent.index * 34; height: 7; radius: 3; color: pic.t.hover }
                                Rectangle { x: 60; y: 26; width: 230 - parent.index * 60; height: 6; radius: 3; color: pic.t.hover }
                            }
                        }
                        Grid {
                            visible: !all.at.hit
                            columns: 4; topPadding: 4
                            Repeater {
                                model: all.at.hit ? [] : ["org.zirah.Notes", "org.zirah.Calculator", "org.zirah.Calendar", "org.zirah.Files", "org.zirah.Mail", "org.zirah.Office", "org.zirah.Pictures", "org.zirah.Terminal"]
                                Item {
                                    required property string modelData
                                    width: 100; height: 84
                                    TopicIcon { anchors.horizontalCenter: parent.horizontalCenter; y: 6; size: 44; icon: parent.modelData }
                                    Text { width: parent.width; y: 56; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: Help.app(parent.modelData).name; color: pic.t.text; font.family: pic.t.font; font.pixelSize: Theme.fs(12.5) }
                                }
                            }
                        }
                    }
                }
            }

            // ---- the quick panel ----
            Loader {
                active: all.at.quick !== undefined
                x: parent.width - 356; y: 42
                sourceComponent: Pop {
                    width: 344; height: grid.height + 100
                    Grid {
                        id: grid
                        x: 14; y: 14
                        columns: 2; spacing: 8
                        Repeater {
                            model: ["Wi-Fi", "Bluetooth", "VPN", "Hotspot", "Do Not Disturb", "Night light", "Nearby Share", "Cast"].concat(all.at.quick === "Block all network" ? ["Block all network"] : [])
                            Rectangle {
                                id: tg
                                required property string modelData
                                readonly property bool on: modelData === "Wi-Fi" || modelData === "Bluetooth"
                                width: 154; height: 50
                                radius: pic.c.square ? 0 : 11
                                color: pic.t.sBg2
                                border.width: 1; border.color: pic.t.sBorder
                                // The round sign is the switch, the name opens more (src/shell/QuickSettings.qml)
                                Rectangle {
                                    x: 8; anchors.verticalCenter: parent.verticalCenter
                                    width: 34; height: 34; radius: pic.c.square ? 0 : 17
                                    color: tg.on ? pic.t.accent : pic.t.hover
                                    border.width: pic.c.square ? 1 : 0; border.color: pic.t.sBorder
                                    PathIcon { anchors.centerIn: parent; size: 19; color: tg.on ? pic.t.onAccent : pic.t.sText; path: all.icons[tg.modelData] || "" }
                                }
                                Text { x: 49; width: parent.width - 54; wrapMode: Text.Wrap; maximumLineCount: 2; lineHeight: 0.95; anchors.verticalCenter: parent.verticalCenter; text: pic.shown(tg.modelData); color: pic.t.sText; font.family: pic.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                Component.onCompleted: if (all.at.quick === modelData) pic.tag(tg)
                            }
                        }
                    }
                    Column {
                        x: 14; y: grid.y + grid.height + 12
                        spacing: 8
                        Repeater {
                            model: [[all.icons.sound, 0.6], ["M12 8a4 4 0 1 0 0 8a4 4 0 0 0 0-8 M12 3v1.5 M12 19.5V21 M3 12h1.5 M19.5 12H21 M5.6 5.6l1 1 M17.4 17.4l1 1 M5.6 18.4l1-1 M17.4 6.6l1-1", 0.75]]
                            Row {
                                required property var modelData
                                spacing: 12
                                PathIcon { size: 18; color: pic.t.text; path: parent.modelData[0] }
                                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 284; height: 8; radius: pic.c.square ? 0 : 4; color: pic.t.hover; border.width: 1; border.color: pic.t.divider
                                    Rectangle { width: parent.width * parent.parent.modelData[1]; height: parent.height; radius: parent.radius; color: pic.t.accent } }
                            }
                        }
                    }
                }
            }
        }
    }

    // A letter with lines, and what's in other windows
    component Lines: Column {
        property int n: 5
        property real wide: 300
        spacing: 11
        Repeater { model: parent.n; Rectangle { required property int index; width: parent.wide * [1, 0.93, 0.97, 0.6, 1, 0.9, 0.74][index % 7]; height: 6; radius: 3; color: pic.c.muted; opacity: pic.c.mono ? 1 : 0.28 } }
    }

    // ---- Control Panel: its first page ----
    Component {
        id: cpScene
        MockWindow {
            title: qsTr("Control Panel")
            tools: [{ text: qsTr("All settings"), button: false }]
            search: qsTr("Search settings")
            Grid {
                x: 14; y: 14
                columns: 3; spacing: 8
                Repeater {
                    // The dozen it stands in
                    model: {
                        const l = CpItems.items, i = Math.max(0, l.findIndex(x => x.id === pic.at.cp))
                        const from = Math.min(Math.floor(i / 12) * 12, Math.max(0, l.length - 12))
                        return l.slice(from, from + 12)
                    }
                    Rectangle {
                        id: cpTile
                        required property var modelData
                        width: 194; height: 64
                        radius: pic.c.radius; color: pic.c.card; border.width: 1; border.color: pic.c.cardBorder
                        Tile { x: 11; anchors.verticalCenter: parent.verticalCenter; size: 38; item: cpTile.modelData }
                        Words { x: 60; width: parent.width - 66; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap; maximumLineCount: 2; font.weight: Font.DemiBold; font.pixelSize: Theme.fs(13); text: cpTile.modelData.label }
                        Component.onCompleted: if (modelData.id === pic.at.cp) pic.tag(cpTile)
                    }
                }
            }
        }
    }

    // ---- a page of rows: Control Panel's, or a sheet in an app ----
    component Rows: Item {
        id: rows
        property var list: []
        property int n: -1
        anchors.fill: parent
        Rectangle {
            x: 18; y: 16; width: parent.width - 36; height: col.height + 8
            radius: pic.c.radius; color: pic.c.card; border.width: 1; border.color: pic.c.cardBorder
            Column {
                id: col
                x: 16; y: 4; width: parent.width - 32
                Repeater {
                    model: rows.list
                    Item {
                        id: row
                        required property var modelData
                        required property int index
                        readonly property string control: modelData[2] || ""
                        width: col.width; height: 68
                        Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: pic.c.divider }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - (control.visible ? control.width + 18 : 0)
                            spacing: 2
                            Words { width: parent.width; text: pic.shown(row.modelData[0]); font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                            Words { width: parent.width; visible: text !== ""; text: pic.shown(row.modelData[1]); color: pic.c.muted }
                        }
                        Item {
                            id: control
                            visible: row.control !== ""
                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            readonly property bool sw: row.control === "sw" || row.control === "on"
                            width: sw ? 46 : button.width; height: sw ? 26 : button.height
                            Rectangle {
                                visible: control.sw
                                anchors.fill: parent; radius: pic.c.square ? 0 : 13
                                color: row.control === "on" ? pic.c.accent : pic.c.tOff
                                border.width: 1; border.color: pic.c.mono ? pic.c.text : row.control === "on" ? pic.c.accent : pic.c.sBorder
                                Rectangle { y: 4; x: row.control === "on" ? parent.width - width - 4 : 4; width: 18; height: 18; radius: pic.c.square ? 0 : 9; color: pic.c.mono ? (row.control === "on" ? pic.t.cSolid : pic.c.text) : "#FFFFFF"; border.width: pic.c.mono ? 0 : 1; border.color: pic.c.sBorder }
                            }
                            PushButton { id: button; visible: !control.sw; text: pic.shown(row.control); fontSize: 13.5; height: 34 }
                        }
                        Component.onCompleted: if (index === rows.n) pic.tag(control.visible ? control : row)
                    }
                }
            }
        }
    }
    Component {
        id: pageScene
        MockWindow {
            readonly property var it: CpItems.byId(pic.at.page.split("/")[0])
            title: qsTr("Control Panel")
            tools: [{ text: "‹  " + qsTr("All") }, { text: it ? it.label : "", button: false }]
            Rows { list: pic.at.rows || []; n: pic.at.n === undefined ? -1 : pic.at.n }
        }
    }

    // ---- an app ----
    Component {
        id: appScene
        MockWindow {
            title: pic.at.app === "org.zirah.Shell" ? "" : Help.app(pic.at.app).name   // the shell's own cards have no app name
            tools: (pic.at.tools || []).map(x => ({ text: pic.shown(x) }))
            marked: pic.at.tools && pic.at.n !== undefined ? pic.at.n : -1
            onMark: (item) => pic.tag(item)
            Rows { visible: !!pic.at.rows; list: pic.at.rows || []; n: pic.at.rows && !pic.at.tools && pic.at.n !== undefined ? pic.at.n : -1 }
            Loader {
                anchors.fill: parent
                active: !pic.at.rows
                sourceComponent: ({ text: textBody, page: paperBody, grid: gridBody, table: tableBody, list: listBody, picture: pictureBody, calendar: calendarBody, chat: chatBody })[pic.at.body] || null
            }
        }
    }
    Component {
        id: textBody
        Column {
            x: 24; y: 20; spacing: 9
            Words { text: qsTr("Shopping"); font.pixelSize: Theme.fs(18); font.weight: Font.Bold }
            Repeater { model: [qsTr("Bread"), qsTr("Two lemons"), qsTr("Something for Sunday"), qsTr("Batteries for the clock")]
                Words { required property string modelData; text: modelData; font.pixelSize: Theme.fs(15) } }
        }
    }
    Component {
        id: paperBody
        Item {
            Rectangle { anchors.fill: parent; color: pic.t.sideSolid }
            Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 18; width: 330; height: 420; color: "#FFFFFF"; border.width: 1; border.color: pic.c.mono ? "#000000" : "#C4CBD5"
                Column { x: 30; y: 34; spacing: 11
                    Rectangle { width: 120; height: 10; radius: 3; color: "#475569" }
                    Item { width: 1; height: 4 }
                    Repeater { model: 9; Rectangle { required property int index; width: 270 * [1, 0.93, 0.97, 0.6, 1, 0.9, 0.96, 0.98, 0.5][index]; height: 6; radius: 3; color: "#CBD5E1" } } } }
        }
    }
    Component {
        id: gridBody
        Grid {
            x: 20; y: 20; columns: 4; spacing: 12
            Repeater { model: 8
                Rectangle { required property int index; width: 138; height: 116; radius: pic.c.radius; color: pic.c.card; border.width: 1; border.color: pic.c.cardBorder
                    Rectangle { x: 12; y: 12; width: 46; height: 46; radius: pic.c.square ? 0 : 10; color: pic.c.mono ? pic.t.cSolid : ["#BFDBFE", "#FBCFE8", "#BBF7D0", "#FDE68A", "#DDD6FE", "#FED7AA", "#A5F3FC", "#FECACA"][parent.index]; border.width: pic.c.mono ? 1 : 0; border.color: pic.c.text; opacity: pic.t.dark ? 0.75 : 1 }
                    Rectangle { x: 12; y: 72; width: 84; height: 7; radius: 3; color: pic.c.muted; opacity: 0.5 }
                    Rectangle { x: 12; y: 88; width: 58; height: 6; radius: 3; color: pic.c.muted; opacity: 0.3 } } }
        }
    }
    Component {
        id: tableBody
        Column {
            x: 20; y: 12
            Repeater { model: 7
                Item { id: tr; required property int index; width: 588; height: 38
                    Rectangle { anchors.fill: parent; anchors.leftMargin: -8; anchors.rightMargin: -8; radius: pic.c.itemRadius; visible: tr.index === 1; color: pic.c.hover }
                    Rectangle { y: 9; width: 20; height: 20; radius: pic.c.square ? 0 : 5; color: pic.c.accent; opacity: pic.c.mono ? 1 : 0.35 }
                    Rectangle { x: 32; y: 15; width: [150, 120, 170, 96, 140, 110, 130][tr.index]; height: 7; radius: 3; color: pic.c.muted; opacity: 0.5 }
                    Repeater { model: 3; Rectangle { required property int index; x: 290 + index * 100; y: 15; width: [56, 40, 64][(index + tr.index) % 3]; height: 7; radius: 3; color: pic.c.muted; opacity: 0.3 } }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: pic.c.divider } } }
        }
    }
    Component {
        id: listBody
        Column {
            x: 20; y: 12; spacing: 4
            Repeater { model: 5
                Item { id: li; required property int index; width: 588; height: 58
                    Rectangle { y: 10; width: 38; height: 38; radius: pic.c.square ? 0 : 19; color: pic.c.mono ? pic.t.cSolid : ["#BFDBFE", "#FBCFE8", "#BBF7D0", "#FDE68A", "#DDD6FE"][li.index]; border.width: pic.c.mono ? 1 : 0; border.color: pic.c.text; opacity: pic.t.dark ? 0.75 : 1 }
                    Rectangle { x: 54; y: 17; width: [170, 130, 190, 150, 110][li.index]; height: 8; radius: 4; color: pic.c.muted; opacity: 0.55 }
                    Rectangle { x: 54; y: 35; width: [300, 340, 250, 320, 280][li.index]; height: 6; radius: 3; color: pic.c.muted; opacity: 0.3 } } }
        }
    }
    Component {
        id: pictureBody
        Item {
            clip: true
            Rectangle { anchors.fill: parent; color: pic.t.sideSolid }
            Rectangle {   // a lake between hills
                anchors.centerIn: parent; width: 430; height: 290; clip: true
                color: pic.c.mono ? "#FFFFFF" : "#BFE0F2"; border.width: pic.c.mono ? 1 : 0; border.color: "#000000"
                Rectangle { x: 318; y: 40; width: 46; height: 46; radius: 23; color: pic.c.mono ? "#FFFFFF" : "#FFD35C"; border.width: pic.c.mono ? 2 : 0; border.color: "#000000" }
                Rectangle { x: -40; y: 130; width: 230; height: 230; rotation: 45; color: pic.c.mono ? "#000000" : "#7FA8BF" }
                Rectangle { x: 170; y: 110; width: 280; height: 280; rotation: 45; color: pic.c.mono ? "#333333" : "#4D7F9E" }
                Rectangle { y: 226; width: parent.width; height: 70; color: pic.c.mono ? "#FFFFFF" : "#8CC3DE"; border.width: pic.c.mono ? 1 : 0; border.color: "#000000" }
            }
        }
    }
    Component {
        id: calendarBody
        Grid {
            x: 14; y: 12; columns: 7; spacing: 4
            Repeater { model: 35
                Rectangle { id: day; required property int index; width: 82; height: 60; color: pic.c.card; border.width: index === 11 ? 2 : 1; border.color: index === 11 ? pic.c.accent : pic.c.cardBorder; radius: pic.c.square ? 0 : 5
                    Words { x: 7; y: 4; font.pixelSize: Theme.fs(11.5); text: day.index + 1 <= 31 ? day.index + 1 : day.index - 30; color: pic.c.muted }
                    Rectangle { visible: [3, 11, 18, 24].includes(day.index); x: 5; y: 30; width: 70; height: 18; radius: pic.c.square ? 0 : 4; color: pic.c.accent; opacity: pic.c.mono ? 1 : 0.4 } } }
        }
    }
    Component {
        id: chatBody
        Item {
            Repeater { model: [[0, 20, 250, 44], [1, 78, 210, 44], [1, 130, 290, 58], [0, 204, 220, 44]]
                Rectangle { id: say; required property var modelData; x: modelData[0] ? parent.width - width - 22 : 22; y: modelData[1]; width: modelData[2]; height: modelData[3]; radius: pic.c.square ? 0 : 14
                    color: modelData[0] ? pic.c.accent : pic.c.card; border.width: 1; border.color: modelData[0] ? pic.c.accent : pic.c.cardBorder
                    Lines { x: 14; y: 14; n: say.modelData[3] > 50 ? 3 : 2; wide: say.width - 28; spacing: 8 } } }
        }
    }

    // ---- Files ----
    Component {
        id: filesScene
        MockWindow {
            id: files
            readonly property var at: pic.at
            readonly property bool trash: at.files === "trash"
            readonly property string on: at.on || "doc"
            title: qsTr("Files")
            tools: {
                const l = [{ text: "‹" }, { text: trash ? qsTr("Trash") : qsTr("Documents"), button: false }]
                if (at.files === "tool" && at.item !== "Search") l.push({ text: pic.shown(at.item).replace(/ \(.*/, "") })
                return l.concat([{ text: qsTr("Guide") }])
            }
            marked: at.files === "tool" ? (at.item === "Guide" ? tools.length - 1 : 2) : -1
            search: qsTr("Search")
            searchMarked: at.files === "tool" && at.item === "Search"
            onMark: (item) => pic.tag(item)
            Rectangle { id: side; width: 138; height: parent.height; color: pic.t.sideSolid
                Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: pic.c.divider }
                Column {
                    x: 8; y: 12; width: parent.width - 16; spacing: 1
                    Repeater {
                        model: {
                            const drives = files.at.files === "side" && ["Drives", "Eject"].includes(files.at.item)
                            const l = drives ? ["Home", "Documents", "Trash", "#Drives", "~USB stick"] : ["Home", "Documents", "Pictures", "Music", "Downloads", "Network", "Trash"]
                            if (files.at.files === "side" && !drives && !l.includes(files.at.item)) l.push(files.at.item)
                            return l
                        }
                        Rectangle {
                            id: place
                            required property string modelData
                            readonly property bool head: modelData.startsWith("#")
                            readonly property bool stick: modelData.startsWith("~")
                            width: 122; height: head ? 34 : 30; radius: pic.c.itemRadius
                            color: !head && modelData === (files.trash ? "Trash" : "Documents") ? pic.t.sideHover : "transparent"
                            Text { x: 10; y: place.head ? 12 : 0; height: parent.height - y; verticalAlignment: Text.AlignVCenter; text: pic.shown(place.modelData.replace(/^[#~]/, "")); color: place.head ? pic.t.sideMuted : pic.t.sideText; font.family: pic.t.font; font.pixelSize: Theme.fs(place.head ? 11.5 : 13); font.weight: place.head ? Font.DemiBold : Font.Normal }
                            PathIcon { id: eject; visible: place.stick; anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2; color: pic.t.sideText; path: "M12 5l7 8H5z M5 18h14" }
                            Component.onCompleted: if (files.at.files === "side") {
                                if (files.at.item === "Eject" ? stick : files.at.item === "Drives" ? stick : modelData === files.at.item) pic.tag(files.at.item === "Eject" ? eject : place)
                            }
                        }
                    }
                }
            }
            Grid {
                id: items
                x: side.width + 10; y: 10
                columns: 4; rowSpacing: 4; columnSpacing: 2
                Repeater {
                    model: files.trash ? [["Old list.txt", "doc", "doc"], ["Boat.jpg", "image", ""]]
                                       : [["House", "folder", ""], ["Trips", "folder", "dir"], ["Letter to Sam.odt", "doc", "doc"], ["Lake.jpg", "image", "pic"], ["Budget 2026.ods", "doc", "tab"], ["Setup.exe", "pkg", "exe"]]
                    Rectangle {
                        id: file
                        required property var modelData
                        readonly property bool chosen: modelData[2] !== "" && modelData[2] === files.on && (files.at.files === "menu" || files.at.files === "item" || files.trash)
                        width: 112; height: 104; radius: pic.c.itemRadius
                        color: chosen ? pic.c.hover : "transparent"
                        border.width: chosen ? 1.5 : 0; border.color: pic.c.accent
                        FileIcon { anchors.horizontalCenter: parent.horizontalCenter; y: 10; kind: file.modelData[1] }
                        Words { width: parent.width - 4; x: 2; y: 72; horizontalAlignment: Text.AlignHCenter; text: file.modelData[0]; font.pixelSize: Theme.fs(12.5) }
                        Component.onCompleted: if (chosen) { menu.by = file; if (files.at.files === "item") pic.tag(file) }
                    }
                }
            }
            // The right-click menu, on the chosen thing or an empty place
            Pop {
                id: menu
                property Item by: null
                visible: files.at.files === "menu" || files.trash
                readonly property bool room: files.on === "room" && !files.trash
                x: room ? side.width + 200 : by ? Math.min(parent.width - width - 10, items.x + by.x + 62) : 250
                y: room ? 118 : by ? Math.min(Math.max(6, parent.height - height - 8), items.y + by.y + 44) : 60
                width: 216; height: entries.height + 10
                radius: Math.min(8, pic.t.popRadius)
                Column {
                    id: entries
                    x: 5; y: 5; width: parent.width - 10
                    Repeater {
                        model: {
                            const l = files.trash ? ["Put Back", "Delete for Good…"] : menu.room ? ["New Folder", "Paste", "Copy Path", "Show Hidden Files"]
                                    : files.on === "dir" ? ["Open", "Compress to Zip", "Send to a Nearby Device…", "Copy", "Rename…", "Move to Trash"]
                                    : ["Open", "Open With…", "Quick Look", "Older Versions…", "Send to a Nearby Device…", "Copy", "Rename…", "Move to Trash"]
                            if (files.at.item && !l.includes(files.at.item)) l.splice(1, 0, files.at.item)
                            return menu.visible ? l : []
                        }
                        Item {
                            id: entry
                            required property string modelData
                            width: entries.width; height: 30
                            Text { x: 10; width: parent.width - 14; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: pic.shown(entry.modelData); color: pic.t.text; font.family: pic.t.font; font.pixelSize: Theme.fs(13) }
                            Component.onCompleted: if (modelData === files.at.item) pic.tag(entry)
                        }
                    }
                }
            }
        }
    }

    // ---- a window taken to the edge; all windows side by side ----
    Component {
        id: snapScene
        Item {
            Rectangle { x: 6; y: 40; width: parent.width / 2 - 9; height: parent.height - 122; radius: pic.t.appRadius; color: Qt.rgba(Qt.color(pic.t.accent).r, Qt.color(pic.t.accent).g, Qt.color(pic.t.accent).b, 0.28); border.width: 2; border.color: pic.t.accent }
            MockWindow {
                x: 270; y: 108; width: 400; height: 300; title: qsTr("Notes")
                Loader { sourceComponent: textBody }
                Item { id: handle; y: -34; width: parent.width; height: 30; Component.onCompleted: pic.tag(handle) }
            }
        }
    }
    Component {
        id: overScene
        Item {
            Rectangle { anchors.fill: parent; color: "#0A0E18"; opacity: 0.5 }
            Row {
                x: 50; y: 170; spacing: 34
                Repeater {
                    model: ["Notes", "Files", "Mail"]
                    Column {
                        id: one
                        required property string modelData
                        spacing: 9
                        MockWindow { id: small; width: 244; height: 168; title: pic.shown(one.modelData)
                            Lines { x: 16; y: 18; wide: 200; n: 4 }
                            Component.onCompleted: if (pic.at.over === one.modelData) pic.tag(small) }
                        Text { width: 244; horizontalAlignment: Text.AlignHCenter; text: pic.shown(one.modelData); color: "#FFFFFF"; font.family: pic.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    }
                }
            }
        }
    }
}
