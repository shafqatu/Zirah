import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// What starts it (canvas step "Starts when"): eight starters as pictures,
// several at once; the one picked shows its settings below. At set times
// hands the timing to Zirah Jobs (Zirah's only scheduler).
Rectangle {
    id: sheet
    required property var app
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var editor: Workflows.editor
    width: 780; height: col.height + 40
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
        return ({ drop: { desktop: true }, folder: { folder: Workflows.localFolder("~/Downloads") }, usb: { label: "", folder: "DCIM" }, times: { when: "every Friday at 17:00" }, wifi: { network: "" } })[kind] || {}
    }
    function done() {
        const kinds = ["drop", "files", "folder", "usb", "shortcut", "times", "login", "wifi"]
        for (const k of kinds) {
            const had = editor.starters.some((s) => s.kind === k)
            const want = on[k] !== undefined
            if (!had && !want) continue
            const p = editor.setStarter(k, want, on[k] || {})
            if (p !== "") { problem = p; focusKind = k; return }
        }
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

    readonly property var tiles: [
        { kind: "drop", title: qsTr("Dropped on its icon"), sub: qsTr("Only the files you drop") },
        { kind: "files", title: qsTr("Right-click in Files"), sub: qsTr("On the files you pick") },
        { kind: "folder", title: qsTr("New files in a folder"), sub: qsTr("A folder you choose") },
        { kind: "usb", title: qsTr("A USB drive plugged in"), sub: qsTr("Any drive, or one by name") },
        { kind: "shortcut", title: qsTr("A keyboard shortcut"), sub: qsTr("Coming later"), later: true },
        { kind: "times", title: qsTr("At set times"), sub: qsTr("Kept by Zirah Jobs"), jobs: true },
        { kind: "login", title: qsTr("When I log in"), sub: qsTr("Once a day at most") },
        { kind: "wifi", title: qsTr("Joining a Wi-Fi network"), sub: qsTr("Home, Office …") }
    ]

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
        Grid {
            id: grid
            width: parent.width
            columns: 4
            spacing: 9
            Repeater {
                model: sheet.tiles
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool picked: sheet.on[modelData.kind] !== undefined
                    readonly property bool focused: sheet.focusKind === modelData.kind
                    width: (grid.width - 3 * grid.spacing) / 4; height: 96
                    radius: Tokens.square ? 0 : 10
                    opacity: modelData.later ? 0.5 : 1
                    color: picked ? (Tokens.mono ? Tokens.paper : Tokens.rgba(Tokens.dark ? "#60A5FA" : sheet.t.accent, 0.1)) : sheet.c.card
                    border.width: focused || picked ? 2 : 1
                    border.color: picked ? (Tokens.mono ? Tokens.ink : sheet.t.accent) : focused ? Theme.c.muted : sheet.c.cardBorder
                    // A tick box, top right
                    Rectangle {
                        anchors.right: parent.right; anchors.rightMargin: 9; y: 9
                        width: 16; height: 16; radius: Tokens.square ? 0 : 4
                        color: parent.picked ? (Tokens.mono ? Tokens.ink : sheet.t.accent) : "transparent"
                        border.width: parent.picked ? 0 : 1.5; border.color: Theme.c.muted
                        PathIcon { anchors.centerIn: parent; visible: parent.parent.picked; path: Icons.check; size: 11; lineWidth: 3; color: Tokens.mono ? Tokens.paper : "#FFFFFF" }
                    }
                    Column {
                        x: 11; y: 11; width: parent.width - 22
                        spacing: 7
                        Rectangle {
                            visible: !modelData.jobs
                            width: 32; height: 32; radius: Tokens.square ? 0 : 8
                            color: parent.parent.picked ? (Tokens.mono ? Tokens.ink : sheet.t.accent) : (Tokens.mono ? Tokens.paper : Tokens.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05))
                            border.width: Tokens.mono && !parent.parent.picked ? 1 : 0; border.color: Tokens.ink
                            PathIcon { anchors.centerIn: parent; path: Icons.starter(modelData.kind); size: 18; color: parent.parent.parent.picked ? (Tokens.mono ? Tokens.paper : "#FFFFFF") : sheet.c.text }
                        }
                        FxIcon { visible: modelData.jobs === true; iconId: "jobs"; size: 32 }
                        Column {
                            width: parent.width
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.title; color: sheet.c.text; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.family: sheet.t.font }
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.sub; color: sheet.c.muted; font.pixelSize: Theme.fs(11); font.family: sheet.t.font }
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        enabled: !modelData.later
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
        }

        // The focused starter's settings
        Rectangle { width: parent.width; height: 1; color: sheet.c.divider }
        Item {
            width: parent.width; height: 160
            // A picture of where its icon shows (dropped on its icon)
            Rectangle {
                id: preview
                visible: sheet.focusKind === "drop"
                width: 300; height: 150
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
                x: sheet.focusKind === "drop" ? 316 : 0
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
                        folder: qsTr("New files in this folder start it once they’ve finished arriving. Files already there aren’t new."),
                        usb: qsTr("When a drive is plugged in, its new files in this folder start it. Leave the name empty for any drive."),
                        times: qsTr("Zirah Jobs runs it on time and keeps its log; it shows up there as a job. It uses the start box’s “Files to use”."),
                        login: qsTr("The first time you log in each day. It uses the start box’s “Files to use”."),
                        wifi: qsTr("When this computer joins the network. It uses the start box’s “Files to use”.")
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
