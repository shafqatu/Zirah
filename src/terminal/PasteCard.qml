import QtQuick
import Zirah.Ui
import Zirah.Terminal
import "Paste.js" as Paste

// Paste with a look first (0.9.6): before several lines, or a line that runs
// as root, runs a script from the internet or deletes everything, Terminal
// shows them numbered in the terminal's own type, marks the ones that need a
// look and says in a line what each does. Nothing is pasted until the person
// says so: Cancel, the first line only, or all of it.
//
//   open(text, result)    result: Paste.check(text, inFullScreenProgram, qsTr),
//                         or leave it out and the card checks the text itself
//   paste(text)           what to paste (the first line has no newline after it)
//   cancelled()
// Esc is Cancel, Enter the button in the accent colour (paste all).
Item {
    id: card
    property var look: null              // the page's look (Looks.js), for the lines' colours
    property real radius: 0              // the dimmed page's corners
    signal paste(string text)
    signal cancelled()
    visible: false

    property string text: ""
    property var result: ({ lines: [], why: [], count: 0, first: 1, risky: 0 })

    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property int total: result.lines.length
    readonly property int shownLines: 300            // more than this: "and 2 000 more lines"
    readonly property int shownReasons: 5
    readonly property string firstLine: total > 0 ? result.lines[result.first - 1].text : ""
    // Amber for "needs a look", in each theme
    readonly property var warn: mono ? { soft: t.popSolid, ink: t.text, edge: t.text, fill: t.popSolid, on: t.text }
                              : t.dark ? { soft: Qt.rgba(0.96, 0.62, 0.04, 0.2), ink: "#FBBF24", edge: "transparent", fill: "#F59E0B", on: "#111827" }
                              : { soft: "#FEF3C7", ink: "#92400E", edge: "transparent", fill: "#F59E0B", on: "#111827" }
    readonly property string typeFamily: TerminalApp.fontFamily !== "" ? TerminalApp.fontFamily : t.monoFont

    function open(text, result) {
        card.text = text
        card.result = result || Paste.check(text, false, qsTr)
        visible = true
        lines.contentY = 0
        box.forceActiveFocus()
    }
    function close() { visible = false }
    function pasteAll() { const s = text; close(); paste(s) }
    function pasteFirst() { const s = firstLine; close(); paste(s) }
    function cancel() { close(); cancelled() }

    // The page under the card, dimmed (a one-bit pattern in Mono)
    Rectangle {
        anchors.fill: parent
        visible: !card.mono
        radius: card.radius
        color: card.look ? Qt.rgba(Qt.color(card.look.bg).r, Qt.color(card.look.bg).g, Qt.color(card.look.bg).b, 0.55) : Qt.rgba(0, 0, 0, 0.3)
    }
    Canvas {
        id: checker
        anchors.fill: parent
        visible: card.mono
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const tile = ctx.createImageData(2, 2)
            for (let i = 0; i < 4; ++i) tile.data[4 * i + 3] = (i === 0 || i === 3) ? 255 : 0
            const p = ctx.createPattern(tile, "repeat")
            if (p) { ctx.fillStyle = p; ctx.fillRect(0, 0, width, height) }
        }
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
    }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: card.cancel() }

    // A button that the keyboard reaches too
    component Btn: FButton {
        id: b
        property string keys: ""        // the card's own keys for it: its tip names them
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: if (enabled) clicked()
        Keys.onReturnPressed: if (enabled) clicked()
        Keys.onEnterPressed: if (enabled) clicked()
        Keys.onSpacePressed: if (enabled) clicked()
        Rectangle {
            visible: b.activeFocus
            anchors.fill: parent; anchors.margins: -3
            radius: card.square ? 0 : b.t.pRadius + 3
            color: "transparent"
            border.width: 2; border.color: card.mono ? card.t.text : card.t.accent
        }
        HoverHandler { id: bHover }
        HoverTip { target: b; hovered: bHover.hovered && b.keys !== ""; text: b.text + " (" + b.keys + ")" }
    }

    Glass {
        id: box
        kind: "menu"
        radius: card.square ? 0 : 14
        width: Math.min(560, card.width - 32)
        height: Math.min(col.implicitHeight + 36, card.height - 24)
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(12, Math.min(70, (card.height - height) / 3))
        focus: true
        Accessible.role: Accessible.AlertMessage
        Accessible.name: head.text
        Accessible.description: sub.text
        Keys.onEscapePressed: card.cancel()
        Keys.onReturnPressed: card.pasteAll()
        Keys.onEnterPressed: card.pasteAll()
        MouseArea { anchors.fill: parent }        // presses on the card stay on it

        Column {
            id: col
            x: 18; y: 18
            width: parent.width - 36
            spacing: 12

            // The clipboard on amber, and the question
            Row {
                width: parent.width
                spacing: 12
                Rectangle {
                    width: 38; height: 38
                    radius: card.square ? 0 : 10
                    color: card.warn.soft
                    border.width: card.mono ? 1 : 0
                    border.color: card.warn.edge
                    PathIcon {
                        anchors.centerIn: parent
                        size: 20; lineWidth: 2
                        path: "M9 4h6v3H9z M8 5.5H6a1 1 0 0 0-1 1V20a1 1 0 0 0 1 1h12a1 1 0 0 0 1-1V6.5a1 1 0 0 0-1-1h-2 M9 12h6 M9 16h4"
                        color: card.warn.ink
                    }
                }
                Column {
                    width: parent.width - 50
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        id: head
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: card.total === 1 ? qsTr("Paste this line?") : qsTr("Paste %n lines?", "", card.total)
                        color: card.t.text
                        font.family: card.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
                    }
                    Text {
                        id: sub
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: card.result.risky === 0 ? qsTr("Read them first: nothing in them looks risky.")
                            : card.total === 1 ? qsTr("Read it first: it needs a look.")
                            : card.result.risky === 1 ? qsTr("Read them first: one line needs a look.")
                            : qsTr("Read them first: %n lines need a look.", "", card.result.risky)
                        color: card.t.muted
                        font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }

            // The lines, numbered, in the terminal's type and colours (left to
            // right in every language: they are commands)
            Rectangle {
                id: page
                property bool upright: true
                width: parent.width
                height: Math.min(lines.contentHeight + 16, Math.max(80, card.height * 0.42))
                radius: card.square ? 0 : 10
                color: card.mono ? "#000000" : (card.look ? card.look.bg : "#0F172A")
                border.width: 1
                border.color: card.mono ? card.t.text : card.t.cardBorder
                clip: true
                readonly property color ink: card.mono ? "#FFFFFF" : (card.look ? card.look.fg : "#E2E8F0")
                Accessible.role: Accessible.List
                Accessible.name: qsTr("The lines to paste")

                Flickable {
                    id: lines
                    x: 1; y: 8
                    width: parent.width - 2 - (bar.visible ? 10 : 0)
                    height: parent.height - 16
                    contentHeight: linesCol.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    Column {
                        id: linesCol
                        width: lines.width
                        Repeater {
                            model: card.result.lines.slice(0, card.shownLines)
                            delegate: Rectangle {
                                id: line
                                required property var modelData
                                width: linesCol.width
                                height: Math.max(22, code.implicitHeight + 4)
                                color: modelData.warn && !card.mono ? Qt.rgba(0.96, 0.62, 0.04, 0.14) : "transparent"
                                Accessible.role: Accessible.ListItem
                                Accessible.name: qsTr("Line %1").arg(modelData.n) + ": " + modelData.text
                                                 + (modelData.warn ? ", " + qsTr("needs a look") : "")
                                Text {
                                    id: number
                                    width: 34; y: 2
                                    rightPadding: 10
                                    horizontalAlignment: Text.AlignRight
                                    text: line.modelData.n
                                    color: page.ink; opacity: 0.45
                                    font.family: card.typeFamily; font.pixelSize: Theme.fs(12.5)
                                }
                                Text {
                                    id: code
                                    x: number.width; y: 2
                                    width: line.width - x - 30
                                    wrapMode: Text.WrapAnywhere
                                    textFormat: Text.PlainText
                                    text: line.modelData.text
                                    color: page.ink
                                    font.family: card.typeFamily; font.pixelSize: Theme.fs(12.5)
                                }
                                // "!" on the lines that need a look
                                Rectangle {
                                    visible: line.modelData.warn
                                    x: line.width - 24; y: 3
                                    width: 16; height: 16
                                    radius: card.square ? 0 : 8
                                    color: card.warn.fill
                                    border.width: card.mono ? 1 : 0
                                    border.color: "#000000"
                                    Text {
                                        anchors.centerIn: parent
                                        text: "!"
                                        color: card.warn.on
                                        font.family: card.t.font; font.pixelSize: 11; font.weight: Font.ExtraBold
                                    }
                                }
                            }
                        }
                        Text {
                            visible: card.total > card.shownLines
                            x: 34
                            height: 24
                            verticalAlignment: Text.AlignVCenter
                            text: qsTr("…and %n more lines", "", card.total - card.shownLines)
                            color: page.ink; opacity: 0.6
                            font.family: card.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                ScrollBar { id: bar; flickable: lines; anchors.right: parent.right; anchors.rightMargin: 2; y: 6; height: parent.height - 12 }
            }

            // What each risky line does
            Column {
                visible: card.result.why.length > 0
                width: parent.width
                spacing: 6
                Repeater {
                    model: card.result.why.slice(0, card.shownReasons)
                    delegate: Item {
                        id: reason
                        required property var modelData
                        width: parent.width
                        height: Math.max(tag.height, said.implicitHeight)
                        Accessible.role: Accessible.StaticText
                        Accessible.name: modelData.tag + ": " + modelData.text
                        Rectangle {
                            id: tag
                            width: tagText.implicitWidth + 12; height: 18
                            radius: card.square ? 0 : 9
                            color: card.warn.soft
                            border.width: card.mono ? 1 : 0
                            border.color: card.warn.edge
                            Text {
                                id: tagText
                                anchors.centerIn: parent
                                text: reason.modelData.tag
                                color: card.warn.ink
                                font.family: card.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold
                            }
                        }
                        Text {
                            id: said
                            x: tag.width + 8
                            width: parent.width - x
                            wrapMode: Text.Wrap
                            text: reason.modelData.text
                            color: card.t.text
                            font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                    }
                }
                Text {
                    visible: card.result.why.length > card.shownReasons
                    text: qsTr("…and %n more", "", card.result.why.length - card.shownReasons)
                    color: card.t.muted
                    font.family: card.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            // A word on what pastes at once, and the three choices
            Item {
                width: parent.width
                height: Math.max(buttons.height, note.implicitHeight)
                Text {
                    id: note
                    width: Math.max(0, parent.width - buttons.width - 12)
                    anchors.verticalCenter: parent.verticalCenter
                    visible: width > 80
                    wrapMode: Text.Wrap
                    text: qsTr("One line with nothing risky pastes at once, as before.")
                    color: card.t.muted
                    font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
                }
                Row {
                    id: buttons
                    anchors.right: parent.right
                    spacing: 8
                    Btn { text: qsTr("Cancel"); keys: "Esc"; onClicked: card.cancel() }
                    Btn {
                        visible: card.total > 1
                        text: qsTr("Paste line %1 only").arg(card.result.first)
                        onClicked: card.pasteFirst()
                    }
                    Btn {
                        primary: true
                        text: card.total === 1 ? qsTr("Paste") : qsTr("Paste all %n", "", card.total)
                        keys: "Enter"
                        onClicked: card.pasteAll()
                    }
                }
            }
        }
    }
}
