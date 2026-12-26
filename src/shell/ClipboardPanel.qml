import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// Clipboard history, Super+V (canvas board TypingClipboardEmoji, steps
// "Clipboard" and "Turn on"; clipboard.h). The first Super+V asks whether
// to keep a history at all; after that: your last copies, by the text
// cursor's app, pins first. Type to search; ↑↓ move, Enter pastes, Shift+Enter
// pastes as plain text, Ctrl+P pins, Delete forgets one, Esc closes. A copy
// that was marked or looked secret shows only that it came.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray" || mono
    readonly property bool shown: Clipboard.open
    readonly property bool asking: Clipboard.state === "ask"
    // Room around the card for its shadow
    readonly property int pad: 12
    width: 444
    height: 544

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop, -1, Layer.KeyboardNone, "zirah-clipboard", 140, 0, 0, 0)
        updateInput()
        if (shown) opened()
        presence.ready = true
    }
    // Made at the first Super+V (MainParts.qml), on the screen while open
    Presence { id: presence; window: win; shown: win.shown }
    function opened() { search.text = ""; filter = "all"; current = 0; Qt.callLater(() => keys.forceActiveFocus()) }
    function updateInput() {
        if (shown) Layer.setInputRect(win, 0, 0, width, height)
        else Layer.setInputRect(win, 0, 0, 1, 1)
        // On demand, as the panels and the launcher: the panel gets the keyboard
        // when it opens, and a click elsewhere takes it away and closes it
        // (exclusive kept it, so a click outside never closed it; 10 Dec 2026)
        Layer.setKeyboard(win, shown ? Layer.KeyboardOnDemand : Layer.KeyboardNone)
    }
    onShownChanged: {
        updateInput()
        if (shown) opened()
        repaint.kick()
    }
    onActiveChanged: if (!active && shown && openedFor > 400) Clipboard.close()
    property int openedFor: 0
    Timer { running: win.shown; interval: 450; onTriggered: win.openedFor = 450 }
    Repainter { id: repaint }
    // Super+V (zirah-shell --clipboard, the shell's D-Bus)
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    // ---- What's listed -------------------------------------------------------------
    property string filter: "all"
    property int current: 0
    readonly property var shownItems: {
        const q = search.text.toLowerCase()
        return Clipboard.items.filter((it) => {
            if (filter === "pinned" && !it.pinned) return false
            if (filter === "text" && it.kind !== "text" && it.kind !== "colour") return false
            if (filter === "pictures" && it.kind !== "picture") return false
            if (filter === "links" && it.kind !== "link") return false
            if (filter === "files" && it.kind !== "files") return false
            if (q !== "" && (it.text + " " + it.app + " " + it.detail).toLowerCase().indexOf(q) < 0) return false
            return true
        })
    }
    function ago(ms) {
        const s = Math.max(0, (Date.now() - ms) / 1000)
        if (s < 60) return qsTr("just now")
        if (s < 3600) return qsTr("%1 min ago").arg(Math.floor(s / 60))
        if (s < 86400) return qsTr("%1 h ago").arg(Math.floor(s / 3600))
        return Say.date(new Date(ms), "d MMM")
    }
    function pasteCurrent(plain) {
        const it = shownItems[current]
        if (it && it.kind !== "secret") Clipboard.paste(it.id, plain)
    }

    Item {
        anchors.fill: parent
        anchors.margins: win.pad
        opacity: win.shown ? 1 : 0
        // In the question, the card is as tall as what it says
        Glass { kind: "pop"; width: parent.width; height: win.asking ? askCol.implicitHeight + 70 : parent.height }

        FocusScope {
            id: keys
            anchors.fill: parent
            focus: true
            Keys.onEscapePressed: Clipboard.close()
            Keys.onPressed: (e) => {
                if (win.asking) return
                if (e.key === Qt.Key_Down) { win.current = Math.min(win.shownItems.length - 1, win.current + 1); list.positionViewAtIndex(win.current, ListView.Contain); e.accepted = true }
                else if (e.key === Qt.Key_Up) { win.current = Math.max(0, win.current - 1); list.positionViewAtIndex(win.current, ListView.Contain); e.accepted = true }
                else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) { win.pasteCurrent((e.modifiers & Qt.ShiftModifier) !== 0); e.accepted = true }
                else if (e.key === Qt.Key_P && (e.modifiers & Qt.ControlModifier)) {
                    const it = win.shownItems[win.current]; if (it) Clipboard.pin(it.id, !it.pinned); e.accepted = true
                } else if (e.key === Qt.Key_Delete) {
                    const it = win.shownItems[win.current]; if (it) Clipboard.remove(it.id); e.accepted = true
                }
            }

            // Head: the name, its keys, settings
            Row {
                id: head
                x: 16; y: 14
                spacing: 8
                Rectangle {
                    width: 26; height: 26; radius: win.square ? 0 : 7
                    color: win.mono ? "transparent" : Qt.alpha(win.t.accent, 0.14)
                    border.width: win.mono ? 1 : 0; border.color: win.t.text
                    Text { anchors.centerIn: parent; text: "📋"; font.pixelSize: Theme.fs(13) }
                }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Clipboard"); color: win.t.text
                       font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Repeater {
                    model: ["Super", "V"]
                    delegate: Rectangle {
                        required property string modelData
                        anchors.verticalCenter: parent.verticalCenter
                        width: capText.implicitWidth + 10; height: 18; radius: win.square ? 0 : 4
                        color: win.mono ? "transparent" : win.t.segBg; border.width: 1; border.color: win.mono ? win.t.text : win.t.divider
                        Text { id: capText; anchors.centerIn: parent; text: parent.modelData; color: win.t.text
                               font.family: win.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold }
                    }
                }
            }
            Text {
                id: gear
                anchors.right: parent.right; anchors.rightMargin: 16; y: 16
                text: "⚙"; color: win.t.muted; font.pixelSize: Theme.fs(15)
                MouseArea { id: gearMouse; anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; hoverEnabled: true
                            onClicked: { Clipboard.close(); Shell.openSettingsPage("input/typing") } }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Clipboard settings")
                HoverTip { target: gear; hovered: gearMouse.containsMouse; text: qsTr("Settings") }
            }

            // ---- The first time: keep a history? ----------------------------------------
            Column {
                id: askCol
                visible: win.asking
                x: 16; y: 54
                width: parent.width - 32
                spacing: 12
                // Copies stacked, as on the board
                Rectangle {
                    width: parent.width; height: 120; radius: win.square ? 0 : 10
                    color: win.mono ? "transparent" : Qt.alpha(win.t.accent, 0.08)
                    border.width: win.mono ? 1 : 0; border.color: win.t.text
                    Repeater {
                        model: [{ x: 70, y: 26, r: -6, g: "▤" }, { x: 150, y: 16, r: 3, g: "✂" }, { x: 120, y: 58, r: -2, g: "▣" }, { x: 210, y: 50, r: 5, g: "T" }]
                        delegate: Rectangle {
                            required property var modelData
                            x: modelData.x; y: modelData.y; rotation: modelData.r
                            width: 120; height: 46; radius: win.square ? 0 : 6
                            color: win.t.popSolid; border.width: 1; border.color: win.t.divider
                            Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: parent.modelData.g; color: win.t.accent; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                            Column { x: 30; anchors.verticalCenter: parent.verticalCenter; spacing: 5
                                     Rectangle { width: 70; height: 4; radius: 2; color: win.t.divider }
                                     Rectangle { width: 50; height: 4; radius: 2; color: win.t.divider } }
                        }
                    }
                }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Keep a history of what you copy?"); color: win.t.text
                       font.family: win.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Super+V then shows your last copies, so you can paste one from earlier.")
                       color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
                Repeater {
                    model: [qsTr("<b>Your last 25 copies</b>, text, pictures, links and files, until you log out."),
                            qsTr("<b>Never passwords.</b> Zirah Passwords and the keyring mark their copies secret, so they're skipped."),
                            qsTr("<b>Only on this computer.</b> Nothing is synced or sent, and other apps never see the history.")]
                    delegate: Row {
                        required property string modelData
                        width: parent.width
                        spacing: 8
                        Text { text: "✓"; color: win.mono ? win.t.text : "#16A34A"; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                        Text { width: parent.width - 22; wrapMode: Text.Wrap; textFormat: Text.StyledText; text: parent.modelData
                               color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    FButton { text: qsTr("Not now"); onClicked: Clipboard.answer(false) }
                    FButton { text: qsTr("Turn on"); primary: true; onClicked: Clipboard.answer(true) }
                }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Not now: Super+V pastes only what you copied last, as today.")
                       color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(10.5) }
            }

            // ---- The history ------------------------------------------------------------
            Column {
                visible: !win.asking
                x: 14; y: 50
                width: parent.width - 28
                spacing: 8
                Rectangle {
                    width: parent.width; height: 32; radius: win.square ? 0 : 7
                    color: win.t.fieldBg || win.t.popSolid; border.width: 1; border.color: win.mono ? win.t.text : win.t.divider
                    Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: "⌕"; color: win.t.muted; font.pixelSize: Theme.fs(14) }
                    TextInput {
                        id: search
                        x: 30; width: parent.width - 40; anchors.verticalCenter: parent.verticalCenter
                        color: win.t.fieldText || win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                        focus: true
                        onTextChanged: win.current = 0
                        Text { visible: search.text === ""; text: qsTr("Search your copies"); color: win.t.muted; font: search.font }
                        Accessible.role: Accessible.EditableText
                        Accessible.name: qsTr("Search your copies")
                    }
                }
                Row {
                    spacing: 5
                    Repeater {
                        model: [{ v: "all", l: qsTr("All") }, { v: "pinned", l: qsTr("Pinned") }, { v: "text", l: qsTr("Text") },
                                { v: "pictures", l: qsTr("Pictures") }, { v: "links", l: qsTr("Links") }, { v: "files", l: qsTr("Files") }]
                        delegate: Rectangle {
                            required property var modelData
                            readonly property bool on: win.filter === modelData.v
                            width: chipText.implicitWidth + 16; height: 22; radius: win.square ? 0 : 11
                            color: on ? (win.mono ? win.t.text : win.t.accent) : (win.mono ? "transparent" : win.t.segBg)
                            border.width: win.mono ? 1 : 0; border.color: win.t.text
                            Text { id: chipText; anchors.centerIn: parent; text: parent.modelData.l; color: parent.on ? win.t.onAccent : win.t.text
                                   font.family: win.t.font; font.pixelSize: Theme.fs(11) }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { win.filter = parent.modelData.v; win.current = 0 } }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.l
                            Accessible.checked: on
                        }
                    }
                }
                ListView {
                    id: list
                    width: parent.width
                    height: win.height - 2 * win.pad - 50 - 32 - 22 - 16 - 44
                    clip: true
                    spacing: 3
                    model: win.shownItems
                    section.property: "pinned"
                    section.delegate: Text {
                        required property string section
                        topPadding: 6; bottomPadding: 3; leftPadding: 4
                        text: section === "true" ? qsTr("PINNED") : qsTr("RECENT")
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold; font.letterSpacing: 0.6
                    }
                    delegate: Rectangle {
                        id: row
                        required property var modelData
                        required property int index
                        readonly property bool sel: index === win.current
                        readonly property bool secret: modelData.kind === "secret"
                        width: list.width; height: 46
                        radius: win.square ? 0 : 7
                        color: sel ? (win.mono ? "transparent" : Qt.alpha(win.t.accent, 0.12)) : rowArea.containsMouse ? win.t.hover : "transparent"
                        border.width: sel ? 1 : 0; border.color: win.mono ? win.t.text : Qt.alpha(win.t.accent, 0.5)
                        Accessible.role: Accessible.ListItem
                        Accessible.name: secret ? qsTr("Never kept: %1").arg(modelData.why) : (modelData.text || modelData.detail)
                        MouseArea { id: rowArea; anchors.fill: parent; hoverEnabled: true; enabled: !row.secret
                                    onClicked: { win.current = row.index; win.pasteCurrent(false) } }
                        // What it is: a picture, a colour, or a sign for the kind
                        Rectangle {
                            id: thumb
                            x: 6; anchors.verticalCenter: parent.verticalCenter
                            width: 34; height: 34; radius: win.square ? 0 : 6
                            color: row.modelData.kind === "colour" ? row.modelData.text.trim()
                                 : row.secret ? win.t.segBg
                                 : row.modelData.kind === "files" ? Qt.alpha("#EF4444", 0.14)
                                 : row.modelData.kind === "link" ? Qt.alpha("#16A34A", 0.14) : Qt.alpha(win.t.accent, 0.14)
                            border.width: 1; border.color: win.t.divider
                            Image {
                                visible: row.modelData.kind === "picture"
                                anchors.fill: parent
                                anchors.margins: 1
                                fillMode: Image.PreserveAspectCrop
                                clip: true
                                source: row.modelData.kind === "picture" ? "image://clipboard/" + row.modelData.id : ""
                                sourceSize: Qt.size(68, 68)
                                asynchronous: true
                            }
                            Text {
                                visible: row.modelData.kind !== "picture" && row.modelData.kind !== "colour"
                                anchors.centerIn: parent
                                text: row.secret ? "🔒" : row.modelData.kind === "files" ? "📄" : row.modelData.kind === "link" ? "🔗" : "T"
                                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
                            }
                        }
                        Column {
                            x: 50; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 50 - 52
                            spacing: 2
                            Text {
                                width: parent.width; elide: Text.ElideRight; maximumLineCount: 1
                                text: row.secret ? (row.modelData.app ? qsTr("A copy from %1").arg(row.modelData.app) : qsTr("A copy"))
                                    : row.modelData.kind === "picture" ? qsTr("Picture, %1").arg(row.modelData.detail)
                                    : row.modelData.kind === "files" ? row.modelData.detail
                                    : row.modelData.text.replace(/\s+/g, " ").trim()
                                color: row.secret ? win.t.muted : win.t.text; font.italic: row.secret
                                font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                            }
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: (row.secret ? qsTr("Never kept: %1").arg(row.modelData.why) + " · " : "")
                                      + (row.modelData.app ? row.modelData.app + " · " : "") + win.ago(row.modelData.time)
                                color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(10.5)
                            }
                        }
                        // Pin, and Enter on the chosen one
                        Rectangle {
                            visible: row.sel && !row.secret
                            anchors.right: pinMark.left; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                            width: 38; height: 26; radius: win.square ? 0 : 4
                            color: win.mono ? "transparent" : win.t.segBg; border.width: 1; border.color: win.t.divider
                            Column { anchors.centerIn: parent
                                     Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Enter"); color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(8.5); font.weight: Font.Bold }
                                     Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("paste"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(8) } }
                        }
                        Text {
                            id: pinMark
                            visible: !row.secret && (row.modelData.pinned || rowArea.containsMouse || row.sel)
                            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                            text: "📌"; opacity: row.modelData.pinned ? 1 : 0.35; font.pixelSize: Theme.fs(13)
                            MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor
                                        onClicked: Clipboard.pin(row.modelData.id, !row.modelData.pinned) }
                            Accessible.role: Accessible.Button
                            Accessible.name: row.modelData.pinned ? qsTr("Unpin") : qsTr("Pin")
                            // (a HoverHandler: the row under it stays hovered, so the pin stays; Ctrl+P pins the chosen one)
                            HoverHandler { id: pinHover }
                            HoverTip { target: pinMark; hovered: pinHover.hovered; text: (row.modelData.pinned ? qsTr("Unpin") : qsTr("Pin")) + (row.sel ? " (Ctrl+P)" : "") }
                        }
                    }
                    Text {
                        visible: list.count === 0
                        anchors.centerIn: parent
                        width: list.width - 40; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                        text: Clipboard.items.length === 0 ? qsTr("Nothing copied yet. Copies show here from now on.") : qsTr("Nothing like that.")
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
            // Foot: how many, where, and Clear
            Item {
                visible: !win.asking
                x: 16; width: parent.width - 32
                anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                height: 20
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    readonly property int count: Clipboard.items.length
                    readonly property string forget: (Shell.prefs["clip.forget"] || "logout") === "hour" ? qsTr("each gone after an hour")
                                                   : (Shell.prefs["clip.forget"] || "logout") === "never" ? qsTr("kept until you clear them") : qsTr("gone when you log out")
                    text: "🔒 " + (count === 1 ? qsTr("1 copy · on this computer · %1").arg(forget)
                                               : qsTr("%n copies · on this computer · %1", "", count).arg(forget))
                    color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(10.5)
                }
                Text {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Clear"); color: win.t.accent; font.family: win.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                    MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: Clipboard.clear() }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Clear the history (pins stay)")
                }
            }
        }
    }
}
