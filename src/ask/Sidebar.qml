import QtQuick
import Zirah.Ui

// The chat window's sidebar (board AIWindow): New chat, search through every
// chat's words, Projects and Starred, the chats by day (a star or the
// project's colour beside each), and at the bottom the model in use with the
// way to Settings.
Item {
    id: side
    property var host: null                 // Main.qml
    property string current: ""             // the open chat's id
    property string page: "chat"            // chat | chats | projects | project
    readonly property var all: AiHistory.chats
    readonly property int starredCount: all.filter(c => c.starred).length
    readonly property string searching: search.text.trim()
    property var found: []
    Timer { id: searchLater; interval: 250; onTriggered: side.found = side.searching === "" ? [] : AiHistory.searchChats(side.searching) }

    function focusSearch() { search.forceActiveFocus(); search.selectAll() }
    function demoSearch(words) { search.text = words; found = AiHistory.searchChats(words) }

    // The chats in their day groups
    readonly property var groups: {
        const today = new Date(); today.setHours(0, 0, 0, 0)
        const t0 = today.getTime() / 1000
        const out = []
        let cur = null
        for (const c of all) {
            const t = c.t || 0
            let key, label
            if (t >= t0) { key = "today"; label = qsTr("Today") }
            else if (t >= t0 - 86400) { key = "yesterday"; label = qsTr("Yesterday") }
            else if (t >= t0 - 6 * 86400) { key = "week"; label = qsTr("Earlier this week") }
            else {
                const d = new Date(t * 1000)
                if (d.getFullYear() === today.getFullYear() && d.getMonth() === today.getMonth()) {
                    key = "month"; label = qsTr("Earlier in %1").arg(d.toLocaleDateString(Qt.locale(), "MMMM"))
                } else {
                    key = d.getFullYear() + "-" + d.getMonth(); label = Qt.locale().standaloneMonthName(d.getMonth(), Locale.LongFormat) + " " + d.getFullYear()   // a heading: the month on its own (Polish "grudzień", not "grudnia")
                }
            }
            if (!cur || cur.key !== key) { cur = { key: key, label: label, chats: [] }; out.push(cur) }
            cur.chats.push(c)
        }
        return out
    }
    function hueOf(projectId) {
        for (const p of AiHistory.projects) if (p.id === projectId) return p.hue || Look.hues[0]
        return ""
    }
    function nameOf(projectId) {
        for (const p of AiHistory.projects) if (p.id === projectId) return p.name || ""
        return ""
    }
    // The searched words, marked in a line
    function marked(line, words) {
        const esc = (s) => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        const at = line.toLowerCase().indexOf(words.toLowerCase())
        if (at < 0 || words === "") return esc(line)
        const mark = Look.mono ? "<u><b>" : "<span style=\"background-color:" + (Look.dark ? "#854D0E" : "#FDE68A") + "\">"
        const end = Look.mono ? "</b></u>" : "</span>"
        return esc(line.slice(0, at)) + mark + esc(line.slice(at, at + words.length)) + end + esc(line.slice(at + words.length))
    }

    Column {
        id: top
        x: 10; y: 12
        width: parent.width - 20
        spacing: 8
        Row {
            width: parent.width
            spacing: 6
            // New chat: the theme's main button
            Rectangle {
                id: newButton
                objectName: "newChat"
                width: parent.width - collapse.width - 6
                height: 34
                radius: Look.square ? 0 : 8
                color: Look.mono ? (newMouse.containsMouse ? Look.ink : Look.paper) : newMouse.containsMouse ? Qt.darker(Look.primary, 1.08) : Look.primary
                border.width: Look.mono || Look.classic ? 1 : 0
                border.color: Look.mono ? Look.ink : Qt.darker(Look.primary, 1.3)
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("New chat (Ctrl+N)")
                readonly property color inkOn: Look.mono ? (newMouse.containsMouse ? Look.paper : Look.ink) : Look.primaryInk
                Row {
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; color: newButton.inkOn; path: Look.icons.plus }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("New chat"); color: newButton.inkOn; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                }
                Text {
                    anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                    text: "Ctrl+N"; opacity: 0.8
                    color: newButton.inkOn; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                }
                MouseArea { id: newMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: side.host.newChat("") }
            }
            IconButton {
                id: collapse
                objectName: "hideSidebar"
                anchors.verticalCenter: parent.verticalCenter
                icon: Look.icons.sidebar; iconSize: 17; color: Look.sideText
                tip: qsTr("Hide the sidebar")
                onClicked: side.host.sidebarOpen = false
            }
        }
        // Search every chat's words
        Rectangle {
            width: parent.width
            height: 32
            radius: Look.square ? 0 : 8
            color: Theme.c.fieldBg
            border.width: search.activeFocus && !Look.square ? 1.5 : 1
            border.color: search.activeFocus ? Look.primary : Theme.c.fieldBorder
            PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; color: Look.muted; path: Look.icons.search }
            TextInput {
                id: search
                objectName: "searchChats"
                x: 32; width: parent.width - 32 - (clearSearch.visible ? 28 : 54)
                height: parent.height
                verticalAlignment: TextInput.AlignVCenter
                clip: true
                color: Theme.c.fieldText
                selectByMouse: true
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                Accessible.name: qsTr("Search chats")
                onTextChanged: searchLater.restart()
                Keys.onEscapePressed: { text = ""; side.host.focusChat() }
                Text { anchors.fill: parent; verticalAlignment: Text.AlignVCenter; visible: search.text === ""; text: qsTr("Search chats"); color: Look.muted; font: search.font; elide: Text.ElideRight }
            }
            Text {
                visible: search.text === ""
                anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                text: "Ctrl+K"; color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
            }
            IconButton {
                id: clearSearch
                objectName: "clearSearch"
                visible: search.text !== ""
                anchors.right: parent.right; anchors.rightMargin: 3; anchors.verticalCenter: parent.verticalCenter
                implicitWidth: 24; implicitHeight: 24
                icon: Look.icons.x; iconSize: 12; color: Look.muted
                tip: qsTr("Clear the search")
                onClicked: search.text = ""
            }
        }
        SideRow { objectName: "openProjects"; icon: Look.icons.folder; label: qsTr("Projects"); count: AiHistory.projects.length; selected: side.page === "projects" || side.page === "project"; onClicked: side.host.showProjects() }
        SideRow { objectName: "openStarred"; icon: Look.icons.star; label: qsTr("Starred", "chats"); count: side.starredCount; selected: side.page === "chats" && side.host.chatsFilter === "starred"; onClicked: side.host.showChats("starred") }
        Rectangle { width: parent.width; height: 1; color: Look.line; opacity: 0.8 }
    }

    // ---- the chats ----
    Flickable {
        id: list
        anchors.top: top.bottom; anchors.topMargin: 6
        anchors.bottom: modelCard.top; anchors.bottomMargin: 8
        x: 10; width: parent.width - 20
        contentHeight: listCol.implicitHeight + 8
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: listCol
            width: list.width - 6
            spacing: 2
            // Searching: the chats whose words have it, with the line it's in
            Text {
                visible: side.searching !== ""
                topPadding: 6; bottomPadding: 4; leftPadding: 8
                text: side.found.length === 0 ? qsTr("No chats with “%1”").arg(side.searching)
                    : side.found.length === 1 ? qsTr("1 chat with “%1”").arg(side.searching) : qsTr("%1 chats with “%2”").arg(side.found.length).arg(side.searching)
                color: Look.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
            }
            Repeater {
                model: side.searching !== "" ? side.found : []
                delegate: Rectangle {
                    id: hit
                    required property var modelData
                    objectName: "searchResult"
                    width: listCol.width
                    height: hitCol.implicitHeight + 14
                    radius: Look.square ? 0 : 7
                    readonly property bool sel: modelData.id === side.current && side.page === "chat"
                    color: sel ? Look.sideSel : hitMouse.containsMouse ? Look.sideHover : "transparent"
                    Column {
                        id: hitCol
                        x: 8; y: 7
                        width: parent.width - 16
                        spacing: 2
                        Text { width: parent.width; elide: Text.ElideRight; text: hit.modelData.title; color: hit.sel ? Look.sideSelText : Look.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
                            textFormat: Text.StyledText
                            text: side.marked(hit.modelData.snippet || "", side.searching)
                            color: hit.sel ? Look.sideSelText : Look.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    MouseArea { id: hitMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: side.host.openChat(hit.modelData.id) }
                }
            }
            // The chats by day
            Repeater {
                model: side.searching === "" ? side.groups : []
                delegate: Column {
                    id: group
                    required property var modelData
                    width: listCol.width
                    spacing: 1
                    Text {
                        topPadding: 10; bottomPadding: 3; leftPadding: 8
                        text: group.modelData.label
                        color: Look.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    Repeater {
                        model: group.modelData.chats
                        delegate: Rectangle {
                            id: row
                            required property var modelData
                            objectName: "chatRow"
                            width: group.width
                            height: 30
                            radius: Look.square ? 0 : 7
                            readonly property bool sel: modelData.id === side.current && side.page === "chat"
                            readonly property string hue: modelData.project ? side.hueOf(modelData.project) : ""
                            color: sel ? Look.sideSel : rowMouse.containsMouse ? Look.sideHover : "transparent"
                            Accessible.role: Accessible.Button
                            Accessible.name: modelData.title + (modelData.starred ? ", " + qsTr("starred") : "")
                            Text {
                                x: 8; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 34
                                elide: Text.ElideRight
                                text: row.modelData.title
                                color: row.sel ? Look.sideSelText : Look.sideText
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: row.sel ? Font.DemiBold : Font.Normal
                            }
                            PathIcon {
                                id: rowStar
                                visible: row.modelData.starred
                                anchors.right: parent.right; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter
                                size: 12; lineWidth: 1.6; color: Look.mono || row.sel ? (row.sel ? Look.sideSelText : Look.ink) : "#D97706"
                                path: Look.icons.star
                            }
                            Rectangle {
                                id: rowDot
                                visible: !row.modelData.starred && row.hue !== ""
                                anchors.right: parent.right; anchors.rightMargin: 11; anchors.verticalCenter: parent.verticalCenter
                                width: 7; height: 7; radius: Look.square ? 0 : 3.5
                                color: Look.mono ? Look.ink : row.hue
                                border.width: row.sel && !Look.mono ? 1 : 0; border.color: "#FFFFFF"
                            }
                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                onClicked: (m) => {
                                    if (m.button === Qt.RightButton) { const p = rowMouse.mapToItem(null, m.x, m.y); side.host.rowMenu(row.modelData.id, p.x, p.y) }
                                    else side.host.openChat(row.modelData.id)
                                }
                            }
                            // The star or the project's colour at the end: what it means, with the pointer on it
                            HoverTip {
                                target: row.modelData.starred ? rowStar : rowDot
                                hovered: rowMouse.containsMouse && rowMouse.mouseX >= row.width - 26 && (row.modelData.starred || row.hue !== "")
                                text: row.modelData.starred ? qsTr("Starred") : side.nameOf(row.modelData.project)
                            }
                        }
                    }
                }
            }
            // No chats yet
            Text {
                visible: side.searching === "" && side.all.length === 0
                width: listCol.width
                topPadding: 14; leftPadding: 8; rightPadding: 8
                wrapMode: Text.Wrap
                text: !AiHistory.keyReady && AiHistory.count > 0 ? qsTr("Your chats are sealed with your keyring. Open it to see them.")
                    : AiHistory.keepDays === 0 ? qsTr("Chats aren’t kept: Settings can keep them.")
                    : qsTr("Your chats will be here, kept on this computer only.")
                color: Look.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
            TextLink {
                visible: side.searching === "" && side.all.length === 0 && !AiHistory.keyReady && AiHistory.count > 0
                x: 8
                text: qsTr("Open the keyring")
                small: true
                onClicked: AiHistory.unlock()
            }
        }
    }
    ScrollBar { flickable: list; anchors.right: parent.right; anchors.rightMargin: 2; anchors.top: list.top; anchors.bottom: list.bottom }

    // ---- the model in use, and Settings ----
    Rectangle {
        id: modelCard
        anchors.bottom: parent.bottom; anchors.bottomMargin: 10
        x: 10; width: parent.width - 20
        height: 50
        radius: Look.square ? 0 : 10
        color: Look.mono ? Look.paper : Look.dark ? Qt.rgba(1, 1, 1, 0.06) : Look.classic ? Theme.c.fieldBg : Qt.rgba(1, 1, 1, 0.7)
        border.width: 1; border.color: Look.mono ? Look.ink : Look.dark ? Qt.rgba(1, 1, 1, 0.1) : Look.classic ? Look.tileBorder : Qt.rgba(1, 1, 1, 0.9)
        Rectangle {
            x: 9; anchors.verticalCenter: parent.verticalCenter
            width: 30; height: 30; radius: Look.square ? 0 : 7
            color: Look.mono ? Look.paper : Look.tone("ok").soft
            border.width: Look.mono ? 1 : 0; border.color: Look.ink
            PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 1.9; color: Look.tone("ok").ink; path: Look.icons.shield }
        }
        Column {
            x: 48; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 48 - 40
            Text { width: parent.width; elide: Text.ElideRight; text: side.host && side.host.chat ? (side.host.chat.modelName || qsTr("No model yet")) : ""; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Only on this computer"); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
        }
        MouseArea {
            id: modelMouse
            objectName: "sidebarModel"
            anchors.fill: parent; anchors.rightMargin: 40
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Choose the model")
            onClicked: side.host.openModels(modelCard)
        }
        HoverTip { target: modelMouse; hovered: modelMouse.containsMouse; text: qsTr("Choose the model") }
        IconButton {
            objectName: "openSettings"
            anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
            icon: Look.icons.gear; iconSize: 16; color: Look.ink
            active: side.host ? side.host.settingsOpen : false
            tip: qsTr("Settings")
            onClicked: side.host.settingsOpen = true
        }
    }

    component SideRow: Rectangle {
        id: srow
        property string icon: ""
        property string label: ""
        property int count: 0
        property bool selected: false
        signal clicked()
        width: parent.width
        height: 30
        radius: Look.square ? 0 : 7
        color: selected ? Look.sideSel : sMouse.containsMouse ? Look.sideHover : "transparent"
        Accessible.role: Accessible.Button
        Accessible.name: label + ", " + count
        PathIcon { x: 9; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 1.8; color: srow.selected ? Look.sideSelText : Look.sideText; path: srow.icon }
        Text { x: 33; anchors.verticalCenter: parent.verticalCenter; text: srow.label; color: srow.selected ? Look.sideSelText : Look.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: srow.selected ? Font.DemiBold : Font.Normal }
        Text { anchors.right: parent.right; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter; text: srow.count; color: srow.selected ? Look.sideSelText : Look.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
        MouseArea { id: sMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: srow.clicked() }
    }
}
