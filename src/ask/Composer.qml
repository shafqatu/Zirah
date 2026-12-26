import QtQuick
import Zirah.Ui

// Where a question is written (board AIWindow, every step): the files handed
// for it as cards with how much of the model's reading room they take, the
// words, and a row of choices: + (files, the selected text, a private chat),
// the chat's style (Options), Think it through, the model (Models), and Send
// (Stop while it answers). Enter sends unless Settings says otherwise;
// Shift+Enter starts a new line; Up in an empty field edits the last question.
Item {
    id: box
    property var view: null                 // ChatView
    property bool big: false                // the new chat's, in the middle of the page
    readonly property alias text: input.text
    readonly property alias inputItem: input
    signal plusPressed(real x, real y)
    signal stylePressed(Item from)
    signal modelPressed(Item from)
    implicitHeight: card.height + note.height + 8

    function takeFocus() { input.forceActiveFocus() }
    function setText(t) { input.text = t; input.cursorPosition = input.length; input.forceActiveFocus() }
    function clear() { input.text = "" }

    readonly property var handed: view ? view.handed : []
    readonly property bool canAsk: view ? view.canAsk : false
    readonly property bool answering: view ? view.answering : false
    readonly property bool ready: answering || (canAsk && input.text.trim() !== "" && !handed.some(h => h.state === "reading"))

    // ---- how much each file takes of what the model reads at once ----
    property var fits: []
    readonly property int used: fits.reduce((n, f) => n + (f.chars || 0), 0)
    readonly property int room: view ? view.fileRoom : 16000
    readonly property real usedPct: room > 0 ? Math.min(1, used / room) : 0
    function refit() { fits = view ? view.fitHanded(input.text) : [] }
    onHandedChanged: refit()
    Timer { id: refitLater; interval: 400; onTriggered: box.refit() }

    Rectangle {
        id: card
        width: parent.width
        height: col.implicitHeight + 24
        radius: Look.square ? 0 : 14
        color: Look.mono ? Look.paper : Look.dark ? "#26262A" : Look.unix ? "#E6E8EE" : Look.gray ? "#FFFFFF" : "#FFFFFF"
        border.width: input.activeFocus && !Look.classic && !Look.mono ? 1.5 : 1
        border.color: Look.mono ? Look.ink : input.activeFocus ? Look.rgba(Look.primary, 0.55) : Look.tileBorder
        // A soft shadow under it in the glassy themes
        Rectangle {
            visible: !Look.classic && !Look.mono
            z: -1
            x: 0; y: 3; width: parent.width; height: parent.height
            radius: parent.radius
            color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, Look.dark ? 0.35 : 0.06)
        }
        Column {
            id: col
            x: 14; y: 12
            width: parent.width - 28
            spacing: 8

            // The reading room the files take, file by file
            Row {
                visible: box.handed.length > 0
                width: parent.width
                spacing: 10
                Item {
                    width: Math.min(280, parent.width * 0.42)
                    height: 6
                    anchors.verticalCenter: parent.verticalCenter
                    Rectangle { anchors.fill: parent; radius: Look.square ? 0 : 3; color: Look.track; border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                    Row {
                        anchors.fill: parent
                        Repeater {
                            model: box.fits
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                readonly property var h: box.handed[index] || ({})
                                height: 6
                                width: box.room > 0 ? parent.width * Math.min(1, (modelData.chars || 0) / box.room) : 0
                                color: Look.mono ? (modelData.how === "parts" ? Look.paper : Look.ink) : Look.kindLook(h).hue
                                border.width: Look.mono && modelData.how === "parts" ? 1 : 0; border.color: Look.ink
                                radius: index === 0 && !Look.square ? 3 : 0
                            }
                        }
                    }
                }
                Text {
                    width: parent.width - parent.children[0].width - 10
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    textFormat: Text.StyledText
                    text: qsTr("Your files take <b>%1%</b> of what %2 can read at once (about %3 letters)")
                              .arg(Math.round(box.usedPct * 100)).arg(box.view ? box.view.modelName || qsTr("the model") : qsTr("the model"))
                              .arg(Number(Math.round(box.room / 1000) * 1000).toLocaleString(Qt.locale(), "f", 0))
                    color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            // The files, two to a row
            Grid {
                visible: box.handed.length > 0
                width: parent.width
                columns: width > 520 ? 2 : 1
                columnSpacing: 8; rowSpacing: 6
                Repeater {
                    model: box.handed
                    delegate: FileChip {
                        required property var modelData
                        required property int index
                        width: (parent.width - (parent.columns - 1) * 8) / parent.columns
                        item: Object.assign({}, modelData, { how: (box.fits[index] || {}).how || "" })
                        onRemoved: box.view.takeBack(index)
                    }
                }
            }
            // Editing the last question
            Row {
                visible: box.view !== null && box.view.editing
                spacing: 8
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; color: Look.muted; path: Look.icons.edit }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Editing your last question: its answer goes when you send."); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                TextLink { objectName: "cancelEdit"; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Cancel"); small: true; onClicked: box.view.cancelEdit() }
            }
            // The words
            Flickable {
                id: inputFlick
                width: parent.width
                height: Math.max(box.big ? 44 : 24, Math.min(input.implicitHeight, box.big ? 200 : 160))
                contentHeight: input.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                function ensureVisible(r) {
                    if (contentY >= r.y) contentY = r.y
                    else if (contentY + height <= r.y + r.height) contentY = r.y + r.height - height
                }
                TextEdit {
                    id: input
                    objectName: "question"
                    width: inputFlick.width
                    wrapMode: TextEdit.Wrap
                    enabled: box.canAsk || box.answering
                    readOnly: !box.canAsk
                    color: Look.ink
                    selectionColor: Look.primary
                    selectedTextColor: "#FFFFFF"
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(box.big ? 15 : 14)
                    Accessible.name: qsTr("Your question")
                    onCursorRectangleChanged: inputFlick.ensureVisible(cursorRectangle)
                    onTextChanged: refitLater.restart()
                    SpellCheck { field: "ask/question"; place: qsTr("Ask Professor’s question"); app: "Ask Professor" }
                    Keys.onPressed: (e) => {
                        const enter = e.key === Qt.Key_Return || e.key === Qt.Key_Enter
                        if (enter && (e.modifiers & Qt.ShiftModifier)) return               // a new line
                        if (enter && ((AiHistory.enterSends && !(e.modifiers & Qt.ControlModifier)) || (!AiHistory.enterSends && (e.modifiers & Qt.ControlModifier)))) {
                            e.accepted = true
                            if (!box.answering) box.view.send(input.text)
                            return
                        }
                        if (e.key === Qt.Key_Escape && box.answering) { e.accepted = true; box.view.stop(); return }
                        if (e.key === Qt.Key_Up && input.text === "" && box.view.canEditLast) { e.accepted = true; box.view.editLast(); return }
                    }
                    Text {
                        anchors.fill: parent
                        visible: input.text === "" && !input.preeditText
                        elide: Text.ElideRight
                        text: !box.view ? "" : box.view.paused ? qsTr("Paused. Resume it to ask.")
                            : box.handed.length > 0 ? qsTr("Ask about your files…")
                            : box.big ? qsTr("Ask the professor anything, or drop files here…")
                            : qsTr("Ask a follow-up…")
                        color: Look.muted
                        font: input.font
                    }
                }
            }
            // The choices: with little room (a side sheet open, larger text) Think it
            // through keeps only its bulb, and a long model name is cut short
            Item {
                id: choices
                width: parent.width
                height: 36
                TextMetrics { id: thinkWords; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; text: qsTr("Think it through") }
                readonly property bool tight: plus.width + styleChip.width + thinkWords.advanceWidth + 43 + 12 + rightRow.width + 12 > width
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    ChoiceChip {
                        id: plus
                        objectName: "composerPlus"
                        icon: Look.icons.plus
                        tip: qsTr("Hand it files or the selected text")
                        onClicked: { const p = plus.mapToItem(null, 0, -8); box.plusPressed(p.x, p.y) }
                    }
                    ChoiceChip {
                        id: styleChip
                        objectName: "composerStyle"
                        icon: Look.icons.sliders
                        label: box.view ? box.view.styleName(box.view.options.style) : ""
                        tip: qsTr("Style and options")
                        onClicked: box.stylePressed(styleChip)
                    }
                    ChoiceChip {
                        objectName: "thinkItThrough"
                        icon: Look.icons.bulb
                        label: choices.tight ? "" : qsTr("Think it through")
                        on: box.view ? box.view.options.think === true : false
                        usable: box.view ? box.view.modelCanThink : false
                        tip: usable ? qsTr("Thinks before answering, and shows it: slower, better at sums, plans and tricky questions")
                                     : qsTr("This model can’t think it through first. Qwen3 and gpt-oss can.")
                        onClicked: box.view.setOption("think", !(box.view.options.think === true))
                    }
                }
                Row {
                    id: rightRow
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    ChoiceChip {
                        id: modelChip
                        maxLabel: Math.max(80, choices.width * 0.3)
                        objectName: "composerModel"
                        plain: true
                        hasDot: true
                        dot: box.view && box.view.aiState !== "broken" ? Look.tone("ok").fill : Look.tone("warn").fill
                        label: box.view ? (box.view.modelName || qsTr("No model")) : ""
                        bold: true
                        trailingIcon: Look.icons.down
                        tip: qsTr("Choose the model")
                        onClicked: box.modelPressed(modelChip)
                    }
                    // Send, or Stop while it answers
                    Rectangle {
                        id: sendButton
                        objectName: box.answering ? "stopAnswer" : "send"
                        width: 34; height: 34
                        radius: Look.square ? 0 : 17
                        color: Look.mono ? (box.ready ? Look.ink : Look.paper) : box.ready ? Look.primary : Look.rgba(Look.primary, 0.4)
                        border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        Accessible.role: Accessible.Button
                        Accessible.name: box.answering ? qsTr("Stop") : qsTr("Send")
                        PathIcon {
                            anchors.centerIn: parent
                            size: box.answering ? 13 : 16; lineWidth: 2.2
                            color: Look.mono ? (box.ready ? Look.paper : Look.ink) : "#FFFFFF"
                            path: box.answering ? Look.icons.stop : "M12 19V5 M6 11l6-6 6 6"
                        }
                        MouseArea {
                            id: sendMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: box.ready ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: box.answering ? box.view.stop() : box.view.send(input.text)
                        }
                        HoverTip {
                            target: sendButton
                            hovered: sendMouse.containsMouse
                            text: box.answering ? qsTr("Stop") + " (Esc)" : qsTr("Send") + (AiHistory.enterSends ? " (Enter)" : " (Ctrl+Enter)")
                        }
                    }
                }
            }
        }
    }
    Text {
        id: note
        anchors.top: card.bottom; anchors.topMargin: 8
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        visible: !box.big
        text: qsTr("Runs only on this computer: no internet, no cloud. It can be wrong, so check what matters.")
        color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        elide: Text.ElideRight
    }

    // A small rounded choice in the composer's row
    component ChoiceChip: Rectangle {
        id: chip
        property string icon: ""
        property string trailingIcon: ""
        property string label: ""
        property string tip: ""
        property bool on: false
        property bool plain: false
        property bool bold: false
        property color dot: "transparent"
        property bool hasDot: false
        property real maxLabel: 0
        // Not now: greyed and not pressed, but its tip still says why (a disabled item gets no hover)
        property bool usable: true
        signal clicked()
        height: 32
        width: chipRow.implicitWidth + (label === "" ? 18 : 22)
        radius: Look.square ? 0 : 8
        opacity: enabled && usable ? 1 : 0.45
        color: on ? (Look.mono ? Look.paper : Look.rgba(Look.primary, Look.dark ? 0.22 : 0.1)) : chipMouse.containsMouse && enabled && usable ? Look.hover : plain ? "transparent" : Look.tile
        border.width: on ? (Look.mono ? 2 : 1.5) : plain ? 0 : 1
        border.color: on ? (Look.mono ? Look.ink : Look.primary) : Look.tileBorder
        Accessible.role: Accessible.Button
        Accessible.name: tip !== "" ? (label !== "" ? label + ": " + tip : tip) : label
        Accessible.checkable: icon === Look.icons.bulb
        Accessible.checked: on
        Row {
            id: chipRow
            anchors.centerIn: parent
            spacing: 7
            Rectangle { visible: chip.hasDot; anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: Look.square ? 0 : 3.5; color: Look.mono ? Look.ink : chip.dot }
            PathIcon { visible: chip.icon !== ""; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 1.9; color: chip.on && !Look.mono ? (Look.dark ? "#93C5FD" : Look.primary) : Look.ink; path: chip.icon }
            Text {
                visible: chip.label !== ""
                anchors.verticalCenter: parent.verticalCenter
                width: chip.maxLabel > 0 ? Math.min(implicitWidth, chip.maxLabel) : implicitWidth
                elide: Text.ElideRight
                text: chip.label
                color: chip.on && !Look.mono ? (Look.dark ? "#93C5FD" : Look.primary) : Look.ink
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: chip.bold || chip.on ? Font.DemiBold : Font.Normal
            }
            PathIcon { visible: chip.trailingIcon !== ""; anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.2; color: Look.ink; path: chip.trailingIcon }
        }
        MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; enabled: chip.enabled; cursorShape: chip.usable ? Qt.PointingHandCursor : Qt.ArrowCursor; onClicked: if (chip.usable) chip.clicked() }
        HoverTip { target: chip; hovered: chipMouse.containsMouse; text: chip.tip }
    }
}
