import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Widgets & plugins › one of your widgets, open (the board WidgetsPlugins,
// step "Make your own"): its widget.qml with simple colours, saved with
// Ctrl+S, "Share as a file…" (NAME.zwidget in Documents), and the widget
// drawn live by zirah-widget-walled in the six looks and in Urdu, again after
// every save. What the walled program says is wrong shows under the code.
Card {
    id: ed
    property string name: ""            // the folder's name (own/NAME)
    property var host
    padding: 14
    spacing: 10
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    property string loadedName: ""
    property string savedText: ""
    property string current: ""         // the code as it is now (kept for the save when the page goes)
    readonly property bool dirty: loadedName !== "" && current !== savedText
    // The widget's name as its code says it
    readonly property string title: {
        const m = /\btitle\s*:\s*(?:qsTr\s*\(\s*)?"([^"\n]{1,80})"/.exec(current)
        return m ? m[1] : name
    }

    // The colours of the board's code, for the look
    readonly property bool darkCode: t.dark && !c.mono
    readonly property var ink: c.mono ? { kw: c.text, ty: c.text, st: c.text, cm: c.text, tx: c.text }
                             : darkCode ? { kw: "#C4B5FD", ty: "#93C5FD", st: "#86EFAC", cm: Qt.rgba(1, 1, 1, 0.5), tx: "#E4E4E7" }
                             : { kw: "#7C3AED", ty: "#1D4ED8", st: "#15803D", cm: "#64748B", tx: "#0F172A" }
    readonly property color codeBg: c.mono ? c.bg : darkCode ? "#18181B" : t.style === "unix" ? "#E6E8EE" : t.style === "gray" ? "#FFFFFF" : "#F8FAFC"
    readonly property color codeBorder: c.mono || c.square ? c.text : c.divider

    function load() {
        loadedName = name
        savedText = name !== "" ? WidgetSettings.read(name) : ""
        code.text = savedText
        current = savedText
        code.cursorPosition = 0
        flick.contentX = 0; flick.contentY = 0
    }
    function save() {
        if (!dirty) return true
        const why = WidgetSettings.save(loadedName, current)
        if (why) { if (host) host.toast(why); return false }
        savedText = current
        return true
    }
    function share() {
        if (!save()) return
        const r = WidgetSettings.share(loadedName)
        if (!host) return
        if (r.why) { host.toast(r.why); return }
        host.toast(qsTr("Saved as %1. Anyone can add it with “Add from a file…”.").arg(r.shown))
    }
    function goToLine(line) {
        const lines = code.text.split("\n")
        let pos = 0
        for (let i = 0; i < Math.min(line - 1, lines.length); ++i) pos += lines[i].length + 1
        code.cursorPosition = Math.min(pos, code.length)
        code.forceActiveFocus()
    }
    // Another of yours opened: what was typed in this one is kept
    onNameChanged: {
        if (dirty) WidgetSettings.save(loadedName, current)
        load()
    }
    Component.onCompleted: load()
    Component.onDestruction: if (dirty) WidgetSettings.save(loadedName, current)

    Shortcut { sequences: [StandardKey.Save]; enabled: ed.visible && ed.loadedName !== ""; onActivated: ed.save() }

    WidgetPreview { id: preview; name: ed.loadedName; active: ed.visible && ed.loadedName !== "" }

    // ---- Its name and folder ----
    Flow {
        width: parent.width
        spacing: 8
        Text {
            id: edTitle
            text: ed.title
            color: ed.c.text
            font.family: ed.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
            Accessible.role: Accessible.Heading
        }
        Text {
            height: edTitle.height; verticalAlignment: Text.AlignBottom; bottomPadding: 1
            text: WidgetSettings.folderText(ed.loadedName)
            textFormat: Text.PlainText
            color: ed.c.muted
            font.family: ed.t.monoFont; font.pixelSize: Theme.fs(11)
            LayoutMirroring.enabled: false
        }
    }

    // ---- The code, left to right in every language ----
    Rectangle {
        id: box
        width: parent.width
        height: Math.min(Math.max(240, code.contentHeight + 22), 540)
        radius: ed.c.itemRadius
        color: ed.codeBg
        border.width: 1
        border.color: ed.codeBorder
        LayoutMirroring.enabled: false
        LayoutMirroring.childrenInherit: true
        MouseArea { anchors.fill: parent; cursorShape: Qt.IBeamCursor; onClicked: code.forceActiveFocus() }

        Flickable {
            id: flick
            anchors.fill: parent; anchors.margins: 1
            clip: true
            contentWidth: Math.max(width, code.contentWidth + 26)
            contentHeight: code.contentHeight + 20
            boundsBehavior: Flickable.StopAtBounds
            function ensureVisible(r) {
                if (contentX >= r.x - 12) contentX = Math.max(0, r.x - 12)
                else if (contentX + width <= r.x + r.width + 12) contentX = r.x + r.width + 12 - width
                if (contentY >= r.y - 10) contentY = Math.max(0, r.y - 10)
                else if (contentY + height <= r.y + r.height + 10) contentY = r.y + r.height + 10 - height
            }
            TextEdit {
                id: code
                x: 12; y: 10
                width: Math.max(10, flick.width - 24)
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.NoWrap
                horizontalAlignment: TextEdit.AlignLeft
                color: ed.ink.tx
                font.family: ed.t.monoFont; font.pixelSize: Theme.fs(12)
                // Code as typed: "=>" and "===" stay two and three characters
                font.features: { "liga": 0, "calt": 0, "dlig": 0 }
                selectByMouse: true
                persistentSelection: true
                selectionColor: ed.c.mono ? ed.c.text : ed.c.accent
                selectedTextColor: ed.c.mono ? ed.c.bg : ed.t.onAccent
                tabStopDistance: 4 * metrics.advanceWidth
                activeFocusOnTab: true
                Accessible.role: Accessible.EditableText
                Accessible.name: qsTr("The code of %1").arg(ed.title)
                onTextChanged: ed.current = text
                onCursorRectangleChanged: flick.ensureVisible(cursorRectangle)
                // Tab puts in four spaces; Return keeps the line's indent (and adds a step after "{")
                Keys.onTabPressed: (e) => { code.remove(code.selectionStart, code.selectionEnd); code.insert(code.cursorPosition, "    ") }
                function newLine(e) {
                    if (e.modifiers & Qt.ControlModifier) { e.accepted = false; return }
                    code.remove(code.selectionStart, code.selectionEnd)
                    const before = code.getText(0, code.cursorPosition)
                    const line = before.slice(before.lastIndexOf("\n") + 1)
                    let indent = /^[ \t]*/.exec(line)[0]
                    if (/[{\[(]\s*$/.test(line)) indent += "    "
                    code.insert(code.cursorPosition, "\n" + indent)
                }
                Keys.onReturnPressed: (e) => code.newLine(e)
                Keys.onEnterPressed: (e) => code.newLine(e)
                FontMetrics { id: metrics; font: code.font }
            }
        }
        CodeColours {
            document: code.textDocument
            keywordColor: ed.ink.kw; typeColor: ed.ink.ty; stringColor: ed.ink.st; commentColor: ed.ink.cm
        }
    }

    // What the walled program said is wrong (click: to that line)
    Text {
        width: parent.width
        visible: !!preview.error.message
        text: visible ? qsTr("Line %1: %2").arg(preview.error.line).arg(preview.error.message) : ""
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ed.c.bad
        font.family: ed.t.font; font.pixelSize: Theme.fs(12)
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: ed.goToLine(preview.error.line) }
    }

    Flow {
        width: parent.width
        spacing: 8
        PushButton { id: saveButton; primary: true; text: qsTr("Save"); enabled: ed.dirty; onClicked: ed.save()
                     HoverHandler { id: saveHover }
                     HoverTip { target: saveButton; hovered: saveHover.hovered; text: qsTr("Save") + " (Ctrl+S)" } }
        PushButton { text: qsTr("Share as a file…"); onClicked: ed.share() }
        Text {
            height: 30
            verticalAlignment: Text.AlignVCenter
            text: ed.dirty ? qsTr("Not saved yet · Ctrl+S saves it") : qsTr("Saved")
            color: ed.c.muted
            font.family: ed.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    // ---- Live, in every look and in Urdu ----
    Text {
        text: qsTr("Live, in every look and in Urdu")
        color: ed.c.text
        font.family: ed.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
    }
    Flow {
        id: tiles
        width: parent.width
        spacing: 8
        readonly property real tile: Math.max(96, Math.min(112, Math.floor((width - 6 * spacing) / 7)))   // (four a row in a narrow window: big enough to read)
        Repeater {
            model: [{ file: "frosted", label: "Frosted" }, { file: "glass", label: "Glass" }, { file: "gel", label: "Gel" },
                    { file: "unix", label: "Unix" }, { file: "gray", label: "Gray" }, { file: "mono", label: "Mono" },
                    { file: "urdu", label: qsTr("Urdu") }]
            delegate: Column {
                id: one
                required property var modelData
                width: tiles.tile
                spacing: 4
                Rectangle {
                    width: parent.width; height: width
                    radius: ed.c.itemRadius
                    color: ed.c.mono ? ed.c.bg : Paint.alpha(ed.c.text, ed.t.dark ? 0.06 : 0.035)
                    border.width: 1
                    border.color: ed.c.mono ? ed.c.text : ed.c.divider
                    Image {
                        anchors.fill: parent; anchors.margins: 4
                        fillMode: Image.PreserveAspectFit
                        // A new picture every 2 s: loaded at once, so the old one stays until it's there
                        asynchronous: false
                        cache: false
                        smooth: true; mipmap: true
                        source: preview.drawn > 0 ? preview.folder + one.modelData.file + ".png?" + preview.drawn : ""
                        Accessible.role: Accessible.Graphic
                        Accessible.name: qsTr("%1 in %2").arg(ed.title).arg(one.modelData.label)
                    }
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: one.modelData.label
                    elide: Text.ElideRight
                    color: ed.c.muted
                    font.family: ed.t.font; font.pixelSize: Theme.fs(10.5)
                }
            }
        }
    }
    Text {
        width: parent.width
        visible: text !== ""
        text: preview.problem
        wrapMode: Text.Wrap
        color: ed.c.warn
        font.family: ed.t.font; font.pixelSize: Theme.fs(11.5)
    }
    Text {
        width: parent.width
        text: qsTr("It reloads each time you save. “Share as a file…” makes a .zwidget anyone can add; opening one shows what it reads and where it goes online first.")
        wrapMode: Text.Wrap
        color: ed.c.muted
        font.family: ed.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1
    }
}
