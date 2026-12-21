import QtQuick
import Zirah.Ui
import Zirah.App

// The side sheet (board AIWindow "An answer"): the professor's long writing
// (a letter, a plan, a list, code), taken out of the answer so it reads and
// keeps well: steps as a timeline, anything else as a page; it follows the
// writing while it's written. Below: Open in Notes, Copy, Save as…, Print.
Item {
    id: sheet
    property var host: null
    property var doc: null                  // {title, text, done}
    property string from: ""                // "From this chat"
    readonly property string text: doc ? doc.text : ""
    // A list of steps ("March: …", "1. …"): a timeline
    readonly property var steps: {
        const lines = text.split("\n").map(l => l.trim()).filter(l => l !== "")
        if (lines.length < 3) return []
        const out = []
        for (const l of lines) {
            const m = /^(?:[-*•]|\d+[.)])\s+(.*)$/.exec(l)
            if (!m) {
                if (out.length === 0 && /^#{1,3}\s|:$/.test(l)) continue    // a heading over the list
                return []
            }
            const item = m[1].replace(/\*\*/g, "")
            const cut = item.search(/[:—–]\s/)
            out.push(cut > 0 && cut < 40 ? { when: item.slice(0, cut).trim(), what: item.slice(cut + 1).replace(/^[\s—–-]+/, "") } : { when: "", what: item })
        }
        return out.length >= 3 ? out : []
    }

    Rectangle { anchors.left: parent.left; width: 1; height: parent.height; color: Look.line }
    Item {
        id: head
        width: parent.width
        height: 64
        Column {
            x: 20; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 70
            Text { width: parent.width; elide: Text.ElideRight; text: sheet.doc ? sheet.doc.title : qsTr("Side sheet"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
            Text {
                width: parent.width; elide: Text.ElideRight
                text: !sheet.doc ? "" : !sheet.doc.done ? qsTr("Being written…")
                    : sheet.steps.length === 1 ? qsTr("%1 · 1 step").arg(sheet.from) : sheet.steps.length ? qsTr("%1 · %n steps", "", sheet.steps.length).arg(sheet.from) : sheet.from
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        IconButton { objectName: "closeSideSheet"; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; icon: Look.icons.x; iconSize: 14; tip: qsTr("Close the side sheet"); onClicked: sheet.host.sheetOpen = false }
    }
    Flickable {
        id: flick
        anchors.top: head.bottom; anchors.bottom: foot.top
        width: parent.width
        contentHeight: body.implicitHeight + 24
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        // While it's written, the newest words stay in sight
        onContentHeightChanged: if (sheet.doc && !sheet.doc.done) contentY = Math.max(0, contentHeight - height)
        Column {
            id: body
            x: 20
            width: flick.width - 40
            Text {
                visible: !sheet.doc
                width: parent.width
                topPadding: 20
                wrapMode: Text.Wrap
                text: qsTr("When the professor writes something to keep, a letter, a plan, a list or code, it opens here.")
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
            // Steps
            Repeater {
                model: sheet.steps
                delegate: Item {
                    required property var modelData
                    required property int index
                    width: body.width
                    height: stepCol.implicitHeight + 18
                    Rectangle {
                        visible: index < sheet.steps.length - 1
                        x: 9; y: 20; width: 2; height: parent.height - 10
                        color: Look.mono ? Look.ink : Look.rgba(Look.primary, 0.25)
                    }
                    Rectangle {
                        x: 3; y: 4
                        width: 14; height: 14; radius: Look.square ? 0 : 7
                        color: Look.mono ? Look.paper : Look.primary
                        border.width: Look.mono ? 1.5 : 3
                        border.color: Look.mono ? Look.ink : Look.rgba(Look.primary, 0.25)
                    }
                    Column {
                        id: stepCol
                        x: 30
                        width: parent.width - 30
                        spacing: 2
                        Text { visible: modelData.when !== ""; width: parent.width; wrapMode: Text.Wrap; text: modelData.when; color: Look.mono ? Look.ink : Look.primary; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                        AnswerText { width: parent.width; fontSize: 13; text: modelData.what }
                    }
                }
            }
            // Anything else: a page
            AnswerText {
                visible: sheet.doc !== null && sheet.steps.length === 0
                width: parent.width
                topPadding: 4
                fontSize: 13.5
                text: sheet.text
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: flick.top; anchors.bottom: flick.bottom }
    Item {
        id: foot
        anchors.bottom: parent.bottom
        width: parent.width
        height: sheet.doc ? 60 : 0
        visible: sheet.doc !== null
        // Narrow: Save as… and Copy are icons beside Print
        readonly property bool narrow: width < 400
        Rectangle { width: parent.width; height: 1; color: Look.line }
        Row {
            x: 16; anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            PushButton {
                objectName: "sheetToNotes"
                primary: true
                icon: Look.icons.notes
                text: qsTr("Open in Notes")
                fontSize: 12.5
                enabled: sheet.doc !== null && sheet.doc.done
                onClicked: sheet.host.toNotes(sheet.doc.title, sheet.text)
            }
            PushButton {
                objectName: "sheetCopy"
                visible: !foot.narrow
                icon: Look.icons.copy
                text: qsTr("Copy")
                fontSize: 12.5
                onClicked: { Clipboard.copy(sheet.text); sheet.host.toast(qsTr("Copied to the clipboard.")) }
            }
            PushButton {
                objectName: "sheetSave"
                visible: !foot.narrow
                text: qsTr("Save as…")
                fontSize: 12.5
                enabled: sheet.doc !== null && sheet.doc.done
                onClicked: sheet.host.saveText(sheet.doc.title, sheet.text)
            }
        }
        IconButton {
            objectName: "sheetSaveIcon"
            visible: foot.narrow
            anchors.right: copyIcon.left; anchors.rightMargin: 2; anchors.verticalCenter: parent.verticalCenter
            icon: Look.icons.save; iconSize: 16
            tip: qsTr("Save as…")
            enabled: sheet.doc !== null && sheet.doc.done
            onClicked: sheet.host.saveText(sheet.doc.title, sheet.text)
        }
        IconButton {
            id: copyIcon
            objectName: "sheetCopyIcon"
            visible: foot.narrow
            anchors.right: printButton.left; anchors.rightMargin: 2; anchors.verticalCenter: parent.verticalCenter
            icon: Look.icons.copy; iconSize: 16
            tip: qsTr("Copy")
            onClicked: { Clipboard.copy(sheet.text); sheet.host.toast(qsTr("Copied to the clipboard.")) }
        }
        IconButton {
            id: printButton
            objectName: "sheetPrint"
            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
            icon: Look.icons.print; iconSize: 16
            tip: qsTr("Print or save as PDF")
            enabled: sheet.doc !== null && sheet.doc.done
            onClicked: sheet.host.printText(sheet.doc.title, sheet.text)
        }
    }
}
