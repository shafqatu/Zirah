import QtQuick
import Zirah.Ui
import Zirah.Files

// Some of it is there already: asked once, before anything is copied or moved
// (FileOps.asked). Many things: where they come from, where they go and what's
// on its way; one answer for all that are there already, each drawn with the
// first one's own pictures; and every one of them with an answer of its own.
// One thing: both side by side, as they look (a text file from the line where
// they begin to differ), with a button for each answer. Keep both is always
// what's chosen to begin with: it's the one that loses nothing.
Item {
    id: dialog
    anchors.fill: parent
    visible: false
    z: 110
    property var question: ({ items: [], to: {}, from: {}, flying: [] })
    property var each: ({})             // source path -> its own answer, where it isn't everyone's
    property string all: "both"
    property int at: 0                  // the button Enter presses (one thing), from the left
    property real fly: 1                // how far the pictures are on their way, when it opens
    signal closed()
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property bool single: question.items.length === 1
    readonly property var one: single ? question.items[0] : null
    readonly property var first: question.items.length > 0 ? question.items[0] : null
    readonly property string where: question.to.name || ""
    readonly property bool gone: question.trash === false
    readonly property color edge: mono || t.bevel ? t.popBorder : t.dark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.12)
    readonly property color ink: mono ? t.text : t.accentInk
    // How many get which answer, and how many are copied in the end
    readonly property var tally: {
        const n = { both: 0, replace: 0, skip: 0 }
        for (const it of question.items) ++n[answerFor(it)]
        return n
    }
    readonly property int going: (question.others || 0) + tally.both + tally.replace
    readonly property bool mixed: question.items.some(it => answerFor(it) !== (all === "replace" && !it.canReplace ? "both" : all))
    // With one thing: Skip only means something when others are copied too
    readonly property var answers: {
        if (!one) return []
        const list = []
        if (question.others > 0) list.push({ id: "skip", label: qsTr("Skip") })
        if (one.canReplace) list.push({ id: "replace", label: one.folder ? qsTr("Merge") : qsTr("Replace") })
        list.push({ id: "both", label: qsTr("Keep both") })
        return list
    }
    readonly property var glyphs: ({
        both: "M8.5 8.5h11v11h-11z M15.5 8.5v-4h-11v11h4",
        replace: "M4.5 12a7.5 7.5 0 0 1 13-5.1L20 9.5 M20 4.5v5h-5 M19.5 12a7.5 7.5 0 0 1-13 5.1L4 14.5 M4 19.5v-5h5",
        skip: "M5 5.5l9 6.5l-9 6.5z M18.5 5.5v13"
    })

    function ask(q) {
        question = q
        each = {}
        all = "both"
        at = answers.length - 1
        visible = true
        arrive.restart()
        list.positionViewAtBeginning()
        card.forceActiveFocus()
    }
    function close() { if (!visible) return; visible = false; FileOps.cancelAnswer(); closed() }
    function give(answer) { visible = false; FileOps.answer(answer, each); closed() }
    function answerFor(it) {
        const a = each[it.from] || all
        return a === "replace" && !it.canReplace ? "both" : a
    }
    function setOne(it, answer) {
        const m = Object.assign({}, each)
        if (answer === all) delete m[it.from]
        else m[it.from] = answer
        each = m
    }
    function setAll(answer) { all = answer; each = {} }
    function tint(a) { const q = Qt.color(t.accent); return Qt.rgba(q.r, q.g, q.b, a) }
    // "12 of its 48 files are there already", and how many of those a merge would put an older one over
    function inside(it) {
        const already = it.there === 0 ? qsTr("None of its files are there yet.")
                      : it.atLeast ? qsTr("%1 or more of its files are there already.").arg(it.there)
                      : qsTr("%1 of its %2 files are there already.").arg(it.there).arg(it.files)
        return it.newerThere > 0 ? already + " " + qsTr("Newer there: %1.").arg(it.newerThere) : already
    }
    function cannot(it) {
        return it.here.kind === "folder" ? qsTr("A folder there has this name, so a file can’t replace it.")
                                          : qsTr("A file there has this name, so a folder can’t replace it.")
    }
    function facts(side) { return [side.sizeText, side.whenText].filter(x => !!x).join(" · ") }
    // What becomes of the old ones, said before it happens
    readonly property bool warns: gone && (single ? one.canReplace : tally.replace > 0)
    readonly property string warning: {
        if (one) {
            if (!one.canReplace) return cannot(one) + " " + qsTr("Keep both calls the new one “%1”.").arg(one.both)
            const old = one.folder ? (gone ? qsTr("Merging replaces the files with the same name and keeps all the others. There’s no Trash in “%1”: what’s replaced is gone for good.").arg(where)
                                           : qsTr("Merging replaces the files with the same name and keeps all the others. What’s replaced goes to the Trash."))
                                   : (gone ? qsTr("There’s no Trash in “%1”: if you replace it, the old one is gone for good.").arg(where)
                                           : qsTr("If you replace it, the old one goes to the Trash."))
            return old + " " + qsTr("Keep both calls the new one “%1”.").arg(one.both)
        }
        if (tally.replace > 0) return gone ? qsTr("There’s no Trash in “%1”: what’s replaced (%2) is gone for good.").arg(where).arg(tally.replace)
                                           : qsTr("What’s replaced (%1) goes to the Trash, and Undo brings it back.").arg(tally.replace)
        if (tally.both > 0) return qsTr("Nothing is lost: the new ones get a number, like “%1”.").arg((question.items.find(it => answerFor(it) === "both") || first).both)
        return qsTr("What’s there stays as it is.")
    }

    NumberAnimation { id: arrive; target: dialog; property: "fly"; from: 0; to: 1; duration: Theme.durSlow * 2; easing.type: Easing.OutCubic }
    Connections {
        target: FileOps
        function onAsked(question) { dialog.ask(question) }
    }

    component Words: Text {
        color: dialog.t.muted
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5)
    }
    component Strong: Text {
        color: dialog.t.text
        textFormat: Text.PlainText
        elide: Text.ElideMiddle
        font.family: dialog.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
    }
    component Tag: Rectangle {
        id: tag
        property string text: ""
        property bool solid: false
        property bool careful: false     // amber: the one that's there is newer
        width: tagText.implicitWidth + 14; height: tagText.implicitHeight + 4
        radius: dialog.square ? 0 : height / 2
        color: dialog.mono ? dialog.t.popSolid : tag.careful ? Qt.rgba(245 / 255, 158 / 255, 11 / 255, dialog.t.dark ? 0.28 : 0.2) : tag.solid ? dialog.t.accent : dialog.tint(dialog.t.dark ? 0.3 : 0.14)
        border.width: dialog.mono ? 1 : 0; border.color: dialog.t.text
        Text {
            id: tagText
            anchors.centerIn: parent
            text: tag.text
            color: dialog.mono ? dialog.t.text : tag.careful ? (dialog.t.dark ? "#FCD34D" : "#78350F") : tag.solid ? dialog.t.onAccent : dialog.t.bevel ? dialog.t.text : dialog.t.dark ? Qt.tint(dialog.t.accent, Qt.rgba(1, 1, 1, 0.45)) : dialog.ink
            font.family: dialog.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
        }
    }
    component Pic: ItemIcon {
        property var file: ({})
        kind: file.kind || "doc"
        path: file.path || ""
        thumb: file.thumb === true
        modified: file.modified || 0
    }

    // Where it comes from, or goes: a server, a drive or a folder, and its name
    component Station: Item {
        id: station
        property var place: ({})
        property string caption: ""
        width: 150; height: 100
        Item {
            id: drawing
            anchors.horizontalCenter: parent.horizontalCenter
            width: 68; height: 56
            FileIcon { visible: station.place.kind !== "server"; kind: station.place.kind === "home" || station.place.kind === "drive" ? station.place.kind : "folder" }
            // A server: three drawers, each with its lights
            Column {
                visible: station.place.kind === "server"
                anchors.centerIn: parent
                spacing: 3
                Repeater {
                    model: 3
                    delegate: Rectangle {
                        id: drawer
                        required property int index
                        width: 56; height: 15
                        radius: dialog.square ? 0 : 4
                        color: dialog.mono ? "#FFFFFF" : index === 0 ? dialog.t.folderC1 : dialog.t.folderC2
                        border.width: dialog.mono || dialog.t.bevel ? 1 : 0
                        border.color: dialog.t.docStroke
                        Rectangle { x: 6; y: 5.5; width: 4; height: 4; radius: dialog.square ? 0 : 2; color: dialog.mono ? "#000000" : "#22C55E" }
                        Rectangle { x: 13; y: 5.5; width: 4; height: 4; radius: dialog.square ? 0 : 2; color: dialog.mono ? "#000000" : "#FFFFFF"; opacity: dialog.mono ? 1 : 0.9 }
                        Rectangle { x: 28; y: 6.5; width: 21; height: 2; radius: dialog.square ? 0 : 1; color: dialog.mono ? "#000000" : "#FFFFFF"; opacity: dialog.mono ? 1 : 0.75 }
                    }
                }
            }
        }
        Strong { y: 60; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: station.place.name || "" }
        Words { y: 60 + Theme.fs(13) + 6; width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.NoWrap; elide: Text.ElideRight; text: station.place.on || ""; font.pixelSize: Theme.fs(12) }
    }

    component Badge: Rectangle {
        id: badge
        property string glyph: ""
        property color fill: dialog.t.accent
        property color sign: "#FFFFFF"
        width: 20; height: 20; radius: dialog.square ? 0 : 10
        color: dialog.mono ? "#FFFFFF" : fill
        border.width: dialog.mono ? 1.5 : 2
        border.color: dialog.mono ? "#000000" : dialog.t.popSolid
        PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 3; path: badge.glyph; color: dialog.mono ? "#000000" : badge.sign }
    }
    // What each answer does, drawn with the first one's own pictures
    component Outcome: Item {
        id: art
        property string answer: "both"
        readonly property var old: dialog.first ? dialog.first.here : ({})
        readonly property var fresh: dialog.first ? dialog.first.coming : ({})
        readonly property real mid: width / 2
        height: 62
        // Both stay, the new one with its number
        Pic { visible: art.answer === "both"; x: art.mid + 4; y: 4; width: 60; height: 52; file: art.old }
        Pic { visible: art.answer === "both"; x: art.mid - 64; y: 4; width: 60; height: 52; file: art.fresh }
        Tag { visible: art.answer === "both"; x: art.mid - 20; y: 40; text: "2"; solid: true }
        // The new one in its place, the old one on its way out
        Pic { visible: art.answer === "replace"; x: art.mid + 14; y: 12; width: 50; height: 43; rotation: 14; opacity: 0.38; file: art.old }
        Pic { visible: art.answer === "replace"; x: art.mid - 48; y: 2; width: 66; height: 57; file: art.fresh }
        Badge { visible: art.answer === "replace"; x: art.mid + 50; y: 38; fill: dialog.gone ? dialog.t.danger : dialog.t.muted
                glyph: dialog.gone ? "M6.5 6.5l11 11 M17.5 6.5l-11 11" : "M6 8h12l-1 12H7z M4 8h16 M9.5 8V4.5h5V8"; sign: dialog.t.dark && !dialog.gone ? "#111111" : "#FFFFFF" }
        // The old one stays; the new one doesn't come
        Pic { visible: art.answer === "skip"; x: art.mid - 64; y: 12; width: 50; height: 43; rotation: -12; opacity: 0.38; file: art.fresh }
        Pic { visible: art.answer === "skip"; x: art.mid - 20; y: 2; width: 66; height: 57; file: art.old }
        Badge { visible: art.answer === "skip"; x: art.mid + 34; y: 38; fill: dialog.t.okDot; glyph: "M5.5 12.5l4.5 4.5l9-10"; sign: dialog.t.dark ? "#111111" : "#FFFFFF" }
    }
    component Tile: Rectangle {
        id: tile
        property string answer: ""
        property string label: ""
        property string hint: ""
        readonly property bool on: dialog.all === answer && !dialog.mixed
        readonly property real need: tileCol.implicitHeight + 22
        radius: dialog.square ? 0 : 14
        color: dialog.mono ? "transparent" : on ? dialog.tint(dialog.t.dark ? 0.22 : 0.1) : tileMouse.containsMouse ? dialog.t.hover
             : dialog.t.dark ? Qt.rgba(1, 1, 1, 0.04) : dialog.t.bevel ? "transparent" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.025)
        border.width: on ? 2 : 1
        border.color: on ? (dialog.mono ? dialog.t.text : dialog.t.accent) : dialog.edge
        Behavior on color { ColorAnimation { duration: Theme.durFast } }
        Column {
            id: tileCol
            x: 12; y: 12
            width: parent.width - 24
            spacing: 2
            Outcome { width: parent.width; answer: tile.answer }
            Item { width: 1; height: 5 }
            Strong { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: tile.label }
            Words { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: tile.hint; font.pixelSize: Theme.fs(12) }
        }
        Rectangle {
            visible: tile.on
            anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 8
            width: 18; height: 18; radius: dialog.square ? 0 : 9
            color: dialog.mono ? "#000000" : dialog.t.accent
            PathIcon { anchors.centerIn: parent; size: 11; lineWidth: 3.2; path: "M5.5 12.5l4.5 4.5l9-10"; color: dialog.t.onAccent }
        }
        MouseArea { id: tileMouse; anchors.fill: parent; hoverEnabled: true; onClicked: dialog.setAll(tile.answer) }
        Accessible.role: Accessible.RadioButton
        Accessible.name: label
        Accessible.description: hint
        Accessible.checked: on
    }
    // One thing's own answer: three signs, and the chosen one says its name
    component Picker: Rectangle {
        id: picker
        property var item: ({})
        readonly property string chosen: dialog.answerFor(item)
        width: signs.width + 6; height: 34
        radius: dialog.square ? 0 : 17
        color: dialog.mono ? "transparent" : dialog.t.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06)
        border.width: dialog.mono || dialog.t.bevel ? 1 : 0; border.color: dialog.edge
        Row {
            id: signs
            x: 3; y: 3
            Repeater {
                model: [{ id: "both", label: qsTr("Keep both") }, { id: "replace", label: picker.item.folder ? qsTr("Merge") : qsTr("Replace") }, { id: "skip", label: qsTr("Skip") }]
                delegate: Rectangle {
                    id: sign
                    required property var modelData
                    readonly property bool on: picker.chosen === modelData.id
                    readonly property bool can: modelData.id !== "replace" || picker.item.canReplace === true
                    readonly property bool risky: modelData.id === "replace" && dialog.gone
                    readonly property color face: dialog.mono ? "#000000" : risky ? "#B45309" : dialog.t.accent
                    width: on ? 22 + name.implicitWidth + 26 : 34
                    height: 28
                    radius: dialog.square ? 0 : 14
                    clip: true
                    opacity: can ? 1 : 0.3
                    color: on ? face : signMouse.containsMouse && can ? dialog.t.hover : "transparent"
                    Behavior on width { NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutCubic } }
                    PathIcon {
                        id: glyph
                        x: sign.on ? 10 : 9; anchors.verticalCenter: parent.verticalCenter
                        size: 16; lineWidth: 2
                        path: dialog.glyphs[sign.modelData.id]
                        color: sign.on ? (sign.risky && !dialog.mono ? "#FFFFFF" : dialog.t.onAccent) : dialog.t.muted
                    }
                    Text {
                        id: name
                        visible: sign.on
                        x: 32; anchors.verticalCenter: parent.verticalCenter
                        text: sign.modelData.label
                        color: glyph.color
                        font.family: dialog.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                    MouseArea { id: signMouse; anchors.fill: parent; hoverEnabled: true; enabled: sign.can; onClicked: dialog.setOne(picker.item, sign.modelData.id) }
                    // (the chosen one says its name already)
                    HoverTip { target: sign; hovered: signMouse.containsMouse && !sign.on; text: sign.modelData.label }
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.label
                    Accessible.checked: on
                }
            }
        }
    }

    // One of two, as it looks: a picture, a page of the text, or its icon
    component Sheet: Rectangle {
        id: sheet
        property var file: ({})
        property var lines: []
        property var others: []          // the other one's lines: what differs is marked
        property string label: ""
        property bool newer: false
        property bool accent: false
        height: 214 + Theme.fs(13) + Theme.fs(12) + 24
        radius: dialog.square ? 0 : 14
        color: dialog.mono ? "transparent" : accent ? dialog.tint(dialog.t.dark ? 0.16 : 0.08) : dialog.t.dark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.035)
        border.width: accent && !dialog.mono ? 1.5 : 1
        border.color: accent && !dialog.mono ? dialog.tint(0.55) : dialog.edge
        Rectangle {
            id: page
            property bool upright: true      // (a page of code or text reads as it was written)
            visible: sheet.lines.length > 0
            x: 12; y: 12
            width: parent.width - 24; height: 190
            clip: true
            radius: dialog.square ? 0 : 8
            color: dialog.mono ? "#FFFFFF" : dialog.t.fieldBg
            border.width: 1; border.color: dialog.edge
            Column {
                x: 1; y: 7
                width: parent.width - 2
                Repeater {
                    model: sheet.lines
                    delegate: Rectangle {
                        id: line
                        required property string modelData
                        required property int index
                        readonly property bool differs: sheet.others.length > 0 && sheet.others[index] !== modelData
                        width: page.width - 2; height: Theme.fs(11) + 5
                        color: !differs || dialog.mono ? "transparent" : sheet.accent ? dialog.tint(dialog.t.dark ? 0.34 : 0.16) : dialog.t.dark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)
                        Text {
                            width: 26; horizontalAlignment: Text.AlignRight
                            anchors.verticalCenter: parent.verticalCenter
                            text: (dialog.one ? dialog.one.firstLine : 1) + line.index
                            color: dialog.t.muted; opacity: 0.7
                            font.family: dialog.t.monoFont; font.pixelSize: Theme.fs(10)
                        }
                        Text {
                            x: 35; width: parent.width - 40
                            anchors.verticalCenter: parent.verticalCenter
                            text: line.modelData
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: dialog.t.fieldText
                            font.family: dialog.t.monoFont; font.pixelSize: Theme.fs(11)
                            font.bold: line.differs && dialog.mono
                        }
                    }
                }
            }
        }
        Pic {
            visible: sheet.lines.length === 0
            large: true
            x: 14; y: 14
            width: parent.width - 28; height: 186
            file: sheet.file
        }
        Strong {
            id: whose
            y: 212; x: 12; width: parent.width - 24 - (newerTag.visible ? newerTag.width + 8 : 0)
            text: sheet.label; elide: Text.ElideRight
        }
        Words { anchors.top: whose.bottom; anchors.topMargin: 4; x: 12; width: parent.width - 24; wrapMode: Text.NoWrap; elide: Text.ElideRight; text: dialog.facts(sheet.file) }
        Tag { id: newerTag; visible: sheet.newer; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: whose.verticalCenter; text: qsTr("Newer"); solid: sheet.accent; careful: !sheet.accent }
    }

    Rectangle { anchors.fill: parent; color: dialog.t.ovBg }
    // (nothing is dropped on the files behind it either, while it waits)
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }
    DropArea { anchors.fill: parent; enabled: dialog.visible; onEntered: (drag) => drag.accepted = false }

    Glass {
        id: card
        kind: "menu"
        radius: dialog.square ? 0 : 18
        anchors.centerIn: parent
        width: Math.min(dialog.single ? 700 : 740, dialog.width - 24)
        height: Math.min(col.implicitHeight + 36, dialog.height - 16)
        focus: true
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text
        Keys.onPressed: (e) => {
            const step = e.key === Qt.Key_Right || e.key === Qt.Key_Tab ? 1 : e.key === Qt.Key_Left || e.key === Qt.Key_Backtab ? -1 : 0
            if (e.key === Qt.Key_Escape) dialog.close()
            else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) dialog.give(dialog.single ? dialog.answers[dialog.at].id : dialog.all)
            else if (step && dialog.single) dialog.at = (dialog.at + step + dialog.answers.length) % dialog.answers.length
            else if (step) {
                const order = ["both", "replace", "skip"]
                dialog.setAll(order[(order.indexOf(dialog.all) + step + 3) % 3])
            }
            e.accepted = true   // (the files behind it get none of them)
        }

        Column {
            id: col
            x: 18; y: 18
            width: parent.width - 36
            spacing: 14

            // ---- many: on their way from one place to the other ----
            Rectangle {
                id: hero
                visible: !dialog.single && dialog.height >= 640
                width: parent.width
                height: 130
                radius: dialog.square ? 0 : 14
                color: dialog.mono || dialog.t.bevel ? dialog.t.cardBg : dialog.tint(dialog.t.dark ? 0.16 : 0.08)
                border.width: dialog.mono || dialog.t.bevel ? 1 : 0; border.color: dialog.edge
                gradient: dialog.mono || dialog.t.bevel ? null : wash
                Gradient {
                    id: wash
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: dialog.tint(dialog.t.dark ? 0.08 : 0.04) }
                    GradientStop { position: 1; color: dialog.tint(dialog.t.dark ? 0.34 : 0.2) }
                }
                Station { id: fromPlace; x: 14; y: 17; place: dialog.question.from }
                Station { id: toPlace; x: parent.width - width - 14; y: 17; place: dialog.question.to }
                Item {
                    id: way
                    readonly property real x0: fromPlace.x + 118
                    readonly property real x1: toPlace.x + 30
                    readonly property real span: x1 - x0
                    function high(k) { return 74 - Math.sin(k * Math.PI) * 34 }     // the bow they fly along
                    anchors.fill: parent
                    Repeater {
                        model: 23
                        delegate: Rectangle {
                            required property int index
                            readonly property real k: index / 22
                            width: 4; height: 4; radius: dialog.square ? 0 : 2
                            x: way.x0 + k * way.span - 2; y: way.high(k) - 2
                            color: dialog.mono ? "#000000" : dialog.t.accent
                            opacity: dialog.mono ? 1 : (0.18 + 0.6 * k) * (k <= dialog.fly ? 1 : 0.2)
                        }
                    }
                    Repeater {
                        model: dialog.question.flying
                        delegate: Pic {
                            required property var modelData
                            required property int index
                            readonly property int many: dialog.question.flying.length
                            readonly property real k: (many > 1 ? 0.2 + 0.58 * index / (many - 1) : 0.5) * dialog.fly
                            file: modelData
                            width: 54; height: 45
                            x: way.x0 + k * way.span - width / 2
                            y: way.high(k) - height / 2 - 2
                            rotation: (index % 2 ? 7 : -8) * dialog.fly
                        }
                    }
                }
                Tag {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: parent.height - height - 12
                    solid: true
                    text: qsTr("%1 items").arg(dialog.question.count || 0)
                }
            }

            Column {
                id: heading
                width: parent.width
                spacing: 4
                Text {
                    id: title
                    width: parent.width
                    wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                    text: dialog.one ? qsTr("“%1” is already in “%2”").arg(dialog.one.name).arg(dialog.where)
                                        : qsTr("%1 of %2 items are already in “%3”").arg(dialog.question.items.length).arg(dialog.question.count).arg(dialog.where)
                    textFormat: Text.PlainText
                    color: dialog.t.text; font.family: dialog.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
                }
                Words {
                    visible: text !== ""
                    width: parent.width
                    text: !(dialog.question.others > 0) ? ""
                        : dialog.question.moving ? qsTr("The others (%1) are new there, and are moved either way.").arg(dialog.question.others)
                                                 : qsTr("The others (%1) are new there, and are copied either way.").arg(dialog.question.others)
                }
            }

            // ---- one: both of them, side by side ----
            Item {
                visible: dialog.single && !sheets.folders
                width: parent.width
                height: sheets.height
                Row {
                    id: sheets
                    readonly property bool folders: dialog.one !== null && dialog.one.folder
                    spacing: 14
                    Sheet {
                        width: (col.width - 14) / 2
                        accent: true
                        label: dialog.question.moving ? qsTr("The one you’re moving") : qsTr("The one you’re copying")
                        file: dialog.one ? dialog.one.coming : ({})
                        lines: dialog.one ? dialog.one.comingLines : []
                        others: dialog.one ? dialog.one.hereLines : []
                        newer: dialog.one !== null && dialog.one.newer === "new"
                    }
                    Sheet {
                        width: (col.width - 14) / 2
                        label: qsTr("There now")
                        file: dialog.one ? dialog.one.here : ({})
                        lines: dialog.one ? dialog.one.hereLines : []
                        others: dialog.one ? dialog.one.comingLines : []
                        newer: dialog.one !== null && dialog.one.newer === "old"
                    }
                }
                // the new one goes over the old one
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 90
                    width: 38; height: 38; radius: dialog.square ? 0 : 19
                    color: dialog.mono ? "#FFFFFF" : dialog.t.accent
                    border.width: dialog.mono ? 2 : 3; border.color: dialog.mono ? "#000000" : dialog.t.popSolid
                    PathIcon { property bool upright: false; anchors.centerIn: parent; size: 18; lineWidth: 2.6; path: "M5 12h14 M13 6l6 6l-6 6"; color: dialog.mono ? "#000000" : dialog.t.onAccent }
                }
            }
            // ---- one folder: how the two go together ----
            Rectangle {
                id: together
                visible: dialog.single && sheets.folders
                readonly property var it: dialog.one || ({ files: 0, there: 0, newerThere: 0 })
                width: parent.width
                height: 196
                radius: dialog.square ? 0 : 14
                color: dialog.mono || dialog.t.bevel ? dialog.t.cardBg : dialog.tint(dialog.t.dark ? 0.14 : 0.07)
                border.width: dialog.mono || dialog.t.bevel ? 1 : 0; border.color: dialog.edge
                FileIcon { anchors.horizontalCenter: parent.horizontalCenter; anchors.horizontalCenterOffset: -46 - 70 * (1 - dialog.fly); y: 30; scale: 1.35; kind: "folder"; opacity: 0.75 }
                FileIcon { anchors.horizontalCenter: parent.horizontalCenter; anchors.horizontalCenterOffset: 46 + 70 * (1 - dialog.fly); y: 30; scale: 1.35; kind: "folder" }
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 42; width: 34; height: 34; radius: dialog.square ? 0 : 17
                    color: dialog.mono ? "#FFFFFF" : dialog.t.accent
                    border.width: dialog.mono ? 2 : 3; border.color: dialog.mono ? "#000000" : dialog.t.popSolid
                    PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.8; path: "M12 5v14 M5 12h14"; color: dialog.mono ? "#000000" : dialog.t.onAccent }
                }
                // All its files in one bar: the new ones, and the ones that are there
                Row {
                    id: shares
                    x: 24; y: 118
                    width: parent.width - 48; height: 12
                    spacing: 3
                    readonly property real part: together.it.files > 0 ? together.it.there / together.it.files : 0
                    Rectangle { width: Math.max(0, (shares.width - 3) * (1 - shares.part)); height: 12; radius: dialog.square ? 0 : 6; color: dialog.mono ? "#FFFFFF" : dialog.t.accent; border.width: dialog.mono ? 1 : 0; border.color: "#000000" }
                    Rectangle { width: Math.max(0, (shares.width - 3) * shares.part); height: 12; radius: dialog.square ? 0 : 6; color: dialog.mono ? "#000000" : dialog.t.warnDot }
                }
                Strong { x: 24; y: 138; text: qsTr("New: %1").arg(together.it.files - together.it.there) }
                Strong { anchors.right: parent.right; anchors.rightMargin: 24; y: 138; text: qsTr("There already: %1").arg(together.it.there) }
                Words { x: 24; y: 138 + Theme.fs(13) + 8; width: parent.width - 48; wrapMode: Text.NoWrap; elide: Text.ElideRight; text: dialog.one && dialog.one.folder ? dialog.inside(dialog.one) : "" }
            }
            Words {
                visible: dialog.one !== null && dialog.one.newer === "same"
                width: parent.width
                text: qsTr("They look the same: same size, same time.")
                color: dialog.t.text
            }

            // ---- many: one answer for all, then each ----
            Row {
                id: tiles
                visible: !dialog.single
                width: parent.width
                spacing: 10
                readonly property real wide: (width - 20) / 3
                readonly property real tall: Math.max(tileBoth.need, tileReplace.need, tileSkip.need)
                Tile {
                    id: tileBoth
                    width: tiles.wide; height: tiles.tall
                    answer: "both"
                    label: qsTr("Keep both")
                    hint: qsTr("The new ones get a number")
                }
                Tile {
                    id: tileReplace
                    width: tiles.wide; height: tiles.tall
                    answer: "replace"
                    label: qsTr("Replace them")
                    hint: dialog.gone ? qsTr("The old ones are gone for good") : qsTr("The old ones go to the Trash")
                }
                Tile {
                    id: tileSkip
                    width: tiles.wide; height: tiles.tall
                    answer: "skip"
                    label: qsTr("Skip them")
                    hint: qsTr("The old ones stay as they are")
                }
            }
            Item {
                visible: !dialog.single
                width: parent.width
                height: list.height
                ListView {
                    id: list
                    width: parent.width
                    readonly property real rowH: Math.max(54, Theme.fs(13) + Theme.fs(12) + 28)
                    readonly property real room: dialog.height - 16 - 36 - (hero.visible ? hero.height + 14 : 0) - heading.height - tiles.tall - foot.height - cancelOne.height - 14 * 4
                    height: rowH * Math.min(count, Math.max(2, Math.min(6, Math.floor(room / rowH))))   // (whole rows)
                    clip: true
                    snapMode: ListView.SnapToItem
                    boundsBehavior: Flickable.StopAtBounds
                    model: dialog.single ? [] : dialog.question.items
                    delegate: Item {
                        id: row
                        required property var modelData
                        required property int index
                        width: list.width
                        height: list.rowH
                        // Without a graphics card, drawings aren't cut off at a list's edge: a row that isn't all in it waits
                        readonly property bool whole: GraphicsInfo.api !== GraphicsInfo.Software || (y >= list.contentY - 3 && y + height <= list.contentY + list.height + 3)
                        opacity: whole ? 1 : 0
                        Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: dialog.mono ? dialog.t.text : dialog.t.divider }
                        Pic { id: newPic; x: 2; anchors.verticalCenter: parent.verticalCenter; width: 42; height: 36; file: row.modelData.coming }
                        PathIcon { id: between; property bool upright: false; anchors.left: newPic.right; anchors.leftMargin: 4; anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.4; path: "M5 12h14 M13 6l6 6l-6 6"; color: dialog.t.muted }
                        Pic { id: oldPic; anchors.left: between.right; anchors.leftMargin: 4; anchors.verticalCenter: parent.verticalCenter; width: 42; height: 36; file: row.modelData.here }
                        Column {
                            anchors.left: oldPic.right; anchors.leftMargin: 12
                            anchors.right: picker.left; anchors.rightMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 3
                            Row {
                                width: parent.width
                                spacing: 8
                                Strong { width: Math.min(implicitWidth, parent.width - (rowTag.visible ? rowTag.width + 8 : 0)); text: row.modelData.name }
                                Tag {
                                    id: rowTag
                                    visible: text !== ""
                                    // (a folder with files in it that are newer there)
                                    careful: row.modelData.newer === "old" || row.modelData.newerThere > 0
                                    text: row.modelData.newer === "new" ? qsTr("Newer") : careful ? qsTr("Newer there") : row.modelData.newer === "same" ? qsTr("The same") : ""
                                }
                            }
                            Words {
                                width: parent.width; wrapMode: Text.NoWrap; elide: Text.ElideRight
                                font.pixelSize: Theme.fs(12)
                                text: row.modelData.folder ? dialog.inside(row.modelData) : !row.modelData.canReplace ? dialog.cannot(row.modelData)
                                    : qsTr("New: %1").arg(dialog.facts(row.modelData.coming)) + "   " + qsTr("There: %1").arg(dialog.facts(row.modelData.here))
                            }
                        }
                        Picker { id: picker; anchors.right: parent.right; anchors.rightMargin: bar.visible ? 14 : 2; anchors.verticalCenter: parent.verticalCenter; item: row.modelData }
                    }
                }
                ScrollBar { id: bar; flickable: list; anchors.right: parent.right; y: 2; height: parent.height - 4 }
            }

            // ---- what becomes of the old ones, and the answer ----
            Rectangle {
                id: foot
                width: parent.width
                height: Math.max(said.implicitHeight, 18) + 18
                radius: dialog.square ? 0 : 10
                color: dialog.mono ? "transparent" : dialog.warns ? Qt.rgba(245 / 255, 158 / 255, 11 / 255, dialog.t.dark ? 0.2 : 0.14) : dialog.t.dark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.04)
                border.width: dialog.mono ? 1 : 0; border.color: dialog.t.text
                PathIcon {
                    id: saysign
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    size: 18; lineWidth: 2
                    path: dialog.warns ? "M12 4L2.8 20h18.4z M12 10v4.5 M12 17.2h.01" : "M12 3l8 3v5.5c0 4.5-3.3 8-8 9.5c-4.7-1.5-8-5-8-9.5V6z M8.5 12l2.5 2.5l4.5-5"
                    color: dialog.mono ? dialog.t.text : dialog.warns ? (dialog.t.dark ? dialog.t.warnDot : "#B45309") : dialog.t.okDot
                }
                Words { id: said; x: 40; width: parent.width - 52; anchors.verticalCenter: parent.verticalCenter; text: dialog.warning; color: dialog.t.text }
            }
            Item {
                width: parent.width; height: cancelOne.height
                FButton { id: cancelOne; text: qsTr("Cancel"); onClicked: dialog.close() }
                Row {
                    id: choices
                    anchors.right: parent.right
                    spacing: 8
                    Repeater {
                        model: dialog.answers
                        delegate: FButton {
                            required property var modelData
                            required property int index
                            text: modelData.label
                            primary: dialog.at === index
                            onClicked: dialog.give(modelData.id)
                        }
                    }
                    FButton {
                        visible: !dialog.single
                        primary: true
                        text: dialog.going === 0 ? qsTr("Skip them all") : dialog.going === 1 ? (dialog.question.moving ? qsTr("Move") : qsTr("Copy"))
                            : (dialog.question.moving ? qsTr("Move %1 items") : qsTr("Copy %1 items")).arg(dialog.going)
                        onClicked: dialog.give(dialog.all)
                    }
                }
            }
        }
    }
}
