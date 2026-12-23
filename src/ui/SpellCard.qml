import QtQuick
import Zirah.Ui

// The card F7 opens under a marked word (SpellCheck.qml, the canvas board
// "SpellCheck"): the word, what it might have been, and Change, Change all,
// Add to my words, Skip. The field keeps the keyboard (and its selection):
// SpellCheck hands the card Up, Down, Enter, F7 and Escape.
// With nothing marked but words in letters none of the person's lists is for
// (0.9.7, board SpellingPacks): how many, and the pack that fits them.
Glass {
    id: card
    kind: "menu"
    visible: false
    z: 101
    width: 430
    height: col.implicitHeight
    property var mark: ({})
    property var words: []
    property var checkedIn: []
    property int chosen: 0
    // {count, lang, name, letters, own, checked: [names]}: words no list judges, or {}
    property var hint: ({})
    signal change(string word)
    signal addLanguage(string lang)    // "ru", "" (another), "own" (theirs: Control Panel's Spelling)
    signal changeAll(string word)
    signal add()
    signal skipped()
    signal close()
    readonly property bool hasWord: !!mark.word
    readonly property bool hinting: !hasWord && (hint.count || 0) > 0
    // A letter or two of the language, for its tile
    readonly property string letters: ({ ru: "Жж", uk: "Її", el: "Ωω", he: "אב" })[hint.lang || ""] || "Aa"
    readonly property color bad: Theme.c.bad
    readonly property bool mono: t.style === "mono"
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Spelling")

    // "Not in English (US) or Deutsch"
    function notIn(names) {
        if (names.length === 0) return ""
        if (names.length === 1) return qsTr("Not in %1").arg(names[0])
        return qsTr("Not in %1 or %2").arg(names.slice(0, -1).join(qsTr(", ", "between the names of languages"))).arg(names[names.length - 1])
    }
    // "Nothing marked in English (UK) or Deutsch"
    function nothingIn(names) {
        if (names.length === 1) return qsTr("Nothing marked in %1").arg(names[0])
        return qsTr("Nothing marked in %1 or %2").arg(names.slice(0, -1).join(qsTr(", ", "between the names of languages"))).arg(names[names.length - 1])
    }
    // A press on the card stays on the card
    MouseArea { anchors.fill: parent }

    Column {
        id: col
        width: parent.width

        // ---- what it is, and which word of how many
        Item {
            width: parent.width; height: 54
            Rectangle {
                id: tile
                x: 14; anchors.verticalCenter: parent.verticalCenter
                width: 30; height: 30
                radius: card.t.popRadius > 0 ? 7 : 0
                color: card.mono ? "#FFFFFF" : card.t.dark ? Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.16) : Qt.rgba(card.bad.r, card.bad.g, card.bad.b, 0.1)
                border.width: card.mono ? 1 : 0
                border.color: card.t.text
                PathIcon {
                    anchors.centerIn: parent
                    size: 22; lineWidth: 2
                    path: "M1 14 q2.5 -4 5 0 t5 0 t5 0 t5 0"
                    color: card.bad
                }
            }
            Column {
                anchors.left: tile.right; anchors.leftMargin: 10
                anchors.right: count.left; anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text {
                    width: parent.width
                    text: qsTr("Spelling")
                    color: card.t.text
                    font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    text: card.hasWord ? card.notIn(card.checkedIn)
                        : card.hinting && (card.hint.checked || []).length > 0 ? card.nothingIn(card.hint.checked) : qsTr("Nothing to look at here")
                    visible: text !== ""
                    elide: Text.ElideRight
                    color: card.t.muted
                    font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Text {
                id: count
                anchors.right: parent.right; anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                visible: card.hasWord
                text: card.hasWord ? qsTr("%1 of %2").arg(card.mark.index).arg(card.mark.total) : ""
                color: card.t.muted
                font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: card.t.divider }
        }

        // ---- the word, and what it might have been
        Column {
            visible: card.hasWord
            x: 14; width: parent.width - 28
            topPadding: 12; bottomPadding: 4
            spacing: 4
            Item {
                width: parent.width; height: word.implicitHeight + 6
                Text {
                    id: word
                    text: card.mark.word || ""
                    textFormat: Text.PlainText
                    color: card.t.text
                    font.family: card.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
                }
                // The same wave as in the text
                Canvas {
                    x: word.x; y: word.y + word.height - 1
                    width: word.paintedWidth; height: 4
                    onWidthChanged: requestPaint()
                    onPaint: {
                        const g = getContext("2d")
                        g.reset()
                        g.strokeStyle = card.bad
                        g.lineWidth = 1.4
                        g.beginPath()
                        for (let x = 0; x <= width; x += 0.5) {
                            const y = 2 - 1.1 * Math.sin(2 * Math.PI * x / 4)
                            if (x === 0) g.moveTo(x, y)
                            else g.lineTo(x, y)
                        }
                        g.stroke()
                    }
                }
            }
            Text {
                topPadding: 8
                text: card.words.length > 0 ? qsTr("Did you mean") : qsTr("No suggestions")
                color: card.t.muted
                font.family: card.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            }
            Repeater {
                model: card.words
                delegate: Rectangle {
                    id: row
                    required property string modelData
                    required property int index
                    readonly property bool on: card.chosen === index
                    width: parent.width; height: 32
                    radius: card.t.popRadius > 0 ? 6 : 0
                    color: !on ? "transparent" : card.mono ? "#FFFFFF" : Qt.rgba(card.t.accent.r, card.t.accent.g, card.t.accent.b, card.t.dark ? 0.22 : 0.12)
                    border.width: on && card.mono ? 1 : 0
                    border.color: card.t.text
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData
                    Accessible.checked: on
                    Rectangle {
                        id: radio
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: 14; height: 14; radius: card.t.popRadius > 0 || card.mono ? 7 : 2
                        color: row.on ? (card.mono ? card.t.text : card.t.accent) : "transparent"
                        border.width: row.on ? 0 : 1.5
                        border.color: card.t.muted
                        Rectangle {
                            visible: row.on
                            anchors.centerIn: parent
                            width: 6; height: 6; radius: 3
                            color: card.mono ? "#FFFFFF" : (card.t.onAccent || "#FFFFFF")
                        }
                    }
                    Text {
                        anchors.left: radio.right; anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData
                        textFormat: Text.PlainText
                        color: card.t.text
                        font.family: card.t.font; font.pixelSize: Theme.fs(14); font.weight: row.on ? Font.DemiBold : Font.Normal
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: card.chosen = row.index
                        onDoubleClicked: card.change(row.modelData)
                    }
                }
            }
        }
        Flow {
            visible: card.hasWord
            x: 14; width: parent.width - 28
            topPadding: 10; bottomPadding: 12
            spacing: 8
            PushButton {
                primary: true; fontSize: 12.5
                text: qsTr("Change")
                enabled: card.words.length > 0
                onClicked: card.change(card.words[card.chosen])
            }
            PushButton {
                fontSize: 12.5; padding: 12
                text: qsTr("Change all")
                enabled: card.words.length > 0
                onClicked: card.changeAll(card.words[card.chosen])
            }
            PushButton { fontSize: 12.5; padding: 12; text: qsTr("Add to my words"); onClicked: card.add() }
            PushButton { fontSize: 12.5; padding: 12; text: qsTr("Skip"); onClicked: card.skipped() }
        }

        // ---- nothing marked, but words no list judges: the pack that fits them
        Item {
            visible: card.hinting
            width: parent.width; height: visible ? hintText.implicitHeight + 24 : 0
            Rectangle {
                id: letterTile
                x: 14; y: 12
                width: 54; height: 54
                radius: card.t.popRadius > 0 ? 8 : 0
                color: card.mono ? "#FFFFFF" : Qt.rgba(card.t.accent.r, card.t.accent.g, card.t.accent.b, card.t.dark ? 0.2 : 0.12)
                border.width: card.mono ? 1 : 0; border.color: card.t.text
                Text {
                    anchors.centerIn: parent
                    text: card.letters
                    color: card.mono || card.t.style === "unix" ? card.t.text : card.t.accent
                    font.family: "DejaVu Serif"; font.pixelSize: 22; font.weight: Font.DemiBold
                }
            }
            Column {
                id: hintText
                anchors.left: letterTile.right; anchors.leftMargin: 12
                anchors.right: parent.right; anchors.rightMargin: 14
                y: 12
                spacing: 4
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: card.hint.own ? qsTr("%n words in %1 letters aren’t checked yet", "", card.hint.count || 0).arg(card.hint.letters || "")
                                        : qsTr("%n words in %1 letters aren’t checked", "", card.hint.count || 0).arg(card.hint.letters || "")
                    color: card.t.text
                    font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: card.hint.own ? qsTr("Their list comes with %1’s pack, which isn’t on this computer yet.").arg(card.hint.name || "")
                                        : qsTr("None of your languages has a list for them. They look like %1: its spelling list works in every app.").arg(card.hint.name || "")
                    color: card.t.muted
                    font.family: card.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
        Flow {
            visible: card.hinting
            x: 14; width: parent.width - 28
            topPadding: 2; bottomPadding: 12
            spacing: 8
            PushButton {
                primary: true; fontSize: 12.5
                text: card.hint.own ? qsTr("Get the %1 list…").arg(card.hint.name || "") : qsTr("Add %1 spelling…").arg(card.hint.name || "")
                onClicked: card.addLanguage(card.hint.own ? "own" : card.hint.lang)
            }
            PushButton { visible: !card.hint.own; fontSize: 12.5; padding: 12; text: qsTr("Another language…"); onClicked: card.addLanguage("") }
        }

        // ---- the keys
        Rectangle { width: parent.width; height: 1; color: card.t.divider }
        Row {
            x: 14; height: 32
            spacing: 16
            Text {
                visible: card.hasWord
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("F7  next word")
                color: card.t.muted
                font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Esc  close")
                color: card.t.muted
                font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }
}
