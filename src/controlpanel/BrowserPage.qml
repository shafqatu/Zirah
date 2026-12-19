import QtQuick
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint

// Control Panel › Browser (the canvas board BrowserChoice): the browser links
// open in, and web apps too. Firefox is built in and stays, whatever is
// picked; Chrome, Edge, Brave and Chromium come from Flathub through Ferrix
// Store's helper (ferrix-browser get) and are kept up to date with the other
// apps. Each web app can be moved to another browser on its own; each
// browser keeps its own sign-in. The registry is src/common/browsers.h, the
// model browserlist.h (Browsers). Tiles are made-up letters, never logos.
Column {
    id: page
    property var host
    spacing: 16
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool wide: width >= 760

    Component.onCompleted: {
        Browsers.live = true
        if (Browsers.snapshotSheet !== "" && entry(Browsers.snapshotSheet)) sheet.ask(entry(Browsers.snapshotSheet))
    }
    Component.onDestruction: Browsers.live = false
    Connections {
        target: Browsers
        function onFailed(text) { if (page.host) page.host.toast(text) }
    }

    readonly property var list: Browsers.list || []
    function entry(id) { for (const b of page.list) if (b.id === id) return b; return null }
    readonly property var yoursB: entry(Browsers.yours)
    readonly property var firefoxB: entry("firefox")
    // Picked in Welcome, or here with "Make it my browser when it's ready", and on its way
    readonly property var comingB: {
        const b = Browsers.pending ? entry(Browsers.choice) : null
        if (b && !b.installed) return b
        for (const x of page.list) if (x.makeDefault && !x.installed) return x
        return null
    }
    readonly property bool coming: comingB !== null && ["starting", "waiting", "running", "stopping"].indexOf(comingB.state) >= 0
    // What the preview and the title show
    readonly property var shownB: yoursB || firefoxB
    readonly property var helpers: Browsers.helpers || ({})
    readonly property bool chromiumType: yoursB !== null && yoursB.id !== "firefox"
    readonly property bool helpersShown: chromiumType && helpers.program === true

    // In the order of the design: yours first, then Firefox, then the others as listed
    readonly property var ordered: {
        const all = Browsers.list || []
        const rank = (b) => b.yours ? -1 : all.findIndex((x) => x.id === b.id)
        return all.slice().sort((a, b) => rank(a) - rank(b))
    }

    readonly property var icons: ({
        check: "M5 12.5l4.5 4.5L19 7.5",
        dl: "M12 4v11 M7 10l5 5 5-5 M5 20h14",
        info: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v6 M12 7.5h.01",
        refresh: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4h-4",
        key: "M7.5 12a3.5 3.5 0 1 0 0 7a3.5 3.5 0 1 0 0-7z M10 13.5L20 3.5 M16 7.5l2.5 2.5 M18.5 5l2 2",
        sign: "M15 3h4a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2h-4 M10 17l5-5-5-5 M15 12H3"
    })

    function movedLine(n) {
        if (n === 1) return qsTr("Web apps open there too, except the one you moved.")
        if (n === 2) return qsTr("Web apps open there too, except the two you moved.")
        if (n === 3) return qsTr("Web apps open there too, except the three you moved.")
        if (n > 3) return qsTr("Web apps open there too, except the %1 you moved.").arg(n)
        return qsTr("Web apps open there too.")
    }
    function stayLine(n) {
        if (n === 1) return qsTr("Web apps stay in Firefox, except the one you moved.")
        if (n > 1) return qsTr("Web apps stay in Firefox, except the %1 you moved.").arg(n)
        return qsTr("Web apps stay in Firefox.")
    }
    readonly property string title: {
        if (page.coming) return qsTr("Links open in %1 for now").arg(page.yoursB ? page.yoursB.name : Browsers.otherApp)
        if (!page.yoursB) return qsTr("Links open in %1").arg(Browsers.otherApp)
        return qsTr("Links open in %1").arg(page.yoursB.name)
    }
    readonly property string line: {
        if (page.coming)
            return Browsers.webApps ? qsTr("%1 is on its way from Flathub. It becomes your browser when it’s ready, and your web apps move with it.").arg(page.comingB.name)
                                    : qsTr("%1 is on its way from Flathub. It becomes your browser when it’s ready.").arg(page.comingB.name)
        if (!page.yoursB)
            return qsTr("You chose it in Software › Web pages and links. Web apps open in Firefox, which stays built in.")
        if (page.yoursB.id === "firefox") {
            const others = page.list.filter((b) => b.id !== "firefox" && b.state === "missing").map((b) => b.name)
            return movedLine(Browsers.movedCount) + " " + (others.length ? qsTr("It’s built in; %1 can be added below.").arg(page.joinOr(others)) : qsTr("It’s built in."))
        }
        return (Browsers.webApps ? movedLine(Browsers.movedCount) : stayLine(Browsers.movedCount)) + " " + qsTr("Firefox stays built in, whatever you choose.")
    }
    function joinOr(names) {
        if (names.length <= 1) return names.join("")
        return qsTr("%1 or %2").arg(names.slice(0, -1).join(", ")).arg(names[names.length - 1])
    }

    function sub(b) {
        const getting = ["starting", "waiting", "running", "stopping"].indexOf(b.state) >= 0
        if (b.state === "builtin") return b.yours ? qsTr("In use · built in") : qsTr("Built in")
        if (b.state === "installed") return b.yours ? qsTr("In use · %1 MB on disk").arg(b.diskMB) : qsTr("Installed · %1 MB on disk").arg(b.diskMB)
        if (b.state === "notforchip") return Browsers.arch === "aarch64" ? qsTr("Not made for ARM computers") : qsTr("Not made for this computer’s kind of chip")
        if (b.state === "starting") return qsTr("Getting %1 · starting").arg(b.name)
        if (b.state === "waiting") return qsTr("Getting %1 · waiting for another app to finish").arg(b.name)
        if (b.state === "running") return qsTr("Getting %1 · %2 of %3 MB").arg(b.name).arg(b.doneMB).arg(b.totalMB)
        if (b.state === "stopping") return qsTr("Stopping…")
        if (b.state === "failed") return b.error !== "" ? qsTr("Couldn’t get it: %1").arg(b.error) : qsTr("Couldn’t get it")
        if (Browsers.pending && Browsers.choice === b.id) return qsTr("Your pick · not downloaded yet")
        return b.x86Only ? qsTr("Not installed · Intel and AMD only") : qsTr("Not installed")
    }

    // ---- the top: where links open, a browser window with its tile
    PageHero {
        id: hero
        width: parent.width
        height: Math.ceil(implicitHeight)
        hue: "#2563EB"
        padding: 20
        Row {
            width: parent.width
            spacing: 22
            Column {
                width: parent.width - (preview.visible ? preview.width + 22 : 0)
                spacing: 8
                Text {
                    text: qsTr("YOUR BROWSER")
                    color: page.c.mono ? page.c.text : hero.p.ink
                    font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: page.title
                    color: hero.text
                    font.family: page.c.mono || !page.t.brandFont ? page.t.font : page.t.brandFont
                    font.pixelSize: Theme.fs(26); font.weight: Font.Bold
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: page.line
                    color: hero.muted
                    lineHeight: 1.15
                    font.family: page.t.font; font.pixelSize: Theme.fs(13.5)
                }
                Flow {
                    width: parent.width
                    spacing: 8
                    topPadding: 4
                    readonly property bool firefox: page.shownB !== null && page.shownB.id === "firefox"
                    visible: firefox || page.chromiumType
                    HeroChip { visible: parent.firefox || page.helpers.passwords === true; text: qsTr("Ferrix Passwords fills in") }
                    HeroChip { visible: parent.firefox || page.helpers.downloads === true; text: qsTr("Big downloads go to Ferrix Downloads") }
                }
            }
            // A browser window, and which browser it is (Mono: with a hard shadow)
            Item {
                id: preview
                visible: page.width >= 560 && page.shownB !== null
                width: 223; height: 131
                Accessible.role: Accessible.Graphic
                Accessible.name: page.shownB ? qsTr("A web page, opening in %1").arg(page.shownB.name) : ""
                Rectangle {
                    visible: page.c.mono
                    x: 3; y: 3; width: 220; height: 128
                    color: page.c.text
                }
                Rectangle {
                    width: 220; height: 128
                    radius: page.c.square ? 0 : 8
                    color: page.c.mono ? page.c.bg : "#FFFFFF"
                    clip: true
                    Rectangle {
                        width: parent.width; height: 22
                        color: page.c.mono ? page.c.bg : "#F1F5F9"
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.mono ? page.c.text : Paint.alpha("#0F172A", 0.1) }
                        Row {
                            x: 8; anchors.verticalCenter: parent.verticalCenter
                            spacing: 5
                            Repeater { model: 2; delegate: Rectangle { width: 7; height: 7; radius: page.c.square ? 0 : 3.5; color: page.c.mono ? page.c.text : "#CBD5E1" } }
                        }
                        Rectangle {
                            x: 36; width: parent.width - 44; height: 12
                            anchors.verticalCenter: parent.verticalCenter
                            radius: page.c.square ? 0 : 6
                            color: page.c.mono ? page.c.bg : "#E2E8F0"
                            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        }
                    }
                    Column {
                        x: 12; y: 34
                        width: parent.width - 24
                        spacing: 7
                        Rectangle { width: parent.width * 0.6; height: 9; radius: page.c.square ? 0 : 4; color: page.c.mono ? page.c.text : "#CBD5E1" }
                        Rectangle { width: parent.width * 0.9; height: 7; radius: page.c.square ? 0 : 4; color: page.c.mono ? page.c.bg : "#E2E8F0"; border.width: page.c.mono ? 1 : 0; border.color: page.c.text }
                        Rectangle { width: parent.width * 0.8; height: 7; radius: page.c.square ? 0 : 4; color: page.c.mono ? page.c.bg : "#E2E8F0"; border.width: page.c.mono ? 1 : 0; border.color: page.c.text }
                        Row {
                            topPadding: 4
                            spacing: 6
                            BrowserTile { size: 22; letter: page.shownB ? page.shownB.letter : ""; hue: page.shownB ? page.shownB.color : "#475569" }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 2
                                text: page.shownB ? qsTr("Opens in %1").arg(page.shownB.name) : ""
                                color: page.c.mono ? page.c.text : "#0F172A"
                                font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                            }
                        }
                    }
                    // Its edge, over what's inside
                    Rectangle {
                        anchors.fill: parent
                        radius: parent.radius
                        color: "transparent"
                        border.width: page.c.mono ? 2 : 1
                        border.color: page.c.mono ? page.c.text : Paint.alpha("#0F172A", 0.15)
                    }
                }
            }
        }
    }

    // ---- the browsers, and where web apps open
    Grid {
        width: parent.width
        columns: page.wide ? 2 : 1
        columnSpacing: 16
        rowSpacing: 16
        readonly property real leftW: page.wide ? Math.floor((width - 16) * 1.05 / 2.05) : width
        readonly property real rightW: page.wide ? width - 16 - leftW : width

        Card {
            id: browsersCard
            width: parent.leftW
            Item {
                width: parent.width; height: 46
                Text {
                    id: browsersHead
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Browsers")
                    color: page.c.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                }
                Text {
                    anchors.left: browsersHead.right; anchors.leftMargin: 12
                    anchors.right: parent.right; anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideRight
                    text: qsTr("From Flathub, kept up to date by Ferrix Store")
                    color: page.c.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
            // By number, so a download's progress updates the rows instead of making them
            // again (a Stop pressed while they're made again never clicks)
            Repeater {
                model: page.ordered.length
                delegate: Item {
                    id: row
                    required property int index
                    readonly property var b: page.ordered[index] || ({})
                    readonly property bool getting: ["starting", "waiting", "running", "stopping"].indexOf(b.state) >= 0
                    readonly property bool off: b.state === "notforchip"
                    width: browsersCard.width
                    height: Math.max(56, textCol.implicitHeight + 20)
                    Rectangle { width: parent.width; height: 1; color: page.c.divider }
                    BrowserTile {
                        x: 14; anchors.verticalCenter: parent.verticalCenter
                        size: 32; letter: row.b.letter; hue: row.b.color
                        opacity: row.off ? 0.5 : 1
                    }
                    Column {
                        id: textCol
                        x: 58
                        width: right.x - x - 12
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        opacity: row.off ? 0.5 : 1
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: row.b.name
                            color: page.c.text
                            font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            text: page.sub(row.b)
                            color: row.b.state === "failed" ? page.c.bad : page.c.muted
                            font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        // How far the download is
                        Item {
                            visible: row.getting
                            width: parent.width; height: 11
                            Rectangle {
                                y: 4; width: parent.width; height: 6
                                radius: page.c.square ? 0 : 3
                                color: page.c.tOff
                                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                Rectangle {
                                    width: Math.max(page.c.square ? 0 : 6, parent.width * row.b.progress)
                                    height: parent.height; radius: parent.radius
                                    color: page.c.mono ? page.c.text : page.c.accent
                                    visible: row.b.state !== "starting" && row.b.state !== "waiting" || row.b.progress > 0
                                }
                            }
                        }
                    }
                    Item {
                        id: right
                        anchors.right: parent.right; anchors.rightMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        width: rightRow.implicitWidth; height: 30
                        Row {
                            id: rightRow
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            NetPill {
                                visible: row.b.yours
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Your browser"); tone: "ok"; fontSize: 11.5
                            }
                            PushButton {
                                visible: !row.b.yours && (row.b.state === "builtin" || row.b.state === "installed")
                                text: qsTr("Use")
                                fontSize: 12.5
                                onClicked: if (Browsers.use(row.b.id) && page.host) page.host.toast(qsTr("Links open in %1 now.").arg(row.b.name))
                            }
                            PushButton {
                                visible: row.b.state === "missing" || row.b.state === "failed"
                                icon: page.icons.dl
                                text: row.b.state === "failed" ? qsTr("Try again") : qsTr("Get · %1 MB").arg(row.b.downloadMB)
                                fontSize: 12.5
                                onClicked: sheet.ask(row.b)
                            }
                            PushButton {
                                visible: row.getting
                                enabled: row.b.state !== "stopping"
                                text: qsTr("Stop")
                                fontSize: 12.5
                                onClicked: Browsers.stop(row.b.id)
                            }
                        }
                    }
                }
            }
        }

        Card {
            id: appsCard
            width: parent.rightW
            Item {
                width: parent.width; height: 46
                Text {
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - seg.width - 40; elide: Text.ElideRight
                    text: qsTr("Web apps open in")
                    color: page.c.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                }
                Segmented {
                    id: seg
                    anchors.right: parent.right; anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    itemHeight: 26
                    fontSize: 12.5
                    options: [{ value: "yours", label: qsTr("Your browser") }, { value: "firefox", label: "Firefox" }]
                    current: Browsers.webApps ? "yours" : "firefox"
                    onPicked: (v) => Browsers.setWebApps(v === "yours")
                }
            }
            Repeater {
                model: (Browsers.sites || []).length
                delegate: Item {
                    id: app
                    required property int index
                    readonly property var s: Browsers.sites[index] || ({})
                    width: appsCard.width
                    height: 46
                    Rectangle { width: parent.width; height: 1; color: page.c.divider }
                    Item {
                        id: appIcon
                        x: 14; anchors.verticalCenter: parent.verticalCenter
                        width: 28; height: 28
                        Image {
                            anchors.fill: parent
                            visible: app.s.icon !== ""
                            source: app.s.icon !== "" ? "file://" + app.s.icon : ""
                            sourceSize: Qt.size(56, 56)
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                        }
                        BrowserTile {
                            visible: app.s.icon === ""
                            size: 28; letter: app.s.letter; hue: page.siteHue(app.s.id)
                        }
                    }
                    Text {
                        id: appName
                        anchors.left: appIcon.right; anchors.leftMargin: 12
                        anchors.right: movedTag.visible ? movedTag.left : picker.left; anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideRight
                        text: app.s.name
                        color: page.c.text
                        font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Medium
                    }
                    NetPill {
                        id: movedTag
                        visible: app.s.moved === true
                        anchors.right: picker.left; anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Moved by you"); fontSize: 11
                    }
                    TextMetrics { id: pickerText; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); text: picker.text }
                    Dropdown {
                        id: picker
                        anchors.right: parent.right; anchors.rightMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(Math.ceil(pickerText.advanceWidth) + 42, Math.max(appsCard.width * 0.5, appsCard.width - 170))
                        fontSize: 12.5
                        menu: page.host ? page.host.menu : null
                        options: { Browsers.list; return page.optionsFor(app.s.id) }
                        current: app.s.browser
                        onPicked: (v) => page.move(app.s, v)
                    }
                }
            }
            // None on yet
            Item {
                visible: (Browsers.sites || []).length === 0
                width: parent.width; height: 64
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
                Text {
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - webAppsBtn.width - 40
                    wrapMode: Text.Wrap
                    text: qsTr("No web apps are on yet. Netflix, Teams, WhatsApp and the others are in Web Apps.")
                    color: page.c.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                PushButton {
                    id: webAppsBtn
                    anchors.right: parent.right; anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Web Apps…"); fontSize: 12.5
                    onClicked: if (page.host) page.host.open("webapps")
                }
            }
            // Moving one means signing in again
            Item {
                visible: (Browsers.sites || []).length > 0
                width: parent.width; height: signText.implicitHeight + 20
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
                PathIcon {
                    x: 14; y: 11
                    size: 15; color: page.c.muted
                    path: page.icons.sign
                }
                Text {
                    id: signText
                    x: 38; y: 10
                    width: parent.width - 52
                    wrapMode: Text.Wrap
                    text: qsTr("Each browser keeps its own sign-in, so an app you move asks you to sign in once more there.")
                    color: page.c.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
    }

    // ---- Ferrix's helpers in a browser from Flathub (ferrix-browser-helpers)
    Card {
        visible: page.helpersShown
        width: parent.width
        padding: 0
        Item {
            width: parent.width; height: 44
            Text {
                id: helpersHead
                x: 16; anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                text: page.yoursB ? qsTr("Ferrix helpers in %1").arg(page.yoursB.name) : ""
                color: page.c.text
                font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
            }
            Text {
                anchors.left: helpersHead.right; anchors.leftMargin: 12
                anchors.right: parent.right; anchors.rightMargin: 16
                anchors.baseline: helpersHead.baseline
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
                text: page.helpers.known === true && page.helpers.available === false
                      ? qsTr("Not ready in %1 yet").arg(page.yoursB ? page.yoursB.name : "")
                      : qsTr("Added with the browser; they stay on this computer")
                color: page.c.muted
                font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
        Item {
            width: parent.width; height: 70
            readonly property bool ready: page.helpers.known === true && page.helpers.available !== false && page.helpers.busy !== true
            Row {
                x: 16; y: 12
                width: parent.width - 32
                spacing: 24
                Helper {
                    width: (parent.width - 24) / 2
                    icon: page.icons.key
                    name: qsTr("Ferrix Passwords"); detail: qsTr("Fills sign-ins and passkeys")
                    on: page.helpers.passwords === true
                    enabled: parent.parent.ready
                    onToggled: (v) => Browsers.setHelper("passwords", v)
                }
                Helper {
                    width: (parent.width - 24) / 2
                    icon: page.icons.dl
                    name: qsTr("Ferrix Downloads"); detail: qsTr("Takes over files over 20 MB")
                    on: page.helpers.downloads === true
                    enabled: parent.parent.ready
                    onToggled: (v) => Browsers.setHelper("downloads", v)
                }
            }
        }
    }

    // A web app's letter tile colour (as Web Apps' tiles have it)
    function siteHue(id) {
        const hues = ["#0F766E", "#B45309", "#6D28D9", "#BE185D", "#475569", "#047857", "#4F46E5", "#0369A1", "#C2410C", "#1D4ED8"]
        let h = 0
        for (let i = 0; i < id.length; ++i) h = (h * 31 + id.charCodeAt(i)) % 9973
        return hues[h % hues.length]
    }
    function optionsFor(siteId) {
        return Browsers.hostsFor(siteId).map((h) => ({ value: h.id, label: h.yours ? qsTr("%1 (your browser)").arg(h.name) : h.name }))
    }
    function move(s, to) {
        if (to === s.browser) return
        Browsers.moveApp(s.id, to)
        const b = entry(to)
        if (page.host && b) page.host.toast(qsTr("%1 opens in %2 from now on. Sign in once more there: each browser keeps its own sign-in.").arg(s.name).arg(b.name))
    }

    component HeroChip: Rectangle {
        id: chip
        property string text
        implicitWidth: chipRow.implicitWidth + 20
        implicitHeight: 26
        radius: page.c.square ? 0 : 13
        color: page.c.mono ? page.c.bg : page.c.card
        border.width: 1
        border.color: page.c.mono ? page.c.text : page.c.cardBorder
        Row {
            id: chipRow
            anchors.centerIn: parent
            spacing: 6
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.4; color: page.c.mono ? page.c.text : page.c.ok; path: page.icons.check }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: chip.text
                color: page.c.text
                font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }

    component Helper: Item {
        id: hp
        property string icon
        property string name
        property string detail
        property bool on: false
        property bool enabled: true
        signal toggled(bool v)
        height: 40
        Rectangle {
            id: hpIcon
            width: 34; height: 34
            anchors.verticalCenter: parent.verticalCenter
            radius: page.c.square ? 0 : 9
            readonly property var hue: Paint.hue(page.c.accent, page.t, page.c)
            color: page.c.mono ? page.c.bg : hue.soft
            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
            PathIcon { anchors.centerIn: parent; size: 18; color: page.c.mono ? page.c.text : page.c.accent; path: hp.icon }
        }
        Column {
            anchors.left: hpIcon.right; anchors.leftMargin: 12
            anchors.right: hpSwitch.left; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text { width: parent.width; elide: Text.ElideRight; text: hp.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Text { width: parent.width; elide: Text.ElideRight; text: hp.detail; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
        }
        Toggle {
            id: hpSwitch
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            name: hp.name
            checked: hp.on
            enabled: hp.enabled
            onToggled: (v) => hp.toggled(v)
        }
    }

    // ---- "Get Edge?"
    NetSheet {
        id: sheet
        host: page.host
        cardWidth: 500
        property var b: null
        property bool makeIt: true
        function ask(x) {
            b = x
            makeIt = true
            open = true
        }
        readonly property string infoLine: {
            if (!b) return ""
            if (b.packaging === "maker") return qsTr("Packaged and checked by %1 itself on Flathub; %1’s terms apply.").arg(b.maker)
            if (b.packaging === "open") return qsTr("The open-source browser Chrome is built on, packaged by volunteers on Flathub. It can’t play protected video, so Netflix and the like stay in Firefox.")
            return qsTr("Packaged by volunteers on Flathub. It fetches %1 from %2, whose terms apply; Ferrix doesn’t check what %1 sends.").arg(b.name).arg(b.maker)
        }

        Row {
            spacing: 14
            BrowserTile { size: 48; letter: sheet.b ? sheet.b.letter : ""; hue: sheet.b ? sheet.b.color : "#475569" }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    text: sheet.b ? qsTr("Get %1?").arg(sheet.b.name) : ""
                    color: page.c.text
                    font.family: page.c.mono || !page.t.brandFont ? page.t.font : page.t.brandFont
                    font.pixelSize: Theme.fs(18); font.weight: Font.Bold
                }
                Text {
                    text: qsTr("From Flathub, into Ferrix Store’s apps")
                    color: page.c.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(13)
                }
            }
        }
        Column {
            width: parent.width
            spacing: 8
            SheetLine {
                icon: page.icons.dl
                text: !sheet.b ? ""
                    : sheet.b.sharedMB > 0 ? qsTr("<b>%1 MB</b> to download, %2 MB on the disk; the first time, about %3\u00a0MB more for parts that apps from Flathub share").arg(sheet.b.downloadMB).arg(sheet.b.diskMB).arg(sheet.b.sharedMB)
                    : qsTr("<b>%1 MB</b> to download, %2 MB on the disk").arg(sheet.b.downloadMB).arg(sheet.b.diskMB)
            }
            SheetLine { icon: page.icons.info; text: sheet.infoLine }
            SheetLine { icon: page.icons.refresh; text: qsTr("Kept up to date with your other apps, in Ferrix Store.") }
        }
        Row {
            spacing: 10
            Toggle {
                id: makeSwitch
                anchors.verticalCenter: parent.verticalCenter
                name: makeLabel.text
                checked: sheet.makeIt
                onToggled: (v) => sheet.makeIt = v
            }
            Text {
                id: makeLabel
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Make it my browser when it’s ready")
                color: page.c.text
                font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                MouseArea { anchors.fill: parent; onClicked: sheet.makeIt = !sheet.makeIt }
            }
        }
        Item {
            width: parent.width; height: 32
            Row {
                anchors.right: parent.right
                spacing: 10
                PushButton { text: qsTr("Cancel"); onClicked: sheet.close() }
                PushButton {
                    primary: true
                    text: sheet.b ? qsTr("Get %1").arg(sheet.b.name) : ""
                    onClicked: {
                        Browsers.get(sheet.b.id, sheet.makeIt)
                        sheet.close()
                    }
                }
            }
        }
    }

    component SheetLine: Item {
        id: sl
        property string icon
        property string text
        width: parent ? parent.width : 0
        height: slText.implicitHeight
        PathIcon { y: 1; size: 16; color: page.c.muted; path: sl.icon }
        Text {
            id: slText
            x: 26; width: parent.width - 26
            wrapMode: Text.Wrap
            textFormat: Text.StyledText
            text: sl.text
            color: page.c.text
            lineHeight: 1.1
            font.family: page.t.font; font.pixelSize: Theme.fs(13)
        }
    }
}
