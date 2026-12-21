import QtQuick
import Zirah.Ui

// What's sent by itself (the board "By themselves"): what goes and what never
// goes when a report is sent without asking, its limits, and since when it's
// on. Shared: Control Panel › Privacy's sheet and Welcome's Privacy step.
//   ReportsSent { width: 540; since: "21 Dec 2026, 14:40"; words: 1; onTurnOff: … }
Column {
    id: sent
    property string since: ""          // "" while "by themselves" isn't on: no ticket
    property int words: 1
    signal turnOff()
    readonly property var c: Theme.c
    readonly property bool mono: Theme.t.style === "mono"
    readonly property bool dk: !mono && Theme.t.dark === true
    readonly property color okInk: mono ? c.text : dk ? "#4ADE80" : "#15803D"
    readonly property color noInk: mono ? c.text : dk ? "#F87171" : "#DC2626"
    readonly property color cardBg: mono ? c.bg : Theme.t.cardBg
    readonly property color cardLine: mono ? c.text : Theme.t.cardBorder
    readonly property real r: c.square ? 0 : 10
    spacing: 12

    component Box: Rectangle {
        property color hue: "#2563EB"
        property string path: ""
        width: 32; height: 32
        radius: sent.c.square ? 0 : 8
        color: sent.mono ? sent.c.bg : Qt.rgba(hue.r, hue.g, hue.b, sent.dk ? 0.20 : 0.12)
        border.width: sent.mono ? 1 : 0; border.color: sent.c.text
        PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 2; path: parent.path; color: sent.mono ? sent.c.text : sent.dk ? Qt.lighter(parent.hue, 1.5) : parent.hue }
    }
    component Mark: Row {
        property string text: ""
        property bool yes: true
        width: parent ? parent.width : 200
        spacing: 8
        PathIcon { y: 3; size: 13; lineWidth: 2.4; path: parent.yes ? "M5 12l5 5l9-10" : "M6 6l12 12 M18 6L6 18"; color: parent.yes ? sent.okInk : sent.noInk }
        Text { width: parent.width - 21; wrapMode: Text.Wrap; text: parent.text; color: sent.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.1 }
    }

    // Goes, and never by itself
    Row {
        width: parent.width
        spacing: 10
        Repeater {
            model: [{ head: qsTr("Goes"), yes: true,
                      items: [qsTr("Where it failed: the last steps, by name"), qsTr("The app, and its version"), qsTr("Zirah’s version; your chip, graphics and memory"),
                              qsTr("Your language"), qsTr("When you said yes, and to which words")] },
                    { head: qsTr("Never by itself"), yes: false,
                      items: [qsTr("Anything you wrote or said"), qsTr("What the app wrote just before"), qsTr("Names of files, people, computers, networks"),
                              qsTr("Your internet address"), qsTr("Memory, core dumps, pictures of the screen"), qsTr("Apps from the Store, boxes or Windows")] }]
            delegate: Rectangle {
                id: side
                required property var modelData
                width: (sent.width - 10) / 2
                height: Math.max(sideCol.implicitHeight + 28, 120)
                radius: sent.r; color: sent.cardBg; border.width: 1; border.color: sent.cardLine
                Column {
                    id: sideCol
                    x: 14; y: 14; width: parent.width - 28
                    spacing: 8
                    Text { text: side.modelData.head; color: side.modelData.yes ? sent.okInk : sent.noInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Repeater { model: side.modelData.items; delegate: Mark { required property string modelData; text: modelData; yes: side.modelData.yes } }
                }
            }
        }
    }

    // Its limits
    Repeater {
        model: [{ h: "#2563EB", p: "M12 3l9 5-9 5-9-5z M3 13l9 5 9-5 M3 17.5l9 5 9-5", t: qsTr("At most 5 a day"), s: qsTr("and the same crash once a day") },
                { h: "#B45309", p: "M3 9a13 13 0 0 1 18 0 M6.5 12.5a8 8 0 0 1 11 0 M10 16a3 3 0 0 1 4 0 M12 19.5h.01 M4 4l16 16", t: qsTr("Offline? It waits"), s: qsTr("Turn this off and the waiting ones are deleted") },
                { h: "#16A34A", p: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3.5 2", t: qsTr("Kept 90 days"), s: qsTr("then deleted on the server") }]
        delegate: Rectangle {
            required property var modelData
            width: sent.width
            height: Math.max(52, rule.implicitHeight + 20)
            radius: sent.r; color: sent.cardBg; border.width: 1; border.color: sent.cardLine
            Box { x: 12; anchors.verticalCenter: parent.verticalCenter; hue: modelData.h; path: modelData.p }
            Column {
                id: rule
                x: 56; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 68
                Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.t; color: sent.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.s; color: sent.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
        }
    }

    // Since when it's on: the date and the words go with every automatic report
    Rectangle {
        visible: sent.since !== ""
        width: sent.width
        height: Math.max(64, ticket.implicitHeight + 24)
        radius: sent.r
        color: sent.mono ? sent.c.bg : sent.dk ? Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0.10) : "#ECFDF3"
        border.width: 1
        border.color: sent.mono ? sent.c.text : sent.dk ? Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0.35) : "#A7E3BF"
        Box { x: 12; anchors.verticalCenter: parent.verticalCenter; hue: "#16A34A"; path: "M12 3l7.5 3v5.5c0 4.5-3 7.9-7.5 9.5c-4.5-1.6-7.5-5-7.5-9.5V6z M8.5 12l2.5 2.5 4.5-4.8" }
        Column {
            id: ticket
            x: 56; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - off.width - 24
            Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("On since %1").arg(sent.since); color: sent.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("You saw the words of version %1. Each automatic report carries that date and version.").arg(sent.words)
                   color: sent.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        }
        PushButton { id: off; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Turn off"); onClicked: sent.turnOff() }
    }
}
