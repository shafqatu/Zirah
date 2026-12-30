import QtQuick
import Zirah.Ui

// Every chat kept (board AIWindowMore "Chats"): search through their words,
// All / Starred / In a project, choose several to move, export or delete, and
// each row's own menu.
Item {
    id: page
    property var host: null
    property string filter: "all"           // all | starred | project
    property var chosen: []                 // ids
    readonly property var all: AiHistory.chats
    readonly property string searching: search.text.trim()
    property var found: []
    Timer { id: searchLater; interval: 250; onTriggered: page.found = page.searching === "" ? [] : AiHistory.searchChats(page.searching) }
    readonly property var shown: {
        const base = searching !== "" ? found.map(f => Object.assign({}, all.find(c => c.id === f.id) || f, { line: f.snippet || "" })) : all
        return base.filter(c => filter === "starred" ? c.starred : filter === "project" ? (c.project || "") !== "" : true)
    }
    function isChosen(id) { return chosen.indexOf(id) >= 0 }
    function choose(id, on) {
        const c = chosen.filter(x => x !== id)
        if (on) c.push(id)
        chosen = c
    }
    onAllChanged: chosen = chosen.filter(id => all.some(c => c.id === id))
    function focusSearch() { search.input.forceActiveFocus() }
    function projectOf(id) { return AiHistory.projects.find(p => p.id === id) || null }
    function when(t) {
        const d = new Date(t * 1000), now = new Date()
        if (d.toDateString() === now.toDateString()) return d.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
        if (d.getFullYear() === now.getFullYear()) return d.toLocaleDateString(Qt.locale(), "d MMM")
        return d.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.implicitHeight + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            x: (flick.width - width) / 2
            y: 26
            width: Math.min(flick.width - 56, 820)
            spacing: 14
            Item {
                width: parent.width
                height: 44
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Text { text: qsTr("Chats"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
                    Text {
                        text: AiHistory.keepDays === 0 ? qsTr("Chats aren’t kept: starred chats and chats in a project are")
                            : qsTr("%n kept on this computer, sealed with your keyring", "", page.all.length)
                        color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                PushButton {
                    id: chatsNew
                    objectName: "chatsNewChat"
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    primary: true
                    icon: Look.icons.plus
                    text: qsTr("New chat")
                    onClicked: page.host.newChat("")
                    HoverHandler { id: chatsNewHover }
                    HoverTip { target: chatsNew; hovered: chatsNewHover.hovered; text: qsTr("New chat (Ctrl+N)") }
                }
            }
            Field {
                id: search
                objectName: "chatsSearch"
                width: parent.width
                placeholder: qsTr("Search every chat’s words")
                name: qsTr("Search every chat’s words")
                onEdited: searchLater.restart()
            }
            Item {
                id: filterLine
                width: parent.width
                // (what to do with the chosen ones goes under the filter when both don't fit)
                readonly property bool twoLines: chosenRow.visible && chatsFilter.width + chosenRow.width + 12 > width
                height: twoLines ? 70 : 32
                Segmented {
                    id: chatsFilter
                    objectName: "chatsFilter"
                    y: Math.round((32 - height) / 2)
                    itemHeight: 28
                    options: [
                        { label: qsTr("All %1").arg(page.all.length), value: "all" },
                        { label: qsTr("Starred %1").arg(page.all.filter(c => c.starred).length), value: "starred" },
                        { label: qsTr("In a project %1").arg(page.all.filter(c => (c.project || "") !== "").length), value: "project" }
                    ]
                    current: page.filter
                    onPicked: (v) => page.filter = v
                }
                // Several chosen: what to do with them all
                Row {
                    id: chosenRow
                    visible: page.chosen.length > 0
                    x: filterLine.twoLines ? 0 : parent.width - width
                    y: (filterLine.twoLines ? 38 : 0) + Math.round((32 - height) / 2)
                    spacing: 8
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("%n chosen", "", page.chosen.length); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; rightPadding: 4 }
                    PushButton {
                        id: moveMany
                        objectName: "chatsMoveChosen"
                        text: qsTr("Move to project"); fontSize: 12.5
                        onClicked: { const p = moveMany.mapToItem(null, 0, moveMany.height + 4); page.host.moveMenu(page.chosen, p.x, p.y) }
                    }
                    PushButton {
                        id: exportMany
                        objectName: "chatsExportChosen"
                        text: qsTr("Export"); fontSize: 12.5
                        onClicked: { const p = exportMany.mapToItem(null, 0, exportMany.height + 4); page.host.exportMenu(page.chosen, p.x, p.y) }
                    }
                    PushButton {
                        objectName: "chatsDeleteChosen"
                        danger: true
                        text: qsTr("Delete…"); fontSize: 12.5
                        onClicked: page.host.deleteChats(page.chosen)
                    }
                }
            }
            Rectangle {
                width: parent.width
                height: list.height
                radius: Look.r
                color: Look.mono ? Look.paper : Look.tile
                border.width: 1; border.color: Look.tileBorder
                Column {
                    id: list
                    width: parent.width
                    Repeater {
                        model: page.shown
                        delegate: Rectangle {
                            id: row
                            required property var modelData
                            required property int index
                            objectName: "chatsRow"
                            readonly property bool on: page.isChosen(modelData.id)
                            readonly property var proj: modelData.project ? page.projectOf(modelData.project) : null
                            width: list.width
                            height: 62
                            radius: index === 0 || index === page.shown.length - 1 ? Look.r : 0
                            color: on ? Look.rgba(Look.primary, Look.dark ? 0.18 : 0.07) : rowMouse.containsMouse ? Look.hover : "transparent"
                            Rectangle { visible: row.index > 0; width: parent.width - 28; x: 14; height: 1; color: Look.line }
                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                onClicked: (m) => {
                                    if (m.button === Qt.RightButton) { const p = rowMouse.mapToItem(null, m.x, m.y); page.host.rowMenu(row.modelData.id, p.x, p.y) }
                                    else if (page.chosen.length) page.choose(row.modelData.id, !row.on)
                                    else page.host.openChat(row.modelData.id)
                                }
                            }
                            // Choose
                            Rectangle {
                                objectName: "chatsChoose"
                                x: 16; anchors.verticalCenter: parent.verticalCenter
                                width: 18; height: 18
                                radius: Look.square ? 0 : 4
                                color: row.on ? (Look.mono ? Look.ink : Look.primary) : Theme.c.fieldBg
                                border.width: row.on && !Look.mono ? 0 : 1.5
                                border.color: Look.mono ? Look.ink : Theme.c.fieldBorder
                                Accessible.role: Accessible.CheckBox
                                Accessible.name: qsTr("Choose %1").arg(row.modelData.title)
                                Accessible.checked: row.on
                                PathIcon { visible: row.on; anchors.centerIn: parent; size: 12; lineWidth: 2.6; color: Look.mono ? Look.paper : Look.primaryInk; path: Look.icons.check }
                                MouseArea { anchors.fill: parent; anchors.margins: -8; cursorShape: Qt.PointingHandCursor; onClicked: page.choose(row.modelData.id, !row.on) }
                            }
                            Column {
                                x: 48; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 48 - 150
                                spacing: 3
                                Row {
                                    width: parent.width
                                    spacing: 8
                                    PathIcon {
                                        id: rowStar
                                        visible: row.modelData.starred; anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 1.6; color: Look.mono ? Look.ink : "#D97706"; path: Look.icons.star
                                        HoverHandler { id: starHover }
                                        HoverTip { target: rowStar; hovered: starHover.hovered; text: qsTr("Starred") }
                                    }
                                    Text {
                                        width: Math.min(implicitWidth, parent.width - (chip.visible ? chip.width + 8 : 0) - 20)
                                        elide: Text.ElideRight
                                        text: row.modelData.title
                                        color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                                    }
                                    Rectangle {
                                        id: chip
                                        visible: row.proj !== null
                                        anchors.verticalCenter: parent.verticalCenter
                                        height: 19; width: chipText.implicitWidth + 14
                                        radius: Look.square ? 0 : 5
                                        readonly property color hue: row.proj ? (row.proj.hue || Look.hues[0]) : Look.hues[0]
                                        color: Look.mono ? Look.paper : Look.rgba(hue, Look.dark ? 0.22 : 0.12)
                                        border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                        Text { id: chipText; anchors.centerIn: parent; text: row.proj ? row.proj.name : ""; color: Look.hueInk(chip.hue); font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                                    }
                                }
                                Text {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    textFormat: page.searching !== "" ? Text.StyledText : Text.PlainText
                                    text: page.searching !== "" && page.host ? page.host.marked(row.modelData.line || "", page.searching) : (row.modelData.line || "")
                                    color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                                }
                            }
                            Text {
                                anchors.right: parent.right; anchors.rightMargin: 56; anchors.verticalCenter: parent.verticalCenter
                                text: page.when(row.modelData.t || 0)
                                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            IconButton {
                                id: rowMore
                                objectName: "chatsRowMenu"
                                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                                icon: Look.icons.more; iconSize: 17
                                tip: qsTr("More")
                                onClicked: { const p = rowMore.mapToItem(null, rowMore.width - 230, rowMore.height + 2); page.host.rowMenu(row.modelData.id, p.x, p.y) }
                            }
                        }
                    }
                    Text {
                        visible: page.shown.length === 0
                        width: list.width
                        padding: 28
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: page.searching !== "" ? qsTr("No chats with “%1”.").arg(page.searching)
                            : page.filter === "starred" ? qsTr("No starred chats. A chat’s menu can star it, and starred chats stay until you delete them.")
                            : page.filter === "project" ? qsTr("No chats in a project yet.")
                            : !AiHistory.keyReady && AiHistory.count > 0 ? qsTr("Your chats are sealed with your keyring. Open it to see them.")
                            : qsTr("No chats yet.")
                        color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
}
