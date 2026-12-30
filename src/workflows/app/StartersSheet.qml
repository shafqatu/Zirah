import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// What starts it (canvas step "Starts when"; 0.9.7: sixteen, in four
// groups): several at once; the one picked shows its settings below. At set
// times hands the timing to Zirah Jobs (Zirah's only scheduler).
Rectangle {
    id: sheet
    required property var app
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var editor: Workflows.editor
    // (narrower in a window under 912 wide: its tiles and settings follow its width)
    width: Math.min(880, parent ? parent.width - 32 : 880); height: col.height + 40
    radius: Tokens.sheetRadius
    color: Tokens.sheet
    border.width: Tokens.mono ? 2 : 1; border.color: Tokens.mono ? Tokens.ink : Theme.t.popBorder

    // A copy of the starters while the sheet is open: {kind: set}
    property var on: ({})
    property string focusKind: "drop"
    property string problem: ""
    onVisibleChanged: if (visible) {
        const m = {}
        for (const s of editor.starters) m[s.kind] = Object.assign({}, s.set)
        on = m
        focusKind = editor.starters.length ? editor.starters[0].kind : "drop"
        problem = ""
        whenCheck = editor.checkWhen((m.times || {}).when || "")
    }
    property var whenCheck: ({})
    function setOn(kind, value) { const m = Object.assign({}, on); if (value) m[kind] = m[kind] || defaults(kind); else delete m[kind]; on = m }
    function setKey(kind, key, value) { const m = Object.assign({}, on); m[kind] = Object.assign({}, m[kind] || defaults(kind)); m[kind][key] = value; on = m }
    function defaults(kind) {
        return ({ drop: { desktop: true }, folder: { folder: Workflows.localFolder("~/Downloads"), events: "new" }, usb: { label: "", folder: "DCIM" },
                  times: { when: "every Friday at 17:00" }, wifi: { network: "", when: "join" }, vpn: { when: "on" }, wake: { when: "wake" },
                  arrive: { from: "both" }, phone: { name: "" }, shortcut: { keys: "" } })[kind] || {}
    }
    readonly property var kinds: [].concat(...Workflows.starterChoices.map((g) => g.kinds.map((k) => k.kind)))
    function setting(kind, key, fallback) { const v = (on[kind] || {})[key]; return v === undefined ? fallback : v }
    function done() {
        const kinds = sheet.kinds
        let newHook = false
        for (const k of kinds) {
            const had = editor.starters.some((s) => s.kind === k)
            const want = on[k] !== undefined
            if (!had && !want) continue
            const p = editor.setStarter(k, want, on[k] || {})
            if (p !== "") { problem = p; focusKind = k; return }
            if (k === "hook" && want && !had) newHook = true
        }
        // A new web hook: stay open on its address and secret
        if (newHook) { focusKind = "hook"; return }
        app.sheet = ""
    }
    MouseArea { anchors.fill: parent }   // clicks stay in the sheet

    // The watched folder, chosen in Zirah's own picker
    QtObject {
        id: folderDialog
        property string kind: ""
        property string key: ""
        function open() { Workflows.choose("starter-folder", qsTr("Choose the folder to watch"), true, false, "") }
    }
    Connections {
        target: Workflows
        function onChosen(purpose, paths) { if (purpose === "starter-folder") sheet.setKey(folderDialog.kind, folderDialog.key, paths[0]) }
    }

    readonly property var tiles: [].concat(...Workflows.starterChoices.map((g) => g.kinds.map((k) => Object.assign({ jobs: k.kind === "times" }, k))))

    Column {
        id: col
        x: 22; y: 20; width: parent.width - 44
        spacing: 14
        Row {
            spacing: 12
            Rectangle {
                width: 40; height: 40; radius: Tokens.square ? 0 : 8
                color: Tokens.squareBg(sheet.editor.hue)
                border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
                PathIcon { anchors.centerIn: parent; path: Icons.flow; size: 22; color: Tokens.squareInk(sheet.editor.hue) }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                Text { text: qsTr("What starts “%1”?").arg(sheet.editor.name); color: sheet.c.text; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold; font.family: sheet.t.font }
                Text { text: qsTr("Pick one or more. The start box hands their files on."); color: sheet.c.muted; font.pixelSize: Theme.fs(12); font.family: sheet.t.font }
            }
        }
        // The starters, by group
        Repeater {
            model: Workflows.starterChoices.filter((g) => g.group === "you" || g.group === "happens")
            delegate: Column {
                id: groupCol
                required property var modelData
                width: col.width
                spacing: 6
                Text { text: groupCol.modelData.title.toUpperCase(); color: sheet.c.muted; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6; font.family: sheet.t.font }
                Grid {
                    id: grid
                    width: parent.width
                    columns: 5
                    spacing: 8
                    Repeater {
                        model: groupCol.modelData.kinds
                        delegate: tileDelegate
                    }
                }
            }
        }
        Row {
            width: col.width
            spacing: 8
            Repeater {
                model: Workflows.starterChoices.filter((g) => g.group === "time" || g.group === "programs")
                delegate: Column {
                    id: smallGroup
                    required property var modelData
                    width: (col.width - 4 * 8) / 5
                    spacing: 6
                    Text { width: parent.width; elide: Text.ElideRight; text: smallGroup.modelData.title.toUpperCase(); color: sheet.c.muted; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6; font.family: sheet.t.font }
                    Repeater {
                        model: smallGroup.modelData.kinds
                        delegate: tileDelegate
                    }
                }
            }
        }
        Component {
            id: tileDelegate
            Rectangle {
                required property var modelData
                readonly property bool picked: sheet.on[modelData.kind] !== undefined
                readonly property bool focused: sheet.focusKind === modelData.kind
                width: (col.width - 4 * 8) / 5; height: 56
                radius: Tokens.square ? 0 : 10
                color: picked ? (Tokens.mono ? Tokens.paper : Tokens.rgba(Tokens.dark ? "#60A5FA" : sheet.t.accent, 0.1)) : sheet.c.card
                border.width: focused || picked ? 2 : 1
                border.color: picked ? (Tokens.mono ? Tokens.ink : sheet.t.accent) : focused ? Theme.c.muted : sheet.c.cardBorder
                // A tick box, top right
                Rectangle {
                    anchors.right: parent.right; anchors.rightMargin: 7; y: 7
                    width: 14; height: 14; radius: Tokens.square ? 0 : 4
                    color: parent.picked ? (Tokens.mono ? Tokens.ink : sheet.t.accent) : "transparent"
                    border.width: parent.picked ? 0 : 1.5; border.color: Theme.c.muted
                    PathIcon { anchors.centerIn: parent; visible: parent.parent.picked; path: Icons.check; size: 10; lineWidth: 3; color: Tokens.mono ? Tokens.paper : "#FFFFFF" }
                }
                Row {
                    x: 9; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Rectangle {
                        visible: !modelData.jobs
                        anchors.verticalCenter: parent.verticalCenter
                        width: 30; height: 30; radius: Tokens.square ? 0 : 8
                        color: parent.parent.picked ? (Tokens.mono ? Tokens.ink : sheet.t.accent) : (Tokens.mono ? Tokens.paper : Tokens.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05))
                        border.width: Tokens.mono && !parent.parent.picked ? 1 : 0; border.color: Tokens.ink
                        PathIcon { anchors.centerIn: parent; path: Icons.starter(modelData.kind); size: 17; color: parent.parent.parent.picked ? (Tokens.mono ? Tokens.paper : "#FFFFFF") : sheet.c.text }
                    }
                    FxIcon { visible: modelData.jobs === true; anchors.verticalCenter: parent.verticalCenter; iconId: "jobs"; size: 30 }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: (col.width - 4 * 8) / 5 - 9 - 38 - 30
                        Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: modelData.title; color: sheet.c.text; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: sheet.t.font; lineHeight: 1.05 }
                        Text { visible: modelData.isNew === true; text: qsTr("NEW"); color: Tokens.mono ? Tokens.ink : sheet.t.accent; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold; font.letterSpacing: 0.5; font.family: sheet.t.font }
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (sheet.focusKind === modelData.kind || !parent.picked) sheet.setOn(modelData.kind, !parent.picked)
                        sheet.focusKind = modelData.kind
                        sheet.problem = ""
                    }
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: modelData.title
                    Accessible.checked: parent.picked
                }
            }
        }

        // The focused starter's settings
        Rectangle { width: parent.width; height: 1; color: sheet.c.divider }
        Item {
            width: parent.width; height: Math.max(140, setCol.height)
            // A picture of where its icon shows (dropped on its icon)
            Rectangle {
                id: preview
                visible: sheet.focusKind === "drop"
                width: 260; height: 140
                radius: Tokens.square ? 0 : 8
                clip: true
                color: Tokens.mono ? Tokens.paper : sheet.t.wall
                border.width: 1; border.color: sheet.c.cardBorder
                Column {
                    anchors.right: parent.right; anchors.rightMargin: 16; y: 14
                    spacing: 4
                    FxIcon { anchors.horizontalCenter: parent.horizontalCenter; iconId: "workflows"; size: 48 }
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(110, label.implicitWidth + 10); height: label.implicitHeight + 4
                        radius: 4
                        color: Tokens.mono ? Tokens.paper : Qt.rgba(0, 0, 0, sheet.t.text === "#FFFFFF" || Tokens.dark ? 0.35 : 0)
                        Text { id: label; anchors.centerIn: parent; width: 104; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: sheet.editor.name; color: Tokens.mono ? Tokens.ink : sheet.t.text; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; font.family: sheet.t.font }
                    }
                }
            }
            Column {
                id: setCol
                x: sheet.focusKind === "drop" ? 276 : 0
                width: parent.width - x
                spacing: 8
                Text {
                    text: (sheet.tiles.find((x) => x.kind === sheet.focusKind) || {}).title || ""
                    color: sheet.c.text; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; font.family: sheet.t.font
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    color: sheet.c.muted; font.pixelSize: Theme.fs(12); font.family: sheet.t.font
                    text: ({
                        drop: qsTr("Drop files on its icon and it runs on those files only: it gets nothing else from your Home."),
                        files: qsTr("Files shows it under Workflows › when you right-click files it takes."),
                        shortcut: qsTr("Press the keys anywhere and it runs. To work on what you copied, start it with a Take the clipboard box."),
                        search: qsTr("Type its name in Search (Super, then a few letters) and press Enter."),
                        terminal: qsTr("In a terminal: zirah-workflow run, with text or files piped in; what it gives comes out. It runs only once you’ve allowed it."),
                        folder: qsTr("Files in this folder start it once they’ve finished arriving or changing. Files already there aren’t new."),
                        usb: qsTr("When a drive is plugged in, its new files in this folder start it. Leave the name empty for any drive."),
                        phone: qsTr("When an iPhone is plugged in by cable and you’ve tapped Trust on it, its new photos and videos start it. Android phones send theirs with Nearby Share: start on “Files arrive” for those."),
                        wifi: qsTr("When this computer joins or leaves the network. It uses the start box’s “Files to use”."),
                        vpn: qsTr("When your VPN goes on or off (Control Panel › VPN)."),
                        online: qsTr("When the computer is back on the internet after being offline."),
                        wake: qsTr("When the computer wakes from sleep, or when you unlock the screen."),
                        login: qsTr("The first time you log in each day. It uses the start box’s “Files to use”."),
                        arrive: qsTr("When something arrives by Nearby Share, or a download finishes, on the files that came."),
                        times: qsTr("Zirah Jobs runs it on time and keeps its log; it shows up there as a job. It uses the start box’s “Files to use”."),
                        hook: qsTr("Programs on this computer can start it at its own address with a secret, which you see once it’s saved. Nothing from outside this computer can reach it.")
                    })[sheet.focusKind] || ""
                }
                // drop: on the desktop
                Item {
                    visible: sheet.focusKind === "drop" && sheet.on.drop !== undefined
                    width: parent.width; height: 24
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("On the desktop"); color: sheet.c.text; font.pixelSize: Theme.fs(12.5); font.family: sheet.t.font }
                    Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; checked: (sheet.on.drop || {}).desktop !== false; onToggled: (v) => sheet.setKey("drop", "desktop", v) }
                }
                Item {
                    visible: sheet.focusKind === "drop" && sheet.on.drop !== undefined
                    width: parent.width; height: 24
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("In the dock (later)"); color: sheet.c.muted; font.pixelSize: Theme.fs(12.5); font.family: sheet.t.font }
                    Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; checked: false; enabled: false }
                }
                // folder, usb: a folder
                Row {
                    visible: (sheet.focusKind === "folder" || sheet.focusKind === "usb") && sheet.on[sheet.focusKind] !== undefined
                    spacing: 6
                    Field {
                        id: folderField
                        width: 330
                        placeholder: sheet.focusKind === "usb" ? qsTr("Folder on the drive (DCIM)") : qsTr("~/Downloads")
                        text: (sheet.on[sheet.focusKind] || {}).folder || ""
                        onEdited: sheet.setKey(sheet.focusKind, "folder", text)
                    }
                    PushButton { visible: sheet.focusKind === "folder"; text: qsTr("Choose…"); onClicked: { folderDialog.kind = "folder"; folderDialog.key = "folder"; folderDialog.open() } }
                }
                // folder: which changes, which files, how long it waits
                Row {
                    visible: sheet.focusKind === "folder" && sheet.on.folder !== undefined
                    spacing: 10
                    Segmented {
                        options: [{ value: "new", label: qsTr("New") }, { value: "changed", label: qsTr("Changed") }, { value: "both", label: qsTr("Both") }, { value: "gone", label: qsTr("Gone") }]
                        current: sheet.setting("folder", "events", "new")
                        fontSize: 11.5
                        onPicked: (v) => sheet.setKey("folder", "events", v)
                    }
                    Field {
                        width: 170
                        mono: true
                        placeholder: qsTr("Any file (or *.jpg *.png)")
                        text: sheet.setting("folder", "patterns", "")
                        onEdited: sheet.setKey("folder", "patterns", text)
                    }
                }
                Row {
                    visible: sheet.focusKind === "folder" && sheet.on.folder !== undefined
                    spacing: 8
                    Toggle { anchors.verticalCenter: parent.verticalCenter; checked: sheet.setting("folder", "sub", false) === true; onToggled: (v) => sheet.setKey("folder", "sub", v) }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Folders inside too"); rightPadding: 14; color: sheet.c.text; font.pixelSize: Theme.fs(12); font.family: sheet.t.font }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Wait"); color: sheet.c.text; font.pixelSize: Theme.fs(12); font.family: sheet.t.font }
                    Field {
                        width: 54
                        text: String(sheet.setting("folder", "quiet", 2))
                        onEdited: { const v = Number(text.replace(",", ".")); if (!isNaN(v) && v >= 1) sheet.setKey("folder", "quiet", Math.min(600, v)) }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("seconds after the last change"); color: sheet.c.muted; font.pixelSize: Theme.fs(12); font.family: sheet.t.font }
                }
                // shortcut: the keys, pressed
                Rectangle {
                    id: keyBox
                    visible: sheet.focusKind === "shortcut" && sheet.on.shortcut !== undefined
                    width: 330; height: 40
                    radius: Math.min(sheet.t.pRadius, 7)
                    color: Theme.c.sBg
                    border.width: activeFocus ? 2 : 1; border.color: activeFocus ? sheet.t.accent : Theme.c.sBorder
                    activeFocusOnTab: true
                    readonly property string keys: sheet.setting("shortcut", "keys", "")
                    Row {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        Repeater {
                            model: keyBox.keys.split("+").filter((k) => k !== "")
                            delegate: KeyCap { required property string modelData; text: modelData; size: 11 }
                        }
                        Text {
                            visible: keyBox.keys === "" || keyBox.activeFocus
                            anchors.verticalCenter: parent.verticalCenter
                            leftPadding: keyBox.keys === "" ? 0 : 8
                            text: keyBox.activeFocus ? qsTr("Press the keys…") : qsTr("Click, then press the keys")
                            color: sheet.c.muted; font.pixelSize: Theme.fs(12); font.family: sheet.t.font
                        }
                    }
                    MouseArea { anchors.fill: parent; onClicked: keyBox.forceActiveFocus() }
                    Keys.onPressed: (e) => {
                        const names = { [Qt.Key_Space]: "Space", [Qt.Key_Return]: "Enter", [Qt.Key_Tab]: "Tab", [Qt.Key_Left]: "Left", [Qt.Key_Right]: "Right", [Qt.Key_Up]: "Up", [Qt.Key_Down]: "Down" }
                        if ([Qt.Key_Meta, Qt.Key_Super_L, Qt.Key_Super_R, Qt.Key_Control, Qt.Key_Alt, Qt.Key_Shift].indexOf(e.key) >= 0) { e.accepted = true; return }
                        if (e.key === Qt.Key_Escape) { keyBox.focus = false; e.accepted = true; return }
                        const mods = []
                        if (e.modifiers & Qt.MetaModifier) mods.push("Super")
                        if (e.modifiers & Qt.ControlModifier) mods.push("Ctrl")
                        if (e.modifiers & Qt.AltModifier) mods.push("Alt")
                        if (e.modifiers & Qt.ShiftModifier) mods.push("Shift")
                        let k = names[e.key] || (e.key >= Qt.Key_F1 && e.key <= Qt.Key_F12 ? "F" + (e.key - Qt.Key_F1 + 1) : String.fromCharCode(e.key))
                        if (!k || k.trim() === "") { e.accepted = true; return }
                        sheet.setKey("shortcut", "keys", mods.concat([k.toUpperCase().length === 1 ? k.toUpperCase() : k]).join("+"))
                        sheet.problem = ""
                        e.accepted = true
                    }
                }
                // hook: its address and secret, once it's saved (they stay on this computer)
                Column {
                    id: hookInfo
                    visible: sheet.focusKind === "hook" && sheet.on.hook !== undefined
                    width: parent.width
                    spacing: 6
                    property var info: sheet.visible ? sheet.editor.hook() : ({})
                    Connections { target: sheet.editor; function onHookChanged() { hookInfo.info = sheet.editor.hook() } }
                    Text {
                        visible: !hookInfo.info.url
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Press Done: its address and secret show here then.")
                        color: sheet.c.muted; font.pixelSize: Theme.fs(12); font.family: sheet.t.font
                    }
                    Repeater {
                        model: hookInfo.info.url ? [{ label: qsTr("Address"), value: hookInfo.info.url, secret: false },
                                                     { label: qsTr("Secret"), value: hookInfo.info.secret, secret: true },
                                                     { label: qsTr("Try it"), value: hookInfo.info.example, secret: true }] : []
                        delegate: Row {
                            required property var modelData
                            spacing: 8
                            Text { anchors.verticalCenter: parent.verticalCenter; width: 62; text: modelData.label; color: sheet.c.muted; font.pixelSize: Theme.fs(12); font.family: sheet.t.font }
                            Rectangle {
                                width: setCol.width - 62 - 8 - 70 - 8; height: 30
                                radius: Math.min(sheet.t.pRadius, 6)
                                color: Tokens.mono ? Tokens.paper : Tokens.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05)
                                border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
                                Text {
                                    x: 9; width: parent.width - 18; anchors.verticalCenter: parent.verticalCenter
                                    elide: Text.ElideMiddle
                                    text: modelData.secret && !shown.checked ? modelData.value.replace(hookInfo.info.secret, "•".repeat(12)) : modelData.value
                                    color: sheet.c.text; font.pixelSize: Theme.fs(11.5); font.family: sheet.t.monoFont
                                }
                            }
                            PushButton { width: 70; fontSize: 11.5; text: qsTr("Copy"); onClicked: { Workflows.copyText(modelData.value); sheet.problem = "" } }
                        }
                    }
                    Row {
                        visible: !!hookInfo.info.url
                        spacing: 8
                        Toggle { id: shown; anchors.verticalCenter: parent.verticalCenter; checked: false }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Show the secret"); rightPadding: 14; color: sheet.c.text; font.pixelSize: Theme.fs(12); font.family: sheet.t.font }
                        PushButton { fontSize: 11.5; text: qsTr("New secret"); onClicked: sheet.problem = sheet.editor.newHookSecret() }
                    }
                }
                // phone: by its name
                Field {
                    visible: sheet.focusKind === "phone" && sheet.on.phone !== undefined
                    width: 330
                    placeholder: qsTr("The iPhone’s name (empty: any iPhone)")
                    text: sheet.setting("phone", "name", "")
                    onEdited: sheet.setKey("phone", "name", text)
                }
                // wifi, vpn, wake, arrive: which way
                Segmented {
                    visible: sheet.focusKind === "wifi" && sheet.on.wifi !== undefined
                    options: [{ value: "join", label: qsTr("Joining") }, { value: "leave", label: qsTr("Leaving") }]
                    current: sheet.setting("wifi", "when", "join")
                    fontSize: 11.5
                    onPicked: (v) => sheet.setKey("wifi", "when", v)
                }
                Segmented {
                    visible: sheet.focusKind === "vpn" && sheet.on.vpn !== undefined
                    options: [{ value: "on", label: qsTr("It goes on") }, { value: "off", label: qsTr("It goes off") }]
                    current: sheet.setting("vpn", "when", "on")
                    fontSize: 11.5
                    onPicked: (v) => sheet.setKey("vpn", "when", v)
                }
                Segmented {
                    visible: sheet.focusKind === "wake" && sheet.on.wake !== undefined
                    options: [{ value: "wake", label: qsTr("Waking up") }, { value: "unlock", label: qsTr("Unlocking") }, { value: "both", label: qsTr("Both") }]
                    current: sheet.setting("wake", "when", "wake")
                    fontSize: 11.5
                    onPicked: (v) => sheet.setKey("wake", "when", v)
                }
                Segmented {
                    visible: sheet.focusKind === "arrive" && sheet.on.arrive !== undefined
                    options: [{ value: "nearby", label: qsTr("Nearby Share") }, { value: "downloads", label: qsTr("Downloads") }, { value: "both", label: qsTr("Both") }]
                    current: sheet.setting("arrive", "from", "both")
                    fontSize: 11.5
                    onPicked: (v) => sheet.setKey("arrive", "from", v)
                }
                Field {
                    visible: sheet.focusKind === "usb" && sheet.on.usb !== undefined
                    width: 330
                    placeholder: qsTr("The drive’s name (empty: any drive)")
                    text: (sheet.on.usb || {}).label || ""
                    onEdited: sheet.setKey("usb", "label", text)
                }
                // times: in plain words, checked by Zirah Jobs
                Field {
                    id: whenField
                    visible: sheet.focusKind === "times" && sheet.on.times !== undefined
                    width: 330
                    placeholder: "every weekday at 9:00"   // English: what Zirah Jobs reads
                    text: (sheet.on.times || {}).when || ""
                    onEdited: { sheet.setKey("times", "when", text); sheet.whenCheck = sheet.editor.checkWhen(text) }
                }
                Row {
                    visible: sheet.focusKind === "times" && sheet.on.times !== undefined
                    spacing: 6
                    PathIcon { path: sheet.whenCheck.ok ? Icons.check : Icons.warn; size: 14; lineWidth: 2.2; color: Tokens.toneInk(sheet.whenCheck.ok ? "ok" : "warn") }
                    Text { text: sheet.whenCheck.ok ? qsTr("Zirah Jobs understood: %1").arg(sheet.whenCheck.understood) : (sheet.whenCheck.why || ""); color: Tokens.toneInk(sheet.whenCheck.ok ? "ok" : "warn"); font.pixelSize: Theme.fs(12); font.family: sheet.t.font }
                }
                Field {
                    visible: sheet.focusKind === "wifi" && sheet.on.wifi !== undefined
                    width: 330
                    placeholder: qsTr("The network’s name")
                    text: (sheet.on.wifi || {}).network || ""
                    onEdited: sheet.setKey("wifi", "network", text)
                }
            }
        }
        Row {
            width: parent.width
            spacing: 8
            PathIcon { visible: sheet.problem !== ""; anchors.verticalCenter: parent.verticalCenter; path: Icons.warn; size: 15; color: Tokens.toneInk("bad") }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 260
                elide: Text.ElideRight
                text: sheet.problem !== "" ? sheet.problem : qsTr("At set times hands the timing to Zirah Jobs, which keeps the log.")
                color: sheet.problem !== "" ? Tokens.toneInk("bad") : sheet.c.muted; font.pixelSize: Theme.fs(11.5); font.family: sheet.t.font
            }
            Item { width: 1; height: 1 }
        }
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 22; anchors.bottom: parent.bottom; anchors.bottomMargin: 18
        spacing: 8
        PushButton { text: qsTr("Cancel"); onClicked: sheet.app.sheet = "" }
        PushButton { primary: true; text: qsTr("Done"); onClicked: sheet.done() }
    }
}
