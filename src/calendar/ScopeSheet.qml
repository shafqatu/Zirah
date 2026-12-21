import QtQuick
import Zirah.Ui
import Zirah.Calendar

// Changing or deleting one time of a repeating event asks once, as on the
// board: only this one, this and later ones, or all of them, each pictured
// as a row of the series' times.
Sheet {
    id: sheet
    cardWidth: 680
    cardHeight: col.implicitHeight + 36
    property string mode: "change"         // change | delete
    property string what: ""               // "You moved Standup on Friday 4 December from 09:00 to 09:15."
    property string before: ""
    property string after: ""
    property string rule: ""
    property string note: ""
    property string scope: "one"
    property var onPick: null
    readonly property var t: Theme.t
    readonly property var c: Theme.c

    function ask(m, words, options, pick) {
        mode = m
        what = words
        before = (options && options.before) || ""
        after = (options && options.after) || ""
        rule = (options && options.rule) || ""
        note = (options && options.note) || ""
        scope = (options && options.scope) || "one"
        onPick = pick
        open()
    }

    Column {
        id: col
        width: parent.width
        spacing: 14
        Column {
            spacing: 3
            Text {
                text: sheet.mode === "delete" ? qsTr("Delete a repeating event?") : qsTr("Change a repeating event?")
                color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
            }
            Text { text: sheet.what; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5) }
        }
        Row {
            width: parent.width
            spacing: 10
            Repeater {
                model: [
                    { id: "one", title: qsTr("Only this one"), text: sheet.mode === "delete" ? qsTr("This time goes. The others stay.") : qsTr("This time changes. The others stay as they are.") },
                    { id: "future", title: qsTr("This and later ones"), text: sheet.mode === "delete" ? qsTr("The series ends before this time. Past ones stay.") : qsTr("From this time on. Past ones stay as they were.") },
                    { id: "all", title: qsTr("All of them"), text: sheet.mode === "delete" ? qsTr("The whole series goes, past times too.") : qsTr("Every time, past ones too.") }
                ]
                delegate: Rectangle {
                    id: choice
                    required property var modelData
                    readonly property bool on: sheet.scope === modelData.id
                    width: (col.width - 20) / 3; height: choiceCol.implicitHeight + 24
                    radius: Look.ir
                    color: on ? (Look.mono ? "#FFFFFF" : Look.accentSoft) : Look.card
                    border.width: on ? 2 : 1
                    border.color: on ? (Look.mono ? "#000000" : Look.accentFill) : Look.cardBorder
                    Column {
                        id: choiceCol
                        x: 12; y: 12
                        width: parent.width - 24
                        spacing: 8
                        Row {
                            spacing: 8
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 16; height: 16; radius: 8
                                color: choice.on ? (Look.mono ? "#000000" : Look.accentFill) : (Look.mono ? "#FFFFFF" : Look.paper)
                                border.width: choice.on ? 0 : 1.5; border.color: Look.mono ? "#000000" : Look.cardBorder
                                Rectangle { visible: choice.on; anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: "#FFFFFF" }
                            }
                            Text { text: choice.modelData.title; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        }
                        // The series' times: which ones this choice touches
                        Row {
                            spacing: 4
                            leftPadding: 2
                            Repeater {
                                model: 10
                                delegate: Rectangle {
                                    required property int index
                                    readonly property bool hit: choice.modelData.id === "all" || (choice.modelData.id === "one" ? index === 4 : index >= 4)
                                    readonly property bool past: index < 4
                                    width: 12; height: hit && sheet.mode === "change" ? 16 : 12
                                    y: hit && sheet.mode === "change" ? 0 : 2
                                    radius: Look.square ? 0 : 3
                                    color: hit ? (sheet.mode === "delete" ? "transparent" : (Look.mono ? "#000000" : Look.accentFill))
                                               : (Look.mono ? "#FFFFFF" : Look.rgba("#64748B", past ? 0.25 : 0.4))
                                    border.width: hit && sheet.mode === "delete" ? 1.5 : (Look.mono && !hit ? 1 : 0)
                                    border.color: sheet.mode === "delete" ? (Look.mono ? "#000000" : Look.tone("bad").fill) : "#000000"
                                    Rectangle {
                                        visible: parent.hit && sheet.mode === "delete"
                                        anchors.centerIn: parent; width: parent.width + 2; height: 1.5; rotation: 45
                                        color: Look.mono ? "#000000" : Look.tone("bad").fill
                                    }
                                }
                            }
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: choice.modelData.text
                            color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.15
                        }
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: sheet.scope = choice.modelData.id }
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.title
                    Accessible.checked: on
                }
            }
        }
        Rectangle {
            visible: sheet.before !== ""
            width: parent.width; height: baCol.implicitHeight + 20
            radius: Look.ir
            color: Look.card; border.width: 1; border.color: Look.cardBorder
            Column {
                id: baCol
                x: 12; y: 10
                width: parent.width - 24
                spacing: 6
                Item {
                    width: parent.width; height: 18
                    Text { width: 56; text: qsTr("Before"); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5) }
                    Text { x: 64; text: sheet.before; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { anchors.right: parent.right; text: sheet.rule; color: sheet.c.muted; font.family: sheet.t.monoFont; font.pixelSize: Theme.fs(10.5) }
                }
                Item {
                    width: parent.width; height: 18
                    Text { width: 56; text: qsTr("After"); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5) }
                    Text {
                        x: 64; width: parent.width - 64; elide: Text.ElideRight
                        text: sheet.scope === "one" ? qsTr("The same, with this one time changed") : sheet.scope === "all" ? qsTr("Every time as you changed it") : sheet.after
                        color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                }
            }
        }
        Text {
            visible: sheet.note !== ""
            width: parent.width; wrapMode: Text.Wrap
            text: sheet.note
            color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.15
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            IconBtn { text: qsTr("Cancel"); onClicked: sheet.close() }
            IconBtn {
                primary: sheet.mode !== "delete"
                danger: sheet.mode === "delete"
                text: sheet.mode === "delete" ? qsTr("Delete") : qsTr("Change")
                onClicked: { const f = sheet.onPick; const s = sheet.scope; sheet.close(); if (f) f(s) }
            }
        }
    }
}
