import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Language & Region › Add a language (the canvas board
// "SpellingAround", step 3): the languages to pick from, each saying what its
// pack brings (spelling, Firefox and Office in it) and how big it is. The
// spelling list rides in the language's pack, so only the languages someone
// uses are downloaded. picked(code) says which one was added.
NetSheet {
    id: sheet
    cardWidth: 640
    property var choices: []          // Region.languageChoices(), less the person's own
    property var kinds: ({})          // code → {kind, pack}: the spelling service's answer
    property var sizes: ({})          // lang-xx → {size, installed}: zirah-updated's
    property var packs: ({})          // code → its pack's name ("" none)
    property string find: ""
    property string chosen: ""
    signal picked(string code)
    readonly property var shown: choices.filter((l) => find === ""
        || l.label.toLowerCase().indexOf(find.toLowerCase()) >= 0 || (l.sub || "").toLowerCase().indexOf(find.toLowerCase()) >= 0)
    readonly property var chosenOne: { for (const l of choices) if (l.value === chosen) return l; return null }

    function openWith(list) {
        choices = list
        find = ""
        chosen = ""
        search.text = ""
        const p = {}
        for (const l of list) p[l.value] = TypingSettings.languagePack(l.value)
        packs = p
        Spelling.askKinds(list.map((l) => l.value))
        TypingSettings.askPackSizes()
        open = true
        Qt.callLater(() => search.input.forceActiveFocus())
    }
    Connections { target: Spelling; function onKindsArrived(k) { sheet.kinds = k } }
    Connections { target: TypingSettings; function onPackSizes(s) { sheet.sizes = s } }

    function english(code) { return code.split("_")[0] === "en" }
    // ok: spelling everywhere; apps: in Zirah's apps; none: no list (or none needed)
    function kindOf(code) {
        if (english(code)) return "ok"
        const k = kinds[code]
        return !k ? "none" : k.kind === "unneeded" ? "none" : k.kind
    }
    function megabytes(code) {
        const s = sizes[packs[code] || ""]
        return s && s.size > 0 ? s.size / 1e6 : 0
    }
    function sizeText(code) {
        const mb = megabytes(code)
        return mb > 0 ? qsTr("%1 MB").arg(mb < 10 ? mb.toFixed(1) : Math.round(mb)) : ""
    }
    function whatItBrings(l) {
        const code = l.value, kind = kindOf(code), pack = packs[code] || ""
        const apps = pack !== "" && pack !== "lang-sw"   // (Swahili's pack is its word list alone)
        if (english(code)) return qsTr("Spelling comes with Zirah")
        if (kind === "apps") return qsTr("Spelling in Zirah apps only; Office and Firefox can’t check it yet")
        if (kind === "ok" && !apps) return l.speaks ? qsTr("Spelling only") : qsTr("Spelling only: Zirah isn’t in this language yet")
        if (kind === "ok" && megabytes(code) >= 10) return qsTr("Spelling, Firefox and Office; its word list is big")
        if (kind === "ok") return qsTr("Spelling, and Firefox and Office in this language")
        if (kinds[code] && kinds[code].kind === "unneeded") return qsTr("Firefox and Office in this language; it needs no spelling list")
        if (apps) return qsTr("Firefox and Office in this language; no good free spelling list yet, so words are left alone")
        // (a language without a pack: Zirah has no list for it, whether or not a good one exists)
        return qsTr("Its dates and numbers; Zirah has no spelling list for it yet")
    }
    function tone(kind) { return kind === "ok" ? sheet.c.ok : kind === "apps" ? sheet.c.warn : sheet.c.muted }
    function chipText(kind) { return kind === "ok" ? qsTr("Spelling") : kind === "apps" ? qsTr("Zirah apps") : qsTr("No spelling") }
    function add() {
        if (chosen === "") return
        const code = chosen
        close()
        picked(code)
    }

    Text { text: qsTr("Add a language"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
    Field {
        id: search
        width: parent.width; height: 34
        placeholder: qsTr("Type a language")
        name: qsTr("Type a language")
        onEdited: { sheet.find = text.trim(); if (sheet.shown.length === 1) sheet.chosen = sheet.shown[0].value }
        onAccepted: if (sheet.shown.length > 0) { if (sheet.chosen === "") sheet.chosen = sheet.shown[0].value; sheet.add() }
    }
    Item {
    width: parent.width
    height: list.height
    ListView {
        id: list
        width: parent.width
        height: Math.min(contentHeight, 6 * 58)
        clip: true
        spacing: 2
        boundsBehavior: Flickable.StopAtBounds
        model: sheet.shown
        delegate: Rectangle {
            id: row
            required property var modelData
            readonly property string kind: sheet.kindOf(modelData.value)
            readonly property bool on: sheet.chosen === modelData.value
            readonly property bool strong: on && (sheet.c.mono || sheet.t.dark || sheet.c.square || sheet.t.style === "gel")
            readonly property color ink: strong ? sheet.c.selText : sheet.c.text
            readonly property color quiet: strong ? sheet.c.selText : sheet.c.muted
            width: list.width
            height: Math.max(56, rowCol.implicitHeight + 12)
            radius: sheet.c.square ? 0 : 7
            color: on ? (strong ? sheet.c.selBg : Paint.alpha(sheet.c.accent, 0.12)) : hover.hovered ? sheet.c.hover : "transparent"
            HoverHandler { id: hover }
            Accessible.role: Accessible.ListItem
            Accessible.name: modelData.label + ", " + sheet.whatItBrings(modelData)
            Accessible.selected: on
            Rectangle {
                id: dot
                x: 12; anchors.verticalCenter: parent.verticalCenter
                width: 9; height: 9; radius: sheet.c.square ? 0 : 4.5
                color: row.strong ? sheet.c.selText : sheet.tone(row.kind)
                border.width: sheet.c.mono && row.kind !== "ok" ? 1 : 0; border.color: sheet.c.text
            }
            Column {
                id: rowCol
                anchors.left: dot.right; anchors.leftMargin: 12
                anchors.right: chip.left; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Row {
                    spacing: 8
                    Text { id: label; text: row.modelData.label; color: row.ink; font.family: sheet.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Text { anchors.baseline: label.baseline; text: row.modelData.english || ""; visible: text !== row.modelData.label
                           color: row.quiet; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                }
                Text { width: parent.width; wrapMode: Text.Wrap; text: sheet.whatItBrings(row.modelData); color: row.quiet; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
            }
            Rectangle {
                id: chip
                anchors.right: size.left; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                height: 22; width: chipText.implicitWidth + 18
                radius: sheet.c.square ? 0 : 11
                color: row.strong ? Qt.rgba(1, 1, 1, 0.2) : sheet.c.mono ? "#FFFFFF" : Paint.alpha(sheet.tone(row.kind), sheet.t.dark ? 0.2 : 0.13)
                border.width: sheet.c.mono ? 1 : 0; border.color: row.on ? sheet.c.selText : sheet.c.text
                Text { id: chipText; anchors.centerIn: parent; text: sheet.chipText(row.kind); color: row.ink; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
            }
            Text {
                id: size
                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                width: 62; horizontalAlignment: Text.AlignRight
                text: sheet.sizeText(row.modelData.value)
                color: row.quiet; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: sheet.chosen = row.modelData.value
                onDoubleClicked: { sheet.chosen = row.modelData.value; sheet.add() }
            }
        }
    }
    ScrollBar { visible: list.contentHeight > list.height; flickable: list; anchors.right: parent.right; height: list.height }
    }
    // The dots, in words
    Column {
        width: parent.width
        spacing: 8
        Rectangle { width: parent.width; height: 1; color: sheet.c.divider }
        Flow {
            width: parent.width
            spacing: 18
            Repeater {
                model: [{ kind: "ok", label: qsTr("Spelling everywhere") }, { kind: "apps", label: qsTr("Spelling in Zirah apps") }, { kind: "none", label: qsTr("No word list yet") }]
                delegate: Row {
                    required property var modelData
                    spacing: 7
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: sheet.c.square ? 0 : 4; color: sheet.tone(parent.modelData.kind) }
                    Text { text: parent.modelData.label; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
        }
    }
    Row {
        width: parent.width
        spacing: 10
        Text {
            width: parent.width - cancel.width - ok.width - 20
            anchors.verticalCenter: parent.verticalCenter
            wrapMode: Text.Wrap
            color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
            text: {
                const l = sheet.chosenOne
                if (!l) return ""
                const size = sheet.sizeText(l.value)
                const now = l.speaks ? qsTr("%1 works in new windows at once; Zirah speaks it from your next sign-in if you make it first.").arg(l.label)
                                     : qsTr("%1 works in new windows at once.").arg(l.label)
                return size !== "" ? qsTr("Downloads %1, signed by Zirah.").arg(size) + " " + now : now
            }
        }
        PushButton { id: cancel; text: qsTr("Cancel"); onClicked: sheet.close() }
        PushButton { id: ok; primary: true; enabled: sheet.chosenOne !== null
                     text: sheet.chosenOne ? qsTr("Add %1").arg(sheet.chosenOne.label) : qsTr("Add"); onClicked: sheet.add() }
    }
}
