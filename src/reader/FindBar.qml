import QtQuick
import Zirah.Ui
import "Icons.js" as Icons

// Find in the document: matches are marked on the pages, with how many and
// which one you're on, and Next / Previous.
Rectangle {
    id: bar
    required property var win
    readonly property var pane: win.pane
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    property bool matchCase: false
    readonly property alias field: field
    signal closeRequested()
    height: 44
    color: "transparent"
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: bar.c.divider }
    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("Find")

    function show(text) {
        if (text !== undefined && text !== "") field.text = text
        field.input.forceActiveFocus()
        field.input.selectAll()
        if (field.text !== "" && pane && pane.findText !== field.text) pane.runFind(field.text, matchCase)
    }

    readonly property string info: {
        if (!pane || field.text === "" || pane.findText === "") return ""
        if (pane.matchCount === 0) return pane.isPdf && !pane.findDone ? qsTr("Looking…") : qsTr("Not found")
        const n = pane.matchCount + (pane.isPdf && !pane.findDone ? "+" : "")
        return pane.currentMatch >= 0 ? qsTr("%1 of %2").arg(pane.currentMatch + 1).arg(n) : qsTr("%1 found").arg(n)
    }

    Timer { id: typing; interval: 250; onTriggered: if (bar.pane) bar.pane.runFind(field.text, bar.matchCase) }

    // Room for Match case too (not beside a side panel in a narrow window); the
    // box takes what's left before Close
    readonly property bool roomy: width >= 560
    Row {
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
        PathIcon { lineWidth: Icons.stroke(size); anchors.verticalCenter: parent.verticalCenter; size: 16; path: Icons.search; color: bar.c.muted }
        Field {
            id: field
            width: Math.max(90, Math.min(320, bar.width - (bar.roomy ? 410 : 282)))
            placeholder: qsTr("Find in document")
            name: qsTr("Find")
            onEdited: typing.restart()
            onAccepted: { if (bar.pane && bar.pane.findText !== text) bar.pane.runFind(text, bar.matchCase); else bar.win.findStep(false) }
            Keys.onEscapePressed: bar.closeRequested()   // (from the text box inside)
        }
        Text {
            width: 90
            elide: Text.ElideRight
            anchors.verticalCenter: parent.verticalCenter
            text: bar.info
            color: bar.info === qsTr("Not found") ? bar.c.bad : bar.c.muted
            font.family: bar.t.font; font.pixelSize: Theme.fs(12)
        }
        ToolButton { anchors.verticalCenter: parent.verticalCenter; command: "findPrevious"; icon: Icons.up; tip: qsTr("Previous"); iconSize: 16; enabled: bar.pane && bar.pane.matchCount > 0; onClicked: bar.win.run(command) }
        ToolButton { anchors.verticalCenter: parent.verticalCenter; command: "findNext"; icon: Icons.down; tip: qsTr("Next"); iconSize: 16; enabled: bar.pane && bar.pane.matchCount > 0; onClicked: bar.win.run(command) }
        CheckRow {
            visible: bar.roomy
            anchors.verticalCenter: parent.verticalCenter
            width: 120
            onPopup: false
            text: qsTr("Match case")
            checked: bar.matchCase
            onToggled: (on) => { bar.matchCase = on; if (bar.pane && field.text !== "") bar.pane.runFind(field.text, on) }
        }
    }
    ToolButton {
        anchors.right: parent.right; anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        icon: Icons.close; iconSize: 14; tip: qsTr("Close"); keys: "Esc"
        onClicked: bar.closeRequested()
    }
}
