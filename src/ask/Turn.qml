import QtQuick
import QtQuick.Window
import Zirah.Ui
import "ProfessorPicture.js" as Picture

// One question and its answer, as board AIWindow "An answer" draws them: the
// files handed with it (pills), the question in a bubble on the right with
// Edit under the latest, the professor's mark beside the answer, "Thought for
// N s" folded away above it, the answer, any long writing as a card that
// opens in the side sheet, the actions (Copy, Try again with ‹ 2 / 2 › when
// there's more than one answer, Save…, Open in Notes, and who answered in
// how long), each thing the professor did with a tick and Undo, the Help page
// it came from, his own buttons, and his pictures.
Column {
    id: turn
    property string question: ""
    property var handed: []
    property string answer: ""
    // Long writing taken out of the answer: [{title, text, done}]
    property var docs: []
    property string thinking: ""
    property real thinkMs: 0
    property bool thinkingNow: false
    // The model is slow on this computer (0.9.12): about this many minutes
    // still to come, said while it reads and thinks; 0: not slow
    property int slowMinutes: 0
    // "" (answered or answering), "waking", "reading", "thinking", "failed"
    property string status: ""
    property string why: ""
    property var suggestions: []
    // Who answered and how fast: "Qwen3 4B · 31 s"
    property string meta: ""
    property bool stopped: false
    property bool live: false
    property bool latest: false
    // Several answers to this question (Try again keeps them all)
    property int versions: 1
    property int shown: 0
    // Done for the person: [{a, said, sub, state: pend|done|failed|undoing|undone, why, undo}]
    property var did: []
    property string help: ""
    property string src: ""
    // Failed, the last one, nothing done for it: Try again asks once more
    property bool canRetry: false
    // Finished, the last one: Try again makes another answer
    property bool canAgain: false
    property bool canEdit: false
    // What would keep an answer that wasn't kept (the keyring)
    property string metaAction: ""
    property string keptWords: ""
    property bool paint: false
    property var pic: null
    // Worked out with Calculator (0.9.8): [{sum, answer} or {sum, error}]
    property var sums: []
    signal retryPressed()
    // Slow here: the Models menu, for a faster one
    signal fasterPressed()
    // It ran out of the memory it may use (0.9.11): Control Panel › Professor's slider
    signal memoryPressed()
    signal againPressed()
    signal editPressed()
    signal versionPressed(int step)
    signal copyPressed()
    signal savePressed()
    signal notesPressed()
    signal docPressed(int index)
    signal metaActionPressed()
    signal picturePressed(string what)
    signal pickedSuggestion(int index)
    signal undoPressed(int index)
    signal redoPressed(int index)
    signal calculatorPressed()
    spacing: 8

    readonly property bool waiting: status === "waking" || status === "thinking" || status === "reading"
    readonly property real side: 44     // the mark's column
    property bool showThought: false

    // ---- what was handed with it ----
    Flow {
        visible: turn.handed.length > 0
        width: parent.width
        layoutDirection: Qt.RightToLeft
        spacing: 6
        Repeater {
            model: turn.handed
            delegate: FileChip { required property var modelData; item: modelData; compact: true; removable: false }
        }
    }

    // ---- the question ----
    Item {
        visible: turn.question !== ""
        width: parent.width
        height: bubble.height
        Rectangle {
            id: bubble
            anchors.right: parent.right
            width: Math.min(Math.max(120, parent.width * 0.74), qText.implicitWidth + 30)
            height: qText.height + 22
            radius: Look.square ? 0 : 14
            color: Look.mono ? Look.paper : Look.dark ? Qt.rgba(96 / 255, 165 / 255, 250 / 255, 0.18)
                 : Look.unix ? "#C9CDD8" : Look.gray ? "#E4E4F4" : Look.rgba(Look.primary, 0.1)
            border.width: Look.mono || Look.classic ? 1 : 0
            border.color: Look.mono ? Look.ink : Look.line
            Text {
                id: qText
                x: 15; y: 11
                width: parent.width - 30
                text: turn.question
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Look.ink
                lineHeight: 1.15
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5)
            }
        }
    }
    Item {
        visible: turn.canEdit
        width: parent.width
        height: 20
        TextLink {
            objectName: "editQuestion"
            anchors.right: parent.right; anchors.rightMargin: 6
            icon: Look.icons.edit
            text: qsTr("Edit")
            tip: qsTr("Edit your question (↑)")
            onClicked: turn.editPressed()
        }
    }

    // ---- the answer, beside the professor's mark ----
    Row {
        width: parent.width
        spacing: 12
        topPadding: 4
        Item {
            width: 32; height: 32
            Rectangle {
                anchors.fill: parent
                radius: Look.square ? 0 : 16
                color: Look.mono ? Look.paper : Look.rgba(Look.primary, Look.dark ? 0.25 : 0.12)
                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                visible: face.source == ""
                PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 1.8; color: Look.mono ? Look.ink : Look.dark ? "#93C5FD" : Look.primary; path: Look.icons.mortarboard }
            }
            Image {
                id: face
                anchors.fill: parent
                source: Picture.face(Look.mono)
                visible: source != ""
                sourceSize: Qt.size(32 * Screen.devicePixelRatio, 32 * Screen.devicePixelRatio)
                smooth: true; mipmap: true
            }
            // A slow breath while it wakes, reads or thinks (none with Reduce motion)
            SequentialAnimation on opacity {
                running: turn.visible && turn.waiting && !Theme.reduceMotion
                loops: Animation.Infinite
                alwaysRunToEnd: true
                NumberAnimation { from: 1; to: 0.35; duration: Theme.durBreath; easing.type: Easing.InOutSine }
                NumberAnimation { from: 0.35; to: 1; duration: Theme.durBreath; easing.type: Easing.InOutSine }
            }
        }
        Column {
            width: parent.width - 44
            spacing: 8
            // Thinking: shown as it goes, then folded away ("Thought for 14 s")
            Rectangle {
                id: thoughtPill
                visible: turn.thinking !== "" || turn.thinkingNow
                height: 28
                width: thoughtRow.implicitWidth + 22
                radius: Look.square ? 0 : 14
                color: thoughtMouse.containsMouse ? Look.hover : "transparent"
                border.width: 1; border.color: Look.tileBorder
                Accessible.role: Accessible.Button
                Accessible.name: thoughtText.text
                Row {
                    id: thoughtRow
                    x: 11; anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 1.8; color: Look.muted; path: Look.icons.bulb }
                    Text {
                        id: thoughtText
                        anchors.verticalCenter: parent.verticalCenter
                        text: turn.thinkingNow ? qsTr("Thinking it through…")
                              : qsTr("Thought for %1 s").arg(Math.max(1, Math.round(turn.thinkMs / 1000)))
                        color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2; color: Look.muted
                               path: turn.showThought || turn.thinkingNow ? Look.icons.down : Look.icons.right }
                }
                MouseArea { id: thoughtMouse; objectName: "thoughtToggle"; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: turn.showThought = !turn.showThought }
            }
            Rectangle {
                visible: (turn.showThought || turn.thinkingNow) && turn.thinking !== ""
                width: parent.width
                height: thoughtBody.implicitHeight + 16
                radius: Look.ir
                color: "transparent"
                Rectangle { width: 2; height: parent.height; color: Look.line }
                Text {
                    id: thoughtBody
                    x: 14; y: 8
                    width: parent.width - 20
                    // While it thinks, the last lines; folded open later, all of it
                    text: turn.thinkingNow ? turn.thinking.slice(-900) : turn.thinking
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: Look.muted
                    lineHeight: 1.12
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.italic: true
                }
            }
            // Waiting for the first words
            Text {
                visible: turn.waiting && !turn.thinkingNow
                width: parent.width
                text: turn.status === "waking" ? qsTr("Waking up…") : turn.status === "reading" ? qsTr("Reading your files…") : qsTr("Thinking…")
                color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
            }
            Text {
                visible: turn.status === "waking"
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("The model is loading into memory, so the first answer takes a few seconds.")
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
            // Slow on this computer (0.9.12): about how long, and a faster model
            Text {
                visible: turn.waiting && turn.slowMinutes > 0
                width: parent.width
                wrapMode: Text.Wrap
                text: turn.slowMinutes === 1 ? qsTr("This model is slow on this computer: about 1 more minute for this answer. A smaller model answers sooner.")
                                             : qsTr("This model is slow on this computer: about %n more minutes for this answer. A smaller model answers sooner.", "", turn.slowMinutes)
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
            TextLink {
                visible: turn.waiting && turn.slowMinutes > 0
                small: true
                text: qsTr("Choose a faster model")
                onClicked: turn.fasterPressed()
            }
            AnswerText {
                visible: turn.answer !== ""
                width: parent.width
                fontSize: 13.5
                text: turn.answer
            }
            // Long writing: a card; it opens in the side sheet
            Repeater {
                model: turn.docs
                delegate: Rectangle {
                    id: docCard
                    required property var modelData
                    required property int index
                    width: Math.min(parent.width, 420)
                    height: 54
                    radius: Look.ir
                    color: docMouse.containsMouse ? Look.hover : Look.tile
                    border.width: 1; border.color: Look.tileBorder
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Open “%1” in the side sheet").arg(modelData.title)
                    Rectangle {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: 32; height: 32; radius: Look.square ? 0 : 7
                        color: Look.mono ? Look.paper : Look.rgba(Look.primary, 0.12)
                        border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 1.8; color: Look.mono ? Look.ink : Look.primary; path: Look.icons.notes }
                    }
                    Column {
                        x: 52; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 52 - 70
                        Text { width: parent.width; elide: Text.ElideRight; text: docCard.modelData.title || qsTr("Writing"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: docCard.modelData.done === false ? qsTr("Writing it in the side sheet…") : qsTr("In the side sheet · %1").arg(Ask.chars(String(docCard.modelData.text || "").length))
                            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    Text {
                        anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Open"); color: Look.mono ? Look.ink : Look.accent
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                    MouseArea { id: docMouse; objectName: "openDoc"; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: turn.docPressed(docCard.index) }
                }
            }
            // Worked out with Calculator: each sum and its answer on a little
            // LCD (the Calculator's glass), so they can be checked, and the
            // way to open them in the Calculator
            Column {
                visible: turn.sums.length > 0 && !turn.live && turn.status !== "failed"
                width: parent.width
                spacing: 6
                Rectangle {
                    id: calcBox
                    objectName: "workedOut"
                    readonly property bool lit: Theme.t.night === true || Theme.t.style === "glass"
                    readonly property color glassTop: Look.mono ? "#E4E5E0" : lit ? "#B7E06A" : "#C7D1A6"
                    readonly property color glassFoot: Look.mono ? "#CFD1CA" : lit ? "#8DC447" : "#A9B784"
                    readonly property color lcdInk: Look.mono ? "#000000" : lit ? "#0F1F07" : "#18220F"
                    width: Math.min(parent.width, 460)
                    height: calcCol.implicitHeight + 14
                    radius: Look.square ? 0 : 6
                    border.width: 1; border.color: Qt.darker(glassFoot, 1.6)
                    gradient: Gradient {
                        GradientStop { position: 0; color: calcBox.glassTop }
                        GradientStop { position: 1; color: calcBox.glassFoot }
                    }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: qsTr("Worked out with Calculator") + ": " + turn.sums.map(x => x.error !== undefined ? x.sum : x.sum + " = " + x.answer).join("; ")
                    Column {
                        id: calcCol
                        x: 10; y: 7
                        width: parent.width - 20
                        spacing: 2
                        Text {
                            text: qsTr("Worked out with Calculator")
                            color: calcBox.lcdInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                        }
                        Repeater {
                            model: turn.sums
                            delegate: Text {
                                required property var modelData
                                width: calcCol.width
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                text: modelData.error !== undefined ? modelData.sum + "   " + qsTr("couldn’t be worked out")
                                                                    : modelData.sum + "   = " + modelData.answer
                                color: calcBox.lcdInk
                                font.family: "IBM 3270"; font.pixelSize: Theme.fs(14)
                            }
                        }
                    }
                }
                TextLink {
                    objectName: "openInCalculator"
                    text: qsTr("Open in Calculator ›")
                    small: true
                    onClicked: turn.calculatorPressed()
                }
            }
            // It couldn't answer: why, in plain words
            Rectangle {
                visible: turn.status === "failed"
                width: parent.width
                height: failRow.implicitHeight + 16
                radius: Look.ir
                color: Look.tone("bad").soft
                border.width: 1
                border.color: Look.tone("bad").line
                Row {
                    id: failRow
                    x: 10; y: 8
                    width: parent.width - 20
                    spacing: 8
                    PathIcon { size: 14; lineWidth: 2.2; color: Look.tone("bad").ink; path: Look.icons.warn }
                    Text {
                        width: parent.width - 22 - (retryLink.visible ? retryLink.implicitWidth + 16 : 0) - (memoryLink.visible ? memoryLink.implicitWidth + 16 : 0)
                        text: turn.why
                        wrapMode: Text.Wrap
                        color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                TextLink {
                    id: retryLink
                    objectName: "retryFailed"
                    anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                    visible: turn.canRetry
                    text: qsTr("Try again")
                    onClicked: turn.retryPressed()
                }
                // (the service's words are English: its three about memory)
                TextLink {
                    id: memoryLink
                    objectName: "memoryFailed"
                    anchors.right: retryLink.visible ? retryLink.left : parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                    visible: turn.status === "failed" && /ran out of memory|GB it may use|GB the AI may use/.test(turn.why)
                    text: qsTr("Memory for the AI…")
                    onClicked: turn.memoryPressed()
                }
            }
        }
    }

    // ---- the actions under a finished answer ----
    Item {
        visible: !turn.live && turn.answer !== "" && turn.status !== "failed"
        x: turn.side
        width: parent.width - turn.side
        height: 30
        // Narrow (the side sheet open): the buttons keep their icons and tips, not their words
        readonly property bool narrow: width < 500
        Row {
            id: acts
            anchors.verticalCenter: parent.verticalCenter
            x: -8
            spacing: 2
            IconButton { objectName: "copyAnswer"; icon: Look.icons.copy; iconSize: 14; label: qsTr("Copy"); color: Look.muted; tip: qsTr("Copy the answer"); onClicked: turn.copyPressed() }
            IconButton { objectName: "tryAgain"; visible: turn.canAgain; icon: Look.icons.again; iconSize: 14; label: parent.parent.narrow ? "" : qsTr("Try again"); color: Look.muted; tip: qsTr("Another answer; this one is kept too"); onClicked: turn.againPressed() }
            // ‹ 2 / 2 ›
            Row {
                visible: turn.versions > 1
                anchors.verticalCenter: parent.verticalCenter
                spacing: 0
                IconButton { objectName: "previousAnswer"; implicitWidth: 22; icon: Look.icons.left; iconSize: 12; color: Look.muted; enabled: turn.shown > 0; tip: qsTr("The answer before"); onClicked: turn.versionPressed(-1) }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: (turn.shown + 1) + " / " + turn.versions
                    color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                IconButton { objectName: "nextAnswer"; implicitWidth: 22; icon: Look.icons.right; iconSize: 12; color: Look.muted; enabled: turn.shown < turn.versions - 1; tip: qsTr("The answer after"); onClicked: turn.versionPressed(1) }
            }
            IconButton { objectName: "saveAnswer"; icon: Look.icons.save; iconSize: 14; label: parent.parent.narrow ? "" : qsTr("Save…"); color: Look.muted; tip: qsTr("Save the answer as a file"); onClicked: turn.savePressed() }
            IconButton { objectName: "answerToNotes"; icon: Look.icons.notes; iconSize: 14; label: parent.parent.narrow ? "" : qsTr("Open in Notes"); color: Look.muted; tip: qsTr("Keep it in Documents › Professor and open it in Notes"); onClicked: turn.notesPressed() }
        }
        Text {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: acts.x + acts.width + implicitWidth + 16 <= parent.width
            text: turn.meta
            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    // ---- each thing done: a tick, how it is now, Undo ----
    Repeater {
        model: turn.did
        delegate: Rectangle {
            id: row
            required property var modelData
            required property int index
            readonly property var d: modelData
            readonly property bool good: d.state === "done"
            x: turn.side
            width: turn.width - turn.side
            height: Math.max(46, rowText.implicitHeight + 16)
            radius: Look.ir
            color: good && !Look.mono ? Look.tone("ok").soft : "transparent"
            border.width: 1
            border.color: d.state === "failed" ? Look.tone("bad").line : good ? Look.tone("ok").line : Look.line
            opacity: d.state === "undone" ? 0.75 : 1
            Rectangle {
                x: 10; anchors.verticalCenter: parent.verticalCenter
                width: 22; height: 22; radius: Look.square ? 0 : 11
                color: row.good ? Look.tone("ok").ink : row.d.state === "failed" ? Look.tone("bad").ink : row.d.state === "undone" ? Look.muted : "transparent"
                border.width: row.d.state === "pend" || row.d.state === "undoing" ? 2 : 0
                border.color: Look.muted
                PathIcon {
                    anchors.centerIn: parent; size: 14; lineWidth: 3
                    visible: row.d.state !== "pend" && row.d.state !== "undoing"
                    color: Look.mono && row.good ? Look.paper : "#FFFFFF"
                    path: row.good ? "M5 12.5l4.5 4.5L19 7.5" : row.d.state === "failed" ? "M7 7l10 10 M17 7L7 17" : "M7 12h10"
                }
            }
            Column {
                id: rowText
                x: 42; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - undoLink.width - 24
                spacing: 1
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: row.d.said
                    font.strikeout: row.d.state === "undone"
                    color: row.d.state === "undone" ? Look.muted : Look.ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text {
                    visible: text !== ""
                    width: parent.width; wrapMode: Text.Wrap
                    text: row.d.state === "failed" ? (row.d.why || "") : row.d.state === "undone" ? qsTr("Undone, as it was before") : (row.d.sub || "")
                    color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            TextLink {
                id: undoLink
                objectName: row.good ? "undoDone" : "redoDone"
                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                visible: (row.good && !!row.d.undo) || row.d.state === "undone"
                text: row.good ? qsTr("Undo") : qsTr("Redo")
                onClicked: row.good ? turn.undoPressed(row.index) : turn.redoPressed(row.index)
            }
        }
    }

    // Paint it, the picture as it's painted, and the picture
    PictureBox {
        visible: !turn.live && (turn.paint || turn.pic !== null)
        x: turn.side
        width: parent.width - turn.side
        paint: turn.paint
        pic: turn.pic
        onPaintPressed: turn.picturePressed("paint")
        onGetPressed: turn.picturePressed("get")
        onNotNowPressed: turn.picturePressed("notNow")
        onStopPressed: turn.picturePressed("stop")
        onSavePressed: turn.picturePressed("save")
        onPaintAppPressed: turn.picturePressed("paintApp")
        onCopyPressed: turn.picturePressed("copy")
        onShowSavedPressed: turn.picturePressed("showSaved")
    }

    // From Help › …: the page it came from; a click opens it in Zirah Help
    Row {
        visible: turn.src !== "" && !turn.live && !turn.did.some(d => d.state === "done" || d.state === "pend" || d.state === "undoing")
        x: turn.side
        spacing: 8
        Rectangle {
            height: 26
            width: srcRow.implicitWidth + 20
            radius: Look.square ? 0 : 13
            color: srcMouse.containsMouse ? Look.hover : "transparent"
            border.width: 1; border.color: Look.line
            Row {
                id: srcRow
                x: 10; anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; color: Look.muted; path: "M5 4h9a4 4 0 0 1 4 4v12H9a4 4 0 0 1-4-4zM5 16a4 4 0 0 1 4-4h9" }
                Text { text: qsTr("From Help › %1").arg(turn.src); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            MouseArea { id: srcMouse; objectName: "openHelpPage"; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Ask.openHelp(turn.help) }
        }
        TextLink { objectName: "showMe"; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Show me"); onClicked: Ask.showMe(turn.help) }
    }

    // The professor's own buttons (Remind me on 1 March, Open Displays…): nothing happens until one is pressed
    Flow {
        readonly property var own: turn.suggestions.map((x, i) => ({ x: x, i: i })).filter(o => o.x.s.do !== "copy")
        visible: own.length > 0 && !turn.live
        x: turn.side
        width: parent.width - turn.side
        spacing: 6
        Repeater {
            model: parent.own
            delegate: Rectangle {
                id: sugg
                required property var modelData
                readonly property var item: modelData.x
                height: 32
                width: suggRow.implicitWidth + 24
                radius: Look.square ? 0 : 8
                color: sugg.item.used ? "transparent" : suggMouse.containsMouse ? Look.hover : Look.tile
                border.width: 1; border.color: Look.tileBorder
                opacity: sugg.item.used ? 0.6 : 1
                Accessible.role: Accessible.Button
                Accessible.name: sugg.item.d.label
                Accessible.description: sugg.item.d.sub || ""
                Row {
                    id: suggRow
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    spacing: 7
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 1.9; color: Look.ink
                               path: sugg.item.s.do === "set" ? Look.icons.check : sugg.item.s.do === "app" ? Look.icons.open : sugg.item.s.do === "page" ? Look.icons.gear : Look.icons.alarm }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: sugg.item.d.label; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                }
                MouseArea { id: suggMouse; objectName: "professorButton"; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; enabled: !sugg.item.used; onClicked: turn.pickedSuggestion(sugg.modelData.i) }
            }
        }
    }

    // Not kept for want of the keyring's key: why, and what would keep it
    Row {
        visible: turn.keptWords !== ""
        x: turn.side
        width: parent.width - turn.side
        spacing: 6
        PathIcon { y: 1; size: 12; lineWidth: 2.2; color: Look.muted; path: Look.icons.lock }
        Text {
            width: parent.width - 18 - (keepLink.visible ? keepLink.implicitWidth + 10 : 0)
            text: turn.keptWords
            wrapMode: Text.Wrap
            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
        TextLink { id: keepLink; objectName: "keepAnswer"; visible: turn.metaAction !== ""; text: turn.metaAction; small: true; onClicked: turn.metaActionPressed() }
    }
}
