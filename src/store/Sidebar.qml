import QtQuick
import Zirah.Ui
import Zirah.Store

// The sidebar, as on the board: the store, a search, Discover, the
// categories, what is on this computer, Settings, and a card saying where
// apps come from (checked publishers on, community apps on or off) and the
// space they take.
Item {
    id: side
    property string current: "discover"
    signal picked(string page)
    signal searched(string text)
    function focusSearch() { search.input.forceActiveFocus() }
    readonly property var t: Theme.t

    readonly property var items: {
        const c = Store.counts
        const list = [{ page: "discover", label: qsTr("Discover"), icon: "sparkle", hue: "#2563EB" }, { head: qsTr("Categories") }]
        for (const s of Store.sections) list.push({ page: s.key, label: s.label, icon: s.icon, hue: s.hue })
        list.push({ head: qsTr("On this computer") })
        list.push({ page: "installed", label: qsTr("Installed"), icon: "apps", hue: "#16A34A", count: c.installed || "" })
        list.push({ page: "updates", label: qsTr("Updates"), icon: "refresh", hue: "#059669", count: c.updates || "", hot: (c.updates || 0) > 0 })
        return list
    }

    // The list and Settings, scrolling in a window too short for them (a small
    // screen at 150 %: 960 × 566 between the top bar and the bottom)
    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: Math.max(height, settingsRow.y + settingsRow.height + 10)
        clip: contentHeight > height + 0.5
        interactive: contentHeight > height + 0.5
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: topCol
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.margins: 10
            spacing: 1

            Row {
                spacing: 11
                leftPadding: 6; topPadding: 6; bottomPadding: 10
                FxIcon { iconId: "store"; size: 40; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Text { text: qsTr("Zirah Store"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                    Text { text: qsTr("Apps, each in its own walls"); color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
            Field {
                id: search
                width: parent.width - 4
                x: 2
                placeholder: qsTr("Search apps")
                onEdited: side.searched(text)
                onAccepted: side.searched(text)
            }
            Item { width: 1; height: 6 }

            Repeater {
                model: side.items
                delegate: Item {
                    id: slot
                    required property var modelData
                    width: topCol.width
                    height: modelData.head !== undefined ? 26 : 30
                    SideRow {
                        anchors.fill: parent
                        entry: slot.modelData
                        on: !!slot.modelData.page && slot.modelData.page === side.current
                        onClicked: { search.text = ""; side.picked(slot.modelData.page) }
                    }
                }
            }
        }

        // Settings sits above the card, or right under the list in a short window
        SideRow {
            id: settingsRow
            anchors.left: parent.left; anchors.right: parent.right
            anchors.leftMargin: 10; anchors.rightMargin: 10
            y: Math.max(topCol.y + topCol.height + 6, card.y - 8 - height)
            entry: ({ page: "settings", label: qsTr("Settings"), icon: "gear", plain: true })
            on: side.current === "settings"
            onClicked: side.picked("settings")
        }
    }
    ScrollBar {
        flickable: flick
        anchors.right: parent.right; anchors.rightMargin: 1
        anchors.top: parent.top; anchors.topMargin: 6; anchors.bottom: parent.bottom; anchors.bottomMargin: 6
    }

    // Where apps come from, and the space they take
    Rectangle {
        id: card
        // (where apps come from is in Settings too: in a window too short for it, it waits)
        visible: y >= topCol.y + topCol.height + 6 + settingsRow.height + 8
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.margins: 12
        height: cardCol.implicitHeight + 20
        radius: Look.ir
        color: Look.dark ? Qt.rgba(1, 1, 1, 0.06) : (Look.mono ? "#FFFFFF" : (Look.classic ? Look.card : Qt.rgba(1, 1, 1, 0.62)))
        border.width: 1
        border.color: Look.cardBorder
        Column {
            id: cardCol
            x: 12; y: 10
            width: parent.width - 24
            spacing: 7
            Row {
                width: parent.width
                spacing: 8
                PathIcon { path: Look.icons.checked; size: 15; lineWidth: 2.2; color: Look.mono ? Look.ink : Look.accent; anchors.verticalCenter: parent.verticalCenter }
                Text { width: parent.width - 23 - onText.implicitWidth - 8; text: qsTr("Checked publishers"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; elide: Text.ElideRight }
                Text { id: onText; text: qsTr("On"); color: Look.tone("ok").ink; font.family: side.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
            }
            Row {
                width: parent.width
                spacing: 8
                PathIcon { path: Look.icons.people; size: 15; lineWidth: 2.2; color: side.t.sideMuted; anchors.verticalCenter: parent.verticalCenter }
                Text { width: parent.width - 23 - commText.implicitWidth - 8; text: qsTr("Community apps"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(11.5); elide: Text.ElideRight }
                Text {
                    id: commText
                    text: Store.communityOn ? qsTr("On") : qsTr("Off")
                    color: Store.communityOn ? Look.tone("warn").ink : side.t.sideMuted
                    font.family: side.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: Store.diskBytes > 0 ? qsTr("From Flathub · %1 here, for every account").arg(Store.niceSize(Store.diskBytes))
                                          : qsTr("From Flathub · for every account")
                color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11); lineHeight: 1.15
            }
        }
    }
}
