import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.NetworkMonitor

// Network Monitor, as on the design's board: the apps using the network on
// the left; a map of where they went; below it the blocklists and where the
// countries come from, or the chosen app's sites, or (in Quiet mode) what
// waits in Decide later. The window as USB Maker draws it: the theme's
// backdrop with the sidebar and the map floating on it as panels. Wayfire
// adds the theme's outline, shadow and resize margin around the window.
Window {
    id: win
    width: 1260; height: 720
    minimumWidth: 900; minimumHeight: 560
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Network Monitor")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    // The wallpaper: on the Basic level the window's backdrop shows a softened copy (WindowBackdrop)
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v         // the theme's own drawing: no picture
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }
    // Asked every 2 seconds while the window is shown. Only a hidden window
    // can be told: on Wayland Qt never reports Window.Minimized (xdg-shell
    // has no such state), so a minimised window goes on asking
    Binding { target: Network; property: "watching"; value: win.visible }

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property bool ready: Network.status === "ok"
    // What shows below the map
    readonly property string below: Network.selected !== "" ? "sites"
                                  : (Network.quiet || Network.laterCount > 0 ? "later" : "overview")

    property var openSite: null        // the site whose "What is this?" is open
    property bool startSiteShown: false

    property string message: ""
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }

    function closeSite() {
        if (!openSite) return
        openSite = null
        if (sites.visible) sites.list.forceActiveFocus()
    }
    function back() {
        if (openSite) closeSite()
        else if (Network.selected !== "") Network.selected = ""
    }

    Connections {
        target: Network
        function onNotice(text) { win.toast(text) }
        function onSelectedChanged() { win.openSite = null }
        function onShowRequested() {
            if (win.visibility === Window.Minimized) win.showNormal()
            win.raise()
            win.requestActivate()
        }
        function onUpdated() {
            // --site: open "What is this?" once the app's sites are in
            if (win.startSiteShown || Network.startSite === "" || Network.sites.count === 0) return
            win.startSiteShown = true
            for (let i = 0; i < Network.sites.count; ++i) {
                const s = Network.sites.get(i)
                if (s.host === Network.startSite || s.label === Network.startSite) { win.openSite = s; break }
            }
        }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+1"; onActivated: Network.range = "now" }
    Shortcut { sequence: "Ctrl+2"; onActivated: Network.range = "today" }
    Shortcut { sequence: "Ctrl+3"; onActivated: Network.range = "month" }
    Shortcut { sequences: ["F5", "Ctrl+R"]; onActivated: Network.refresh() }

    Item {
        id: frame
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: win.back()
        readonly property real gap: win.t.panelGap

        // The window as USB Maker draws it: the theme's backdrop with the
        // sidebar and the map floating on it as panels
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
        }

        // ---- sidebar: the app, and the apps using the network ----
        Panel {
            id: sidePanel
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 290
            height: frame.height - y - frame.gap
            AppList {
                id: sidebar
                anchors.fill: parent
            }
        }

        Panel {
            id: contentPanel
            anchors.left: sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height

        // Now / Today / This month, the totals, and Quiet mode
        Item {
            id: toolbar
            width: parent.width; height: 52
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
            RangePicker {
                id: rangePicker
                x: 16; anchors.verticalCenter: parent.verticalCenter
                current: Network.range
                enabled: win.ready
                onPicked: (v) => Network.range = v
            }
            Text {
                anchors.left: rangePicker.right; anchors.leftMargin: 14
                anchors.right: quietRow.left; anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                visible: win.ready
                text: Network.totalsLine
                color: win.c.muted
                font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Row {
                id: quietRow
                anchors.right: parent.right; anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 14
                Text {
                    visible: Network.quiet && win.ready
                    anchors.verticalCenter: parent.verticalCenter
                    text: Network.quietLine
                    color: Look.warn
                    font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                }
                Row {
                    spacing: 8
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Quiet mode")
                        color: win.c.text
                        opacity: win.ready ? 1 : 0.45
                        font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                        MouseArea { anchors.fill: parent; enabled: win.ready; onClicked: quietSwitch.toggled(!quietSwitch.checked) }
                    }
                    NetSwitch {
                        id: quietSwitch
                        anchors.verticalCenter: parent.verticalCenter
                        name: qsTr("Quiet mode")
                        checked: Network.quiet
                        enabled: win.ready
                        Accessible.description: qsTr("No questions for a while: new connections are blocked without asking and wait in Decide later.")
                        onToggled: (on) => {
                            if (!on) { Network.setQuiet(0); return }
                            const p = quietSwitch.mapToItem(frame, quietSwitch.width, quietSwitch.height + 6)
                            quietMenu.openAt(p.x - quietMenu.menuWidth, p.y, [
                                { id: "30", label: qsTr("For 30 minutes") },
                                { id: "60", label: qsTr("For 1 hour") },
                                { id: "on", label: qsTr("Until I turn it off") }], quietSwitch.activeFocus)
                        }
                    }
                }
            }
        }

        Item {
            id: content
            anchors.top: toolbar.bottom; anchors.bottom: parent.bottom
            width: parent.width

            Item {
                id: main
                visible: win.ready
                width: parent.width; height: parent.height
                readonly property real inner: width - 36
                readonly property real room: height - 28 - 12
                readonly property real belowNeeds: win.below === "overview" ? overview.implicitHeight : 150
                readonly property real mapHeight: Math.round(Math.max(180, Math.min(room * 0.63, inner * 372 / 760, room - belowNeeds)))

                MapPanel {
                    id: mapPanel
                    x: 18; y: 14
                    width: main.inner; height: main.mapHeight
                }

                Item {
                    id: belowArea
                    x: 18
                    y: mapPanel.y + mapPanel.height + 12
                    width: main.inner
                    height: main.height - y - 14

                    OverviewCards {
                        id: overview
                        visible: win.below === "overview"
                        width: parent.width
                        height: Math.min(implicitHeight, parent.height)
                        onClearAsked: confirmDialog.ask(qsTr("Clear the history?"),
                                                        qsTr("Network Monitor forgets which apps went where and how much they used. Your answers and the blocklists stay."),
                                                        qsTr("Clear"), () => Network.clearHistory())
                    }
                    SitesCard {
                        id: sites
                        visible: win.below === "sites"
                        width: parent.width
                        height: Math.min(wanted, parent.height)
                        openKey: win.openSite ? win.openSite.key : ""
                        onSiteChosen: (site, fromKeyboard) => {
                            win.openSite = site
                            if (fromKeyboard) Qt.callLater(whatIsThis.focusFirst)
                        }
                        onCloseAsked: win.closeSite()
                    }
                    LaterCard {
                        visible: win.below === "later"
                        width: parent.width
                        height: Math.min(wanted, parent.height)
                    }
                }

                // A press anywhere else closes "What is this?" (and still does what it does)
                MouseArea {
                    anchors.fill: parent
                    visible: win.openSite !== null
                    z: 40
                    onPressed: (m) => {
                        const p = mapToItem(whatIsThis, m.x, m.y)
                        if (!whatIsThis.contains(p)) win.openSite = null
                        m.accepted = false
                    }
                }
                WhatIsThis {
                    id: whatIsThis
                    visible: win.openSite !== null && win.below === "sites"
                    z: 50
                    site: win.openSite || ({})
                    app: Network.selectedApp
                    x: belowArea.x + sites.width - 18 - width
                    y: Math.max(8, belowArea.y + 10 - height)
                    onCloseAsked: win.closeSite()
                }
            }

            // No service, or it can't be read: say so plainly
            Column {
                visible: Network.status === "missing" || Network.status === "error"
                anchors.centerIn: parent
                width: Math.min(460, parent.width - 80)
                spacing: 14
                PathIcon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 40; lineWidth: 1.6
                    path: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M9 9l6 6 M15 9l-6 6"
                    color: win.c.muted
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: Network.problem
                    color: win.c.text
                    font.family: win.t.font; font.pixelSize: Theme.fs(14)
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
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
            Accessible.role: Accessible.AlertMessage
            Accessible.name: win.message
        }

        // Outline for the rounded themes (the compositor draws the classic ones)
        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }

        ContextMenu {
            id: quietMenu
            menuWidth: 200
            onChosen: (id) => Network.setQuiet(id === "on" ? 4294967295 : Number(id))
            onClosed: quietSwitch.forceActiveFocus()
        }
        ConfirmDialog { id: confirmDialog }
    }
}
