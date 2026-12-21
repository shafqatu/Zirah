import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// The sidebar: the app's own list (canvas step "Your workflows"), or in a
// workflow, its actions to drag onto the board and the picked box's settings.
Item {
    id: side
    required property var app
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var week: Workflows.week
    readonly property var counts: week.counts || ({})

    // ============ the app's own list ============
    Item {
        anchors.fill: parent
        visible: Workflows.view !== "editor"

        Row {
            id: head
            x: 14; y: 16
            spacing: 10
            FxIcon { iconId: "workflows"; size: 40 }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text { text: qsTr("Zirah Workflows"); color: side.t.sideText; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold; font.family: side.t.font }
                Text {
                    text: (side.week.count === 1 ? qsTr("1 workflow") : qsTr("%1 workflows").arg(side.week.count || 0)) + (side.week.failed ? qsTr(" · %1 didn’t finish").arg(side.week.failed) : "")
                    color: side.t.sideMuted; font.pixelSize: Theme.fs(11.5); font.family: side.t.font
                }
            }
        }
        PushButton {
            id: newButton
            x: 12; y: head.y + head.height + 12
            width: parent.width - 24
            primary: true
            text: qsTr("New workflow")
            property string command: "new"
            onClicked: { const id = Workflows.newWorkflow(""); if (id) Workflows.open(id) }
        }
        Column {
            id: nav
            x: 10; y: newButton.y + newButton.height + 6
            width: parent.width - 20
            spacing: 1
            Repeater {
                model: [
                    { head: qsTr("See") },
                    { key: "all", label: qsTr("All workflows"), d: Icons.flow, n: side.week.count || 0 },
                    { key: "today", label: qsTr("Ran today"), d: Icons.clock, n: side.week.ranToday || 0 },
                    { head: qsTr("Starts with") },
                    { key: "drop", label: qsTr("Dropping on its icon"), d: Icons.drop, n: side.counts.drop || 0 },
                    { key: "files", label: qsTr("Right-click in Files"), d: Icons.menu, n: side.counts.files || 0 },
                    { key: "folders", label: qsTr("Folders and drives"), d: Icons.folder, n: side.counts.folders || 0 },
                    { key: "times", label: qsTr("At set times"), d: Icons.clock, n: side.counts.times || 0 },
                    { head: qsTr("Needs a look") },
                    { key: "failed", label: qsTr("Didn’t finish"), d: Icons.warn, n: side.week.failed || 0, tone: "bad" },
                    { key: "waiting", label: qsTr("Waiting for your OK"), d: Icons.eye, n: side.week.waiting || 0, tone: "warn" }
                ]
                delegate: Item {
                    required property var modelData
                    readonly property bool on: modelData.key === Workflows.filter
                    width: nav.width
                    height: modelData.head ? 30 : 29
                    Text {
                        visible: modelData.head !== undefined
                        x: 8; anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                        text: modelData.head || ""
                        color: side.t.sideMuted; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.4; font.family: side.t.font
                    }
                    Rectangle {
                        visible: modelData.head === undefined
                        anchors.fill: parent
                        radius: Tokens.square ? 0 : 6
                        color: parent.on ? side.t.selBg : (hover.containsMouse ? side.t.sideHover : "transparent")
                        PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; path: modelData.d || ""; size: 16; color: parent.parent.on ? side.t.selText : side.t.sideText }
                        Text {
                            x: 33; anchors.verticalCenter: parent.verticalCenter
                            text: modelData.label || ""
                            color: parent.parent.on ? side.t.selText : side.t.sideText
                            font.pixelSize: Theme.fs(13); font.weight: parent.parent.on ? Font.DemiBold : Font.Normal; font.family: side.t.font
                        }
                        Rectangle {
                            visible: (modelData.n || 0) > 0
                            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                            height: 18; width: Math.max(20, count.implicitWidth + 12)
                            radius: Tokens.square ? 0 : 9
                            color: modelData.tone === "bad" ? Tokens.bad : modelData.tone === "warn" ? (Tokens.mono ? Tokens.paper : Tokens.warn)
                                 : (Tokens.mono ? Tokens.paper : (Tokens.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)))
                            border.width: Tokens.mono && modelData.tone !== "bad" ? 1 : 0
                            border.color: Tokens.ink
                            Text {
                                id: count
                                anchors.centerIn: parent
                                text: modelData.n || 0
                                color: modelData.tone === "bad" ? "#FFFFFF" : modelData.tone === "warn" ? (Tokens.mono ? Tokens.ink : "#111827") : side.t.sideText
                                font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.family: side.t.font
                            }
                        }
                        MouseArea {
                            id: hover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: Workflows.filter = (Workflows.filter === modelData.key ? "all" : modelData.key)
                        }
                    }
                }
            }
        }
        // Zirah has one scheduler: Jobs
        Rectangle {
            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
            anchors.margins: 10; anchors.bottomMargin: 12
            height: jobsNote.implicitHeight + 20
            radius: Tokens.square ? 0 : 10
            color: Tokens.mono ? Tokens.paper : (Tokens.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05))
            border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
            Row {
                id: jobsNote
                x: 11; y: 10
                width: parent.width - 22
                spacing: 9
                FxIcon { iconId: "jobs"; size: 26 }
                Column {
                    width: parent.width - 35
                    spacing: 2
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Times are kept by Zirah Jobs"); color: side.t.sideText; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: side.t.font }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("A workflow that runs at set times shows up there, with its log."); color: side.t.sideMuted; font.pixelSize: Theme.fs(11); lineHeight: 1.15; font.family: side.t.font }
                }
            }
        }
    }

    // ============ a workflow: its actions, or the picked box ============
    Item {
        anchors.fill: parent
        visible: Workflows.view === "editor"

        Item {
            id: back
            x: 14; y: 14; width: backRow.width; height: 20
            Row {
                id: backRow
                spacing: 4
                PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Icons.back; size: 14; color: Tokens.mono ? Tokens.ink : side.t.accent; lineWidth: 2.2 }
                Text { text: qsTr("Your workflows"); color: Tokens.mono ? Tokens.ink : side.t.accent; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.family: side.t.font }
            }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: Workflows.view = "library" }
        }
        Segmented {
            id: tabs
            x: 14; y: back.y + back.height + 10
            width: parent.width - 28
            options: [{ value: "actions", label: qsTr("Actions") }, { value: "box", label: qsTr("This box") }]
            current: side.app.sideTab
            onPicked: (v) => side.app.sideTab = v
        }
        Palette {
            x: 12; y: tabs.y + tabs.height + 10
            width: parent.width - 24; height: parent.height - y - 12
            visible: side.app.sideTab === "actions"
            enabled: !Workflows.editor.viewOnly
            opacity: Workflows.editor.viewOnly ? 0.5 : 1
        }
        Inspector {
            x: 14; y: tabs.y + tabs.height + 12
            width: parent.width - 28; height: parent.height - y - 12
            visible: side.app.sideTab === "box"
            app: side.app
        }
    }
}
