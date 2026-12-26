import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Console

// The log: newest first, by level, searchable; click a message for what it
// means. Live while the window is open.
Item {
    id: view
    property var host
    property var commandList: null          // the window's CommandList (the toolbar's More)
    property string title: ""
    property string openKey: ""
    property int openPriority: -1          // the open line's (Report This Line… is for errors and warnings)
    property var menu: null                // the window's ContextMenu
    function openRow(key, priority) { openKey = key; openPriority = key ? priority : -1 }
    // Report This Line…: an error or a warning, while reports are on (the report window shows it first)
    function reportable(priority) { return Crashes.reports && priority >= 0 && priority <= 4 }
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    function focusSearch() { search.input.forceActiveFocus(); search.input.selectAll() }
    // Where a row's level, source and message start: as before at the usual text
    // size, further along when the time or a level's name needs it (at Larger
    // text the time ran into its level, 25 Dec 2026; "ddd HH:mm" is a day ago)
    TextMetrics { id: timeRoom; font.family: view.t.monoFont; font.pixelSize: Theme.fs(12); text: "0000 00:00" }
    TextMetrics { id: levelRoom; font.family: view.t.font; font.pixelSize: Theme.fs(12)
        text: [qsTranslate("QObject", "Error"), qsTranslate("QObject", "Warning"), qsTranslate("QObject", "Info")]
              .reduce(function (a, b) { return b.length > a.length ? b : a }) }
    readonly property real xLevel: 20 + Math.max(76, Math.ceil(timeRoom.advanceWidth) + 6)
    readonly property real xSource: xLevel + Math.max(84, Math.ceil(levelRoom.advanceWidth) + 18 + 10)
    // (the source gives way first in a narrow window: the message is what's read)
    readonly property real xMessage: xSource + Math.round(Math.min(150 * Math.max(1, Theme.textScale), Math.max(100, (width - xSource) / 4))) + 10

    // The topic's name, then the level, search, Live and Export (inside the content panel).
    // Narrow, Export, Live and the level go into More, in that order
    Item {
        id: toolbar
        width: parent.width; height: 56
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.c.divider }
        Text {
            x: 20; anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, parent.width - x - tools.width - 34)
            elide: Text.ElideRight
            text: view.title
            color: view.c.text
            font.family: view.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        OverflowRow {
            id: tools
            commands: view.commandList
            spacing: 8
            // As wide as what stays (and More), leaving the topic's name some room: More
            // takes Export, then Live, then the level, and sits at the row's end
            readonly property real room: Math.max(0, toolbar.width - 20 - 14 - 34 - 110)
            readonly property real moreWidth: 46        // (More's three dots and arrow, and a little)
            width: {
                const stays = [[levels.implicitWidth, search.width, liveButton.implicitWidth, exportButton.implicitWidth],
                               [levels.implicitWidth, search.width, liveButton.implicitWidth],
                               [levels.implicitWidth, search.width], [search.width]]
                for (let i = 0; i < stays.length; ++i) {
                    const w = stays[i].reduce((a, b) => a + b, 0) + (stays[i].length - 1) * spacing + (i > 0 ? spacing + moreWidth : 0)
                    if (w <= room || i === stays.length - 1) return w
                }
                return 0
            }
            height: 32
            anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            Segmented {
                id: levels
                property string command: "level"
                property int keep: 2
                options: Logs.topic === "problems"
                         ? [{ label: qsTr("Errors only"), value: "errors" }, { label: qsTr("Errors and warnings"), value: "warnings" }]
                         : [{ label: qsTr("Errors only"), value: "errors" }, { label: qsTr("Errors and warnings"), value: "warnings" }, { label: qsTr("All"), value: "all" }]
                current: Logs.level
                onPicked: (v) => view.host.run("level:" + v)
            }
            Field {
                id: search
                width: 170
                placeholder: qsTr("Search")
                name: qsTr("Search the log")
                input.leftPadding: 26
                onEdited: Logs.search = text
                PathIcon {
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    size: 14; lineWidth: 2
                    path: "M11 4a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M20 20l-4-4"
                    color: view.c.muted
                }
            }
            PushButton {
                id: liveButton
                property string command: "live"
                property int keep: 1
                text: Logs.live ? qsTr("Live") : qsTr("Paused")
                primary: Logs.live
                onClicked: view.host.run(command)
                Accessible.name: Logs.live ? qsTr("Live: new messages appear as they come. Click to pause.") : qsTr("Paused. Click to follow new messages.")
                HoverHandler { id: liveHover }
                HoverTip { target: liveButton; hovered: liveHover.hovered; text: liveButton.Accessible.name }
            }
            PushButton {
                id: exportButton
                property string command: "export"
                text: qsTr("Export")
                onClicked: view.host.run(command)
            }
        }
    }

    // Only your own messages without the journal group
    Rectangle {
        id: notice
        visible: !Logs.systemAccess
        anchors.top: toolbar.bottom
        width: parent.width; height: visible ? noticeText.implicitHeight + 16 : 0
        color: Qt.rgba(view.c.warn.r, view.c.warn.g, view.c.warn.b, 0.14)
        Text {
            id: noticeText
            x: 20; width: parent.width - 40
            anchors.verticalCenter: parent.verticalCenter
            wrapMode: Text.Wrap
            text: qsTr("You see your own messages only. To see the whole system's, an administrator adds you to the “systemd-journal” group.")
            color: view.c.text
            font.family: view.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    ListView {
        id: list
        anchors.top: notice.bottom; anchors.bottom: status.top
        width: parent.width
        clip: true
        model: Logs.rows
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        delegate: Rectangle {
            id: row
            required property string key
            required property string time
            required property string level
            required property int priority
            required property string source
            required property string message
            required property string explain
            readonly property bool open: key === view.openKey
            readonly property bool canReport: open && view.reportable(row.priority)
            width: list.width
            height: line.height + (open ? meaning.implicitHeight + 10 + (canReport ? reportLine.height + 8 : 0) : 0)
            color: open ? view.c.selBg : (mouse.containsMouse ? view.c.hover : "transparent")
            Item {
                id: line
                width: parent.width; height: 30
                Text { x: 20; width: view.xLevel - 26; anchors.verticalCenter: parent.verticalCenter; text: row.time; color: row.open ? view.c.selText : view.c.muted; font.family: view.t.monoFont; font.pixelSize: Theme.fs(12) }
                Chip {
                    x: view.xLevel; anchors.verticalCenter: parent.verticalCenter
                    implicitHeight: 20
                    text: row.level
                    kind: row.priority <= 3 ? "bad" : (row.priority === 4 ? "warn" : "none")
                    dot: false
                    // (Mono Inverted: a black pill with a white edge, so the white words show)
                    color: view.c.mono ? view.c.bg : (kind === "none" ? view.c.segBg : Qt.rgba(dotColor.r, dotColor.g, dotColor.b, view.t.dark ? 0.24 : 0.16))
                    border.color: view.c.text
                }
                Text { x: view.xSource; width: view.xMessage - x - 10; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: row.source; color: row.open ? view.c.selText : view.c.text; font.family: view.t.monoFont; font.pixelSize: Theme.fs(12) }
                Text {
                    x: view.xMessage; width: parent.width - x - 16
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    text: row.message
                    color: row.open ? view.c.selText : view.c.text
                    font.family: view.t.monoFont; font.pixelSize: Theme.fs(12)
                }
            }
            Text {
                id: meaning
                visible: row.open
                x: view.xMessage; y: line.height
                width: parent.width - x - 16
                wrapMode: Text.Wrap
                text: row.message.length > 120 ? row.message + "\n\n" + row.explain : row.explain
                color: row.open ? view.c.selText : view.c.muted
                font.family: view.t.font; font.pixelSize: Theme.fs(12)
            }
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: (m) => {
                    if (m.button === Qt.RightButton) {
                        // Right click: this line, and what can be done with it
                        view.openRow(row.key, row.priority)
                        if (!view.menu || !view.reportable(row.priority)) return
                        const p = mapToItem(view.menu, m.x, m.y)
                        view.menu.openAt(p.x, p.y, [{ id: "reportLine", label: qsTr("Report This Line…") }])
                        return
                    }
                    view.openRow(row.open ? "" : row.key, row.priority)
                }
            }
            // The open line's own button (above the click area): report it, the report window first
            PushButton {
                id: reportLine
                visible: row.canReport
                x: view.xMessage; y: meaning.y + meaning.implicitHeight + 6
                height: 28; padding: 12; fontSize: 12.5
                text: qsTr("Report this…")
                onClicked: view.host.run("reportLine")
            }
            Accessible.role: Accessible.ListItem
            Accessible.name: row.time + " " + row.level + " " + row.source + ": " + row.message
        }
        Text {
            visible: list.count === 0
            anchors.centerIn: parent
            width: Math.min(420, parent.width - 60)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: Logs.loading ? qsTr("Reading the log…") : (Logs.search ? qsTr("No messages match “%1”.").arg(Logs.search) : qsTr("Nothing here since this computer started."))
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(13)
        }
    }
    ScrollBar { flickable: list; anchors.right: parent.right; anchors.rightMargin: 2; y: list.y + 2; height: list.height - 4 }

    Item {
        id: status
        anchors.bottom: parent.bottom
        width: parent.width; height: Theme.footerHeight   // (every app's footer)
        Rectangle { width: parent.width; height: 1; color: view.c.divider }
        Text {
            x: 20; width: parent.width - 40
            elide: Text.ElideRight
            anchors.verticalCenter: parent.verticalCenter
            text: Logs.shown === 1 ? qsTr("1 message since this computer started · click one for what it means")
                                   : qsTr("%1 messages since this computer started · click one for what it means").arg(Logs.shown)
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(12)
        }
    }
}
