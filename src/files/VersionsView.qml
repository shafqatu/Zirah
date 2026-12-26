import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Files

// Older versions of one file, in the window's place until Back: the old one
// beside the file as it is now, every version on a shelf underneath, and at
// the right what's different, what can be done, and the professor, whose
// pocket watch goes back with the pages (src/versions keeps them).
FocusScope {
    id: view
    required property var host
    property string path: ""
    property string startAt: ""          // a version's key, from the details pane
    signal closed()
    property alias old: old
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool dark: t.dark
    readonly property real gap: t.panelGap
    readonly property string name: path.slice(path.lastIndexOf("/") + 1)
    readonly property var entries: old.entries
    readonly property var entry: entries[old.index] || ({ when: "", now: true, key: "" })
    readonly property bool isNow: entry.now === true
    readonly property var seen: old.view
    readonly property string kind: seen.kind || ""
    readonly property bool done: old.state === "done"
    readonly property bool working: old.state === "working"
    readonly property bool helper: Appearance.prefs["professor.show"] !== false
    // Room for both pages side by side?
    readonly property bool wide: content.width > 600
    readonly property bool marks: (kind === "text" || kind === "sheet") && !isNow && !seen.same

    // Its commands in the window's list ("versions:" ids, Main.qml's run); the keys are Keys.onPressed's
    readonly property bool canAct: !isNow && !working && kind !== "" && !done && old.count > 0
    readonly property bool canForget: isNow && !done && old.count > 0 && !entries.every(e => e.backup || e.now)
    function commandEntries() {
        const pick = qsTr("Choose an older version on the shelf")
        const e = (menu, list) => list.map(x => Object.assign({ menu: menu }, x))
        return e("file", [
            { id: "versions:put", label: qsTr("Put This One Back"), enabled: canAct, reason: pick, words: qsTr("restore revert") },
            { id: "versions:copy", label: qsTr("Save a Copy Beside It"), enabled: canAct, reason: pick, words: qsTr("duplicate keep both") },
            { id: "versions:open", label: qsTr("Open It to Look"), enabled: canAct, reason: pick, words: qsTr("view read") },
            { separator: true },
            { id: "versions:forget", label: qsTr("Clear Its Older Versions…"), enabled: canForget, reason: qsTr("Go to “Now” first"), words: qsTr("delete forget") } ]).concat(e("edit", [
            { id: "versions:undo", label: qsTr("Undo"), shortcut: "Ctrl+Z", enabled: done && old.canUndo, reason: qsTr("Nothing to undo"), words: qsTr("back revert") } ]), e("go", [
            { id: "versions:back", label: qsTr("Back to the Folder"), shortcut: "Alt+Left", words: qsTr("close leave") },
            { separator: true },
            { id: "versions:earlier", label: qsTr("Earlier Version"), shortcut: "Left", enabled: old.index > 0, reason: qsTr("This is the oldest one"), words: qsTr("older previous") },
            { id: "versions:later", label: qsTr("Later Version"), shortcut: "Right", enabled: old.index < entries.length - 1, reason: qsTr("This is the file now"), words: qsTr("newer next") },
            { id: "versions:first", label: qsTr("Oldest Version"), shortcut: "Home", enabled: old.index > 0, reason: qsTr("This is the oldest one") },
            { id: "versions:now", label: qsTr("The File Now"), shortcut: "End", enabled: !isNow, reason: qsTr("This is the file now") } ]))
    }
    function forget() {
        confirm.ask(qsTr("Clear the older versions of “%1”?").arg(view.name),
                    qsTr("The file itself stays as it is. Its older versions can’t be brought back."), qsTr("Clear them"), () => old.forgetAll())
    }
    function run(id) {
        switch (id) {
        case "put": old.putBack(); break
        case "copy": old.saveCopy(); break
        case "open": old.openCopy(); break
        case "forget": forget(); break
        case "undo": if (done) old.undo(); break
        case "back": view.closed(); break
        case "earlier": old.index = old.index - 1; break
        case "later": old.index = old.index + 1; break
        case "first": old.index = 0; break
        case "now": old.index = entries.length - 1; break
        }
    }

    focus: true
    Component.onCompleted: forceActiveFocus()
    Keys.onPressed: (e) => {
        const alt = e.modifiers & Qt.AltModifier
        if (alt && e.key === Qt.Key_Left) view.closed()
        else if (e.key === Qt.Key_Left) old.index = old.index - 1
        else if (e.key === Qt.Key_Right) old.index = old.index + 1
        else if (e.key === Qt.Key_Home) old.index = 0
        else if (e.key === Qt.Key_End) old.index = entries.length - 1
        else if (e.key === Qt.Key_Escape || e.key === Qt.Key_Backspace) view.closed()
        else if ((e.modifiers & Qt.ControlModifier) && e.key === Qt.Key_Z && view.done) old.undo()
        else return
        e.accepted = true
    }

    OlderVersions {
        id: old
        path: view.path
        onListChanged: if (ready && view.startAt !== "") { const at = view.startAt; view.startAt = ""; pick(at) }
        onStateChanged: if (state === "done") professor.move = "happy"
        onIndexChanged: professor.move = state === "done" ? "happy" : "watch"
    }

    // ---- the pages and the shelf ----
    Panel {
        id: content
        x: view.gap; y: 0
        width: parent.width - side.width - view.gap * 3
        height: parent.height - view.gap

        Item {
            id: tools
            width: parent.width; height: 48
            Rectangle {
                id: back
                x: 12; anchors.verticalCenter: parent.verticalCenter
                width: backRow.implicitWidth + 22; height: 32
                radius: Math.min(view.t.pRadius, 7)
                border.width: activeFocus ? 2 : 1
                border.color: activeFocus ? view.c.accent : view.c.sBorder
                gradient: Gradient { GradientStop { position: 0; color: view.c.sBg } GradientStop { position: 1; color: view.c.sBg2 } }
                activeFocusOnTab: true
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Back to the folder")
                Keys.onSpacePressed: view.closed()
                Keys.onReturnPressed: view.closed()
                Rectangle { anchors.fill: parent; radius: parent.radius; color: backMouse.containsMouse ? view.c.hover : "transparent" }
                Row {
                    id: backRow
                    anchors.centerIn: parent
                    spacing: 3
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.4; color: view.c.sText; path: "M15 6l-6 6l6 6" }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Back"); color: view.c.sText; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                }
                MouseArea { id: backMouse; anchors.fill: parent; hoverEnabled: true; onClicked: view.closed() }
                HoverTip { target: back; hovered: backMouse.containsMouse; command: "versions:back"; text: qsTr("Back") + " (Alt+Left)" }
            }
            Text {
                anchors.left: back.right; anchors.leftMargin: 12; anchors.right: legend.left; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                text: view.name
                elide: Text.ElideMiddle
                color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
            }
            Row {
                id: legend
                visible: view.marks && content.width > 480
                width: visible ? implicitWidth : 0
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                spacing: 14
                component Mark: Row {
                    property string word
                    property string meaning
                    property bool old: false
                    spacing: 5
                    Rectangle {
                        width: sample.implicitWidth + 10; height: sample.implicitHeight + 2
                        radius: view.t.appRadius === 0 ? 0 : 2
                        color: parent.old ? (view.mono ? "#000000" : "#FFDF7E") : (view.mono ? "#FFFFFF" : "#D5EBDA")
                        border.width: view.mono ? 1 : 0; border.color: view.c.muted
                        Text { id: sample; anchors.centerIn: parent; text: word; color: parent.parent.old && view.mono ? "#FFFFFF" : "#1B1F27"; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.underline: !parent.parent.old }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: meaning; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12.5) }
                }
                Mark { old: true; word: qsTr("marked"); meaning: qsTr("gone now") }
                Mark { visible: view.wide; word: qsTr("underlined"); meaning: qsTr("new since") }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.mono ? view.t.cText : view.c.divider }
        }

        Item {
            id: pages
            anchors.top: tools.bottom; anchors.bottom: shelf.top
            x: 16; width: parent.width - 32
            readonly property bool both: !view.isNow && view.wide
            readonly property real each: both ? Math.floor((width - 16) / 2) : width
            readonly property bool tabs: view.kind === "sheet" && (view.seen.sheets || []).length > 1
            readonly property var sheet: (view.seen.sheets || [])[old.sheet] || ({ widths: [], firstThen: -1, firstNow: -1 })

            component Heading: Text {
                y: 10; height: 20
                color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Heading { id: leftHeading; visible: view.kind === "text" || view.kind === "sheet" || view.kind === "pdf"; width: pages.each; text: view.isNow ? qsTr("Now") : view.entry.when }
            Heading { visible: leftHeading.visible && pages.both; x: pages.width - pages.each; width: pages.each; text: qsTr("Now") }

            Item {
                id: area
                y: leftHeading.visible ? 34 : 12
                width: parent.width; height: parent.height - y - 12 - (pages.tabs ? sheetTabs.height + 8 : 0)

                // Words
                VersionPage {
                    visible: view.kind === "text" && !view.isNow
                    width: pages.each; height: parent.height
                    model: old.thenPage; old: true; code: view.seen.code === true; firstChange: view.seen.firstThen ?? -1
                    name: qsTr("The older version")
                }
                VersionPage {
                    visible: view.kind === "text" && (view.isNow || pages.both)
                    x: parent.width - width; width: pages.each; height: parent.height
                    model: old.nowPage; code: view.seen.code === true; firstChange: view.seen.firstNow ?? -1
                    name: qsTr("The file now")
                }
                // Cells
                VersionTable {
                    visible: view.kind === "sheet" && !view.isNow
                    width: pages.each; height: parent.height
                    model: old.thenPage; old: true; widths: pages.sheet.widths; firstChange: pages.sheet.firstThen
                    name: qsTr("The older version")
                }
                VersionTable {
                    visible: view.kind === "sheet" && (view.isNow || pages.both)
                    x: parent.width - width; width: pages.each; height: parent.height
                    model: old.nowPage; widths: pages.sheet.widths; firstChange: pages.sheet.firstNow
                    name: qsTr("The file now")
                }
                // Pictures
                VersionWipe {
                    visible: view.kind === "picture"
                    anchors.fill: parent
                    function source(p, stamp) { return p ? "image://thumb/" + stamp + "/" + encodeURIComponent(p) : "" }
                    thenSource: visible && !view.isNow ? source(view.seen.thenPath, view.entry.stamp) : ""
                    nowSource: visible ? source(view.seen.nowPath, view.seen.stamp) : ""
                    thenName: view.entry.when
                }
                // PDFs
                VersionPdf {
                    visible: view.kind === "pdf" && !view.isNow
                    width: pages.each; height: parent.height
                    path: visible ? view.seen.thenPath || "" : ""; pages: view.seen.thenPages || 0
                    name: qsTr("The older version")
                }
                VersionPdf {
                    visible: view.kind === "pdf" && (view.isNow || pages.both)
                    x: parent.width - width; width: pages.each; height: parent.height
                    path: visible ? view.seen.nowPath || "" : ""; pages: view.seen.nowPages || 0
                    name: qsTr("The file now")
                }
                // Anything else: the facts are at the right
                Column {
                    visible: (view.kind === "other" || (view.kind === "" && !old.comparing)) && old.ready && old.problem === ""
                    anchors.centerIn: parent
                    width: Math.min(400, parent.width - 20)
                    spacing: 14
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 74; height: 92
                        radius: view.t.appRadius === 0 ? 0 : 8
                        color: view.t.docFill || "transparent"
                        border.width: 2; border.color: view.t.docStroke || view.c.muted
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                        text: view.kind === "" ? "" : view.isNow ? qsTr("Zirah can’t show this kind of file here.")
                            : qsTr("Zirah can’t show this kind of file side by side. Open the old one to look at it: it opens as a copy, so nothing changes.")
                        color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(14); lineHeight: 1.25
                    }
                }
            }
            // A workbook's sheets; a dot where something is different
            Flickable {
                id: sheetTabs
                visible: pages.tabs
                anchors.bottom: parent.bottom; anchors.bottomMargin: 10
                width: parent.width; height: tabRow.implicitHeight
                contentWidth: tabRow.implicitWidth
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Segmented {
                    id: tabRow
                    options: (view.seen.sheets || []).map((s, i) => ({ label: (s.name || qsTr("Sheet %1").arg(i + 1)) + (s.changed && !view.isNow ? " •" : ""), value: i }))
                    current: old.sheet
                    onPicked: (i) => old.sheet = i
                }
            }
        }

        Rectangle { anchors.top: shelf.top; width: parent.width; height: 1; color: view.mono ? view.t.cText : view.c.divider }
        VersionsShelf {
            id: shelf
            anchors.bottom: parent.bottom
            width: parent.width; height: implicitHeight
            old: old
        }
    }

    // ---- what it's like, and what to do with it ----
    Panel {
        id: side
        kind: "side"
        anchors.right: parent.right; anchors.rightMargin: view.gap
        y: 0; height: parent.height - view.gap
        width: Math.round(Math.min(292, Math.max(236, view.width * 0.26)))

        component Words: Text {
            width: parent.width; wrapMode: Text.Wrap
            color: view.t.sideMuted; font.family: view.t.font; font.pixelSize: Theme.fs(13.5); lineHeight: 1.2
        }
        Column {
            id: words
            x: 16; y: 16
            width: parent.width - 32
            spacing: 6
            // What's said takes one to four lines: the buttons below stay put while the pages go by
            Item {
                id: said
                property real most: 0
                readonly property bool still: !view.done && old.count > 0
                width: parent.width
                height: still ? Math.max(saying.height, most) : saying.height
                FontMetrics { id: line; font.family: view.t.font; font.pixelSize: Theme.fs(13.5) }
                Column {
                    id: saying
                    width: parent.width
                    spacing: 6
                    onHeightChanged: said.grow()
                    Text {
                        id: title
                        width: parent.width; wrapMode: Text.Wrap
                        text: view.done ? qsTr("It’s back.") : !old.ready ? "" : view.isNow && old.count === 0 ? qsTr("No older versions yet") : view.entry.when
                        color: view.t.sideText; font.family: view.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    Words {
                        text: {
                            if (view.done)
                                return qsTr("%1 is as it was %2. What you had a moment ago stands on the shelf too.").arg(view.name).arg(old.putWhen)
                            if (old.problem !== "") return old.problem
                            if (!old.ready) return ""
                            if (old.count === 0) return view.reason(old.why)
                            if (view.isNow) return view.kind === "other" ? qsTr("This is the file as you have it.") : qsTr("This is the file as you have it. Pick an older page to compare.")
                            return old.comparing ? " " : view.seen.summary || ""
                        }
                        Accessible.role: Accessible.StaticText
                        Accessible.name: text
                    }
                    Words { visible: !view.done && view.entry.backup === true; text: qsTr("From your backup drive.") }
                    Words { visible: old.searching; text: qsTr("Looking in your backup for older ones…") }
                }
                function grow() { if (still) most = Math.max(most, saying.height, title.height + 6 + Math.ceil(line.height * 1.2) * 2) }
                onStillChanged: grow()
                Connections { target: old; function onPathChanged() { said.most = 0 } }
            }
            Item { width: 1; height: 4 }
            PushButton {
                visible: view.done
                width: parent.width; height: 38; primary: true
                text: qsTr("Good")
                onVisibleChanged: if (visible) forceActiveFocus()
                onClicked: { old.good(); professor.move = "calm"; view.forceActiveFocus() }
            }
            PushButton {
                id: undoButton
                visible: view.done && old.canUndo; width: parent.width; height: 38; text: qsTr("Undo"); onClicked: { old.undo(); view.forceActiveFocus() }
                HoverHandler { id: undoHover }
                HoverTip { target: undoButton; hovered: undoHover.hovered; command: "versions:undo"; text: qsTr("Undo") + " (Ctrl+Z)" }
            }
            PushButton {
                visible: !view.done && old.count > 0
                width: parent.width; height: 38; primary: true
                enabled: !view.isNow && !view.working && view.kind !== ""
                text: view.working ? qsTr("Putting it back…") : qsTr("Put this one back")
                onClicked: old.putBack()
            }
            PushButton {
                visible: !view.done && old.count > 0
                width: parent.width; height: 38
                enabled: !view.isNow && !view.working && view.kind !== ""
                text: qsTr("Save a copy beside it")
                onClicked: old.saveCopy()
            }
            PushButton {
                visible: !view.done && old.count > 0
                width: parent.width; height: 38
                enabled: !view.isNow && !view.working && view.kind !== ""
                text: qsTr("Open it to look")
                onClicked: old.openCopy()
            }
            Words { visible: text !== ""; topPadding: 4; text: old.message; color: view.t.sideText; Accessible.role: Accessible.AlertMessage; Accessible.name: text }
            Words {
                visible: view.isNow && !view.done && old.count > 0 && !view.entries.every(e => e.backup || e.now)
                topPadding: 8
                text: qsTr("Clear its older versions…")
                color: view.mono ? view.t.sideText : view.t.accent
                font.underline: view.mono || clearMouse.containsMouse
                activeFocusOnTab: visible
                Keys.onReturnPressed: clearMouse.clicked(null)
                Accessible.role: Accessible.Button
                Accessible.name: text
                MouseArea {
                    id: clearMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: view.forget()
                }
            }
        }
        Professor {
            id: professor
            readonly property real room: side.height - words.y - words.height - 10
            visible: view.helper && room > 110
            active: visible
            width: Math.min(206, room, side.width - 20); height: width
            anchors.right: parent.right; anchors.rightMargin: 10
            anchors.bottom: parent.bottom; anchors.bottomMargin: -3
            move: "watch"
            // The oldest page is furthest back
            stayAt: move === "watch" ? Math.round(4 + (1 - (view.entries.length > 1 ? old.index / (view.entries.length - 1) : 1)) * 20) : -1
            description: qsTr("The professor, with his pocket watch")
        }
    }
    function reason(why) {
        switch (why) {
        case "off": return qsTr("Zirah isn’t keeping older versions now. Turn it on in Control Panel › Backup.")
        case "cloud": return qsTr("This file is in a cloud drive. Zirah leaves those to the service.")
        case "machine": return qsTr("Virtual machines are left alone.")
        case "elsewhere": return qsTr("Zirah keeps older versions of the files on this computer, not on USB sticks or network drives.")
        case "big": return qsTr("This file is over 500 MB. Files that big are left alone.")
        case "left": return qsTr("This folder is left alone. You chose that in Control Panel › Backup.")
        case "outside": return qsTr("Zirah keeps older versions of the files in your home folder.")
        case "hidden": case "kind": return qsTr("Zirah leaves this kind of file alone.")
        default: return qsTr("Each time this file is saved, the one before will stand here.")
        }
    }
    ConfirmDialog { id: confirm; onClosed: view.forceActiveFocus() }
}
