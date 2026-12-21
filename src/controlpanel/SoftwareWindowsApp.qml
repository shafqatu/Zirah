import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// One Windows app's page in Software (the home "Windows apps", an app
// picked): who made it and whether that's signed, its size and when it came;
// what it can see (the folders on its H: drive, removable drives as E:, the
// internet), how it looks (Zirah's frame, sharp or scaled on sharp screens,
// how it draws, which Windows it takes this computer for) and its C: drive:
// shown in Files, reset, or removed with the app. Each choice is a picture
// first; changes go through `zirah-windows set` (WindowsApps).
Column {
    id: app
    property var page                    // SoftwarePage
    property string appId: ""
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var a: WindowsApps.apps.find((x) => x.id === app.appId) || ({})
    readonly property var s: a.settings || ({})
    readonly property var programs: a.programs || []
    readonly property color hue: page.hueOf("windows")
    readonly property var paint: Paint.hue(page.winHue, t, c)
    readonly property bool busy: WindowsApps.busyId === appId
    spacing: 14

    function set(key, value) { WindowsApps.setSetting(app.appId, key, value) }
    function sees(folder) { return (app.s.folders || []).indexOf(folder) >= 0 }
    function toggleFolder(folder) {
        const now = (app.s.folders || []).slice()
        const at = now.indexOf(folder)
        if (at >= 0) now.splice(at, 1); else now.push(folder)
        // In the usual order, whichever was clicked first
        app.set("folders", app.folders.map((f) => f.key).filter((f) => now.indexOf(f) >= 0))
    }
    function open(n) { const why = WindowsApps.open(app.appId, n); if (why && app.page.host) app.page.host.toast(why) }
    // "Notepad++", or "7-Zip and its other program"
    readonly property string otherPrograms: programs.length <= 1 ? "" : programs.length === 2 ? qsTr("its other program") : qsTr("its %1 other programs").arg(programs.length - 1)
    function askRemove() { app.page.askRemoveWindows(app.appId) }
    function askReset() {
        const name = app.a.name || ""
        app.page.host.confirm.ask(qsTr("Reset %1’s settings?").arg(name),
            qsTr("%1 forgets the settings it keeps on its C: drive, as if it had just been added. Files in your own folders and the choices on this page stay.").arg(name),
            qsTr("Reset"), () => WindowsApps.reset(app.appId))
    }

    readonly property var folders: [
        { key: "Desktop", label: qsTr("Desktop"), d: "M3 5h18v11H3z M8 20h8 M12 16v4" },
        { key: "Documents", label: qsTr("Documents"), d: "M7 3h7l4 4v14H7z M14 3v4h4 M10 12h5 M10 16h5" },
        { key: "Downloads", label: qsTr("Downloads"), d: "M12 4v11 M7 10l5 5 5-5 M5 20h14" },
        { key: "Music", label: qsTr("Music"), d: "M9 18V5l11-2v13 M9 18a3 3 0 1 1-6 0a3 3 0 1 1 6 0z M20 16a3 3 0 1 1-6 0a3 3 0 1 1 6 0z" },
        { key: "Pictures", label: qsTr("Pictures"), d: "M4 5h16v14H4z M4 16l5-5 4 4 3-3 4 4 M15.5 8.5h.01" },
        { key: "Videos", label: qsTr("Videos"), d: "M4 6h16v12H4z M10 9.5v5l4.5-2.5z" }]

    function signedWords() {
        const g = app.a.signed || {}
        if (g.state === "good") return qsTr("Signed by %1").arg(g.signer || qsTr("its maker"))
        if (g.state === "bad") return qsTr("Its signature doesn’t match")
        if (g.state === "none") return qsTr("Not signed")
        return qsTr("Signature not checked")
    }
    function archWords(arch) { return arch === "i386" ? qsTr("32-bit") : arch === "arm64" ? qsTr("64-bit, for ARM") : qsTr("64-bit") }

    component Glyph: Shape {
        property string d
        property color ink
        property real px: 18
        property real stroke: 2
        width: px; height: px
        preferredRendererType: Shape.CurveRenderer
        ShapePath { scale: Qt.size(px / 24, px / 24); strokeColor: ink; strokeWidth: stroke; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: d } }
    }
    component CardHead: Item {
        id: head
        property string title
        property string sub
        property string d
        width: parent ? parent.width : 0; height: 54
        Rectangle {
            id: headIcon
            x: 16; anchors.verticalCenter: parent.verticalCenter
            width: 30; height: 30; radius: app.c.square ? 0 : 8
            color: app.c.mono ? app.c.bg : app.paint.soft
            border.width: app.c.mono ? 1 : 0; border.color: app.c.text
            Glyph { anchors.centerIn: parent; px: 17; d: head.d; ink: app.paint.ink }
        }
        Column {
            anchors.left: headIcon.right; anchors.leftMargin: 11; anchors.verticalCenter: parent.verticalCenter
            anchors.right: parent.right; anchors.rightMargin: 16
            Text { text: head.title; color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
            Text { visible: head.sub !== ""; width: parent.width; elide: Text.ElideRight; text: head.sub; color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: app.c.divider }
    }
    // A choice drawn as a picture: picked, it has the accent's edge and a tick
    component PictureChoice: Rectangle {
        id: pc
        property bool picked: false
        property string label
        property string note
        default property alias art: artBox.data
        signal chosen()
        height: 150
        radius: app.c.itemRadius
        color: app.c.mono ? app.c.bg : picked ? Paint.alpha(app.c.accent, Paint.isDark(app.c) ? 0.14 : 0.06) : Paint.alpha(app.c.text, 0.025)
        border.width: picked ? 2 : 1
        border.color: picked ? (app.c.mono ? app.c.text : app.c.accent) : (app.c.mono ? app.c.text : app.c.divider)
        Item { id: artBox; x: 12; y: 12; width: parent.width - 24; height: 82 }
        Rectangle {
            visible: pc.picked
            x: parent.width - 26; y: 8; width: 18; height: 18; radius: app.c.square ? 0 : 9
            color: app.c.mono ? app.c.text : app.c.accent
            PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 3; path: "M5 12l5 5L20 7"; color: app.c.mono ? app.c.bg : "#FFFFFF" }
        }
        Column {
            x: 12; y: 102; width: parent.width - 24
            spacing: 2
            Text { width: parent.width; elide: Text.ElideRight; text: pc.label; color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: pc.note; color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(11) }
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: pc.chosen() }
        Accessible.role: Accessible.RadioButton
        Accessible.checked: picked
        Accessible.name: label
    }
    // A big on/off tile with a picture (a folder, a drive, the internet)
    component SeeTile: Rectangle {
        id: st
        property bool on: false
        property string label
        property string state1      // its words when on
        property string state0      // and off
        property string d
        property bool wide: false
        signal flipped()
        height: wide ? 74 : 112
        radius: app.c.itemRadius
        color: app.c.mono ? app.c.bg : on ? Paint.alpha(app.hue, Paint.isDark(app.c) ? 0.16 : 0.07) : Paint.alpha(app.c.text, 0.025)
        border.width: on ? 1.5 : 1
        border.color: on ? (app.c.mono ? app.c.text : Paint.alpha(app.hue, 0.6)) : (app.c.mono ? app.c.text : app.c.divider)
        // The picture: a folder (or the tile's own shape), coloured when it's seen, faded and crossed when it isn't
        Item {
            id: pic
            x: st.wide ? 14 : (parent.width - width) / 2
            y: st.wide ? (parent.height - height) / 2 : 12
            width: 54; height: 44
            opacity: st.on ? 1 : 0.5
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: app.c.mono ? "#000000" : st.on ? app.hue : app.c.muted
                    strokeWidth: 1.5
                    strokeStyle: st.on ? ShapePath.SolidLine : ShapePath.DashLine
                    dashPattern: [3, 2]
                    fillColor: app.c.mono ? (st.on ? "#000000" : "#FFFFFF") : st.on ? Paint.alpha(app.hue, 0.22) : "transparent"
                    joinStyle: ShapePath.RoundJoin
                    PathSvg { path: "M2 8 Q2 4 6 4 H19 L24 9 H48 Q52 9 52 13 V38 Q52 42 48 42 H6 Q2 42 2 38 Z" }
                }
            }
            Glyph { x: (parent.width - px) / 2; y: 16; px: 20; stroke: 2; d: st.d; ink: app.c.mono ? (st.on ? "#FFFFFF" : "#000000") : st.on ? app.paint.ink : app.c.muted }
        }
        // Crossed out when hidden
        Rectangle {
            visible: !st.on
            x: pic.x + 6; y: pic.y + pic.height / 2; width: pic.width - 12; height: 2
            rotation: -28; antialiasing: true
            color: app.c.mono ? "#000000" : app.c.muted
        }
        Column {
            x: st.wide ? pic.x + pic.width + 14 : 8
            y: st.wide ? (parent.height - height) / 2 : 62
            width: st.wide ? parent.width - x - 60 : parent.width - 16
            spacing: 1
            Text { width: parent.width; horizontalAlignment: st.wide ? Text.AlignLeft : Text.AlignHCenter; elide: Text.ElideRight; text: st.label
                   color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width; horizontalAlignment: st.wide ? Text.AlignLeft : Text.AlignHCenter; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                   text: st.on ? st.state1 : st.state0
                   color: st.on ? (app.c.mono ? app.c.text : app.paint.ink) : app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(11) }
        }
        Toggle {
            visible: st.wide
            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
            name: st.label
            checked: st.on
            onToggled: st.flipped()
        }
        MouseArea { anchors.fill: parent; z: -1; cursorShape: Qt.PointingHandCursor; onClicked: st.flipped() }
        Accessible.role: Accessible.CheckBox
        Accessible.checked: on
        Accessible.name: label
    }

    // ---- the way back ----
    Row {
        spacing: 4
        Repeater {
            model: [{ label: qsTr("Software"), to: "all" }, { label: qsTr("Windows apps"), to: "windows" }]
            delegate: Row {
                required property var modelData
                spacing: 4
                Text {
                    text: modelData.label
                    color: crumbMouse.containsMouse ? app.c.accent : app.c.muted
                    font.family: app.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                    font.underline: app.c.mono && crumbMouse.containsMouse
                    Accessible.role: Accessible.Link
                    Accessible.name: qsTr("Back to %1").arg(text)
                    MouseArea { id: crumbMouse; anchors.fill: parent; anchors.margins: -3; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: app.page.closeWindowsApp(modelData.to) }
                }
                Text { text: "›"; color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(12.5) }
            }
        }
        Text { text: app.a.name || ""; color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
    }

    // ---- who it is ----
    PageHero {
        width: parent.width
        hue: app.page.winHue
        padding: 18
        Column {
        width: parent.width
        spacing: 14
        Item {
            width: parent.width
            height: Math.max(bigIcon.height, who.implicitHeight, openCol.implicitHeight)
            WinIcon { id: bigIcon; size: 72; source: app.a.iconPath || ""; name: app.a.name || ""; key: app.appId }
            Column {
                id: who
                anchors.left: bigIcon.right; anchors.leftMargin: 18
                anchors.right: openCol.left; anchors.rightMargin: 16
                spacing: 6
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: app.a.name || ""
                    color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading; Accessible.name: text
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: [app.a.publisher, app.a.version ? qsTr("version %1").arg(app.a.version) : ""].filter((x) => !!x).join(" · ")
                    color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Flow {
                    width: parent.width
                    spacing: 6
                    // Signed, and by whom
                    Rectangle {
                        readonly property string st: (app.a.signed || {}).state || "unknown"
                        readonly property color tone: app.c.mono ? app.c.text : st === "good" ? app.c.ok : st === "bad" ? app.c.bad : st === "none" ? app.c.warn : app.c.muted
                        height: 24; width: signRow.implicitWidth + 16
                        radius: app.c.square ? 0 : 12
                        color: app.c.mono ? app.c.bg : Paint.alpha(tone, 0.12)
                        border.width: app.c.mono ? 1 : 0; border.color: app.c.text
                        Row {
                            id: signRow
                            anchors.centerIn: parent
                            spacing: 5
                            Glyph {
                                anchors.verticalCenter: parent.verticalCenter; px: 14; stroke: 2.2; ink: parent.parent.tone
                                d: parent.parent.st === "good" ? "M12 3l7 3v5c0 5-3 8-7 10c-4-2-7-5-7-10V6z M9 12l2 2 4-4"
                                 : "M12 3l7 3v5c0 5-3 8-7 10c-4-2-7-5-7-10V6z M12 8v5 M12 16h.01"
                            }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: app.signedWords(); color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Medium }
                        }
                        Accessible.role: Accessible.StaticText
                        Accessible.name: app.signedWords()
                    }
                    Repeater {
                        model: [app.archWords(app.a.arch), app.a.kind === "kept" ? qsTr("Kept as it came, not installed") : qsTr("Installed"),
                                app.a.sizeText || "", app.a.addedText ? qsTr("Added %1").arg(app.a.addedText) : ""].filter((x) => x !== "")
                        delegate: Rectangle {
                            required property string modelData
                            height: 24; width: factText.implicitWidth + 16
                            radius: app.c.square ? 0 : 12
                            color: app.c.mono ? app.c.bg : Paint.alpha(app.c.text, 0.06)
                            border.width: app.c.mono ? 1 : 0; border.color: app.c.text
                            Text { id: factText; anchors.centerIn: parent; text: modelData; color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                    }
                }
                Text {
                    visible: ((app.a.signed || {}).state || "") === "none"
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Nobody vouches for who made it. Like every Windows app here, it sees only what you allow below.")
                    color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Column {
                id: openCol
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                PushButton {
                    anchors.right: parent.right
                    primary: true
                    text: app.a.running ? qsTr("Open again") : qsTr("Open")
                    enabled: !app.busy
                    onClicked: app.open(0)
                }
                Row {
                    visible: app.a.running === true
                    anchors.right: parent.right
                    spacing: 5
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: app.c.square ? 0 : 4; color: app.c.mono ? app.c.text : app.c.ok }
                    Text { text: qsTr("Open now"); color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
        }
        // Its other programs (one app, several entries in Applications)
        Flow {
            visible: app.programs.length > 1
            width: parent.width
            spacing: 6
            Text { height: 26; verticalAlignment: Text.AlignVCenter; text: qsTr("Its programs"); color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(12) }
            Repeater {
                model: app.programs
                delegate: Rectangle {
                    id: prog
                    required property var modelData
                    required property int index
                    height: 26; width: progRow.implicitWidth + 16
                    radius: app.c.square ? 0 : 6
                    color: progMouse.containsMouse ? app.c.hover : app.c.card
                    border.width: 1; border.color: app.c.mono ? app.c.text : app.c.cardBorder
                    Row {
                        id: progRow
                        anchors.centerIn: parent
                        spacing: 6
                        WinIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; source: prog.modelData.iconPath || ""; name: prog.modelData.name || ""; key: app.appId + prog.index }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: prog.modelData.name || ""; color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    MouseArea { id: progMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: app.open(prog.index) }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Open %1").arg(prog.modelData.name || "")
                }
            }
        }
        }
    }

    // ---- what it can see ----
    Card {
        width: parent.width
        CardHead {
            title: qsTr("What it can see")
            sub: qsTr("Its H: drive holds only the folders you turn on; nothing else of yours is there")
            d: "M2 12s3.5-7 10-7 10 7 10 7-3.5 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z"
        }
        Grid {
            id: folderGrid
            x: 14; width: parent.width - 28
            topPadding: 14; bottomPadding: 10
            columns: width > 760 ? 6 : 3
            spacing: 10
            Repeater {
                model: app.folders
                delegate: SeeTile {
                    required property var modelData
                    width: (folderGrid.width - (folderGrid.columns - 1) * folderGrid.spacing) / folderGrid.columns
                    on: app.sees(modelData.key)
                    label: modelData.label
                    d: modelData.d
                    state1: qsTr("As H:\\%1").arg(modelData.key)
                    state0: qsTr("Hidden")
                    onFlipped: app.toggleFolder(modelData.key)
                }
            }
        }
        Row {
            id: wideRow
            x: 14; width: parent.width - 28
            bottomPadding: 14
            spacing: 10
            SeeTile {
                wide: true
                width: (wideRow.width - wideRow.spacing) / 2
                on: app.s.drives !== false
                label: qsTr("Removable drives")
                d: "M8 3h8v6H8z M6 9h12v10a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2z M10 5v2 M14 5v2"
                state1: qsTr("USB sticks and cards show as E:")
                state0: qsTr("Not shown")
                onFlipped: app.set("drives", !on)
            }
            SeeTile {
                wide: true
                width: (wideRow.width - wideRow.spacing) / 2
                on: app.s.network !== false
                label: qsTr("Internet")
                d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.5 3.5 5.5 3.5 9s-1 6.5-3.5 9 M12 3c-2.5 2.5-3.5 5.5-3.5 9s1 6.5 3.5 9"
                state1: qsTr("Through the app firewall, which asks first")
                state0: qsTr("Offline: no network at all")
                onFlipped: app.set("network", !on)
            }
        }
        Text {
            visible: app.a.running === true
            x: 16; width: parent.width - 32
            bottomPadding: 14
            wrapMode: Text.Wrap
            text: qsTr("%1 is open: changes here count from the next time it starts.").arg(app.a.name || "")
            color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    // ---- how it looks ----
    Card {
        width: parent.width
        CardHead { title: qsTr("Look"); sub: qsTr("How its windows look and draw"); d: "M4 5h16v14H4z M4 9h16 M7 7h.01 M9.5 7h.01" }
        // Zirah's frame: before and after
        Item {
            width: parent.width
            height: 112
            Row {
                id: frameArt
                x: 16; anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                WinFrame {
                    width: 104; height: 70; anchors.verticalCenter: parent.verticalCenter
                    zirah: false; title: app.a.name || ""; iconSource: app.a.iconPath || ""; appKey: app.appId
                    kind: "text"; shadow: false
                    opacity: app.s.frame === false ? 1 : 0.5
                }
                Glyph { anchors.verticalCenter: parent.verticalCenter; px: 16; stroke: 2.2; d: "M5 12h14 M13 6l6 6l-6 6"; ink: app.c.muted }
                WinFrame {
                    width: 104; height: 70; anchors.verticalCenter: parent.verticalCenter
                    zirah: true; title: app.a.name || ""; iconSource: app.a.iconPath || ""; appKey: app.appId
                    kind: "text"; shadow: false
                    opacity: app.s.frame === false ? 0.5 : 1
                }
            }
            Column {
                anchors.left: frameArt.right; anchors.leftMargin: 18
                anchors.right: frameToggle.left; anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text { text: qsTr("Zirah frame"); color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: app.s.frame === false ? qsTr("Its windows keep the title bar they came with. Turn on to give them the same one as your other apps.")
                                                : qsTr("Its windows have the same title bar as your other apps. Turn off for a program that draws its own.")
                    color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Toggle {
                id: frameToggle
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Zirah frame")
                checked: app.s.frame !== false
                onToggled: (on) => app.set("frame", on)
            }
            Rectangle { anchors.bottom: parent.bottom; x: 16; width: parent.width - 32; height: 1; color: app.c.divider }
        }
        // Sharp or scaled on high-resolution screens
        Column {
            x: 16; width: parent.width - 32
            topPadding: 14; bottomPadding: 14
            spacing: 10
            Text { text: qsTr("On high-resolution screens"); color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Row {
                width: parent.width
                spacing: 10
                Repeater {
                    model: [{ value: "sharp", label: qsTr("Sharp"), note: qsTr("Crisp, at its own size. On a sharp screen it may look small.") },
                            { value: "scaled", label: qsTr("Scaled"), note: qsTr("Twice as big, a little soft. Best for old programs and games.") }]
                    delegate: PictureChoice {
                        id: scaleChoice
                        required property var modelData
                        width: (parent.width - 10) / 2
                        picked: (app.s.scale || "sharp") === modelData.value
                        label: modelData.label
                        note: modelData.note
                        onChosen: app.set("scale", modelData.value)
                        // A screen, and the window on it at its size
                        Rectangle {
                            anchors.centerIn: parent
                            width: 132; height: 80
                            radius: app.c.square ? 0 : 5
                            color: app.c.mono ? "#FFFFFF" : app.t.dark ? "#0F172A" : "#E2E8F0"
                            border.width: 2; border.color: app.c.mono ? "#000000" : app.t.dark ? "#334155" : "#94A3B8"
                            clip: true
                            readonly property bool big: scaleChoice.modelData.value === "scaled"
                            WinFrame {
                                x: parent.big ? 10 : 34; y: parent.big ? 9 : 22
                                width: parent.big ? 112 : 58; height: parent.big ? 66 : 36
                                title: parent.big ? (app.a.name || "") : ""
                                iconSource: app.a.iconPath || ""; appKey: app.appId
                                kind: app.a.arch === "i386" ? "game" : "text"
                                shadow: false
                                soft: parent.big ? 0.9 : 0
                            }
                        }
                    }
                }
            }
        }
        Rectangle { x: 16; width: parent.width - 32; height: 1; color: app.c.divider }
        // How it draws
        Item {
            width: parent.width
            height: Math.max(64, drawTexts.implicitHeight + 28)
            Column {
                id: drawTexts
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 32 - drawSeg.width - 16
                spacing: 3
                Text { text: qsTr("Graphics"); color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: ({ auto: qsTr("Zirah picks what works best for this program."),
                             fast: qsTr("The graphics card’s newest way of drawing: best for games and 3D."),
                             compatible: qsTr("The older, slower way. Try it when windows stay black or draw wrongly.") })[app.s.graphics || "auto"] || ""
                    color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Segmented {
                id: drawSeg
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                itemHeight: 26; fontSize: 12
                options: [{ label: qsTr("Automatic"), value: "auto" }, { label: qsTr("Fast"), value: "fast" }, { label: qsTr("Most compatible"), value: "compatible" }]
                current: app.s.graphics || "auto"
                onPicked: (v) => app.set("graphics", v)
            }
            Rectangle { anchors.bottom: parent.bottom; x: 16; width: parent.width - 32; height: 1; color: app.c.divider }
        }
        // Which Windows it takes this computer for
        Item {
            width: parent.width
            height: Math.max(64, actsTexts.implicitHeight + 28)
            Column {
                id: actsTexts
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 32 - actsSeg.width - 16
                spacing: 3
                Text { text: qsTr("Acts as"); color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: (app.s.windows || "10") === "10" ? qsTr("Programs see Windows 10. Pick an older one for a program that only starts on the Windows it was made for.")
                                                           : qsTr("Programs see Windows %1, for an old program that only starts on the Windows it was made for.").arg(app.s.windows === "xp" ? "XP" : app.s.windows)
                    color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Segmented {
                id: actsSeg
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                itemHeight: 26; fontSize: 12
                options: [{ label: qsTr("Windows 10"), value: "10" }, { label: qsTr("Windows 7"), value: "7" }, { label: qsTr("Windows XP"), value: "xp" }]
                current: app.s.windows || "10"
                onPicked: (v) => app.set("windows", v)
            }
        }
    }

    // ---- its C: drive ----
    Card {
        width: parent.width
        CardHead { title: qsTr("Its C: drive"); sub: qsTr("Where it keeps its program files, its settings and what it saves for itself"); d: "M4 7h16v10H4z M7 14h.01 M10 14h7" }
        Item {
            width: parent.width
            height: 96
            // The drive, with what's on it
            Item {
                id: drive
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: 96; height: 64
                Rectangle {
                    anchors.fill: parent
                    radius: app.c.square ? 0 : 9
                    color: app.c.mono ? "#FFFFFF" : app.paint.soft
                    border.width: 1.5; border.color: app.c.mono ? "#000000" : app.paint.line
                    Text { x: 12; y: 9; text: "C:"; color: app.c.mono ? "#000000" : app.paint.ink; font.family: app.t.font; font.pixelSize: 20; font.weight: Font.Bold }
                    Rectangle { x: parent.width - 20; y: 16; width: 7; height: 7; radius: app.c.square ? 0 : 3.5; color: app.c.mono ? "#000000" : app.c.ok }
                    Rectangle {
                        x: 12; y: parent.height - 18; width: parent.width - 24; height: 6
                        radius: app.c.square ? 0 : 3
                        color: app.c.mono ? "#FFFFFF" : Paint.alpha(app.c.text, 0.1)
                        border.width: app.c.mono ? 1 : 0; border.color: "#000000"
                        // Its share of all the Windows apps' space
                        Rectangle {
                            readonly property real all: WindowsApps.apps.reduce((n, x) => n + Math.max(0, x.size || 0), 0)
                            width: Math.max(4, parent.width * (all > 0 ? Math.min(1, (app.a.size || 0) / all) : 0)); height: parent.height
                            radius: parent.radius; color: app.c.mono ? "#000000" : app.hue
                        }
                    }
                }
            }
            Column {
                anchors.left: drive.right; anchors.leftMargin: 18
                anchors.right: driveButtons.left; anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text { text: app.a.sizeText ? qsTr("%1 on its drive").arg(app.a.sizeText) : qsTr("Its drive"); color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Only %1 uses it. Your own files stay in your folders, never in here.").arg(app.a.name || "")
                    color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            PushButton {
                id: driveButtons
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 28; fontSize: 12
                text: qsTr("Show in Files")
                onClicked: { const why = WindowsApps.showDrive(app.appId); if (why && app.page.host) app.page.host.toast(why) }
            }
            Rectangle { anchors.bottom: parent.bottom; x: 16; width: parent.width - 32; height: 1; color: app.c.divider }
        }
        // What it did, and its whole locker back as it was on a day before (src/diary)
        Item {
            width: parent.width
            height: Math.max(58, diaryTexts.implicitHeight + 24)
            Column {
                id: diaryTexts
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 32 - diaryButtons.width - 16
                spacing: 2
                Text { text: qsTr("Its diary"); color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("The files it opened and the sites it reached. And its drive, put back as it was on a day before.")
                       color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            Row {
                id: diaryButtons
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                PushButton { implicitHeight: 28; fontSize: 12; text: qsTr("Diary"); onClicked: app.page.host.open("security/diary/windows:" + app.appId) }
                PushButton { implicitHeight: 28; fontSize: 12; text: qsTr("Put it back…"); enabled: !app.busy; onClicked: app.page.host.open("security/diary/windows:" + app.appId + "/back") }
            }
            Rectangle { anchors.bottom: parent.bottom; x: 16; width: parent.width - 32; height: 1; color: app.c.divider }
        }
        // Reset
        Item {
            width: parent.width
            height: Math.max(58, resetTexts.implicitHeight + 24)
            Column {
                id: resetTexts
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 32 - resetButton.width - 16
                spacing: 2
                Text { text: qsTr("Reset its settings"); color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("For when it won’t start or behaves oddly: it starts again as it was when it was added.")
                       color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            PushButton {
                id: resetButton
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 28; fontSize: 12
                text: app.busy && WindowsApps.busyWhat === "reset" ? qsTr("Resetting…") : qsTr("Reset…")
                enabled: !app.busy && !app.a.running
                onClicked: app.askReset()
            }
            Rectangle { anchors.bottom: parent.bottom; x: 16; width: parent.width - 32; height: 1; color: app.c.divider }
        }
        // Remove
        Item {
            width: parent.width
            height: Math.max(58, removeTexts.implicitHeight + 24)
            Column {
                id: removeTexts
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 32 - removeButton.width - 16
                spacing: 2
                Text { text: app.otherPrograms ? qsTr("Remove %1 and %2").arg(app.a.name || "").arg(app.otherPrograms) : qsTr("Remove %1").arg(app.a.name || "")
                       color: app.c.text; font.family: app.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("With its C: drive. No password: it’s yours. You can also drag it from the dock or Applications onto the Trash.")
                       color: app.c.muted; font.family: app.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            PushButton {
                id: removeButton
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 28; fontSize: 12
                danger: true
                text: app.busy && WindowsApps.busyWhat === "remove" ? qsTr("Removing…") : qsTr("Remove…")
                enabled: !app.busy
                onClicked: app.askRemove()
            }
        }
    }
}
