import QtQuick
import Zirah.Ui
import Zirah.Contacts

// The sidebar, as on the board: the app and how many people, New contact,
// search, All people and Favourites, each account's address books under its
// address, the ones kept only here, and the smart groups. At the bottom, a
// card when the same person seems to be here twice.
Item {
    id: side
    property string current: "all"
    property var books: []
    property var accounts: []
    property var counts: ({})
    property string status: ""
    property int pairs: 0
    property alias searchText: search.text
    signal picked(string book)
    signal newContact()
    signal searched(string text)
    signal duplicates()
    readonly property var t: Theme.t
    function focusSearch() { search.forceActiveFocus(); search.selectAll() }

    readonly property var items: {
        const out = [{ book: "all", label: qsTr("All people"), icon: "people", count: counts.all ?? 0 },
                     { book: "favourites", label: qsTr("Favourites"), icon: "star", count: counts.favourites ?? 0 }]
        let group = ""
        const per = counts.books || {}
        // Accounts in the order Control Panel › Accounts lists them, this computer's last
        const order = (id) => { const i = accounts.findIndex(a => a.id === id); return id === "local" ? 9999 : (i < 0 ? 999 : i) }
        const list = books.slice().sort((a, b) => order(a.group) - order(b.group) || a.name.localeCompare(b.name))
        for (const b of list) {
            if (b.group !== group) {
                group = b.group
                out.push({ head: b.group === "local" ? qsTr("On this computer") : b.groupWords })
            }
            out.push({ book: b.id, label: b.name, path: Look.bookIcon(b), count: per[b.id] ?? b.count ?? 0 })
        }
        out.push({ head: qsTr("Smart groups") })
        out.push({ book: "birthdays", label: qsTr("Birthdays this month"), icon: "cake", count: counts.birthdays ?? 0 })
        out.push({ book: "encrypted", label: qsTr("Can get encrypted mail"), icon: "lock", count: counts.encrypted ?? 0 })
        out.push({ book: "noemail", label: qsTr("No email address"), icon: "hidden", count: counts.noemail ?? 0 })
        return out
    }

    Flickable {
        id: flick
        anchors.left: parent.left; anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: dupCard.visible ? dupCard.top : parent.bottom
        anchors.bottomMargin: dupCard.visible ? 8 : 0
        contentHeight: col.implicitHeight + 12
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: col
            x: 10; y: 10
            width: flick.width - 20
            spacing: 1

            Row {
                spacing: 10
                leftPadding: 4; topPadding: 4; bottomPadding: 10
                Item {
                    width: 38; height: 38
                    anchors.verticalCenter: parent.verticalCenter
                    FxIcon { id: appIcon; anchors.fill: parent; iconId: "contacts"; size: 38 }
                    Rectangle {
                        visible: !appIcon.available
                        anchors.fill: parent
                        radius: Look.square ? 0 : 9
                        color: Look.mono ? Look.paper : (Look.dark ? "#92400E" : "#F59E0B")
                        border.width: Look.mono || Look.classic ? 1 : 0; border.color: Look.cardBorder
                        PathIcon { anchors.centerIn: parent; size: 22; lineWidth: 2; path: Look.icons.person; color: Look.mono ? Look.ink : "#FFFFFF" }
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Text { text: qsTr("Contacts"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                    Text {
                        text: side.status
                        color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11)
                        width: col.width - 60; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                    }
                }
            }
            IconBtn {
                width: parent.width - 4; x: 2
                height: 32
                primary: true
                icon: "plus"
                text: qsTr("New contact")
                command: "newContact"
                keyTip: true
                fontSize: 12.5
                onClicked: side.newContact()
            }
            Item { width: 1; height: 6 }
            Rectangle {
                width: parent.width - 4; x: 2; height: 28
                radius: Theme.c.fieldRadius
                color: Theme.c.fieldBg
                border.width: search.activeFocus && !Theme.c.square ? 2 : 1
                border.color: search.activeFocus ? Theme.c.accent : Theme.c.fieldBorder
                PathIcon { x: 9; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: Look.icons.search; color: Theme.c.muted }
                TextInput {
                    id: search
                    anchors.left: parent.left; anchors.leftMargin: 30
                    anchors.right: clear.left; anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    clip: true
                    color: Theme.c.fieldText
                    selectionColor: Theme.c.accent; selectedTextColor: "#FFFFFF"
                    font.family: side.t.font; font.pixelSize: Theme.fs(12)
                    Accessible.name: qsTr("Search people")
                    onTextChanged: searchDelay.restart()
                    Keys.onEscapePressed: text = ""
                }
                Text {
                    anchors.left: search.left; anchors.verticalCenter: parent.verticalCenter
                    visible: search.text === "" && !search.activeFocus
                    width: search.width; elide: Text.ElideRight   // (a hint that doesn't fit is cut short inside its box)
                    text: qsTr("Search people")
                    color: Theme.c.muted; font.family: side.t.font; font.pixelSize: Theme.fs(12)
                }
                Item {
                    id: clear
                    width: search.text === "" ? 0 : 22; height: parent.height
                    anchors.right: parent.right; anchors.rightMargin: 2
                    PathIcon { anchors.centerIn: parent; visible: search.text !== ""; size: 11; lineWidth: 2.4; path: Look.icons.x; color: Theme.c.muted }
                    MouseArea { id: clearMouse; anchors.fill: parent; enabled: search.text !== ""; hoverEnabled: true; onClicked: search.text = "" }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Clear the search")
                    HoverTip { target: clear; hovered: clearMouse.containsMouse; text: qsTr("Clear the search") }
                }
                Timer { id: searchDelay; interval: 180; onTriggered: side.searched(search.text) }
            }
            Item { width: 1; height: 6 }

            Repeater {
                model: side.items
                delegate: Item {
                    id: slot
                    required property var modelData
                    readonly property bool head: modelData.head !== undefined
                    readonly property bool on: !head && modelData.book === side.current
                    width: col.width
                    height: head ? 26 : 28
                    Text {
                        visible: slot.head
                        x: 8; anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                        width: parent.width - 12
                        elide: Text.ElideRight
                        text: slot.modelData.head || ""
                        color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                    }
                    Rectangle {
                        visible: !slot.head
                        anchors.fill: parent
                        radius: Look.rowR
                        color: slot.on ? (Look.glass ? Qt.rgba(1, 1, 1, 0.16) : side.t.selBg) : (hover.containsMouse ? side.t.sideHover : "transparent")
                        PathIcon {
                            x: 9; anchors.verticalCenter: parent.verticalCenter
                            path: slot.modelData.path || Look.icons[slot.modelData.icon || "people"]
                            size: 15; lineWidth: 2
                            color: slot.on ? side.t.selText : side.t.sideText
                        }
                        Text {
                            anchors.left: parent.left; anchors.leftMargin: 33
                            anchors.right: countText.left; anchors.rightMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            text: slot.modelData.label || ""
                            elide: Text.ElideRight
                            color: slot.on ? side.t.selText : side.t.sideText
                            font.family: side.t.font; font.pixelSize: Theme.fs(12.5); font.weight: slot.on ? Font.DemiBold : Font.Normal
                        }
                        Text {
                            id: countText
                            anchors.right: parent.right; anchors.rightMargin: 9
                            anchors.verticalCenter: parent.verticalCenter
                            text: slot.modelData.count !== undefined ? String(slot.modelData.count) : ""
                            opacity: 0.8
                            color: slot.on ? side.t.selText : side.t.sideText
                            font.family: side.t.font; font.pixelSize: Theme.fs(11)
                        }
                        MouseArea {
                            id: hover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: side.picked(slot.modelData.book)
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: (slot.modelData.label || "") + ", " + (slot.modelData.count ?? 0)
                    }
                }
            }
        }
    }

    // The same person twice: a card that opens the Duplicates sheet
    Rectangle {
        id: dupCard
        visible: side.pairs > 0
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.margins: 10
        height: dupCol.implicitHeight + 18
        radius: Look.ir
        color: Look.mono ? Look.paper : (Look.dark ? Qt.rgba(1, 1, 1, 0.06) : (Look.classic ? Look.card : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05)))
        border.width: Look.mono || Look.classic ? 1 : 0
        border.color: Look.cardBorder
        Column {
            id: dupCol
            x: 11; y: 9
            width: parent.width - 22
            spacing: 3
            Row {
                spacing: 6
                PathIcon { size: 14; lineWidth: 2; path: Look.icons.dup; color: side.t.sideText; anchors.verticalCenter: parent.verticalCenter }
                Text { text: qsTr("The same person twice?"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: Look.plural(side.pairs, qsTr("1 pair to look at"), qsTr("%1 pairs to look at"))
                color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: side.duplicates() }
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("The same person twice? Look at them")
    }
}
