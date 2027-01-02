import QtQuick
import Zirah.Ui
import Zirah.Shell

// Cast, from Quick settings and the top bar (canvas board Cast, steps "Pick a
// screen" and "One window"): what to show as small pictures, every TV and
// screen on this network with whether it proved it's genuine, where the sound
// plays, and Cast. "One window" then shows the windows by their live
// pictures; "A video or photos" the newest ones in Videos and Pictures.
// The panel keeps one size while open (Popup.qml): pages swap inside it.
// Each cast starts with Control Panel › Casting's choices (sound, pointer);
// while casting is off there, opening the panel opens that page instead.
Item {
    id: panel
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool shown: Shell.openPanel === "cast"
    readonly property bool glass: t.style === "glass" && t.dark === true   // the dark glass: Glass Midnight (Glass was charcoal by day until 0.9.13)
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property color rose: mono ? t.text : "#DB2777"
    readonly property bool plainLinks: mono || Theme.name === "Unix Classic"
    width: 448
    height: 596
    focus: true

    property string what: "screen"          // screen | window | file
    property string sound: "tv"             // tv | both | here
    property string picked: ""              // screen id
    property string page: "main"            // main | windows | files
    property int pickedWindow: -1

    // The question is about one screen: that one is picked
    Connections {
        target: Cast
        function onChanged() { if (Cast.problem.screen) panel.picked = Cast.problem.screen }
    }
    onShownChanged: {
        // Casting is off (Control Panel › Casting): its page, where it's turned
        // on (which closes the panel), once this change is told. Closing the
        // panel from inside it is a binding loop that leaves "shown" stuck at
        // true, and the next open then never comes here (seen in QEMU, 2 Jan 2027)
        if (shown && !Cast.castingOn) { Qt.callLater(() => { if (Shell.openPanel === "cast") Shell.openSettingsPage("casting") }); return }
        if (shown) sound = Cast.startSound
        Cast.watch(shown)
        if (!shown) { page = "main"; Cast.watchThumbnails([]); if (Cast.problem.text !== undefined) Cast.dismissProblem() }
    }

    // The screens as the list shows them, the TV you can cast to first
    readonly property var rows: {
        const out = []
        const list = Cast.screens
        for (let i = 0; i < list.length; i++) {
            const s = list[i]
            const gc = s.kind === "googlecast"
            const pill = s.kind === "miracast" ? { kind: "info", text: qsTr("Direct link") }
                       : s.kind === "mice" ? { kind: "info", text: qsTr("Network") }
                       : s.genuine === "yes" ? { kind: "ok", text: qsTr("Genuine") }
                       : s.genuine === "no" ? { kind: "warn", text: qsTr("Not proven") }
                       : { kind: "none", text: qsTr("Checking…") }
            const soundOnly = s.video === false || s.group === true
            const state = s.casting ? qsTr("Casting", "a screen's state") : soundOnly ? qsTr("Sound only")
                        : s.genuine === "no" ? qsTr("Asks first") : s.status ? qsTr("In use") : qsTr("Ready")
            const kind = s.kind === "miracast" ? qsTr("Miracast · by Wi-Fi Direct")
                       : s.kind === "mice" ? qsTr("Miracast over the network")
                       : s.status ? qsTr("%1 · playing %2").arg(s.model || "Google Cast").arg(s.status)
                       : !s.model || s.model === "Google Cast" ? qsTr("Google Cast")
                       : qsTr("%1 · Google Cast").arg(s.model)
            out.push({ id: s.id, name: s.name, kind: kind, pill: pill, state: state,
                       usable: !(soundOnly && panel.what !== "file"), ready: state === qsTr("Ready") || state === qsTr("Casting", "a screen's state") })
        }
        out.sort((a, b) => (b.usable - a.usable) || (b.ready - a.ready) || a.name.localeCompare(b.name))
        return out
    }
    readonly property var current: {
        for (let i = 0; i < rows.length; i++) if (rows[i].id === picked && rows[i].usable) return rows[i]
        for (let i = 0; i < rows.length; i++) if (rows[i].usable) return rows[i]
        return null
    }
    readonly property string networkName: Network.current && Network.current.name ? Network.current.name
                                        : Network.wired && Network.wired.connected ? qsTr("the wired network") : ""

    function go(trust) {
        if (!current) return
        // Known not to be genuine: ask first, here (once: "Cast anyway" is remembered)
        if (trust) Cast.trustScreen(current.id)
        if (!trust && current.pill.kind === "warn" && !Cast.trusted(current.id)) { Cast.askTrust(current.id); return }
        if (what === "screen") {
            Cast.castScreen(current.id, Shell.mainScreen, sound, Cast.pointer, trust)
            Shell.closePanels()
        } else if (what === "window") {
            if (page !== "windows") { page = "windows"; Cast.watchThumbnails(windowIds()); return }
            if (pickedWindow < 0) return
            Cast.castWindow(current.id, pickedWindow, windowTitle(pickedWindow), sound, Cast.pointer, trust)
            Shell.closePanels()
        } else {
            if (page !== "files") { page = "files"; Cast.refreshRecent(); return }
        }
    }
    function windowIds() {
        const out = []
        for (let i = 0; i < Shell.windows.length && out.length < 6; i++) out.push(Shell.windows[i].id)
        return out
    }
    function windowTitle(id) {
        for (let i = 0; i < Shell.windows.length; i++) if (Shell.windows[i].id === id) return Shell.windows[i].name + " · " + Shell.windows[i].title
        return ""
    }

    component Caps: Text {
        color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
        font.letterSpacing: 0.6
    }
    // A small desktop, drawn: what each choice sends
    component Miniature: Rectangle {
        id: mini
        property string kind: "screen"
        radius: panel.square ? 0 : 6
        clip: true
        gradient: Gradient {
            GradientStop { position: 0; color: panel.mono ? "#FFFFFF" : panel.t.dark || panel.glass ? "#2A2B30" : "#C9DAF6" }
            GradientStop { position: 1; color: panel.mono ? "#FFFFFF" : panel.t.dark || panel.glass ? "#121316" : "#93B4EC" }
        }
        border.width: panel.mono ? 1 : 0
        border.color: panel.t.text
        readonly property color win: panel.mono ? "#FFFFFF" : panel.t.dark || panel.glass ? "#3A3B40" : "#FFFFFF"
        Rectangle { visible: mini.kind === "screen"; width: parent.width; height: 5; color: Qt.rgba(1, 1, 1, panel.t.dark ? 0.25 : 0.7) }
        Rectangle { visible: mini.kind === "screen"; x: parent.width * 0.1; y: parent.height * 0.25; width: parent.width * 0.5; height: parent.height * 0.55; radius: 2; color: mini.win; border.width: panel.mono ? 1 : 0 }
        Rectangle { visible: mini.kind === "screen"; x: parent.width * 0.4; y: parent.height * 0.42; width: parent.width * 0.48; height: parent.height * 0.48; radius: 2; color: mini.win; border.width: panel.mono ? 1 : 0 }
        Rectangle { visible: mini.kind === "window"; x: parent.width * 0.08; y: parent.height * 0.36; width: parent.width * 0.18; height: parent.height * 0.48; radius: 2; color: Qt.rgba(1, 1, 1, 0.35) }
        Rectangle { visible: mini.kind === "window"; x: parent.width * 0.2; y: parent.height * 0.16; width: parent.width * 0.64; height: parent.height * 0.7; radius: 3; color: mini.win
                    border.width: 2; border.color: panel.rose }
        Rectangle {   // a photo, and a play sign
            visible: mini.kind === "file"; anchors.fill: parent
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: panel.mono ? "#FFFFFF" : "#7DD3FC" }
                GradientStop { position: 0.5; color: panel.mono ? "#FFFFFF" : "#FDE68A" }
                GradientStop { position: 1; color: panel.mono ? "#FFFFFF" : "#F59E0B" }
            }
        }
        Rectangle {
            visible: mini.kind === "file"; anchors.centerIn: parent
            width: 26; height: 26; radius: panel.square ? 0 : 13; color: Qt.rgba(0, 0, 0, panel.mono ? 1 : 0.45)
            PathIcon { anchors.centerIn: parent; anchors.horizontalCenterOffset: 1; size: 13; color: "#FFFFFF"; path: "M8 5l11 7-11 7z" }
        }
    }

    Column {
        id: col
        x: 16; y: 16
        width: parent.width - 32
        spacing: 12

        // Who this is, and the way to its settings
        Row {
            width: parent.width
            spacing: 10
            FxIcon { iconId: "cast"; size: 32; anchors.verticalCenter: parent.verticalCenter }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                Text { id: castName; text: qsTr("Cast"); color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                Text {
                    id: castWhere
                    width: Math.min(implicitWidth, col.width - 32 - 30 - settingsLink.implicitWidth)
                    elide: Text.ElideRight
                    text: panel.networkName ? qsTr("TVs and screens on %1").arg(panel.networkName) : qsTr("Not on a network")
                    color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Item { width: Math.max(0, parent.width - 32 - 3 * parent.spacing - Math.max(castName.implicitWidth, castWhere.width) - settingsLink.width); height: 1 }
            Text {
                id: settingsLink
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Casting settings…")
                color: panel.glass ? "#FFFFFF" : panel.plainLinks ? panel.t.text : panel.t.accentInk
                font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                font.underline: panel.plainLinks || settingsMouse.containsMouse
                Accessible.role: Accessible.Link
                Accessible.name: text
                MouseArea { id: settingsMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: Shell.openSettingsPage("casting") }
            }
        }

        // ---- Main page: what, where, sound
        Column {
            visible: panel.page === "main"
            width: parent.width
            spacing: 12

            Caps { text: qsTr("WHAT TO SHOW") }
            Row {
                spacing: 10
                Repeater {
                    model: [{ id: "screen", label: qsTr("Whole screen") }, { id: "window", label: qsTr("One window") }, { id: "file", label: qsTr("A video or photos") }]
                    delegate: Rectangle {
                        id: choice
                        required property var modelData
                        readonly property bool on: panel.what === modelData.id
                        width: (col.width - 20) / 3; height: 100
                        radius: panel.square ? 0 : 10
                        color: on ? Qt.alpha(panel.t.accent, panel.mono ? 0 : 0.1) : choiceMouse.containsMouse ? panel.t.hover : "transparent"
                        border.width: on ? 2 : 1
                        border.color: on ? (panel.mono ? panel.t.text : panel.t.accent) : Qt.alpha(panel.t.text, 0.14)
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.label
                        Accessible.checked: on
                        Miniature { kind: choice.modelData.id; x: 8; y: 8; width: parent.width - 16; height: 58 }
                        Row {
                            x: 7; y: 72; spacing: 5
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 12; height: 12; radius: panel.square ? 0 : 6
                                color: "transparent"; border.width: choice.on ? 4 : 1.5
                                border.color: choice.on ? (panel.mono ? panel.t.text : panel.t.accent) : panel.t.muted
                            }
                            Text { text: choice.modelData.label; color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
                                   font.weight: choice.on ? Font.DemiBold : Font.Normal
                                   width: choice.width - 30; elide: Text.ElideRight }
                        }
                        MouseArea { id: choiceMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: panel.what = choice.modelData.id }
                    }
                }
            }

            Caps { text: qsTr("SCREENS NEARBY") }
            Item {
                width: parent.width
                height: 5 * 50
                Column {
                    width: parent.width
                    spacing: 0
                    Repeater {
                        model: panel.rows.slice(0, 5)
                        delegate: Rectangle {
                            id: row
                            required property var modelData
                            readonly property bool on: panel.current !== null && panel.current.id === modelData.id
                            width: col.width; height: 50
                            radius: panel.square ? 0 : 9
                            opacity: modelData.usable ? (modelData.pill.kind === "warn" ? 0.85 : 1) : 0.5
                            color: on ? Qt.alpha(panel.t.accent, panel.mono ? 0 : 0.1) : rowMouse.containsMouse ? panel.t.hover : "transparent"
                            border.width: on ? 1 : 0
                            border.color: panel.mono ? panel.t.text : Qt.alpha(panel.t.accent, 0.5)
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.name + ", " + modelData.kind + ", " + modelData.pill.text + ", " + modelData.state
                            Rectangle {   // a TV
                                x: 8; anchors.verticalCenter: parent.verticalCenter
                                width: 36; height: 36; radius: panel.square ? 0 : 8
                                gradient: Gradient {
                                    GradientStop { position: 0; color: panel.mono ? "#000000" : "#374151" }
                                    GradientStop { position: 1; color: panel.mono ? "#000000" : "#111827" }
                                }
                                PathIcon { anchors.centerIn: parent; size: 18; color: "#FFFFFF"; path: "M3 5h18v12H3z M8 21h8 M12 17v4" }
                            }
                            Column {
                                x: 54; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 54 - chip.width - state.width - 28
                                Text { width: parent.width; elide: Text.ElideRight; text: row.modelData.name
                                       color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                Text { width: parent.width; elide: Text.ElideRight; text: row.modelData.kind
                                       color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5) }
                            }
                            Chip {
                                id: chip
                                anchors.right: state.left; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                                text: row.modelData.pill.text; kind: row.modelData.pill.kind
                            }
                            Text {
                                id: state
                                anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                                width: 64; horizontalAlignment: Text.AlignRight
                                text: row.modelData.state
                                color: row.modelData.state === qsTr("Ready") ? panel.c.ok : row.modelData.state === qsTr("Casting", "a screen's state") ? panel.rose : panel.t.muted
                                font.family: panel.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                            }
                            MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; enabled: row.modelData.usable
                                        cursorShape: Qt.PointingHandCursor; onClicked: panel.picked = row.modelData.id }
                        }
                    }
                }
                // Nothing yet: the list fills in as screens answer
                Column {
                    visible: panel.rows.length === 0
                    anchors.centerIn: parent
                    spacing: 10
                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 6
                        Repeater {
                            model: 3
                            delegate: Rectangle {
                                required property int index
                                width: 8; height: 8; radius: panel.square ? 0 : 4
                                color: panel.t.muted
                                SequentialAnimation on opacity {
                                    running: panel.shown && panel.rows.length === 0 && !Theme.reduceMotion
                                    loops: Animation.Infinite
                                    PauseAnimation { duration: index * 200 }
                                    NumberAnimation { from: 0.25; to: 1; duration: 400 }
                                    NumberAnimation { from: 1; to: 0.25; duration: 400 }
                                    PauseAnimation { duration: (2 - index) * 200 }
                                }
                            }
                        }
                    }
                    Text {
                        width: col.width - 40; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                        text: panel.networkName ? qsTr("Looking for TVs and screens on %1…").arg(panel.networkName)
                                                : qsTr("Join a network to see the TVs on it.")
                        color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
        }

        // ---- One window: the windows by their live pictures
        Column {
            visible: panel.page === "windows"
            width: parent.width
            spacing: 10
            Caps { text: qsTr("WHICH WINDOW?") }
            Grid {
                columns: 2; columnSpacing: 10; rowSpacing: 10
                Repeater {
                    model: Shell.windows.slice(0, 6)
                    delegate: Rectangle {
                        id: wtile
                        required property var modelData
                        readonly property bool on: panel.pickedWindow === modelData.id
                        width: (col.width - 10) / 2; height: 112
                        radius: panel.square ? 0 : 9
                        color: wmouse.containsMouse ? panel.t.hover : "transparent"
                        border.width: on ? 3 : 1
                        border.color: on ? panel.rose : Qt.alpha(panel.t.text, 0.14)
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.name + ", " + modelData.title
                        Rectangle {
                            x: 6; y: 6; width: parent.width - 12; height: 74
                            radius: panel.square ? 0 : 5
                            color: Qt.alpha(panel.t.text, 0.06)
                            clip: true
                            Image {
                                anchors.fill: parent; anchors.margins: 2
                                fillMode: Image.PreserveAspectFit
                                cache: false; asynchronous: true
                                source: Cast.thumbnails[String(wtile.modelData.id)] || ""
                            }
                            AppIcon {
                                visible: !Cast.thumbnails[String(wtile.modelData.id)]
                                anchors.centerIn: parent; size: 36; appId: wtile.modelData.app
                            }
                        }
                        Text {
                            x: 8; y: 86; width: parent.width - 16; elide: Text.ElideRight
                            text: wtile.modelData.name + " · " + wtile.modelData.title
                            color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
                            font.weight: wtile.on ? Font.DemiBold : Font.Normal
                        }
                        MouseArea { id: wmouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: panel.pickedWindow = wtile.modelData.id }
                    }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: Shell.windows.length === 0 ? qsTr("No windows are open.")
                                                 : qsTr("Only this window goes to the TV, filling it. Windows moved over it never show there.")
                color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
            }
        }

        // ---- A video or photos: the newest ones
        Column {
            visible: panel.page === "files"
            width: parent.width
            spacing: 10
            Caps { text: qsTr("RECENT VIDEOS AND PHOTOS") }
            Grid {
                columns: 3; columnSpacing: 8; rowSpacing: 8
                Repeater {
                    model: Cast.recent
                    delegate: Rectangle {
                        id: ftile
                        required property var modelData
                        width: (col.width - 16) / 3; height: 108
                        radius: panel.square ? 0 : 9
                        color: fmouse.containsMouse ? panel.t.hover : "transparent"
                        border.width: 1; border.color: Qt.alpha(panel.t.text, 0.14)
                        Rectangle {
                            x: 6; y: 6; width: parent.width - 12; height: 70
                            radius: panel.square ? 0 : 5; clip: true
                            color: Qt.alpha(panel.t.text, 0.08)
                            Image {
                                visible: ftile.modelData.kind === "photo"
                                anchors.fill: parent; fillMode: Image.PreserveAspectCrop
                                asynchronous: true; sourceSize.width: 240
                                source: ftile.modelData.kind === "photo" ? ftile.modelData.url : ""
                            }
                            Rectangle {
                                visible: ftile.modelData.kind === "video"
                                anchors.centerIn: parent; width: 28; height: 28; radius: panel.square ? 0 : 14
                                color: Qt.rgba(0, 0, 0, 0.5)
                                PathIcon { anchors.centerIn: parent; anchors.horizontalCenterOffset: 1; size: 14; color: "#FFFFFF"; path: "M8 5l11 7-11 7z" }
                            }
                        }
                        Text { x: 6; y: 82; width: parent.width - 12; elide: Text.ElideMiddle; text: ftile.modelData.name
                               color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(11) }
                        MouseArea {
                            id: fmouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (panel.current) { Cast.castFile(panel.current.id, ftile.modelData.path, false); Shell.closePanels() }
                        }
                    }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: Cast.recent.length === 0 ? qsTr("No videos or photos in Videos, Pictures or Downloads yet.")
                                              : qsTr("The TV plays the file itself, as sharp as it is.")
                color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    // A screen that can't prove it's genuine: ask before anything goes to it
    Rectangle {
        visible: Cast.problem.text !== undefined
        x: 16; width: parent.width - 32
        anchors.bottom: soundRow.top; anchors.bottomMargin: 10
        height: problemCol.implicitHeight + 20
        radius: panel.square ? 0 : 9
        color: panel.t.popSolid
        border.width: 1
        border.color: Cast.problem.notProven ? panel.c.warn : panel.c.bad
        Rectangle { anchors.fill: parent; radius: parent.radius; color: Qt.alpha(Cast.problem.notProven ? panel.c.warn : panel.c.bad, panel.mono ? 0 : 0.12) }
        Column {
            id: problemCol
            x: 10; y: 10; width: parent.width - 20
            spacing: 8
            Text { width: parent.width; wrapMode: Text.Wrap; text: Cast.problem.text || ""
                   color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12) }
            Text {
                visible: Cast.problem.notProven === true
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("A real Google TV or Chromecast always can. Cast only if you know this screen.")
                color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
            }
            Row {
                visible: Cast.problem.notProven === true
                spacing: 8
                PushButton { text: qsTr("Cast anyway"); fontSize: 12; padding: 12; onClicked: { Cast.dismissProblem(); panel.go(true) } }
                PushButton { text: qsTr("Don't"); fontSize: 12; padding: 12; onClicked: Cast.dismissProblem() }
            }
        }
    }

    // Where the sound plays (the screen and windows; files play on the TV)
    Row {
        id: soundRow
        x: 16; anchors.bottom: buttons.top; anchors.bottomMargin: 8
        height: 28
        spacing: 10
        opacity: panel.what !== "file" && panel.page !== "files" ? 1 : 0
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Sound"); color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
        }
        Segmented {
            anchors.verticalCenter: parent.verticalCenter
            enabled: parent.opacity > 0
            options: [{ label: qsTr("On the TV"), value: "tv" }, { label: qsTr("Both"), value: "both" }, { label: qsTr("Here"), value: "here" }]
            current: panel.sound
            onPicked: (v) => panel.sound = v
        }
    }
    // Cancel, Cast
    Row {
        id: buttons
        anchors.right: parent.right; anchors.rightMargin: 16
        anchors.bottom: footer.top; anchors.bottomMargin: 12
        spacing: 8
        PushButton {
            text: panel.page === "main" ? qsTr("Cancel") : qsTr("Back")
            fontSize: 12; padding: 12
            onClicked: { if (panel.page === "main") Shell.closePanels(); else { panel.page = "main"; Cast.watchThumbnails([]) } }
        }
        PushButton {
            visible: panel.page !== "files"
            primary: true
            enabled: panel.current !== null && (panel.page !== "windows" || panel.pickedWindow >= 0)
            fontSize: 12; padding: 12
            text: !panel.current ? qsTr("Cast")
                : panel.what === "window" && panel.page === "main" ? qsTr("Pick a window…")
                : panel.what === "file" ? qsTr("Choose…")
                : qsTr("Cast to %1").arg(panel.current.name.length > 22 ? panel.current.name.substring(0, 21) + "…" : panel.current.name)
            onClicked: panel.go(false)
        }
    }

    // The promise
    Row {
        id: footer
        x: 16; anchors.bottom: parent.bottom; anchors.bottomMargin: 14
        spacing: 6
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; color: panel.t.muted; path: "M6 11V8a6 6 0 0 1 12 0v3 M5 11h14v10H5z" }
        Text { text: qsTr("Passwords, admin questions and the lock screen never reach the TV.")
               width: panel.width - 32 - 19; elide: Text.ElideRight
               color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5) }
    }

    Keys.onEscapePressed: { if (page !== "main") page = "main"; else Shell.closePanels() }
}
