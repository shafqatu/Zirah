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
                width: side.width - 78
                spacing: 1
                Text { text: qsTr("Zirah Workflows"); color: side.t.sideText; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold; font.family: side.t.font }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Steps your computer does for you"); color: side.t.sideMuted; font.pixelSize: Theme.fs(11.5); font.family: side.t.font }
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
            HoverHandler { id: newHover }
            HoverTip { target: newButton; hovered: newHover.hovered; commands: side.app.commandList; command: newButton.command; text: newButton.text }
        }
        Column {
            id: nav
            x: 10; y: newButton.y + newButton.height + 8
            width: parent.width - 20
            spacing: 1
            readonly property bool inLibrary: Workflows.view === "library"
            readonly property var runs: Workflows.allRuns
            Repeater {
                model: [
                    { view: "library", key: "all", label: qsTr("Your workflows"), d: Icons.flow, n: side.week.count || 0 },
                    { view: "gallery", label: qsTr("Gallery"), d: Icons.gallery, n: Workflows.templates.length, isNew: true },
                    { view: "runs", label: qsTr("Runs"), d: Icons.runs, n: side.week.total || 0, bad: side.week.failed || 0 },
                    { head: qsTr("Started by") },
                    { view: "library", key: "keys", label: qsTr("Keys and search"), d: Icons.keyboard, n: side.counts.keys || 0 },
                    { view: "library", key: "files", label: qsTr("Files and folders"), d: Icons.folder, n: side.counts.files || 0 },
                    { view: "library", key: "drives", label: qsTr("Drives and phone"), d: Icons.usb, n: side.counts.drives || 0 },
                    { view: "library", key: "network", label: qsTr("Network"), d: Icons.wifi, n: side.counts.network || 0 },
                    { view: "library", key: "times", label: qsTr("Set times · Jobs"), d: Icons.clock, n: side.counts.times || 0 },
                    { view: "library", key: "programs", label: qsTr("Terminal and hooks"), d: Icons.terminal, n: side.counts.programs || 0 }
                ]
                delegate: Item {
                    required property var modelData
                    readonly property bool on: modelData.view === Workflows.view
                        && (modelData.view !== "library" || (modelData.key === "all" ? ["all", "today", "look", "failed", "waiting"].indexOf(Workflows.filter) >= 0 : modelData.key === Workflows.filter))
                    width: nav.width
                    height: modelData.head ? 32 : 30
                    Text {
                        visible: modelData.head !== undefined
                        x: 8; anchors.bottom: parent.bottom; anchors.bottomMargin: 5
                        text: (modelData.head || "").toUpperCase()
                        color: side.t.sideMuted; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6; font.family: side.t.font
                    }
                    Rectangle {
                        visible: modelData.head === undefined
                        anchors.fill: parent
                        radius: Tokens.square ? 0 : 6
                        color: parent.on ? side.t.selBg : (hover.containsMouse ? side.t.sideHover : "transparent")
                        PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; path: modelData.d || ""; size: 16; color: parent.parent.on ? side.t.selText : side.t.sideText }
                        Text {
                            x: 33; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 33 - counts.width - 10; elide: Text.ElideRight
                            text: modelData.label || ""
                            color: parent.parent.on ? side.t.selText : side.t.sideText
                            font.pixelSize: Theme.fs(13); font.weight: parent.parent.on ? Font.DemiBold : Font.Normal; font.family: side.t.font
                        }
                        Row {
                            id: counts
                            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            Rectangle {
                                visible: modelData.isNew === true
                                anchors.verticalCenter: parent.verticalCenter
                                width: newText.implicitWidth + 10; height: 16; radius: Tokens.square ? 0 : 4
                                color: Tokens.mono ? Tokens.paper : Tokens.rgba(side.t.accent, Tokens.dark ? 0.3 : 0.14)
                                border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
                                Text { id: newText; anchors.centerIn: parent; text: qsTr("NEW"); color: Tokens.mono ? Tokens.ink : side.t.accent; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold; font.letterSpacing: 0.4; font.family: side.t.font }
                            }
                            Rectangle {
                                visible: (modelData.bad || 0) > 0
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.max(18, badText.implicitWidth + 10); height: 18; radius: Tokens.square ? 0 : 9
                                color: Tokens.mono ? Tokens.ink : Tokens.rgba("#DC2626", Tokens.dark ? 0.35 : 0.14)
                                Text { id: badText; anchors.centerIn: parent; text: modelData.bad || 0; color: Tokens.mono ? Tokens.paper : Tokens.toneInk("bad"); font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.family: side.t.font }
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: (modelData.n || 0) > 0
                                text: modelData.n || 0
                                color: side.t.sideMuted; font.pixelSize: Theme.fs(11.5); font.family: side.t.font
                            }
                        }
                        MouseArea {
                            id: hover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (modelData.view === "library") Workflows.filter = modelData.key
                                Workflows.view = modelData.view
                            }
                            Accessible.role: Accessible.Button
                            Accessible.name: modelData.label || ""
                        }
                    }
                }
            }
        }
        // Runs are walled in (in a window too short for it under the list, it waits)
        Rectangle {
            visible: y >= nav.y + nav.height + 8
            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
            anchors.margins: 10; anchors.bottomMargin: 12
            height: wallNote.implicitHeight + 20
            radius: Tokens.square ? 0 : 10
            color: Tokens.mono ? Tokens.paper : (Tokens.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05))
            border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
            Row {
                id: wallNote
                x: 11; y: 10
                width: parent.width - 22
                spacing: 8
                PathIcon { path: Icons.shield; size: 16; color: side.t.sideMuted; lineWidth: 2 }
                Text {
                    width: parent.width - 24; wrapMode: Text.Wrap
                    text: qsTr("Runs are walled in: no internet unless a box names where, and nothing else on your screen gets pressed or typed.")
                    color: side.t.sideMuted; font.pixelSize: Theme.fs(11); lineHeight: 1.15; font.family: side.t.font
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
