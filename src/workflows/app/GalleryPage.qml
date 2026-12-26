import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// The Gallery (0.9.7, board "Workflows 0.9.7 · The Gallery"): ready-made
// workflows by what they're for, each with its small diagram, what starts it
// and how many things it asks. The one picked shows on the right: its
// questions, the apps it uses and what it can reach, then Add it.
Item {
    id: page
    required property var app
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    property string group: "all"
    property string search: ""
    property string picked: ""
    property bool looking: false          // Look first: its steps, in place of its questions
    property var answers: ({})            // template id → {question id: answer}
    // The cards stay made; the ones that don't match are hidden (a card's
    // diagram is a Canvas, and Qt's canvas can crash when one is destroyed
    // with a paint still to do)
    function matches(x) {
        return (group === "all" || x.group === group)
            && (search === "" || (x.title + " " + x.sub).toLowerCase().indexOf(search.toLowerCase()) >= 0)
    }
    readonly property var tpl: Workflows.templates.find((x) => x.id === picked) || null
    readonly property bool wide: width >= 860
    readonly property real leftWidth: (wide ? width - detail.width - 16 - 14 : width) - 22 - (wide ? 0 : 22)

    function answersFor(t) {
        if (!t) return {}
        if (answers[t.id]) return answers[t.id]
        const a = {}
        for (const q of t.questions) a[q.id] = q.type === "folder" ? Workflows.localFolder(q.answer) : q.answer
        return a
    }
    function setAnswer(qid, v) {
        const all = Object.assign({}, answers)
        all[picked] = Object.assign({}, answersFor(tpl))
        all[picked][qid] = v
        answers = all
    }
    function addIt() {
        const id = Workflows.fromTemplate(picked, answersFor(tpl))
        if (id) Workflows.open(id)
    }
    // The starter as a card says it: its keys, its drive, its time; else its name
    function starterText(t) {
        const s = t.starters[0]
        if (!s) return qsTr("You start it")
        return ["shortcut", "usb", "times", "phone"].indexOf(s.kind) >= 0 && s.line ? s.line.replace(qsTr(" · in Zirah Jobs"), " · Jobs") : s.title
    }
    function asksText(n) { return n === 0 ? qsTr("Asks nothing") : n === 1 ? qsTr("Asks 1 thing") : qsTr("Asks %1 things").arg(n) }

    Component.onCompleted: {
        if (picked !== "" || !Workflows.templates.length) return
        if (Workflows.demo.step !== undefined) {     // the design's picture: Receipts, in its group
            picked = "receipts"
            group = (Workflows.templates.find((x) => x.id === picked) || {}).group || "all"
        } else picked = Workflows.templates[0].id
    }

    // ---- the header
    Item {
        id: header
        x: 22; y: 16
        width: page.leftWidth; height: 46
        Column {
            spacing: 2
            Text { text: qsTr("Gallery"); color: page.c.text; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold; font.family: page.t.font }
            Text {
                width: header.width - tools.width - 20; elide: Text.ElideRight
                text: qsTr("Ready-made, then yours to change")
                color: page.c.muted; font.pixelSize: Theme.fs(12.5); font.family: page.t.font
            }
        }
        Row {
            id: tools
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Field {
                width: 170
                placeholder: qsTr("Search the gallery")
                onEdited: page.search = text
            }
            PushButton {
                id: openButton
                text: qsTr("Open a file…"); property string command: "openFile"; onClicked: Workflows.choose("import", qsTr("Open a workflow"), false, false, "")
                HoverHandler { id: openHover }
                HoverTip { target: openButton; hovered: openHover.hovered; commands: page.app.commandList; command: openButton.command; text: openButton.text }
            }
        }
    }

    // ---- the groups, as chips
    Flow {
        id: chips
        x: 22; y: header.y + header.height + 12
        width: page.leftWidth
        spacing: 8
        Repeater {
            model: Workflows.templateGroups
            delegate: Rectangle {
                required property var modelData
                readonly property bool on: page.group === modelData.id
                width: chipRow.width + 22; height: 28
                radius: Tokens.square ? 0 : 14
                color: on ? (Tokens.mono ? Tokens.ink : Tokens.rgba(page.t.accent, Tokens.dark ? 0.3 : 0.12)) : page.c.card
                border.width: on && !Tokens.mono ? 0 : 1
                border.color: Tokens.mono ? Tokens.ink : page.c.cardBorder
                Row {
                    id: chipRow
                    anchors.centerIn: parent
                    spacing: 7
                    Rectangle {
                        visible: modelData.id !== "all"
                        anchors.verticalCenter: parent.verticalCenter
                        width: 8; height: 8; radius: Tokens.square ? 0 : 4
                        color: Tokens.mono ? (parent.parent.on ? Tokens.paper : Tokens.ink) : modelData.hue || page.t.accent
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.title; color: parent.parent.on ? (Tokens.mono ? Tokens.paper : page.t.accent) : page.c.text; font.pixelSize: Theme.fs(12.5); font.weight: parent.parent.on ? Font.DemiBold : Font.Normal; font.family: page.t.font }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.count; color: parent.parent.on ? (Tokens.mono ? Tokens.paper : page.t.accent) : page.c.muted; font.pixelSize: Theme.fs(11.5); font.family: page.t.font }
                }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.group = parent.modelData.id }
            }
        }
    }

    // ---- the cards
    Flickable {
        id: flick
        x: 22; y: chips.y + chips.height + 12
        width: page.leftWidth
        height: parent.height - y - 14
        contentHeight: grid.height + 8
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Grid {
            id: grid
            width: flick.width - 6
            columns: width > 440 ? 2 : 1
            spacing: 12
            Repeater {
                model: Workflows.templates
                delegate: Rectangle {
                    id: card
                    required property var modelData
                    readonly property var tp: modelData
                    readonly property bool on: page.picked === tp.id
                    visible: page.matches(tp)
                    width: (grid.width - (grid.columns - 1) * grid.spacing) / grid.columns
                    height: 186
                    radius: Tokens.square ? 0 : 10
                    color: page.c.card
                    border.width: on || hover.containsMouse ? 2 : 1
                    border.color: on ? (Tokens.mono ? Tokens.ink : page.t.accent) : hover.containsMouse ? Theme.c.muted : page.c.cardBorder
                    clip: true
                    Rectangle {
                        id: wash
                        x: card.border.width; y: card.border.width
                        width: parent.width - 2 * card.border.width; height: 82
                        radius: Tokens.square ? 0 : 9
                        color: Tokens.miniWash(card.tp.hue)
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 10; color: parent.color }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
                        Text {
                            x: 10; y: 8
                            text: card.tp.groupTitle.toUpperCase()
                            color: Tokens.mono ? Tokens.ink : Tokens.squareInk(card.tp.hue); font.pixelSize: Theme.fs(10); font.weight: Font.Bold; font.letterSpacing: 0.6; font.family: page.t.font
                        }
                        MiniFlow { x: 12; y: 26; width: parent.width - 24; height: 48; mini: card.tp.mini; hue: card.tp.hue; tile: 22 }
                    }
                    Column {
                        x: 13; y: wash.height + 10
                        width: parent.width - 26
                        spacing: 4
                        Text { width: parent.width; elide: Text.ElideRight; text: card.tp.title; color: page.c.text; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; font.family: page.t.font }
                        Text { width: parent.width; height: 34; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: card.tp.sub; color: page.c.muted; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1; font.family: page.t.font }
                        Row {
                            spacing: 8
                            Rectangle {
                                width: Math.min(starterRow.width + 14, card.width - 120); height: 22
                                radius: Tokens.square ? 0 : 6
                                color: Tokens.mono ? Tokens.paper : Tokens.dark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05)
                                border.width: 1; border.color: page.c.cardBorder
                                clip: true
                                Row {
                                    id: starterRow
                                    x: 7; anchors.verticalCenter: parent.verticalCenter
                                    spacing: 5
                                    PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Icons.starter((card.tp.starters[0] || {}).kind || "start"); size: 12; lineWidth: 2.2; color: page.c.text }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: Math.min(implicitWidth, card.width - 120 - 38)
                                        elide: Text.ElideRight
                                        text: page.starterText(card.tp); color: page.c.text; font.pixelSize: Theme.fs(11); font.family: page.t.font
                                    }
                                }
                            }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: page.asksText(card.tp.questions.length); color: page.c.muted; font.pixelSize: Theme.fs(11); font.family: page.t.font }
                        }
                    }
                    MouseArea {
                        id: hover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { page.picked = card.tp.id; page.looking = false }
                        onDoubleClicked: { page.picked = card.tp.id; page.addIt() }
                        Accessible.role: Accessible.Button
                        Accessible.name: card.tp.title
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; x: flick.x + flick.width - 4; y: flick.y; height: flick.height }

    // ---- the one picked
    Rectangle {
        id: detail
        visible: page.tpl !== null && (page.wide || page.picked !== "")
        anchors.right: parent.right; anchors.rightMargin: 16
        y: page.wide ? header.y : chips.y
        width: page.wide ? Math.min(340, page.width * 0.38) : Math.min(360, page.width - 60)
        height: parent.height - y - 14
        radius: Tokens.square ? 0 : 12
        color: page.wide ? page.c.card : Tokens.sheet
        border.width: Tokens.mono ? 2 : 1; border.color: Tokens.mono ? Tokens.ink : page.c.cardBorder
        clip: true
        readonly property var tp: page.tpl || ({ questions: [], uses: [], reach: [], starters: [], steps: [], mini: {}, hue: "#0F766E", title: "", sub: "" })
        readonly property var ans: page.answersFor(page.tpl)

        Rectangle {
            id: bigWash
            x: 1; y: 1; width: parent.width - 2; height: 112
            radius: Tokens.square ? 0 : 11
            color: Tokens.miniWash(detail.tp.hue)
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 12; color: parent.color }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
            MiniFlow { x: 18; y: 18; width: parent.width - 36; height: 78; mini: detail.tp.mini; hue: detail.tp.hue; tile: 34 }
            PathIcon {
                id: closeDetail
                visible: !page.wide
                anchors.right: parent.right; anchors.rightMargin: 10; y: 10
                path: Icons.cross; size: 14; color: page.c.muted; lineWidth: 2.4
                MouseArea { id: closeDetailMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; onClicked: page.picked = "" }
                HoverTip { target: closeDetail; hovered: closeDetailMouse.containsMouse; text: qsTr("Close") }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Close")
                Accessible.onPressAction: page.picked = ""
            }
        }
        Flickable {
            id: dflick
            x: 16; y: bigWash.height + 12
            width: parent.width - 32; height: parent.height - y - buttons.height - 26
            contentHeight: dcol.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: dcol
                width: dflick.width
                spacing: 9
                Text { width: parent.width; wrapMode: Text.Wrap; text: detail.tp.title; color: page.c.text; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold; font.family: page.t.font }
                Text { width: parent.width; wrapMode: Text.Wrap; text: detail.tp.sub; color: page.c.muted; font.pixelSize: Theme.fs(12); lineHeight: 1.15; font.family: page.t.font }

                // It asks you
                Text {
                    visible: !page.looking && detail.tp.questions.length > 0
                    topPadding: 4
                    text: qsTr("IT ASKS YOU"); color: page.c.muted; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6; font.family: page.t.font
                }
                Repeater {
                    model: page.looking ? [] : detail.tp.questions
                    delegate: Row {
                        required property var modelData
                        required property int index
                        width: dcol.width
                        spacing: 9
                        Rectangle {
                            width: 20; height: 20; radius: Tokens.square ? 0 : 10
                            color: Tokens.mono ? Tokens.paper : Tokens.rgba(page.t.accent, Tokens.dark ? 0.3 : 0.12)
                            border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
                            Text { anchors.centerIn: parent; text: index + 1; color: Tokens.mono ? Tokens.ink : page.t.accent; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.family: page.t.font }
                        }
                        Column {
                            width: parent.width - 29
                            spacing: 5
                            Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.text; color: page.c.text; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.family: page.t.font }
                            QuestionField {
                                width: parent.width
                                type: modelData.type
                                value: detail.ans[modelData.id]
                                chooseKey: page.picked + "." + modelData.id
                                onAnswered: (v) => page.setAnswer(modelData.id, v)
                            }
                        }
                    }
                }
                Text {
                    visible: !page.looking && detail.tp.questions.length === 0
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("It asks nothing: add it and it’s ready.")
                    color: page.c.muted; font.pixelSize: Theme.fs(12); font.family: page.t.font
                }

                // Look first: its steps
                Text {
                    visible: page.looking
                    topPadding: 4
                    text: qsTr("ITS STEPS"); color: page.c.muted; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6; font.family: page.t.font
                }
                Repeater {
                    model: page.looking ? [{ starter: true }].concat(detail.tp.steps) : []
                    delegate: Row {
                        required property var modelData
                        width: dcol.width
                        spacing: 9
                        Rectangle {
                            width: 26; height: 26; radius: Tokens.square ? 0 : 6
                            color: modelData.starter ? Tokens.deep(detail.tp.hue) : modelData.hazard ? Tokens.hazardHead : Tokens.node
                            border.width: modelData.starter ? 0 : 1; border.color: Tokens.nodeEdge
                            PathIcon { anchors.centerIn: parent; visible: modelData.starter === true || (modelData.fx || "") === ""; path: modelData.starter ? Icons.starter((detail.tp.starters[0] || {}).kind || "start") : Icons.diamond; size: 15; lineWidth: 2.2; color: modelData.starter ? Tokens.deepInk : page.c.text }
                            FxIcon { anchors.centerIn: parent; visible: modelData.starter !== true && (modelData.fx || "") !== ""; iconId: modelData.fx || ""; size: 18 }
                        }
                        Column {
                            width: parent.width - 35
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.starter ? ((detail.tp.starters[0] || {}).title || "") : modelData.title; color: page.c.text; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.family: page.t.font }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.starter ? ((detail.tp.starters[0] || {}).line || "") : modelData.sub; color: page.c.muted; font.pixelSize: Theme.fs(11.5); font.family: page.t.font }
                        }
                    }
                }

                // The apps it uses
                Flow {
                    width: parent.width
                    spacing: 6
                    topPadding: 4
                    Text { height: 26; verticalAlignment: Text.AlignVCenter; rightPadding: 4; text: qsTr("USES"); color: page.c.muted; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6; font.family: page.t.font }
                    Repeater {
                        model: detail.tp.uses
                        delegate: Rectangle {
                            required property var modelData
                            width: useRow.width + 14; height: 26
                            radius: Tokens.square ? 0 : 6
                            color: Tokens.mono ? Tokens.paper : Tokens.dark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.04)
                            border.width: 1; border.color: page.c.cardBorder
                            Row {
                                id: useRow
                                anchors.centerIn: parent
                                spacing: 5
                                FxIcon { anchors.verticalCenter: parent.verticalCenter; iconId: modelData.fx || "workflows"; size: 16 }  // Decide and wait has no app of its own
                                Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.title; color: page.c.text; font.pixelSize: Theme.fs(11.5); font.family: page.t.font }
                            }
                        }
                    }
                }
                // What it can reach, worked out by Zirah from its boxes
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
                Repeater {
                    model: detail.tp.reach
                    delegate: Row {
                        required property var modelData
                        width: dcol.width
                        spacing: 7
                        PathIcon {
                            path: modelData.kind === "sends" ? Icons.globe : modelData.kind === "box" ? Icons.box : modelData.kind === "ai" ? Icons.shield
                                : modelData.kind === "hook" ? Icons.hook : modelData.kind === "runs" ? Icons.terminal : modelData.kind === "changes" ? Icons.warn : Icons.folder
                            size: 14; lineWidth: 2; color: Tokens.toneInk(modelData.tone === "ok" ? "none" : modelData.tone)
                        }
                        Text { width: parent.width - 21; wrapMode: Text.Wrap; text: modelData.text; color: page.c.text; font.pixelSize: Theme.fs(11.5); font.family: page.t.font }
                    }
                }
            }
        }
        Row {
            id: buttons
            anchors.right: parent.right; anchors.rightMargin: 16; anchors.bottom: parent.bottom; anchors.bottomMargin: 14
            spacing: 8
            PushButton { text: page.looking ? qsTr("Its questions") : qsTr("Look first"); onClicked: page.looking = !page.looking }
            PushButton { primary: true; text: qsTr("Add it"); property string command: "addTemplate"; onClicked: page.addIt() }
        }
    }
}
