import QtQuick
import Zirah.Ui
import Zirah.Mail
import "Icons.js" as Icons

// The messages of the chosen mailbox, newest first: who, when, the subject
// with what's special about it (signed, encrypted, attachment) and the first
// line. A dot marks unread mail.
Item {
    id: pane
    required property var host
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    property string menuKey: ""
    // As in Files: a solid band in the theme's selection colour, or the
    // accent where that is only a tint
    readonly property bool solidSel: Qt.color(t.cSelBg).a > 0.99
    readonly property color selFill: solidSel ? t.cSelBg : c.accent
    readonly property color selInk: solidSel ? t.cSelText : t.onAccent
    readonly property color hoverFill: c.mono ? t.cHover : (t.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.045))

    readonly property int count: view.count
    function focusList() { view.forceActiveFocus() }
    function openAt(i) {
        if (i < 0 || i >= view.count) return
        view.currentIndex = i
        view.positionViewAtIndex(i, ListView.Contain)
        const key = Mail.messages.get(i).key
        if (pane.host.draft) pane.host.closeCompose()
        Mail.open(key)
    }

    ListView {
        id: view
        anchors.fill: parent
        clip: true
        model: Mail.messages
        topMargin: 6; bottomMargin: 6
        spacing: 2
        boundsBehavior: Flickable.StopAtBounds
        currentIndex: -1
        focus: true
        keyNavigationEnabled: false
        Keys.onUpPressed: pane.host.run("previousMessage")
        Keys.onDownPressed: pane.host.run("nextMessage")
        Keys.onDeletePressed: pane.host.run("delete")
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Messages")

        delegate: Item {
            id: row
            required property int index
            required property string key
            required property string from
            required property string subject
            required property string snippet
            required property string when
            required property bool unread
            required property bool signed
            required property bool encrypted
            required property bool attachment
            required property bool msProtected
            required property bool draft
            readonly property bool on: key === Mail.currentKey && !pane.host.draft
            readonly property color ink: on ? pane.selInk : pane.c.text
            readonly property color faint: on ? pane.selInk : pane.c.muted
            width: view.width
            height: col.implicitHeight + 20
            Accessible.role: Accessible.ListItem
            Accessible.name: (unread ? qsTr("Unread, ") : "") + from + ", " + subject + ", " + when

            // Inset and rounded, as Files' rows
            Rectangle {
                x: 8; width: parent.width - 16; height: parent.height
                radius: pane.c.square ? 0 : 8
                color: row.on ? pane.selFill : (mouse.containsMouse ? pane.hoverFill : "transparent")
            }
            // Between two rows that aren't lit, a faint line
            Rectangle {
                visible: !row.on && row.index < view.count - 1 && Mail.messages.indexOf(Mail.currentKey) !== row.index + 1
                anchors.bottom: parent.bottom; anchors.bottomMargin: -1
                x: 20; width: parent.width - 40; height: 1
                color: pane.c.divider
                opacity: 0.7
            }

            Column {
                id: col
                x: 18; y: 10
                width: parent.width - 36
                spacing: 3
                Row {
                    width: parent.width
                    spacing: 6
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 7; height: 7
                        radius: pane.c.square ? 0 : 3.5
                        color: row.unread ? (row.on ? row.ink : (pane.c.mono ? pane.t.cText : pane.c.accent)) : "transparent"
                    }
                    Text {
                        width: parent.width - 13 - whenText.width - 6
                        text: row.from
                        elide: Text.ElideRight
                        color: row.ink
                        font.family: pane.t.font; font.pixelSize: Theme.fs(13)
                        font.weight: row.unread ? Font.DemiBold : Font.Normal
                    }
                    Text {
                        id: whenText
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.when
                        color: row.faint
                        font.family: pane.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                Row {
                    x: 13
                    width: parent.width - 13
                    spacing: 6
                    Text {
                        width: parent.width - badges.width - (badges.width > 0 ? 6 : 0)
                        text: row.subject
                        elide: Text.ElideRight
                        color: row.ink
                        font.family: pane.t.font; font.pixelSize: Theme.fs(13)
                        font.weight: row.unread ? Font.DemiBold : Font.Normal
                    }
                    Row {
                        id: badges
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 5
                        Repeater {
                            model: [row.signed ? "signed" : "", row.encrypted || row.msProtected ? "encrypted" : "", row.attachment ? "attachment" : ""].filter(b => b !== "")
                            delegate: PathIcon {
                                id: badge
                                required property string modelData
                                size: 13; lineWidth: 2
                                path: Icons.badge(modelData)
                                color: row.ink
                                Accessible.role: Accessible.Graphic
                                Accessible.name: modelData === "signed" ? qsTr("Signed") : (modelData === "attachment" ? qsTr("Attachment")
                                                                         : (row.msProtected ? qsTr("Protected by Microsoft") : qsTr("Encrypted")))
                                // (the row's pointer: the row takes the hover)
                                readonly property bool over: {
                                    if (!mouse.containsMouse) return false
                                    const p = badge.mapFromItem(mouse, mouse.mouseX, mouse.mouseY)
                                    return p.x >= -3 && p.y >= -3 && p.x <= width + 3 && p.y <= height + 3
                                }
                                HoverTip { target: badge; hovered: badge.over; text: badge.Accessible.name }
                            }
                        }
                    }
                }
                Text {
                    x: 13
                    width: parent.width - 13
                    text: row.snippet !== "" ? row.snippet
                          : (row.msProtected ? qsTr("Protected message: open it with the link inside")
                             : (row.encrypted ? qsTr("Encrypted message") : ""))
                    visible: text !== ""
                    elide: Text.ElideRight
                    font.italic: row.snippet === "" && (row.encrypted || row.msProtected)
                    color: row.faint
                    font.family: pane.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: (e) => {
                    view.forceActiveFocus()
                    if (e.button === Qt.RightButton) {
                        if (row.draft) return
                        pane.menuKey = row.key
                        const p = mapToItem(pane.host.menu, e.x, e.y)
                        const trash = Mail.inTrash(row.key)
                        pane.host.menu.openAt(p.x, p.y, [
                            { id: "markRead", label: row.unread ? qsTr("Mark as read") : qsTr("Mark as unread") },
                            { separator: true },
                            { id: "delete", label: trash ? qsTr("Delete for good…") : qsTr("Move to Trash"), shortcut: "Delete", danger: true }
                        ], false)
                        return
                    }
                    pane.openAt(row.index)
                }
            }
        }
    }
    ScrollBar { flickable: view; anchors.right: view.right; anchors.top: view.top; anchors.bottom: view.bottom }

    Connections {
        target: pane.host.menu
        enabled: pane.menuKey !== ""
        function onChosen(id) {
            const key = pane.menuKey
            pane.menuKey = ""
            // The row right-clicked, which needn't be the open one (Message › and Edit › act on the open one)
            if (id === "markRead") Mail.setRead(key, !Mail.isRead(key))
            else if (id === "delete") pane.host.deleteMessage(key)
        }
        function onClosed() { Qt.callLater(() => pane.menuKey = "") }
    }

    Column {
        visible: view.count === 0
        anchors.centerIn: parent
        width: parent.width - 60
        spacing: 6
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: Mail.accounts.length === 0 ? qsTr("No accounts yet")
                  : (Mail.search !== "" ? qsTr("Nothing matches “%1”").arg(Mail.search)
                     : (Mail.busy ? qsTr("Checking for mail…") : qsTr("No messages here")))
            color: pane.c.text
            font.family: pane.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Medium
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            visible: text !== ""
            text: Mail.accounts.length === 0 ? qsTr("Add a Google, Microsoft or other mail account to see your mail here.")
                  : (Mail.search !== "" ? qsTr("Search looks through the messages Mail has fetched: the newest 200 in each folder.") : "")
            color: pane.c.muted
            font.family: pane.t.font; font.pixelSize: Theme.fs(12)
        }
    }
}
