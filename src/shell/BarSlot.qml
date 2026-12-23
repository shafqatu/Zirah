import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// One item of the top bar that isn't a status item (those are StatusRow's,
// barmodel.js): Start, Overview, the app's name, the keyboard, the
// professor, the lights that come and go, and the buttons a person may put
// on the bar (Screenshot, Clipboard, Emoji, Search, Workspaces, Show
// desktop, Do Not Disturb). BarZones.qml places them; BarItems.qml names them.
Item {
    id: slot
    property string item: ""
    property var sz: ({ cap: 26, font: 13, icon: 18 })
    property var pal: ({})
    property int level: 0
    property bool arrange: false
    signal act(string action, Item from)
    readonly property var t: Theme.t
    readonly property int barH: Shell.barHeight
    // Its width at each of the bar's levels, 0 roomy … 3 tightest, as the bar
    // plans with them (TopBar.qml): made only of what doesn't change with the
    // level, so the bar can't choose by what it chose. An item that looks the
    // same at every level is as wide as it is.
    readonly property var plan: {
        const it = loader.item
        if (!it) return [0, 0, 0, 0]
        if (it.plan !== undefined) return it.plan
        const w = it.width
        return [w, w, w, w]
    }
    readonly property Item lightsItem: item === "lights" && loader.item ? loader.item : null
    implicitWidth: loader.item ? loader.item.width : 0
    implicitHeight: barH

    Loader {
        id: loader
        anchors.verticalCenter: parent.verticalCenter
        sourceComponent: {
            if (BarItems.isPlugin(slot.item)) return slot.arrange ? picture : plugin
            switch (slot.item) {
            case "start": return start
            case "over": return over
            case "app": return app
            case "menus": return slot.arrange ? picture : menus
            case "lights": return slot.arrange ? picture : lights
            case "flag": return flag
            case "professor": return professor
            case "spaces": return spaces
            case "shot": case "clip": case "emoji": case "search": case "desk": case "dnd": return button
            }
            return null
        }
    }

    Component {
        id: picture
        BarPicture { item: slot.item; sz: slot.sz }
    }

    // The app's menus, one title each (AppMenuBar.qml, from the "every command
    // findable" work): the bar reads only its implicit size; its clicks are its own.
    // It may take the bar's sizes (sz) and level (at 3 the titles fold into "»").
    Component {
        id: menus
        Loader {
            id: menuBar
            source: "AppMenuBar.qml"
            width: item ? item.implicitWidth : 0
            height: item ? item.implicitHeight : 0
            // (the titles as each level shows them: see plan above)
            readonly property var plan: item ? item.plan : [0, 0, 0, 0]
            onLoaded: {
                if ("sz" in item) item.sz = Qt.binding(() => slot.sz)
                if ("level" in item) item.level = Qt.binding(() => slot.level)
            }
        }
    }

    // A plugin's item (src/widgets): its symbol and a few words, drawn here from
    // what the plugin said (Plugins, pluginitems.cpp); a click opens its menu
    Component {
        id: plugin
        BarButton {
            id: plugButton
            readonly property var p: Plugins.items[slot.item] || null
            // (a plugin that is gone, or not there yet, keeps its place and shows nothing)
            visible: p !== null
            width: p ? implicitWidth : 0
            // (its words go at level 3; from what never changes with the level:
            // see plan above; 9: BarButton's ends, 6: its spacing)
            readonly property real fullWidth: p ? plugIcon.width + (p.text !== "" ? plugWords.implicitWidth + 6 : 0) + 2 * 9 : 0
            readonly property var plan: p ? [fullWidth, fullWidth, fullWidth, plugIcon.width + 2 * 9] : [0, 0, 0, 0]
            tip: p ? p.from : ""
            active: Shell.openPanel === "pluginmenu" && Plugins.menuFor === slot.item
            Accessible.role: Accessible.Button
            Accessible.name: p ? (p.text !== "" ? p.from + ", " + p.text : p.from) : ""
            onClicked: {
                if (Shell.openPanel === "pluginmenu" && Plugins.menuFor !== slot.item) Shell.closePanels()
                Plugins.menuFor = slot.item
                slot.act("pluginmenu", plugButton)
            }
            PathIcon {
                id: plugIcon
                anchors.verticalCenter: parent.verticalCenter
                size: Math.min(17, slot.sz.icon)
                color: slot.t.barText
                lineWidth: 1.9
                path: BarItems.symbolPath(plugButton.p ? plugButton.p.symbol : "puzzle")
            }
            Text {
                id: plugWords
                visible: plugButton.p !== null && plugButton.p.text !== "" && slot.level < 3
                anchors.verticalCenter: parent.verticalCenter
                // (isolated: a plugin's words never turn the bar's own around)
                text: plugButton.p ? "\u2068" + plugButton.p.text + "\u2069" : ""
                color: slot.t.barText
                font.family: slot.t.font; font.pixelSize: Theme.fs(slot.sz.font); font.weight: Font.DemiBold
                font.features: { "tnum": 1 }
            }
        }
    }

    Component {
        id: start
        Item {
            width: launcherButton.width
            height: launcherButton.height
            BarButton {
                id: launcherButton
                tip: "Launcher (Super)"
                active: Shell.openPanel === "launcher" || drop.containsDrag
                quiet: true
                width: 34
                onClicked: Shell.toggleLauncher()
                // Zirah's round shield (LauncherMark.qml): 20 px, 24 on the Large bar
                LauncherMark {
                    size: slot.barH >= 40 ? 24 : 20
                    hovered: launcherButton.hovered
                    held: launcherButton.active
                    open: Shell.openPanel === "launcher"
                    dropping: drop.containsDrag
                }
            }
            // A software package dropped on the launcher button is installed (the installer asks first)
            DropArea {
                id: drop
                anchors.fill: launcherButton
                enabled: !slot.arrange
                keys: ["text/uri-list"]
                onDropped: (ev) => {
                    if (!ev.hasUrls || ev.urls.length === 0) return
                    const url = ev.urls[0].toString()
                    if (!url.startsWith("file://")) return
                    // A picture: others like it (search by meaning, when it's on)
                    if (Search.byMeaning && /\.(jpe?g|png|webp|heic|heif|avif)$/i.test(url)) { Shell.findSimilar(decodeURIComponent(url.substring(7))); ev.accept(Qt.CopyAction); return }
                    Shell.installPackage(decodeURIComponent(url.substring(7)))
                    ev.accept()
                }
            }
        }
    }

    Component {
        id: over
        BarButton {
            tip: "Overview (Super+Tab)"
            width: 32
            onClicked: Shell.toggleOverview()
            Shape {   // (straight lines only: crisper without smoothing at sizes like 125%)
                width: 16; height: 16
                ShapePath {
                    strokeColor: slot.t.barText; strokeWidth: 2; fillColor: "transparent"; joinStyle: ShapePath.RoundJoin
                    PathMove { x: 2; y: 3 } PathLine { x: 9.5; y: 3 } PathLine { x: 9.5; y: 8.5 } PathLine { x: 2; y: 8.5 } PathLine { x: 2; y: 3 }
                    PathMove { x: 6.5; y: 7.5 } PathLine { x: 14; y: 7.5 } PathLine { x: 14; y: 13 } PathLine { x: 6.5; y: 13 } PathLine { x: 6.5; y: 7.5 }
                }
            }
        }
    }

    // The focused app's name and its menu (AppMenu.qml)
    Component {
        id: app
        BarButton {
            id: appButton
            readonly property bool named: Shell.focused.name !== undefined
            // (the name goes at level 3, the ⌄ stays: see plan above; 10: the ⌄,
            // 9: BarButton's ends, 6: its spacing)
            readonly property real fullWidth: named ? Math.ceil(appName.advanceWidth) + 10 + 2 * 9 + 6 : 0
            readonly property var plan: named ? [fullWidth, fullWidth, fullWidth, 10 + 2 * 9] : [0, 0, 0, 0]
            visible: named || slot.arrange
            width: named || slot.arrange ? implicitWidth : 0
            // (lit for its own card, not for a menu opened from the bar's menus: AppMenuBar.qml)
            active: Shell.openPanel === "appmenu" && AppCommands.dropMenu === "" && !AppCommands.dropWhole
            onClicked: slot.act("appmenu", appButton)
            TextMetrics { id: appName; text: Shell.focused.name || ""; font.family: slot.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { visible: slot.level < 3; text: Shell.focused.name || (slot.arrange ? BarItems.name("app") : ""); color: slot.t.barText; font.family: slot.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Shape {
                preferredRendererType: Shape.CurveRenderer
                width: 10; height: 10; anchors.verticalCenter: parent.verticalCenter
                ShapePath { strokeColor: slot.t.barText; strokeWidth: 2.2; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                    PathMove { x: 2; y: 3.5 } PathLine { x: 5; y: 6.5 } PathLine { x: 8; y: 3.5 } }
            }
        }
    }

    Component {
        id: lights
        BarLights { sz: slot.sz; pal: slot.pal; level: slot.level; onAct: (action, from) => slot.act(action, from) }
    }

    // The way to type in use: its flag, or letters ("EN", "拼"); the typing menu (TypingLight.qml, typing.h)
    Component {
        id: flag
        TypingLight { sz: slot.sz; onOpen: (from) => slot.act("typing", from) }
    }

    Component {
        id: professor
        ProfessorButton { id: face; arrange: slot.arrange; onAct: (action) => slot.act(action, face) }
    }

    // A button for something with a shortcut, put on the bar by the person
    Component {
        id: button
        BarButton {
            id: extra
            readonly property bool lit: slot.item === "dnd" && Notifications.doNotDisturb
            width: 32
            active: lit
            tip: BarItems.name(slot.item) + ({ shot: " (Print Screen)", clip: " (Super+V)", emoji: " (Super+.)", desk: "", search: "", dnd: "" })[slot.item]
            Accessible.role: Accessible.Button
            Accessible.name: BarItems.name(slot.item)
            onClicked: {
                if (slot.item === "shot") Shell.inputAction("screenshot-bar")
                else if (slot.item === "clip") Shell.openClipboard()
                else if (slot.item === "emoji") Shell.openEmoji()
                else if (slot.item === "search") Shell.inputAction("search")
                else if (slot.item === "desk") Shell.inputAction("desktop")
                else if (slot.item === "dnd") Notifications.doNotDisturb = !Notifications.doNotDisturb
            }
            PathIcon {
                size: Math.min(17, slot.sz.icon)
                color: slot.t.barText
                lineWidth: 1.9
                path: BarItems.icons[slot.item] || ""
            }
        }
    }

    // Workspaces: a dot for each, the one in use filled; a click goes there
    Component {
        id: spaces
        Row {
            id: dots
            spacing: 2
            height: slot.sz.cap
            Accessible.role: Accessible.Grouping
            Accessible.name: BarItems.name("spaces")
            Repeater {
                model: Math.max(1, Shell.workspaceCount)
                delegate: Item {
                    required property int index
                    width: 14; height: dots.height
                    readonly property bool here: Shell.workspace === index
                    Rectangle {
                        anchors.centerIn: parent
                        width: here ? 9 : 7; height: width
                        radius: slot.t.style === "unix" || slot.t.style === "gray" || slot.t.style === "mono" ? 1 : width / 2
                        color: here ? slot.t.barText : "transparent"
                        border.width: 1.5
                        border.color: slot.t.barText
                        opacity: here ? 1 : (dotMouse.containsMouse ? 0.9 : 0.6)
                    }
                    MouseArea {
                        id: dotMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: Shell.setWorkspace(index)
                    }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Workspace %1").arg(index + 1)
                }
            }
        }
    }
}
