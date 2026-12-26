import QtQuick
import Zirah.Ui
import Zirah.Shell

// The Lend sheet (the board LendStart, steps Lend sheet, Partner and Others):
// who's borrowing it (A friend, A child, Partner, Others), their name, for how
// long, what they get and what stays yours, then your password and "Lend it
// now". Nothing happens before that: Cancel leaves everything as it was.
Item {
    id: sheet
    property ContextMenu menu: null
    property real maxHeight: 800
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property real pad: 22
    readonly property real inner: width - 2 * pad
    implicitHeight: Math.min(maxHeight, body.implicitHeight + 40)
    height: implicitHeight
    focus: true
    Keys.onEscapePressed: LendDesk.closeFace()

    // ---- what is picked ----
    property string kind: "friend"
    property string until: "hour"           // hour, today, back
    property bool fWifi: true
    property bool fInternetOnly: true
    property bool fInstalls: true
    property bool cWifi: true
    property var sites: [{ site: "wikipedia.org", on: true }, { site: "khanacademy.org", on: true },
                         { site: "scratch.mit.edu", on: true }, { site: "duolingo.com", on: false }]
    property bool pKeep: true
    property bool pHome: true
    property bool pShare: true
    property string sharePath: LendDesk.folders.length > 0 ? LendDesk.folders[0].path : ""
    property string preset: "repair"
    property bool oInternet: true
    property bool oHome: false
    property bool oWifi: false
    property bool oInstalls: true
    property bool oTests: true
    // (driver add-ons and firmware: only an administrator owner can allow them; zirah-lendd refuses them otherwise)
    readonly property bool admin: Shell.isAdmin
    property bool oAddons: admin
    property bool oFirmware: admin

    readonly property string who: nameField.text.trim()
    readonly property string wifiName: Shell.network.ssid || ""
    readonly property int siteCount: sites.filter(s => s.on).length
    // Partner lent to again: their kept desktop, found by the name
    readonly property var keptOne: {
        const n = who.toLowerCase()
        if (n === "") return null
        let best = null
        for (const k of Lend.kept) if (String(k.name || "").toLowerCase() === n && (!best || (k.since || 0) > (best.since || 0))) best = k
        return best
    }
    readonly property string shareName: {
        for (const f of LendDesk.folders) if (f.path === sharePath) return f.name
        return ""
    }
    property double now: Date.now()
    Timer { interval: 20000; repeat: true; running: sheet.visible; onTriggered: sheet.now = Date.now() }

    function pickKind(k) {
        if (kind === k) return
        kind = k
        until = k === "partner" || k === "others" ? "back" : "hour"
        Lend.clearProblem()
    }
    function pickPreset(p) {
        preset = p
        if (p === "repair") {
            oInternet = true; oHome = false; oWifi = false; oInstalls = true
            oTests = true; oAddons = admin; oFirmware = admin
        } else {
            oTests = false; oAddons = false; oFirmware = false
        }
    }
    function untilTime() {
        const n = new Date(now)
        if (until === "hour") return Math.floor(now / 1000) + 3600
        if (until === "today") return Math.floor(new Date(n.getFullYear(), n.getMonth(), n.getDate() + 1).getTime() / 1000)
        return 0
    }
    function addSite(text) {
        let s = String(text || "").trim().toLowerCase().replace(/^[a-z]+:\/\//, "").replace(/^www\./, "")
        s = s.split("/")[0].split("?")[0].split(":")[0]
        if (!/^[a-z0-9-]+(\.[a-z0-9-]+)+$/.test(s)) return false
        if (sites.some(x => x.site === s)) { sites = sites.map(x => x.site === s ? { site: s, on: true } : x); return true }
        if (sites.length >= 12) return false
        sites = sites.concat([{ site: s, on: true }])
        return true
    }
    function plan() {
        const p = { kind: kind, name: who, until: untilTime(), preset: "", note: "" }
        if (kind === "friend") Object.assign(p, { internet: true, homeDevices: !fInternetOnly, wifi: fWifi, installs: fInstalls })
        else if (kind === "child") Object.assign(p, { internet: true, homeDevices: false, wifi: cWifi, installs: false,
                                                      sites: sites.filter(s => s.on).map(s => s.site) })
        else if (kind === "partner") Object.assign(p, { internet: true, homeDevices: pHome, wifi: true, installs: true, keep: pKeep,
                                                        keptId: pKeep && keptOne ? String(keptOne.id) : "", share: pShare ? sharePath : "" })
        else Object.assign(p, { preset: preset, internet: oInternet, homeDevices: oHome, wifi: oWifi, installs: oInstalls,
                                tests: oTests, addons: oAddons && admin, firmware: oFirmware && admin, note: noteField.text.trim() })
        return p
    }
    readonly property bool ready: who !== "" && password.text !== "" && !Lend.busy
                                  && (kind !== "child" || siteCount > 0) && (kind !== "partner" || !pShare || sharePath !== "")
    function lendNow() {
        if (!ready) return
        const pw = password.text
        password.text = ""
        LendDesk.lend(plan(), pw)
    }
    // Back from a refusal (the password, a check): the password again
    Connections {
        target: LendDesk
        function onFaceChanged() {
            if (LendDesk.face !== "sheet") return
            password.text = ""
            Qt.callLater(() => (sheet.who === "" ? nameField : password).input.forceActiveFocus())
        }
    }
    Component.onCompleted: {
        const k = LendDesk.plan.kind
        if (k === "child" || k === "partner" || k === "others") pickKind(k)
        // (search's "repair": Others, from the Repair shop preset)
        if (k === "others" && LendDesk.plan.preset === "repair") pickPreset("repair")
        if (LendDesk.plan.name) nameField.text = LendDesk.plan.name
        Qt.callLater(() => nameField.input.forceActiveFocus())
    }

    // ---- the parts ----
    component Label: Text {
        color: Theme.c.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
        font.letterSpacing: 0.77; font.capitalization: Font.AllUppercase
        elide: Text.ElideRight
    }
    component Radio: Rectangle {
        property bool on: false
        width: 16; height: 16
        radius: LendLook.square ? 0 : 8
        color: Theme.c.fieldBg
        border.width: on ? 5 : 1.5
        border.color: on ? (LendLook.mono ? LendLook.pen : Theme.c.accent) : Theme.c.fieldBorder
    }
    component KindCard: LendChoice {
        id: kc
        property string title: ""
        property string sub: ""
        property var art: []
        property bool doctor: false
        property string chip: ""
        property string chipIcon: ""
        readonly property real contentH: kcol.implicitHeight + 24
        name: title
        Column {
            id: kcol
            width: parent.width
            spacing: 8
            Row {
                height: 38
                spacing: 6
                DoctorIcon { visible: kc.doctor; size: 32; anchors.verticalCenter: parent.verticalCenter }
                Repeater {
                    model: kc.art
                    delegate: FxIcon { required property var modelData; size: 32; iconId: modelData; anchors.verticalCenter: parent.verticalCenter }
                }
                LendPill { visible: kc.chip !== ""; text: kc.chip; icon: kc.chipIcon; tone: "info"; anchors.verticalCenter: parent.verticalCenter }
            }
            Row {
                spacing: 8
                Radio { on: kc.picked; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: kc.title
                    color: Theme.c.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold
                }
            }
            Text {
                width: parent.width
                text: kc.sub
                wrapMode: Text.Wrap
                lineHeight: 1.12
                color: Theme.c.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }
    component TimeCard: LendChoice {
        id: tc
        property string title: ""
        property string sub: ""
        property string icon: ""
        padX: 11; padY: 9
        height: 52
        name: title
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 11
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 30; height: 30
                radius: LendLook.square ? 0 : 15
                color: LendLook.soft
                border.width: LendLook.mono ? 1 : 0; border.color: LendLook.pen
                PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 2; color: LendLook.ink; path: tc.icon }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text {
                    text: tc.title
                    color: Theme.c.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
                }
                Text {
                    text: tc.sub
                    color: Theme.c.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
    }
    component AppStrip: Row {
        property var apps: []
        spacing: 6
        Repeater {
            model: parent.apps
            delegate: FxIcon { required property var modelData; size: 30; iconId: modelData }
        }
    }
    component Line: Row {
        property string icon: ""
        property string text: ""
        property real room: 300
        spacing: 8
        PathIcon { size: 14; lineWidth: 2; color: Theme.c.muted; path: parent.icon; anchors.verticalCenter: parent.verticalCenter }
        Text {
            width: parent.room - 22
            text: parent.text
            wrapMode: Text.Wrap
            color: Theme.c.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    Glass { anchors.fill: parent; kind: "menu"; radius: LendLook.sheetRadius }

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: body.implicitHeight + 40
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        clip: interactive

        Column {
            id: body
            x: sheet.pad; y: 18
            width: sheet.inner
            spacing: 14

            // Lend this computer
            Item {
                width: parent.width
                height: Math.max(44, head.implicitHeight)
                LendKeyBadge { id: badge; size: 44 }
                Column {
                    id: head
                    x: badge.width + 14
                    width: parent.width - x - 40
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3
                    Text {
                        text: qsTr("Lend this computer")
                        color: Theme.c.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width
                        text: qsTr("They get a desktop of their own. Your things stay locked away until you take it back.")
                        wrapMode: Text.Wrap
                        color: Theme.c.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                    }
                }
                Rectangle {
                    id: closeButton
                    anchors.right: parent.right
                    anchors.top: parent.top
                    width: 28; height: 28
                    radius: LendLook.square ? 0 : 14
                    color: closeMouse.containsMouse ? Theme.c.hover : "transparent"
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Cancel")
                    PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.2; color: Theme.c.muted; path: LendLook.xPath }
                    MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: LendDesk.closeFace() }
                    HoverTip { target: closeButton; hovered: closeMouse.containsMouse; text: qsTr("Cancel") + " (Esc)" }
                }
            }

            // Who's borrowing it?
            Column {
                width: parent.width
                spacing: 8
                Label { text: qsTr("Who’s borrowing it?") }
                Row {
                    id: kinds
                    width: parent.width
                    spacing: 10
                    readonly property real each: (width - 3 * spacing) / 4
                    readonly property real tallest: Math.max(k1.contentH, k2.contentH, k3.contentH, k4.contentH)
                    KindCard {
                        id: k1
                        width: kinds.each; height: kinds.tallest
                        picked: sheet.kind === "friend"
                        title: qsTr("A friend")
                        sub: qsTr("The internet, a fresh browser, Office and a folder of their own.")
                        art: ["webapps", "office", "files", "pictures"]
                        onClicked: sheet.pickKind("friend")
                    }
                    KindCard {
                        id: k2
                        width: kinds.each; height: kinds.tallest
                        picked: sheet.kind === "child"
                        title: qsTr("A child")
                        sub: qsTr("Only the sites you tick. Nothing installed. The time left shown big.")
                        art: ["notes", "calculator"]
                        chip: sheet.siteCount === 1 ? qsTr("1 site") : qsTr("%1 sites").arg(sheet.siteCount)
                        chipIcon: LendLook.checkPath
                        onClicked: sheet.pickKind("child")
                    }
                    KindCard {
                        id: k3
                        width: kinds.each; height: kinds.tallest
                        picked: sheet.kind === "partner"
                        title: qsTr("Partner")
                        sub: qsTr("Their own desktop, kept for next time. Your home devices. A folder of yours to look at.")
                        art: ["pictures", "audioplayer"]
                        chip: qsTr("Kept")
                        chipIcon: LendLook.homePath
                        onClicked: sheet.pickKind("partner")
                    }
                    KindCard {
                        id: k4
                        width: kinds.each; height: kinds.tallest
                        picked: sheet.kind === "others"
                        title: qsTr("Others")
                        sub: qsTr("You pick the switches. Starts from a preset, such as Repair shop.")
                        doctor: true
                        art: ["hardware"]
                        chip: qsTr("Presets")
                        chipIcon: LendLook.layersPath
                        onClicked: sheet.pickKind("others")
                    }
                }
            }

            // Their name, for how long?
            Row {
                width: parent.width
                spacing: 16
                Column {
                    width: 220
                    anchors.bottom: parent.bottom
                    spacing: 8
                    Label { text: qsTr("Their name") }
                    Field {
                        id: nameField
                        width: 220
                        name: qsTr("Their name")
                        Component.onCompleted: input.maximumLength = 40
                        onAccepted: password.input.forceActiveFocus()
                    }
                }
                Column {
                    id: times
                    width: parent.width - 236
                    spacing: 8
                    Label { text: qsTr("For how long?") }
                    Row {
                        width: parent.width
                        spacing: 10
                        readonly property real each: (width - 2 * spacing) / 3
                        TimeCard {
                            width: parent.each
                            picked: sheet.until === "hour"
                            title: qsTr("An hour")
                            sub: qsTr("until %1", "a time of day: until 14:00").arg(Lend.timeText(Math.floor(sheet.now / 1000) + 3600))
                            icon: LendLook.hourglassPath
                            onClicked: sheet.until = "hour"
                        }
                        TimeCard {
                            width: parent.each
                            picked: sheet.until === "today"
                            title: qsTr("Today")
                            sub: qsTr("until midnight")
                            icon: LendLook.sunPath
                            onClicked: sheet.until = "today"
                        }
                        TimeCard {
                            width: parent.each
                            picked: sheet.until === "back"
                            title: qsTr("Until I take it back")
                            sub: qsTr("no end time")
                            icon: LendLook.keyPath
                            onClicked: sheet.until = "back"
                        }
                    }
                }
            }

            // What they get, what stays yours
            Row {
                width: parent.width
                spacing: 14
                readonly property real tall: Math.max(gets.implicitHeight, stays.implicitHeight)
                LendCard {
                    id: gets
                    width: parent.width - 374
                    height: parent.tall
                    spacing: 9
                    Item {
                        width: parent.width
                        height: 16
                        Label {
                            width: parent.width - own.implicitWidth - 12
                            text: sheet.kind === "others" && sheet.preset === "repair" ? qsTr("What the shop gets")
                                : sheet.who !== "" ? qsTr("What %1 gets").arg(sheet.who) : qsTr("What they get")
                        }
                        Text {
                            id: own
                            anchors.right: parent.right
                            text: qsTr("An account of their own")
                            color: Theme.c.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }

                    // A friend
                    Column {
                        visible: sheet.kind === "friend"
                        width: parent.width
                        spacing: 0
                        AppStrip { apps: ["webapps", "office", "files", "pictures", "videoplayer", "audioplayer", "notes", "calculator", "camera", "weather"]; bottomPadding: 8 }
                        LendOption {
                            width: parent.width
                            title: sheet.wifiName !== "" ? qsTr("Use my Wi-Fi “%1”").arg(sheet.wifiName) : qsTr("Use my Wi-Fi")
                            sub: sheet.who !== "" ? qsTr("%1 can join it without seeing its password").arg(sheet.who) : qsTr("They can join it without seeing its password")
                            checked: sheet.fWifi
                            onToggled: (on) => sheet.fWifi = on
                        }
                        LendOption {
                            width: parent.width
                            title: qsTr("The internet only")
                            sub: qsTr("Not your printer, TV or other devices")
                            checked: sheet.fInternetOnly
                            onToggled: (on) => sheet.fInternetOnly = on
                        }
                        LendOption {
                            width: parent.width
                            title: qsTr("Apps they install go with them")
                            sub: sheet.who !== "" ? qsTr("Into %1’s space only").arg(sheet.who) : qsTr("Into their space only")
                            checked: sheet.fInstalls
                            onToggled: (on) => sheet.fInstalls = on
                        }
                    }

                    // A child: the sites to tick, nothing installed, the time shown big
                    Column {
                        visible: sheet.kind === "child"
                        width: parent.width
                        spacing: 0
                        AppStrip { apps: ["webapps", "notes", "calculator", "pictures", "camera", "clocks"]; bottomPadding: 8 }
                        Rectangle { width: parent.width; height: 1; color: Theme.c.divider }
                        Column {
                            width: parent.width
                            topPadding: 7; bottomPadding: 8
                            spacing: 7
                            Column {
                                width: parent.width
                                spacing: 1
                                Text {
                                    text: qsTr("Only these sites")
                                    color: Theme.c.text
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                                }
                                Text {
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    text: qsTr("Everything else stays closed. Tick the ones they may open.")
                                    color: Theme.c.muted
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                }
                            }
                            Flow {
                                width: parent.width
                                spacing: 6
                                Repeater {
                                    model: sheet.sites
                                    delegate: Rectangle {
                                        id: siteChip
                                        required property var modelData
                                        required property int index
                                        width: siteRow.implicitWidth + 16
                                        height: 28
                                        radius: LendLook.square ? 0 : 7
                                        color: modelData.on ? LendLook.pickedBg : Theme.c.fieldBg
                                        border.width: 1
                                        border.color: modelData.on ? LendLook.pickedBorder : Theme.c.fieldBorder
                                        Row {
                                            id: siteRow
                                            x: 8
                                            anchors.verticalCenter: parent.verticalCenter
                                            spacing: 7
                                            LendCheckBox {
                                                anchors.verticalCenter: parent.verticalCenter
                                                checked: siteChip.modelData.on
                                                name: siteChip.modelData.site
                                                onToggled: (on) => sheet.sites = sheet.sites.map((s, i) => i === siteChip.index ? { site: s.site, on: on } : s)
                                            }
                                            Text {
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: siteChip.modelData.site
                                                color: Theme.c.text
                                                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                                            }
                                        }
                                    }
                                }
                            }
                            Row {
                                spacing: 8
                                Field {
                                    id: siteField
                                    width: 220
                                    name: qsTr("Add one")
                                    placeholder: qsTr("Add one, such as bbc.co.uk")
                                    warn: siteWarn
                                    property bool siteWarn: false
                                    onEdited: siteWarn = false
                                    onAccepted: { if (sheet.addSite(text)) text = ""; else siteWarn = true }
                                }
                                PushButton {
                                    text: qsTr("Add")
                                    icon: LendLook.plusPath
                                    fontSize: 12.5
                                    enabled: siteField.text.trim() !== ""
                                    onClicked: { if (sheet.addSite(siteField.text)) siteField.text = ""; else siteField.siteWarn = true }
                                }
                            }
                        }
                        LendOption {
                            width: parent.width
                            title: sheet.wifiName !== "" ? qsTr("Use my Wi-Fi “%1”").arg(sheet.wifiName) : qsTr("Use my Wi-Fi")
                            sub: sheet.who !== "" ? qsTr("%1 can join it without seeing its password").arg(sheet.who) : qsTr("They can join it without seeing its password")
                            checked: sheet.cWifi
                            onToggled: (on) => sheet.cWifi = on
                        }
                        Rectangle { width: parent.width; height: 1; color: Theme.c.divider }
                        Column {
                            width: parent.width
                            topPadding: 8
                            spacing: 6
                            Line { room: parent.width; icon: LendLook.banPath; text: qsTr("Nothing installed: the Store and Lockers stay shut for them.") }
                            Line { room: parent.width; icon: LendLook.clockPath; text: qsTr("The time left shown big at the top of the screen.") }
                        }
                    }

                    // Partner
                    Column {
                        visible: sheet.kind === "partner"
                        width: parent.width
                        spacing: 0
                        AppStrip { apps: ["webapps", "office", "files", "pictures", "videoplayer", "audioplayer", "notes", "camera", "weather", "clocks"]; bottomPadding: 8 }
                        LendOption {
                            width: parent.width
                            title: sheet.who !== "" ? qsTr("Keep %1’s desktop for next time").arg(sheet.who) : qsTr("Keep their desktop for next time")
                            sub: sheet.who !== "" ? qsTr("Apps, files and settings wait, locked, until you lend to %1 again").arg(sheet.who)
                                                  : qsTr("Apps, files and settings wait, locked, until you lend to them again")
                            checked: sheet.pKeep
                            onToggled: (on) => sheet.pKeep = on
                        }
                        LendOption {
                            width: parent.width
                            title: qsTr("Your home devices")
                            sub: qsTr("The printer upstairs, the TV, the speakers")
                            checked: sheet.pHome
                            onToggled: (on) => sheet.pHome = on
                        }
                        LendOption {
                            width: parent.width
                            title: qsTr("A folder of yours to look at")
                            sub: sheet.who !== "" ? qsTr("%1 can open it, not change it").arg(sheet.who) : qsTr("They can open it, not change it")
                            checked: sheet.pShare
                            onToggled: (on) => sheet.pShare = on
                            Dropdown {
                                width: 120
                                enabled: sheet.pShare
                                menu: sheet.menu
                                options: LendDesk.folders.map(f => ({ value: f.path, label: f.name }))
                                current: sheet.sharePath
                                onPicked: (v) => sheet.sharePath = v
                            }
                        }
                    }

                    // Others: a preset, then every switch
                    Column {
                        visible: sheet.kind === "others"
                        width: parent.width
                        spacing: 0
                        Item {
                            width: parent.width
                            height: 40
                            Row {
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 10
                                Label { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Preset") }
                                Dropdown {
                                    width: 170
                                    anchors.verticalCenter: parent.verticalCenter
                                    menu: sheet.menu
                                    options: [{ value: "repair", label: qsTr("Repair shop") }, { value: "", label: qsTr("No preset") }]
                                    current: sheet.preset
                                    onPicked: (v) => sheet.pickPreset(v)
                                }
                            }
                            Text {
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Change any switch below")
                                color: Theme.c.muted
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                            }
                        }
                        Grid {
                            id: eight
                            width: parent.width
                            columns: 2
                            columnSpacing: 20
                            readonly property real half: (width - columnSpacing) / 2
                            LendOption { width: eight.half; title: qsTr("The internet"); sub: qsTr("For drivers and manuals"); checked: sheet.oInternet; onToggled: (on) => sheet.oInternet = on }
                            LendOption { width: eight.half; title: qsTr("Your home devices"); sub: qsTr("Printer, TV, speakers"); checked: sheet.oHome; onToggled: (on) => sheet.oHome = on }
                            LendOption { width: eight.half; title: qsTr("Use my Wi-Fi"); sub: qsTr("Off: their own Wi-Fi or a cable"); checked: sheet.oWifi; onToggled: (on) => sheet.oWifi = on }
                            LendOption { width: eight.half; title: qsTr("Apps they install"); sub: qsTr("Into their space only"); checked: sheet.oInstalls; onToggled: (on) => sheet.oInstalls = on }
                            LendOption { width: eight.half; title: qsTr("The Doctor’s hardware tests"); sub: qsTr("Battery, keyboard, memory, disk"); checked: sheet.oTests; onToggled: (on) => sheet.oTests = on }
                            LendOption { width: eight.half; title: qsTr("Driver add-ons signed by Zirah"); enabled: sheet.admin; checked: sheet.oAddons && sheet.admin; onToggled: (on) => sheet.oAddons = on
                                         sub: sheet.admin ? qsTr("You keep or remove them afterwards") : qsTr("Only an administrator can allow this") }
                            LendOption { width: eight.half; title: qsTr("Firmware updates"); enabled: sheet.admin; checked: sheet.oFirmware && sheet.admin; onToggled: (on) => sheet.oFirmware = on
                                         sub: sheet.admin ? qsTr("Listed for you; can’t be undone") : qsTr("Only an administrator can allow this") }
                            LendOption { width: eight.half; title: qsTr("An end time"); sub: qsTr("Off: until you take it back"); checked: sheet.until !== "back"
                                         onToggled: (on) => sheet.until = on ? "hour" : "back" }
                        }
                        Line { room: parent.width; icon: LendLook.boxPath; topPadding: 6
                               text: qsTr("No administrator. Terminal opens a box of theirs: root inside, nothing of yours.") }
                    }
                }

                // What stays yours
                LendCard {
                    id: stays
                    width: 360
                    height: parent.tall
                    spacing: 10
                    Item {
                        width: parent.width
                        height: 22
                        Label { anchors.verticalCenter: parent.verticalCenter; width: parent.width - locks.width - 10; text: qsTr("What stays yours") }
                        LendPill { id: locks; anchors.right: parent.right; text: qsTr("Keyring locks"); icon: LendLook.lockPath; tone: "ok" }
                    }
                    Grid {
                        width: parent.width
                        columns: 4
                        rowSpacing: 8
                        columnSpacing: Math.max(0, (parent.width - 4 * 76) / 3)
                        LendSealed { icon: "documents"; label: qsTr("Your files") }
                        LendSealed { icon: "passwords"; label: qsTr("Passwords") }
                        LendSealed { icon: "mail"; label: qsTr("Mail") }
                        LendSealed { icon: "webapps"; label: qsTr("Your browser") }
                        LendSealed {
                            readonly property bool looking: sheet.kind === "partner" && sheet.pShare && sheet.shareName !== ""
                            icon: looking ? "pictures" : "containers"
                            look: looking
                            label: looking ? qsTr("%1: view only").arg(sheet.shareName) : qsTr("Lockers")
                        }
                        LendSealed { icon: "backup"; label: qsTr("Backup") }
                        LendSealed { icon: "accounts"; label: qsTr("Accounts") }
                        LendSealed { icon: "network"; label: qsTr("Wi-Fi passwords") }
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: sheet.kind === "others" && sheet.preset === "repair"
                              ? qsTr("Walled off: the shop’s account can’t open them. Your passwords lock too, encrypted with your password until you’re back.")
                              : sheet.who !== "" ? qsTr("Walled off: %1’s account can’t open them. Your passwords lock too, encrypted with your password until you’re back.").arg(sheet.who)
                              : qsTr("Walled off: their account can’t open them. Your passwords lock too, encrypted with your password until you’re back.")
                        color: Theme.c.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Column {
                        visible: sheet.kind === "others"
                        width: parent.width
                        spacing: 8
                        Label { text: qsTr("A note shown to them") }
                        Field {
                            id: noteField
                            width: parent.width
                            name: qsTr("A note shown to them")
                            placeholder: qsTr("Some keys stick. The battery is empty by lunchtime.")
                            Component.onCompleted: input.maximumLength = 400
                        }
                    }
                }
            }

            // No restart
            Column {
                width: parent.width
                spacing: 6
                Line {
                    room: parent.width
                    icon: LendLook.zapPath
                    text: qsTr("No restart: your apps wait behind, locked, just as you left them. Alarms don’t ring while it’s lent.")
                }
                // (no swap part: the space is in memory, and a restart wipes it)
                Line {
                    visible: !Lend.lastsRestart && !(sheet.kind === "partner" && sheet.pKeep)
                    room: parent.width
                    icon: LendLook.infoPath
                    text: qsTr("Their space is in memory on this computer (it has no swap part): a restart or a power cut wipes it.")
                }
            }

            // Why it didn't happen
            Row {
                readonly property string why: LendDesk.problem !== "" ? LendDesk.problem : Lend.problem
                visible: why !== ""
                width: parent.width
                spacing: 8
                LendStatusIcon { tone: "bad"; size: 18; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    width: parent.width - 26
                    anchors.verticalCenter: parent.verticalCenter
                    text: parent.why
                    wrapMode: Text.Wrap
                    color: LendLook.tone("bad").ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
            }

            // Your password, Cancel, Lend it now
            Item {
                width: parent.width
                height: passCol.implicitHeight
                Column {
                    id: passCol
                    spacing: 8
                    Label { text: qsTr("Your password") }
                    Field {
                        id: password
                        width: 240
                        name: qsTr("Your password")
                        Component.onCompleted: input.echoMode = TextInput.Password
                        onAccepted: sheet.lendNow()
                    }
                }
                Row {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    spacing: 10
                    PushButton { text: qsTr("Cancel"); onClicked: LendDesk.closeFace() }
                    PushButton {
                        primary: true
                        text: qsTr("Lend it now")
                        icon: LendLook.keyPath
                        enabled: sheet.ready
                        onClicked: sheet.lendNow()
                    }
                }
            }
        }
    }
}
