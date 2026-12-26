import QtQuick
import Zirah.Ui
import Zirah.Passwords
import "Icons.js" as Icons

// The list of the group picked in the sidebar: a tile with the site's letter,
// the title and the user name (or why it's in Security, or when it was
// deleted), and in Codes the current code.
Item {
    id: list
    signal newClicked()
    property var commands: null        // the window's CommandList (the + button's tip)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    // As in Files: a solid band in the theme's selection colour, or the
    // accent where that is only a tint
    readonly property bool solidSel: Qt.color(t.cSelBg).a > 0.99
    readonly property color selFill: solidSel ? t.cSelBg : c.accent
    readonly property color selInk: solidSel ? t.cSelText : t.onAccent
    readonly property color hoverFill: c.mono ? t.cHover : (t.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.045))
    property alias view: rowsView

    readonly property string group: Passwords.group
    readonly property string title: ({ all: qsTr("All passwords"), passkeys: qsTr("Passkeys"), codes: qsTr("Codes"), notes: qsTr("Notes"),
                                       wifi: qsTr("Wi-Fi"), security: qsTr("Security"), deleted: qsTr("Recently deleted") })[group] || ""
    readonly property string note: ({
        codes: qsTr("Verification codes for two-step sign-in, made on this computer. Add one by pasting the setup key or the link a website shows."),
        security: qsTr("Checked on this computer only: passwords that are weak, easy to guess, or used on more than one website. Nothing is ever sent anywhere."),
        deleted: qsTr("Deleted passwords stay here for 30 days, then they are removed for good."),
        wifi: qsTr("Wi-Fi passwords aren’t in this list. Zirah keeps them with your saved networks, and Passwords doesn’t read those.")
    })[group] || ""
    // Passkeys are made on the site, in Firefox: nothing to add here.
    readonly property bool canAdd: group !== "deleted" && group !== "wifi" && group !== "passkeys"

    function move(step) {
        const rows = Passwords.rows
        if (!rows.length) return
        let i = rows.findIndex(r => r.id === Passwords.selectedId)
        i = Math.max(0, Math.min(rows.length - 1, i + step))
        Passwords.selectedId = rows[i].id
        rowsView.positionViewAtIndex(i, ListView.Contain)
    }

    Item {
        id: header
        width: parent.width; height: 54
        Row {
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: list.title
                color: list.c.text
                font.family: list.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            // How many, as a pill
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                visible: Passwords.listed
                width: countText.implicitWidth + 14; height: countText.implicitHeight + 4
                radius: list.c.square ? 0 : height / 2
                color: list.c.mono ? "transparent" : list.c.segBg
                border.width: list.c.mono || list.t.bevel ? 1 : 0
                border.color: list.c.mono ? list.t.cText : list.c.divider
                Text {
                    id: countText
                    anchors.centerIn: parent
                    text: Passwords.rows.length
                    color: list.c.muted
                    font.family: list.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                }
            }
        }
        PushButton {
            id: addButton
            visible: list.canAdd
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            implicitWidth: 30; implicitHeight: 30
            padding: 0
            Accessible.name: list.group === "notes" ? qsTr("New note") : qsTr("New password")
            property string command: "newItem"
            onClicked: list.newClicked()
            PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.2; path: Icons.plus; color: list.c.sText }
            HoverHandler { id: addHover }
            HoverTip { target: addButton; hovered: addHover.hovered; commands: list.commands; command: addButton.command; text: addButton.Accessible.name }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: list.c.divider }
    }

    Text {
        id: noteText
        visible: list.note !== ""
        anchors.top: header.bottom
        width: parent.width
        leftPadding: 16; rightPadding: 16; topPadding: 10; bottomPadding: 10
        wrapMode: Text.Wrap
        text: list.note
        color: list.c.muted
        font.family: list.t.font; font.pixelSize: Theme.fs(12)
        lineHeight: 1.15
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: list.c.divider }
    }

    ListView {
        id: rowsView
        anchors.top: noteText.visible ? noteText.bottom : header.bottom
        anchors.bottom: footNote.visible ? footNote.top : parent.bottom
        width: parent.width
        clip: true
        topMargin: 6; bottomMargin: 6
        spacing: 2
        boundsBehavior: Flickable.StopAtBounds
        model: Passwords.rows
        activeFocusOnTab: true
        Accessible.role: Accessible.List
        Accessible.name: list.title
        Keys.onUpPressed: list.move(-1)
        Keys.onDownPressed: list.move(1)
        Keys.onPressed: (e) => {
            if (e.key === Qt.Key_Home) { list.move(-100000); e.accepted = true }
            else if (e.key === Qt.Key_End) { list.move(100000); e.accepted = true }
        }
        delegate: Item {
            id: row
            required property var modelData
            required property int index
            readonly property bool on: modelData.id === Passwords.selectedId
            readonly property var code: Passwords.codes[modelData.id]
            width: rowsView.width
            height: 52
            Accessible.role: Accessible.ListItem
            Accessible.name: modelData.title + ", " + modelData.sub
            Accessible.selected: on
            // Inset and rounded, as Files' rows
            Rectangle {
                x: 8; width: parent.width - 16; height: parent.height
                radius: list.c.square ? 0 : 8
                color: row.on ? list.selFill : (rowMouse.containsMouse ? list.hoverFill : "transparent")
                border.width: row.on && rowsView.activeFocus && list.c.mono ? 1 : 0
                border.color: list.t.cText
            }
            SiteTile {
                id: rowTile
                x: 18; anchors.verticalCenter: parent.verticalCenter
                size: 32
                letter: row.modelData.letter
                tint: row.modelData.color
            }
            // A passkey: the key on the tile's corner
            Rectangle {
                visible: row.modelData.kind === "passkey"
                x: rowTile.x + rowTile.width - 12; y: rowTile.y + rowTile.height - 12
                width: 16; height: 16
                radius: list.c.square ? 0 : 8
                color: list.c.mono ? "#FFFFFF" : "#4F46E5"
                border.width: list.c.mono ? 1 : 1.5
                border.color: list.c.mono ? "#000000" : (list.t.dark ? "#1F1F23" : "#FFFFFF")
                PathIcon {
                    anchors.centerIn: parent
                    size: 10; lineWidth: 2.4
                    path: Icons.passkey
                    color: list.c.mono ? "#000000" : "#FFFFFF"
                }
            }
            Column {
                x: 60
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 18 - (codeText.visible ? codeText.width + 10 : 0) - (warnIcon.visible ? 26 : 0)
                       - (whenText.visible ? whenText.width + 10 : 0)
                spacing: 1
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: row.modelData.title
                    color: row.on ? list.selInk : list.c.text
                    font.family: list.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: row.modelData.sub
                    color: row.on ? list.selInk : list.c.muted
                    opacity: row.on ? 0.85 : 1
                    font.family: list.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Text {
                id: codeText
                visible: list.group === "codes" && row.modelData.hasCode
                anchors.right: warnIcon.visible ? warnIcon.left : parent.right
                anchors.rightMargin: warnIcon.visible ? 10 : 18
                anchors.verticalCenter: parent.verticalCenter
                text: row.code ? row.code.code : "··· ···"
                color: row.on ? list.selInk : list.c.text
                font.family: list.t.monoFont; font.pixelSize: Theme.fs(14); font.weight: Font.Medium
                Accessible.name: qsTr("Code %1").arg(text)
            }
            Text {
                id: whenText
                visible: (row.modelData.when || "") !== ""
                anchors.right: parent.right; anchors.rightMargin: 18
                anchors.verticalCenter: parent.verticalCenter
                text: row.modelData.when || ""
                color: row.on ? list.selInk : list.c.muted
                opacity: row.on ? 0.85 : 1
                font.family: list.t.font; font.pixelSize: Theme.fs(11.5)
            }
            PathIcon {
                id: warnIcon
                visible: row.modelData.warn
                anchors.right: parent.right; anchors.rightMargin: 18
                anchors.verticalCenter: parent.verticalCenter
                size: 16; lineWidth: 2
                path: Icons.warn
                color: row.on ? list.selInk : list.c.warn
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("Needs attention")
                // (the row takes the hover: the pointer over the sign)
                readonly property bool over: rowMouse.containsMouse && rowMouse.mouseX >= warnIcon.x - 4 && rowMouse.mouseX <= warnIcon.x + warnIcon.width + 4
                HoverTip { target: warnIcon; hovered: warnIcon.visible && warnIcon.over; text: warnIcon.Accessible.name }
            }
            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: { Passwords.selectedId = row.modelData.id; rowsView.forceActiveFocus() }
            }
        }
    }
    // Passkeys: where they come from
    Text {
        id: footNote
        visible: list.group === "passkeys"
        anchors.bottom: parent.bottom
        width: parent.width
        leftPadding: 16; rightPadding: 16; topPadding: 10; bottomPadding: 12
        wrapMode: Text.Wrap
        text: qsTr("Passkeys are made on the site, in Firefox. There’s nothing to type here.")
        color: list.c.muted
        font.family: list.t.font; font.pixelSize: Theme.fs(12)
        lineHeight: 1.15
        Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: list.c.divider }
    }
    ScrollBar {
        flickable: rowsView
        anchors.right: parent.right; anchors.rightMargin: 2
        anchors.top: rowsView.top; anchors.bottom: rowsView.bottom
    }

    // Empty
    Column {
        visible: Passwords.listed && Passwords.rows.length === 0 && list.group !== "wifi"
        anchors.top: rowsView.top; anchors.topMargin: 24
        x: 20; width: parent.width - 40
        spacing: 6
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            text: Passwords.search !== "" ? qsTr("Nothing matches “%1”.").arg(Passwords.search)
                  : ({ all: qsTr("No passwords yet"), passkeys: qsTr("No passkeys yet"), codes: qsTr("No verification codes yet"), notes: qsTr("No notes yet"),
                       wifi: qsTr("No Wi-Fi passwords yet"), security: qsTr("Nothing to fix"), deleted: qsTr("Nothing deleted") })[list.group] || ""
            color: list.c.text
            font.family: list.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            text: Passwords.search !== "" ? qsTr("Search looks at titles, websites and user names in this group.")
                  : ({ all: qsTr("Add one with +, or bring yours over with Import…"),
                       passkeys: qsTr("When a website offers a passkey in Firefox, Zirah asks whether to save it here."),
                       codes: qsTr("Edit a password and paste the setup key its website shows when you turn on two-step sign-in."),
                       notes: qsTr("Keep anything private here: it’s encrypted with your login password."),
                       security: qsTr("None of your passwords is weak or used on more than one website."),
                       deleted: qsTr("Deleted passwords wait here for 30 days.") })[list.group] || ""
            color: list.c.muted
            font.family: list.t.font; font.pixelSize: Theme.fs(12)
        }
    }
}
