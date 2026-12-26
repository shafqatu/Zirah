import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Weather

// Zirah Weather, as on the design's board "Weather": your places on the
// left with where the forecast comes from; today, the week ahead, rain and
// wind or a warning on the right, floating as panels on the theme's backdrop
// like USB Maker. Adding a place and the settings are sheets over it.
Window {
    id: win
    width: 1100; height: 760
    minimumWidth: 940; minimumHeight: 640
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Zirah Weather")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius

    // today, week, rain, warning
    property string page: "today"
    readonly property bool sheetOpen: addSheet.visible || settingsSheet.visible
    function showPage(p) {
        if (!p) return
        if (sheetOpen && (p === "add" || p === "settings")) return      // (not a second sheet on the first)
        if (p === "add") { addSheet.open(); return }
        if (p === "settings") { settingsSheet.open(); return }
        if (["today", "week", "rain", "warning"].includes(p)) page = p
    }
    function bringForward() {
        if (!visible) visible = true
        if (visibility === Window.Minimized) showNormal()
        raise(); requestActivate()
    }
    onPageChanged: if (page === "warning" && Weather.warnings.length === 0) page = "today"

    property string message: ""
    function toast(text) { if (!text) return; message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }
    Connections { target: Weather; function onMessage(text) { win.toast(text) } }

    // ---- commands: one list (src/ui/CommandList.qml) for the menu button, F10,
    // the top bar's card and the check; every key and button runs run(id) ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Weather")
        helpAbout: "app:org.zirah.Weather"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go"),
                { id: "place", title: qsTr("Place"), icon: Look.icons.pin }]
        entries: () => {
            const has = Weather.status.hasPlaces === true
            const noPlace = qsTr("Add a place first")
            const n = Weather.places.length
            const cur = Weather.current
            const p = cur >= 0 && cur < n ? Weather.places[cur] : null
            const out = [
                { id: "addPlace", menu: "file", label: qsTr("Add a Place…"), shortcut: "Ctrl+N", words: qsTr("new town city location") },
                commands.std("preferences", { words: qsTr("settings units preferences top bar") }),
                { id: "today", menu: "view", label: qsTr("Today"), shortcut: "Ctrl+1", enabled: has, reason: noPlace, checked: has && win.page === "today" },
                { id: "week", menu: "view", label: qsTr("Week Ahead"), shortcut: "Ctrl+2", enabled: has, reason: noPlace, checked: has && win.page === "week", words: qsTr("days forecast") },
                { id: "rain", menu: "view", label: qsTr("Rain and Wind"), shortcut: "Ctrl+3", enabled: has, reason: noPlace, checked: has && win.page === "rain" },
                { id: "warning", menu: "view", label: qsTr("Warning"), enabled: has && Weather.warnings.length > 0,
                  reason: has ? qsTr("No warnings now") : noPlace, checked: has && win.page === "warning", words: qsTr("alert storm") },
                { separator: true, menu: "view" },
                { id: "refresh", menu: "view", label: qsTr("Refresh"), shortcut: "F5", enabled: has && !Weather.fetching,
                  reason: has ? qsTr("Asking MET Norway already") : noPlace, words: qsTr("reload update again forecast") }
            ]
            for (let i = 0; i < n; ++i)
                out.push({ id: "place:" + i, menu: "go", label: Weather.places[i].name, checked: i === cur })
            out.push(
                { id: "here", menu: "place", label: qsTr("This Is Where I Am"), enabled: !!p && !p.here,
                  reason: p ? qsTr("It is Here already") : noPlace, words: qsTr("here home my location") },
                { id: "moveUp", menu: "place", label: qsTr("Move Up"), enabled: !!p && cur > 0, reason: p ? qsTr("It is first already") : noPlace },
                { id: "moveDown", menu: "place", label: qsTr("Move Down"), enabled: !!p && cur < n - 1, reason: p ? qsTr("It is last already") : noPlace },
                { separator: true, menu: "place" },
                { id: "removePlace", menu: "place", label: p ? qsTr("Remove %1").arg(p.name) : qsTr("Remove Place"), enabled: !!p,
                  reason: noPlace, words: qsTr("delete forget") })
            // Under a sheet the commands wait for it: Ctrl+N and Ctrl+, put one sheet on the other
            return win.sheetOpen ? out.map(e => e.separator ? e : Object.assign({}, e, { enabled: false, reason: qsTr("Close the open sheet first") })) : out
        }
        onTriggered: (id) => win.run(id)
    }
    // A button's tip: its command's name and keys (HoverTip asks the window)
    function tipOf(id) { return commands.tipOf(id) }
    function run(id) {
        const cur = Weather.current
        switch (id) {
        case "addPlace": addSheet.open(); break
        case "preferences": settingsSheet.open(); break
        case "refresh": Weather.refresh(); break
        case "today": case "week": case "rain": case "warning": showPage(id); break
        case "here": Weather.setHere(cur); break
        case "moveUp": Weather.movePlace(cur, cur - 1); break
        case "moveDown": Weather.movePlace(cur, cur + 1); break
        case "removePlace": Weather.removePlace(cur); break
        default:
            if (id.startsWith("place:")) Weather.select(Number(id.slice(6)))
        }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequences: ["F5", "Ctrl+R"]; onActivated: commands.run("refresh") }
    Shortcut { sequence: "Ctrl+N"; onActivated: commands.run("addPlace") }
    Shortcut { sequence: "Ctrl+,"; onActivated: commands.run("preferences") }
    Shortcut { sequence: "Ctrl+1"; onActivated: commands.run("today") }
    Shortcut { sequence: "Ctrl+2"; onActivated: commands.run("week") }
    Shortcut { sequence: "Ctrl+3"; onActivated: commands.run("rain") }

    Item {
        id: frame
        anchors.fill: parent
        focus: true
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
            commands: commands
        }

        Panel {
            id: sidePanel
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 248
            height: frame.height - y - frame.gap
            Sidebar {
                anchors.fill: parent
                onAddPlace: win.run("addPlace")
                onShowWarning: win.run("warning")
                onCommand: (id) => win.run(id)
            }
        }

        Panel {
            id: contentPanel
            anchors.left: sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height

            // The pages, and refresh and settings
            Item {
                id: head
                x: 20; y: 14
                width: parent.width - 40; height: 32
                visible: Weather.status.hasPlaces === true
                Segmented {
                    anchors.verticalCenter: parent.verticalCenter
                    options: [{ label: qsTr("Today"), value: "today", command: "today" }, { label: qsTr("Week ahead"), value: "week", command: "week" },
                              { label: qsTr("Rain and wind"), value: "rain", command: "rain" }]
                        .concat(Weather.warnings.length ? [{ label: qsTr("Warning"), value: "warning" }] : [])
                    current: win.page
                    fontSize: 12.5
                    onPicked: (v) => win.page = v
                }
                Row {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: Weather.fetching
                        text: qsTr("Asking MET Norway…")
                        color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                    IconBtn { icon: "refresh"; command: "refresh"; commands: commands; tip: qsTr("Refresh (asks again only once the forecast has expired)"); enabled: !Weather.fetching; onClicked: win.run("refresh") }
                    IconBtn { icon: "gear"; command: "preferences"; commands: commands; tip: qsTr("Weather settings"); onClicked: win.run("preferences") }
                }
            }

            Loader {
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.top: head.visible ? head.bottom : parent.top
                anchors.topMargin: head.visible ? 6 : 0
                sourceComponent: !Weather.status.hasPlaces ? firstPlace
                                 : !Weather.loaded ? waiting
                                 : ({ week: weekPage, rain: rainPage, warning: warningPage })[win.page] || todayPage
            }
            Component { id: todayPage; TodayPage { onShowWarning: win.page = "warning"; onShowRain: win.page = "rain" } }
            Component { id: weekPage; WeekPage {} }
            Component { id: rainPage; RainWindPage {} }
            Component { id: warningPage; WarningPage {} }
            Component {
                id: waiting
                Item {
                    Column {
                        anchors.centerIn: parent
                        width: Math.min(420, parent.width - 40)
                        spacing: 10
                        WeatherGlyph { anchors.horizontalCenter: parent.horizontalCenter; kind: "partly"; size: 64 }
                        Text {
                            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: Weather.fetching ? qsTr("Asking MET Norway for %1’s forecast…").arg(Weather.place.name || "")
                                                   : qsTr("No forecast for %1 yet.").arg(Weather.place.name || "")
                            color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: Weather.status.error ? qsTr("The last try didn’t work: %1").arg(Weather.status.error)
                                                       : qsTr("It comes as soon as this computer is online.")
                            color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        IconBtn { anchors.horizontalCenter: parent.horizontalCenter; icon: "refresh"; command: "refresh"; text: qsTr("Try now"); enabled: !Weather.fetching; onClicked: win.run("refresh") }
                    }
                }
            }
            Component {
                id: firstPlace
                Item {
                    Column {
                        anchors.centerIn: parent
                        width: Math.min(460, parent.width - 40)
                        spacing: 12
                        FxIcon { anchors.horizontalCenter: parent.horizontalCenter; iconId: "weather"; size: 72 }
                        Text {
                            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: qsTr("Which place’s weather?")
                            color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: qsTr("Pick a town from the list on this computer, or type coordinates. Weather never guesses where you are from your internet address.")
                            color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        IconBtn { anchors.horizontalCenter: parent.horizontalCenter; primary: true; icon: "plus"; command: "addPlace"; text: qsTr("Add a place"); onClicked: win.run("addPlace") }
                    }
                }
            }
        }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 60
            anchors.horizontalCenter: contentPanel.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 30
            width: Math.min(messageText.implicitWidth + 32, contentPanel.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, contentPanel.width - 72)
                wrapMode: Text.Wrap
                text: win.message
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            MouseArea { anchors.fill: parent; onClicked: win.message = "" }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: win.message
        }

        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }

        AddPlaceSheet { id: addSheet; anchors.fill: parent; z: 75; onAdded: (text) => { if (text) win.toast(text); win.page = "today" } }
        SettingsSheet { id: settingsSheet; anchors.fill: parent; z: 76 }
    }

    // Pictures of each state (zirah-weather --demo WHAT): today, week, rain,
    // warning, add:TEXT, settings
    function demo(what) {
        const [kind, a] = String(what).split(":")
        if (kind === "add") { addSheet.open(); addSheet.query = a || "" }
        else showPage(kind)
    }
}
