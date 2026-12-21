import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// Control Panel › Language & Region › Spelling › Words I added (the canvas
// board "SpellingAround", step 2): every word the person taught Zirah, in any
// app, Zirah Office or Firefox, with where and when. A word added here counts
// everywhere; a word removed here goes from Office's and Firefox's lists too
// (the spelling service keeps them in step: src/spell/core/words.h).
NetSheet {
    id: sheet
    cardWidth: 600
    property string find: ""
    readonly property var shown: Spelling.words.filter((w) => find === "" || w.word.toLowerCase().indexOf(find.toLowerCase()) >= 0)
    onOpenChanged: if (open) { find = ""; addField.text = ""; Spelling.loadWords() }
    // The apps' names as the service keeps them, in the person's words
    function appName(app) {
        const names = { "Notes": qsTr("Notes"), "Mail": qsTr("Mail"), "Calendar": qsTr("Calendar"), "Contacts": qsTr("Contacts"),
                        "Phone": qsTr("Phone"), "Whiteboard": qsTr("Whiteboard"), "Workflows": qsTr("Workflows"),
                        "Nearby Share": qsTr("Nearby Share"), "Paint": qsTr("Paint"), "Reader": qsTr("Reader"),
                        "Passwords": qsTr("Passwords"), "Ask Professor": qsTr("Ask Professor"), "Office": qsTr("Office"),
                        "Control Panel": qsTr("Control Panel"), "Report a problem": qsTr("Report a problem") }
        return names[app] || app
    }
    function addIt() {
        const w = addField.text.trim()
        if (w === "" || /\s/.test(w)) return
        Spelling.add(w)
        addField.text = ""
        Qt.callLater(Spelling.loadWords)
    }

    Row {
        width: parent.width
        spacing: 10
        Text { id: title; text: qsTr("Words I added"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
        Text { anchors.baseline: title.baseline; text: Spelling.words.length === 1 ? qsTr("1 word") : qsTr("%n words", "", Spelling.words.length); color: sheet.c.accent; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
    }
    Text {
        width: parent.width; wrapMode: Text.Wrap
        text: qsTr("Words you taught Zirah, in any app. Zirah apps, Office and Firefox all accept them. The list stays on this computer.")
        color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
    }
    Row {
        width: parent.width
        spacing: 8
        Field {
            id: addField
            width: parent.width - addButton.width - findField.width - 16; height: 32
            placeholder: qsTr("A word to add")
            name: qsTr("A word to add")
            onAccepted: sheet.addIt()
        }
        PushButton { id: addButton; height: 32; text: qsTr("Add"); enabled: addField.text.trim() !== ""; onClicked: sheet.addIt() }
        Field {
            id: findField
            width: 170; height: 32
            placeholder: qsTr("Find")
            name: qsTr("Find")
            onEdited: sheet.find = text.trim()
        }
    }
    // The table
    Column {
        width: parent.width
        Item {
            width: parent.width; height: 28
            Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Word"); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
            Text { x: parent.width * 0.42; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Added in"); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
            Text { x: parent.width * 0.66; anchors.verticalCenter: parent.verticalCenter; text: qsTr("When"); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: sheet.c.divider }
        }
        Text {
            visible: sheet.shown.length === 0
            topPadding: 14; bottomPadding: 14; x: 10
            text: Spelling.words.length === 0 ? qsTr("No words yet. “Add to my words” in any app puts them here.") : qsTr("No word has that in it.")
            color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Repeater {
            model: sheet.shown
            delegate: Rectangle {
                id: row
                required property var modelData
                width: parent.width; height: 34
                radius: sheet.c.square ? 0 : 6
                color: hover.hovered || removeButton.activeFocus ? sheet.c.hover : "transparent"
                HoverHandler { id: hover }
                Text { x: 10; width: parent.width * 0.42 - 16; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight
                       text: row.modelData.word; textFormat: Text.PlainText
                       color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                Text { x: parent.width * 0.42; width: parent.width * 0.24 - 8; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight
                       text: sheet.appName(row.modelData.app); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                Text { x: parent.width * 0.66; anchors.verticalCenter: parent.verticalCenter
                       text: row.modelData.when ? Qt.formatDate(new Date(row.modelData.when), "d MMM") : ""
                       color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                PushButton {
                    id: removeButton
                    visible: hover.hovered || activeFocus
                    anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                    height: 26; fontSize: 12; padding: 10
                    icon: "M6 6l12 12M18 6L6 18"
                    text: qsTr("Remove")
                    Accessible.name: qsTr("Remove “%1”").arg(row.modelData.word)
                    onClicked: { Spelling.remove(row.modelData.word); Qt.callLater(Spelling.loadWords) }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: sheet.c.divider; opacity: 0.6 }
            }
        }
    }
    Row {
        width: parent.width
        spacing: 10
        Text {
            width: parent.width - done.width - 10; anchors.verticalCenter: parent.verticalCenter
            wrapMode: Text.Wrap
            text: qsTr("Removing a word here removes it from Office and Firefox too.")
            color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
        }
        PushButton { id: done; primary: true; text: qsTr("Done"); onClicked: sheet.close() }
    }
}
