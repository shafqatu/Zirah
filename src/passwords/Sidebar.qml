import QtQuick
import Zirah.Ui
import Zirah.Passwords
import "Icons.js" as Icons

// The sidebar, on its floating panel (the Panel paints it): Passwords' name,
// search, the groups as tiles with their counts, and the lock: how long
// Passwords stays open, with Import…, Export… and Lock.
Item {
    id: side
    signal command(string id)          // import, export, lock and the groups (Main.qml's run)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool locked: !Passwords.unlocked
    property alias searchField: searchInput

    Column {
        id: top
        x: 14; y: 14
        width: parent.width - 28
        spacing: 12

        // Who this is, as USB Maker's sidebar names itself
        Row {
            width: parent.width
            spacing: 10
            Item {
                anchors.verticalCenter: parent.verticalCenter
                width: 36; height: 36
                FxIcon { id: mark; anchors.fill: parent; size: 36; iconId: "passwords" }
                IconTile { visible: !mark.available; anchors.fill: parent; size: 36; path: Icons.key; fg: "#4F46E5"; bg: "#E0E7FF" }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text {
                    text: qsTr("Passwords")
                    color: side.t.sideText
                    font.family: side.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Text {
                    text: qsTr("Kept on this computer")
                    color: side.t.sideMuted
                    font.family: side.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }

        // Search
        Rectangle {
            width: parent.width; height: 32
            radius: side.c.fieldRadius
            color: side.c.fieldBg
            border.width: searchInput.activeFocus && !side.c.square ? 2 : 1
            border.color: searchInput.activeFocus ? side.c.accent : side.c.fieldBorder
            opacity: side.locked ? 0.6 : 1
            PathIcon {
                x: 9; anchors.verticalCenter: parent.verticalCenter
                size: 14; lineWidth: 2.2
                path: Icons.search
                color: side.c.muted
            }
            TextInput {
                id: searchInput
                x: 29; width: parent.width - x - (clearSearch.visible ? 26 : 8); height: parent.height
                verticalAlignment: TextInput.AlignVCenter
                clip: true
                enabled: !side.locked
                color: side.c.fieldText
                selectionColor: side.c.accent; selectedTextColor: "#FFFFFF"
                font.family: side.t.font; font.pixelSize: Theme.fs(13)
                Accessible.role: Accessible.EditableText
                Accessible.name: qsTr("Search")
                onTextChanged: searchDelay.restart()
                Keys.onEscapePressed: text = ""
                Keys.onDownPressed: side.downFromSearch()
                Text {
                    anchors.fill: parent
                    verticalAlignment: Text.AlignVCenter
                    visible: searchInput.text === "" && !searchInput.preeditText
                    elide: Text.ElideRight   // (a hint that doesn't fit is cut short inside its box)
                    text: qsTr("Search")
                    color: side.c.muted
                    opacity: 0.85
                    font: searchInput.font
                }
            }
            Timer { id: searchDelay; interval: 150; onTriggered: Passwords.search = searchInput.text.trim() }
            Item {
                id: clearSearch
                visible: searchInput.text !== ""
                anchors.right: parent.right; anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                width: 22; height: 22
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Clear search")
                PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.4; path: "M6 6l12 12 M18 6L6 18"; color: side.c.muted }
                MouseArea { id: clearMouse; anchors.fill: parent; hoverEnabled: true; onClicked: searchInput.text = "" }
                HoverTip { target: clearSearch; hovered: clearMouse.containsMouse; text: clearSearch.Accessible.name }
            }
        }

        // The groups
        Grid {
            id: grid
            columns: 2
            spacing: 8
            readonly property real tileWidth: (parent.width - spacing) / 2
            Repeater {
                model: Icons.groups
                delegate: Rectangle {
                    id: tile
                    required property var modelData
                    readonly property bool on: Passwords.group === modelData.id && !side.locked
                    readonly property string command: modelData.id
                    readonly property color ink: on ? side.t.selText : side.t.cText
                    width: grid.tileWidth
                    height: tileColumn.implicitHeight + 20
                    radius: side.c.radius
                    readonly property color flat: on ? side.t.selBg : side.c.card
                    gradient: Gradient {
                        GradientStop { position: 0; color: tile.on && side.t.selGrad.length === 2 ? side.t.selGrad[0] : tile.flat }
                        GradientStop { position: 1; color: tile.on && side.t.selGrad.length === 2 ? side.t.selGrad[1] : tile.flat }
                    }
                    border.width: on ? 2 : 1
                    border.color: on ? side.c.accent : side.c.cardBorder
                    opacity: side.locked ? 0.75 : 1
                    activeFocusOnTab: !side.locked
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.label + (side.locked ? "" : ", " + (Passwords.counts[modelData.id] || 0))
                    Accessible.checked: on
                    Keys.onReturnPressed: tileMouse.clicked(null)
                    Keys.onSpacePressed: tileMouse.clicked(null)
                    Rectangle {
                        anchors.fill: parent; radius: parent.radius
                        color: tileMouse.containsMouse && !tile.on && !side.locked ? side.c.hover : "transparent"
                    }
                    Rectangle {   // keyboard focus
                        visible: tile.activeFocus
                        anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3
                        color: "transparent"; border.width: 2; border.color: side.c.accent
                    }
                    Column {
                        id: tileColumn
                        x: 10; y: 10
                        width: parent.width - 20
                        spacing: 8
                        Item {
                            width: parent.width; height: 28
                            Rectangle {
                                width: 28; height: 28
                                radius: side.c.square ? 0 : 14
                                // Mono: a black dot, white on the black of a picked tile
                                color: side.c.mono ? (tile.on ? Theme.t.cBg : Theme.t.cText) : tile.modelData.color
                                PathIcon {
                                    anchors.centerIn: parent
                                    size: 16; lineWidth: 2
                                    path: tile.modelData.icon
                                    color: side.c.mono ? (tile.on ? Theme.t.cText : Theme.t.cBg) : "#FFFFFF"
                                }
                            }
                            Text {
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                visible: !side.locked
                                text: Passwords.counts[tile.modelData.id] !== undefined ? Passwords.counts[tile.modelData.id] : ""
                                color: tile.ink
                                font.family: side.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
                            }
                        }
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: qsTranslate("Groups", tile.modelData.label)
                            color: tile.ink
                            font.family: side.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        }
                    }
                    MouseArea {
                        id: tileMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: !side.locked
                        onClicked: side.command(tile.modelData.id)
                    }
                }
            }
        }
    }

    // The lock
    Rectangle {
        id: lockCard
        x: 14
        anchors.bottom: parent.bottom; anchors.bottomMargin: 14
        width: parent.width - 28
        height: lockColumn.implicitHeight + 20
        radius: side.c.radius
        color: side.c.card
        border.width: 1; border.color: side.c.cardBorder
        readonly property int minutes: Math.ceil(Passwords.graceSeconds / 60)
        // In a window too short for it all under the groups (a small screen at 150 %), the
        // card keeps its line and buttons and leaves out the words under the line
        readonly property real fullHeight: lockLine.implicitHeight + lockWords.implicitHeight + 28 + 2 * lockColumn.spacing + 20
        readonly property bool cramped: side.height - 14 - fullHeight < top.y + top.height + 10
        Column {
            id: lockColumn
            x: 10; y: 10
            width: parent.width - 20
            spacing: 6
            Row {
                id: lockLine
                spacing: 8
                PathIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 16; lineWidth: 2
                    path: side.locked ? Icons.lock : Icons.open
                    color: side.locked ? (side.c.mono ? Theme.t.cText : side.c.muted) : side.c.ok
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: lockColumn.width - 24
                    wrapMode: Text.Wrap
                    text: side.locked ? qsTr("Locked")
                          : Passwords.graceSeconds < 60 ? qsTr("Unlocked for less than a minute")
                          : lockCard.minutes === 1 ? qsTr("Unlocked for 1 more minute")
                          : qsTr("Unlocked for %1 more minutes").arg(lockCard.minutes)
                    color: side.c.text
                    font.family: side.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                }
            }
            Text {
                id: lockWords
                visible: !lockCard.cramped
                width: parent.width
                wrapMode: Text.Wrap
                text: side.locked ? qsTr("Type your login password to open Passwords.")
                                  : qsTr("After that, showing or filling a password asks for your login password again.")
                color: side.c.muted
                font.family: side.t.font; font.pixelSize: Theme.fs(12)
                lineHeight: 1.15
            }
            Item {
                width: parent.width; height: 26 + 2
                Row {
                    y: 2
                    spacing: 6
                    PushButton { property string command: "import"; text: qsTr("Import…"); fontSize: 12; padding: 10; implicitHeight: 26; onClicked: side.command(command) }
                    PushButton { property string command: "export"; text: qsTr("Export…"); fontSize: 12; padding: 10; implicitHeight: 26; onClicked: side.command(command) }
                }
                PushButton {
                    id: lockButton
                    y: 2
                    visible: !side.locked
                    anchors.right: parent.right
                    property string command: "lock"
                    text: qsTr("Lock"); fontSize: 12; padding: 10; implicitHeight: 26
                    onClicked: side.command(command)
                    // (its key: Ctrl+L)
                    HoverHandler { id: lockHover }
                    HoverTip { target: lockButton; hovered: lockHover.hovered; command: lockButton.command; text: lockButton.text }
                }
            }
        }
    }

    signal downFromSearch()
}
