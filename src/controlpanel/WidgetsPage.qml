import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Widgets & plugins (the canvas board WidgetsPlugins, step
// "Make your own", 21 Dec 2026; src/widgets/CONTRACT.md): what was added, what
// each reads and where it may go online, the "Scripts on the bar" switch,
// "Make a widget" (a template in your own folder, edited beside the list and
// drawn live in every look and in Urdu) and "Add from a file…" (the .zwidget
// files in Downloads, Documents and Desktop, or one dropped on the page; the
// widget host then shows what it reads before anything is added).
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool wide: width >= 760
    // What was added: Zirah's own only where they're on the desktop or the bar
    readonly property var rows: WidgetSettings.added.filter(w => w.kind !== "zirah" || w.placed > 0 || w.bar)
    readonly property var own: rows.filter(w => w.kind === "own")
    property string editing: ""          // the own widget open in the editor (its folder's name)
    property string keyed: ""            // a shared widget with keys, its keys shown beside the list (0.9.7)
    property bool naming: false          // "Make a widget" asks for its name
    // Scrolls the page (the nearest Flickable above it) until the item shows:
    // the name's card opens below the list, often under the window's edge
    function bringIntoView(item) {
        let f = page.parent
        while (f && f.contentY === undefined) f = f.parent
        if (!f || !item) return
        const p = item.mapToItem(f.contentItem, 0, 0)
        const bottom = p.y + item.height + 16
        if (bottom > f.contentY + f.height) f.contentY = Math.min(bottom - f.height, Math.max(0, f.contentHeight - f.height))
        else if (p.y < f.contentY) f.contentY = Math.max(0, p.y - 16)
    }

    function tell(why) { if (why && page.host) page.host.toast(why) }
    // The first of yours opens in the editor, as on the board
    onOwnChanged: if (editing === "" && own.length > 0) editing = own[0].name
    Component.onCompleted: WidgetSettings.refresh()
    Connections { target: WidgetSettings; function onFailed(why) { page.tell(why) } }

    // Keys: asked of the host for every own and shared one
    onRowsChanged: { for (const w of rows) if (w.kind !== "zirah") WidgetSettings.loadKeys(w.widget) }
    function keysOf(w) { return WidgetSettings.keys[w.widget] || [] }
    // What a widget is, what it reads and where it goes online, in a line
    function subOf(w) {
        const reads = w.reads || [], online = w.online || []
        const parts = [w.bar ? qsTr("Widget and bar item") : qsTr("Widget")]
        const ks = keysOf(w)
        if (ks.length > 0) {
            const set = ks.filter(k => k.set)
            parts.push(set.length > 0 ? qsTr("key for %1").arg(set.map(k => k.host).join(", ")) : qsTr("no key yet"))
        }
        // Zirah's own: the host's words for what it reads ("Zirah’s weather"), already translated
        if (w.kind === "zirah" && w.readsWords) {
            parts.push(w.readsWords)
        } else {
            const names = { battery: qsTr("the battery"), computer: qsTr("processor and memory use"), weather: qsTr("the weather"), calendar: qsTr("your calendar") }
            const known = w.kind === "zirah" ? reads.filter(r => names[r] !== undefined) : reads
            if (known.length > 0) parts.push(qsTr("reads %1").arg(known.map(r => names[r] || r).join(", ")))
            if (online.length > 0) parts.push(qsTr("online: %1").arg(online.join(", ")))
            if (known.length === 0 && online.length === 0) parts.push(qsTr("reads nothing"))
        }
        return parts.join(" · ")
    }
    function pillOf(w) {
        if (keysOf(w).some(k => k.state !== "ok")) return { text: qsTr("Needs a key"), tone: "warn" }
        return w.kind === "own" ? { text: qsTr("Yours"), tone: "info" }
             : w.kind === "shared" ? { text: qsTr("Shared"), tone: "warn" }
             : { text: qsTr("Zirah’s"), tone: "ok" }
    }
    readonly property var zirahHues: ({ "zirah/clock": "#4338CA", "zirah/weather": "#D97706", "zirah/events": "#2563EB", "zirah/computer": "#0E7490",
                                        "zirah/battery": "#16A34A", "zirah/notes": "#CA8A04", "zirah/worldclocks": "#0369A1", "zirah/photo": "#BE185D" })
    function hueOf(w) { return w.kind === "own" ? "#E11D48" : w.kind === "shared" ? "#15803D" : (zirahHues[w.widget] || "#475569") }
    readonly property var extraIcons: ({
        events: "M4 6h16v14H4z M4 10h16 M8 3v4 M16 3v4",
        globe: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M5.6 6.6c2.6 1.6 2.6 9.2 0 10.8 M18.4 6.6c-2.6 1.6-2.6 9.2 0 10.8",
        photo: "M4 5h16v14H4z M4 16l5-5 4 4 3-3 4 4 M15.5 8.5h.01"
    })
    function iconOf(w) {
        if (w.symbol && extraIcons[w.symbol]) return extraIcons[w.symbol]
        if (w.symbol && BarItems.symbols[w.symbol]) return BarItems.symbols[w.symbol]
        return (w.online || []).length > 0 ? extraIcons.globe : BarItems.symbolPath("puzzle")
    }

    function askRemove(w) {
        const body = w.kind === "own" ? qsTr("It comes off the desktop and the bar, and its folder goes to the Trash.")
                   : w.kind === "shared" ? qsTr("It comes off the desktop and the bar, and is deleted. The .zwidget file you added it from stays where it is.")
                   : qsTr("It comes off the desktop and the bar. “Add widgets…” in the desktop’s menu adds it again.")
        page.host.confirm.ask(qsTr("Remove “%1”?").arg(w.title), body, qsTr("Remove"), () => {
            if (w.kind === "own" && page.editing === w.name) page.editing = ""
            page.tell(WidgetSettings.remove(w.widget))
        })
    }
    function makeIt() {
        const r = WidgetSettings.make(nameField.text)
        if (r.why) { tell(r.why); return }
        naming = false
        nameField.text = ""
        editing = r.name
    }
    function pickFile() {
        const files = WidgetSettings.widgetFiles()
        if (files.length === 0) { tell(qsTr("There are no .zwidget files in Downloads, Documents or Desktop. You can also drop one on this page.")); return }
        page.host.picker.open(qsTr("Add a widget from a file"), files, "", (v) => page.tell(WidgetSettings.addFile(v)))
    }

    // A small flat button with a line icon (Edit, Remove)
    component IconButton: Item {
        id: ib
        property string icon
        property string label
        signal clicked()
        width: 28; height: 28
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: label
        Keys.onSpacePressed: ib.clicked()
        Keys.onReturnPressed: ib.clicked()
        Rectangle {
            anchors.fill: parent
            radius: page.c.square ? 0 : 6
            color: ibMouse.pressed ? Paint.alpha(page.c.text, 0.12) : ibMouse.containsMouse ? page.c.hover : "transparent"
            border.width: ib.activeFocus ? 2 : 0
            border.color: page.c.mono ? page.c.text : page.c.accent
        }
        PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2; path: ib.icon; color: ibMouse.containsMouse ? page.c.text : page.c.muted }
        MouseArea { id: ibMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: ib.clicked() }
        HoverTip { target: ib; hovered: ibMouse.containsMouse; text: ib.label }
    }

    Item {
        id: body
        width: parent.width
        height: page.wide ? Math.max(left.height, right.height) : left.height + 16 + right.height

        // ---- What you added, the scripts switch, Make and Add ----
        Column {
            id: left
            anchors.left: parent.left
            width: page.wide ? Math.round(Math.max(300, Math.min(400, body.width * 0.4))) : body.width
            spacing: 12

            Card {
                width: parent.width
                Repeater {
                    model: page.rows
                    delegate: Rectangle {
                        id: row
                        required property var modelData
                        required property int index
                        readonly property var w: modelData
                        readonly property bool mine: w.kind === "own"
                        readonly property bool keyed: page.keysOf(w).length > 0
                        readonly property bool open: mine ? page.editing === w.name : keyed && page.keyed === w.widget
                        function pick() {
                            if (mine) { page.editing = w.name; page.keyed = "" }
                            else if (keyed) { page.keyed = w.widget; page.editing = "" }
                        }
                        width: parent.width
                        height: Math.max(54, texts.implicitHeight + 20)
                        color: "transparent"
                        activeFocusOnTab: mine || keyed
                        Keys.onReturnPressed: pick()
                        Keys.onSpacePressed: pick()
                        Accessible.role: mine || keyed ? Accessible.Button : Accessible.StaticText
                        Accessible.name: w.title + ", " + page.subOf(w) + ", " + page.pillOf(w).text
                        Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: page.c.divider }
                        // The open one tinted (inside the card's corners), the others when the pointer is on them
                        Rectangle {
                            anchors.fill: parent; anchors.margins: 4
                            radius: page.c.itemRadius
                            color: row.open && !page.c.mono ? Paint.alpha(page.c.accent, page.t.dark ? 0.16 : 0.08)
                                 : rowMouse.containsMouse && (row.mine || row.keyed) ? page.c.hover : "transparent"
                        }
                        // The open one: a mark at its start (Mono too, which has no tint)
                        Rectangle {
                            visible: row.open
                            anchors.left: parent.left; anchors.leftMargin: 4
                            width: 3; height: parent.height - 18; anchors.verticalCenter: parent.verticalCenter
                            color: page.c.mono ? page.c.text : page.c.accent
                        }
                        Rectangle {
                            visible: row.activeFocus
                            anchors.fill: parent; anchors.margins: 2
                            radius: page.c.square ? 0 : 6
                            color: "transparent"; border.width: 2; border.color: page.c.mono ? page.c.text : page.c.accent
                        }
                        MouseArea {
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: row.mine || row.keyed
                            cursorShape: Qt.PointingHandCursor
                            onClicked: row.pick()
                        }
                        NetIconBox {
                            id: rowIcon
                            anchors.left: parent.left; anchors.leftMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            width: 32
                            hue: page.hueOf(row.w)
                            path: page.iconOf(row.w)
                        }
                        Column {
                            id: texts
                            anchors.left: rowIcon.right; anchors.leftMargin: 10
                            anchors.right: tools.left; anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 1
                            Text {
                                width: parent.width
                                text: row.w.title || row.w.widget
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: page.c.text
                                font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            }
                            Text {
                                width: parent.width
                                text: page.subOf(row.w)
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                color: page.c.muted
                                font.family: page.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                        Row {
                            id: tools
                            anchors.right: parent.right; anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            NetPill {
                                anchors.verticalCenter: parent.verticalCenter
                                text: page.pillOf(row.w).text
                                tone: page.pillOf(row.w).tone
                                fontSize: 10.5
                            }
                            Item { width: 4; height: 1 }
                            IconButton {
                                visible: row.mine
                                anchors.verticalCenter: parent.verticalCenter
                                icon: "M4 20h4L19 9l-4-4L4 16z M13.5 6.5l4 4"
                                label: qsTr("Edit %1").arg(row.w.title)
                                onClicked: page.editing = row.w.name
                            }
                            IconButton {
                                anchors.verticalCenter: parent.verticalCenter
                                opacity: WidgetSettings.hostRunning ? 1 : 0.4
                                icon: "M5 7h14 M10 4h4 M7 7l1 13h8l1-13 M10 11v6 M14 11v6"
                                label: qsTr("Remove %1").arg(row.w.title)
                                onClicked: WidgetSettings.hostRunning ? page.askRemove(row.w) : page.tell(WidgetSettings.remove(row.w.widget))
                            }
                        }
                    }
                }
                Text {
                    visible: WidgetSettings.loaded && page.rows.length === 0
                    x: 16; width: parent.width - 32
                    topPadding: 14; bottomPadding: 14
                    text: qsTr("Nothing added yet. Zirah’s own widgets are added from the desktop: “Add widgets…” in its menu.")
                    wrapMode: Text.Wrap
                    color: page.c.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            Text {
                width: parent.width
                visible: WidgetSettings.loaded && !WidgetSettings.hostRunning
                text: qsTr("The widget host isn’t running, so nothing here can change now; your own widgets can still be made and edited. It starts with the desktop.")
                wrapMode: Text.Wrap
                color: page.c.warn
                font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }

            Card {
                width: parent.width
                SettingRow {
                    title: qsTr("Scripts on the bar")
                    subtitle: WidgetSettings.scripts
                        ? qsTr("On. A script in ~/.local/share/zirah/bar-scripts prints a few lines every few seconds; Zirah shows them on the bar. It runs walled off, like a plugin.")
                        : qsTr("Off. A script prints a few lines every few seconds; Zirah shows them on the bar. It runs walled off, like a plugin.")
                    divider: false
                    Toggle {
                        name: qsTr("Scripts on the bar")
                        checked: WidgetSettings.scripts
                        enabled: WidgetSettings.hostRunning
                        onToggled: (on) => page.tell(WidgetSettings.setScripts(on))
                    }
                }
            }

            Flow {
                width: parent.width
                spacing: 8
                PushButton {
                    primary: true
                    text: qsTr("Make a widget")
                    onClicked: { page.naming = true; nameField.input.forceActiveFocus(); Qt.callLater(() => page.bringIntoView(nameCard)) }
                }
                PushButton { text: qsTr("Add from a file…"); onClicked: page.pickFile() }
            }

            // "Make a widget": its name first
            Card {
                id: nameCard
                width: parent.width
                visible: page.naming
                padding: 14
                spacing: 8
                Text {
                    width: parent.width
                    text: qsTr("What is it called? It starts as a Pomodoro clock you can change.")
                    wrapMode: Text.Wrap
                    color: page.c.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Field {
                    id: nameField
                    width: parent.width
                    name: qsTr("Name")
                    placeholder: qsTr("Pomodoro")
                    onAccepted: page.makeIt()
                }
                Row {
                    spacing: 8
                    PushButton { primary: true; text: qsTr("Make"); enabled: nameField.text.trim() !== ""; onClicked: page.makeIt() }
                    PushButton { text: qsTr("Cancel"); onClicked: { page.naming = false; nameField.text = "" } }
                }
            }
        }

        // ---- The one open: its keys, its code and its live pictures ----
        Column {
            id: right
            anchors.right: parent.right
            y: page.wide ? 0 : left.height + 16
            width: page.wide ? body.width - left.width - 18 : body.width
            spacing: 14
            WidgetKeys {
                width: parent.width
                widget: page.editing !== "" ? "own/" + page.editing : page.keyed
                host: page.host
            }
            WidgetEditor {
                id: editor
                visible: page.editing !== ""
                width: parent.width
                name: page.editing
                host: page.host
            }
            Card {
                id: empty
                visible: page.editing === "" && page.keyed === ""
                width: parent.width
                padding: 16
                spacing: 6
                Text {
                    width: parent.width
                    text: qsTr("Your own widgets")
                    color: page.c.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
                }
                Text {
                    width: parent.width
                    text: qsTr("“Make a widget” starts one from a template in your own folder. It shows here live in all six looks and in Urdu, and reloads each time you save.")
                    wrapMode: Text.Wrap
                    color: page.c.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }

        // A .zwidget dropped anywhere on the page
        DropArea {
            id: drop
            anchors.fill: parent; anchors.margins: -8
            onEntered: (drag) => { if (drag.hasUrls && drag.urls.some(u => String(u).toLowerCase().endsWith(".zwidget"))) drag.accept(Qt.CopyAction); else drag.accepted = false }
            onDropped: (d) => {
                const u = d.urls.find(x => String(x).toLowerCase().endsWith(".zwidget"))
                if (u) { page.tell(WidgetSettings.addFile(String(u))); d.accept(Qt.CopyAction) }
            }
        }
        Rectangle {
            visible: drop.containsDrag
            anchors.fill: parent; anchors.margins: -8
            radius: page.c.radius
            color: page.c.mono ? "transparent" : Paint.alpha(page.c.accent, 0.06)
            border.width: 2; border.color: page.c.mono ? page.c.text : page.c.accent
        }
    }
}
