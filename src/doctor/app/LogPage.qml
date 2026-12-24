import QtQuick
import Zirah.Ui
import Zirah.Doctor

// The Doctor's log (board DoctorClean, "Doctor’s log"): everything Doctor
// changed, newest first, by day, with Undo where it can be undone. What it
// removed waits here 30 days, then it's let go; "Let go now…" asks first.
DocPage {
    id: page
    readonly property var entries: DoctorLog.entries.slice().sort((a, b) => b.when - a.when)
    readonly property real monthAgo: Date.now() / 1000 - 30 * 86400
    readonly property int recent: entries.filter(e => e.when >= monthAgo).length
    readonly property int undoable: entries.filter(e => e.canUndo).length

    title: qsTr("Doctor’s log")
    text: qsTr("Everything Doctor changed, and how to undo it. Removed things stay here 30 days, then they’re let go.")
    move: entries.length === 0 ? "calm" : "books"
    tools: [
        Rectangle {
            width: heldRow.width + 24
            height: heldRow.height + 16
            radius: DoctorLook.cardR
            color: DoctorLook.card
            border.width: 1
            border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.cardBorder
            Row {
                id: heldRow
                x: 12
                y: 8
                spacing: 10
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        text: qsTr("Held in the log")
                        color: DoctorLook.muted
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(11.5)
                    }
                    Text {
                        text: DoctorLog.heldBytes > 0 ? DoctorLog.held : qsTr("Nothing")
                        color: DoctorLook.text
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(16)
                        font.weight: Font.Bold
                    }
                }
                PushButton {
                    anchors.verticalCenter: parent.verticalCenter
                    height: 28
                    fontSize: 12.5
                    enabled: DoctorLog.heldBytes > 0 && !DoctorLog.busy
                    text: qsTr("Let go now…")
                    property string command: "letGo"
                    onClicked: page.askLetGo()
                }
            }
        }
    ]

    function askLetGo() { win.askLetGo() }      // Main.qml asks (its command does too)
    Component.onCompleted: DoctorLog.reload()

    // ---- small pieces ----
    component Figure: Column {
        property string label: ""
        property string value: ""
        spacing: 1
        Text {
            text: parent.value
            color: DoctorLook.text
            font.family: Theme.t.font
            font.pixelSize: Theme.fs(17)
            font.weight: Font.Bold
        }
        Text {
            text: parent.label
            color: DoctorLook.muted
            font.family: Theme.t.font
            font.pixelSize: Theme.fs(11.5)
        }
    }
    component SmallButton: PushButton {
        height: 26
        fontSize: 12
        padding: 10
    }
    // What became of each thing: the log's own words, and ours for what was deleted for good
    function wordsOf(item) {
        if (item.words) return item.words
        if (item.state === "deleted") return qsTr("Deleted for good")
        return ""
    }

    // ---- this month, in three numbers ----
    DocCard {
        visible: page.entries.length > 0
        padding: 14
        Row {
            spacing: 28
            Figure {
                value: String(page.recent)
                label: page.recent === 1 ? qsTr("change in the last 30 days") : qsTr("changes in the last 30 days")
            }
            Figure {
                value: String(page.undoable)
                label: qsTr("can still be undone")
            }
            Figure {
                value: DoctorLog.heldBytes > 0 ? DoctorLog.held : "0"
                label: qsTr("waiting to be let go")
            }
        }
    }

    // ---- nothing yet ----
    DocCard {
        visible: page.entries.length === 0
        area: "log"
        spacing: 8
        Text {
            text: qsTr("Nothing yet")
            color: DoctorLook.text
            font.family: Theme.t.font
            font.pixelSize: Theme.fs(15)
            font.weight: Font.Bold
        }
        Text {
            width: parent.width
            text: qsTr("When Doctor changes or removes something, it’s written here first, with a way back.")
            wrapMode: Text.Wrap
            color: DoctorLook.muted
            font.family: Theme.t.font
            font.pixelSize: Theme.fs(13)
        }
    }

    // ---- the timeline ----
    DocCard {
        id: timeline
        visible: page.entries.length > 0
        padding: 0
        spacing: 0
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Doctor’s log")
        Item { width: 1; height: 16 }
        Repeater {
            model: page.entries
            delegate: Item {
                id: entry
                required property var modelData
                required property int index
                readonly property bool firstOfDay: index === 0 || page.entries[index - 1].day !== modelData.day
                readonly property bool last: index === page.entries.length - 1
                width: timeline.width
                height: entryBody.height + (last ? 18 : 16)
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.day + " " + modelData.time + ". " + modelData.title + ". " + modelData.text
                // When
                Column {
                    x: 6
                    width: 64
                    Text {
                        visible: entry.firstOfDay
                        width: parent.width
                        horizontalAlignment: Text.AlignRight
                        text: entry.modelData.day
                        color: DoctorLook.text
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(12.5)
                        font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignRight
                        text: entry.modelData.time
                        color: entry.firstOfDay ? DoctorLook.muted : DoctorLook.text
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(12.5)
                        font.weight: entry.firstOfDay ? Font.Normal : Font.Bold
                    }
                }
                // The ring and the line down to the next
                Rectangle {
                    x: 84
                    y: 3
                    width: 12
                    height: 12
                    radius: DoctorLook.square ? 0 : 6
                    color: DoctorLook.paper
                    border.width: 2.5
                    border.color: entry.modelData.undone ? DoctorLook.tone("none").fill : DoctorLook.hues.doc.fill
                }
                Rectangle {
                    visible: !entry.last
                    x: 89
                    y: 17
                    width: 2
                    height: parent.height - 17
                    color: DoctorLook.line
                }
                // What
                Column {
                    id: entryBody
                    x: 110
                    width: parent.width - 110 - 18
                    spacing: 3
                    Item {
                        width: parent.width
                        height: Math.max(entryTitle.height, entryButtons.height)
                        Text {
                            id: entryTitle
                            width: parent.width - entryButtons.width - 10
                            text: entry.modelData.title
                            wrapMode: Text.Wrap
                            color: entry.modelData.undone ? DoctorLook.muted : DoctorLook.text
                            font.family: Theme.t.font
                            font.pixelSize: Theme.fs(14)
                            font.weight: Font.Bold
                            font.strikeout: entry.modelData.undone
                        }
                        Row {
                            id: entryButtons
                            anchors.right: parent.right
                            spacing: 8
                            Rectangle {
                                visible: entry.modelData.undone
                                width: undoneText.implicitWidth + 16
                                height: 22
                                radius: DoctorLook.pillR
                                color: DoctorLook.tone("none").soft
                                border.width: DoctorLook.mono ? 1 : 0
                                border.color: DoctorLook.ink
                                Text {
                                    id: undoneText
                                    anchors.centerIn: parent
                                    text: qsTr("Undone")
                                    color: DoctorLook.tone("none").ink
                                    font.family: Theme.t.font
                                    font.pixelSize: Theme.fs(11.5)
                                    font.weight: Font.DemiBold
                                }
                            }
                            SmallButton {
                                visible: entry.modelData.trash && !entry.modelData.undone
                                text: qsTr("Open the Trash")
                                onClicked: Doctor.openFolder(SpaceCheck.trashFolder)
                            }
                            SmallButton {
                                visible: entry.modelData.canUndo
                                enabled: !DoctorLog.busy
                                icon: DoctorLook.icons.undo
                                text: qsTr("Undo")
                                onClicked: DoctorLog.undo(entry.modelData.id)
                            }
                        }
                    }
                    Text {
                        visible: text !== ""
                        width: parent.width
                        text: entry.modelData.text
                        wrapMode: Text.Wrap
                        color: DoctorLook.muted
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(12.5)
                    }
                    // Each thing, and what became of it
                    Repeater {
                        model: entry.modelData.items
                        delegate: Item {
                            id: thing
                            required property var modelData
                            width: entryBody.width
                            height: Math.max(thingName.height, 18) + 10
                            Accessible.role: Accessible.ListItem
                            Accessible.name: modelData.name + ", " + modelData.size + ". " + page.wordsOf(modelData)
                            Rectangle {
                                x: 2
                                anchors.verticalCenter: parent.verticalCenter
                                width: 7
                                height: 7
                                radius: DoctorLook.square ? 0 : 3.5
                                color: DoctorLook.dotFill(thing.modelData.undoable ? "ok" : "none")
                                border.width: DoctorLook.dotRing(thing.modelData.undoable ? "ok" : "none")
                                border.color: DoctorLook.ink
                            }
                            Text {
                                id: thingName
                                x: 18
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 18 - thingSize.width - thingWords.width - 20
                                text: thing.modelData.name
                                elide: Text.ElideMiddle
                                color: DoctorLook.text
                                font.family: Theme.t.font
                                font.pixelSize: Theme.fs(12.5)
                            }
                            Text {
                                id: thingSize
                                anchors.right: thingWords.left
                                anchors.rightMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                text: thing.modelData.bytes > 0 ? thing.modelData.size : ""
                                color: DoctorLook.text
                                font.family: Theme.t.font
                                font.pixelSize: Theme.fs(12.5)
                                font.weight: Font.Bold
                            }
                            Text {
                                id: thingWords
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(200, entryBody.width * 0.4)
                                text: page.wordsOf(thing.modelData)
                                elide: Text.ElideRight
                                color: DoctorLook.muted
                                font.family: Theme.t.font
                                font.pixelSize: Theme.fs(12)
                            }
                        }
                    }
                }
            }
        }
    }
}
