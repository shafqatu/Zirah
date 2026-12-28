import QtQuick
import Zirah.Ui
import Zirah.Store

// A category, or what a search found: the apps as cards, best liked first.
Item {
    id: page
    property string sectionKey: ""
    property string query: ""
    readonly property var t: Theme.t
    readonly property var info: sectionKey !== "" ? Store.sectionInfo(sectionKey) : ({})
    readonly property var apps: Store.revision < 0 ? [] : (sectionKey !== "" ? Store.section(sectionKey) : Store.search(query))

    Item {
        id: head
        x: 22; y: 18
        width: parent.width - 44; height: 46
        Rectangle {
            id: headIcon
            visible: page.sectionKey !== ""
            width: 38; height: 38
            anchors.verticalCenter: parent.verticalCenter
            radius: Look.square ? 0 : 9
            readonly property var wash: Look.heroOf(page.info.hue || "#64748B")
            color: Look.mono ? "transparent" : wash.a
            border.width: 1; border.color: Look.mono ? Look.ink : wash.border
            PathIcon { anchors.centerIn: parent; path: Look.icons[page.info.icon || "apps"]; size: 20; lineWidth: 2.1; color: Look.mono ? Look.ink : headIcon.wash.ink }
        }
        Column {
            anchors.left: headIcon.visible ? headIcon.right : parent.left; anchors.leftMargin: headIcon.visible ? 12 : 0
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                text: page.sectionKey !== "" ? (page.info.label || "") : qsTr("Search: “%1”").arg(page.query)
                color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
            }
            Text {
                text: page.apps.length === 0 ? (page.sectionKey !== "" ? qsTr("Nothing here yet.") : qsTr("No app matches. Try another word, or its maker’s name."))
                      : (page.apps.length === 1 ? qsTr("1 app") : qsTr("%1 apps").arg(page.apps.length)) + (Store.communityOn ? "" : qsTr(" from checked publishers")) + (Store.showReviews ? qsTr(" · best liked first") : "")
                color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }

    // Work: Zirah Office is already here (the board "Office apps in Zirah
    // Store": the store says so before listing other office apps)
    Rectangle {
        id: officeNote
        visible: page.sectionKey === "work"
        anchors.left: parent.left; anchors.leftMargin: 22
        anchors.right: parent.right; anchors.rightMargin: 22
        anchors.top: head.bottom; anchors.topMargin: 12
        height: visible ? 62 : 0
        radius: Look.square ? 0 : 10
        readonly property var wash: Look.heroOf("#1D4ED8")
        color: Look.mono ? "transparent" : wash.a
        border.width: 1; border.color: Look.mono ? Look.ink : wash.border
        FxIcon { id: officeIcon; x: 14; anchors.verticalCenter: parent.verticalCenter; size: 36; iconId: "office" }
        Column {
            anchors.left: officeIcon.right; anchors.leftMargin: 12
            anchors.right: officeOpen.left; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text { text: qsTr("Zirah Office is already here"); color: Look.mono ? Look.ink : officeNote.wash.ink; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Text {
                width: parent.width; elide: Text.ElideRight
                text: qsTr("It edits with Zirah’s own walled LibreOffice (no internet, no macros). You only need a store app for something it can’t do.")
                color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        PushButton {
            id: officeOpen
            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Open Zirah Office")
            property string command: "openOffice"
            onClicked: win.run("openOffice")
        }
    }

    GridView {
        id: grid
        anchors.left: parent.left; anchors.leftMargin: 22
        anchors.right: parent.right; anchors.rightMargin: 12
        anchors.top: officeNote.visible ? officeNote.bottom : head.bottom; anchors.topMargin: 12
        anchors.bottom: parent.bottom
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cellWidth: Math.floor(width / 3)
        cellHeight: 128
        model: page.apps
        // Games: Steam, the launchers and the cloud above the games (the Gaming board)
        header: page.sectionKey !== "play" ? null : gamesHead
        delegate: Item {
            required property var modelData
            width: grid.cellWidth; height: grid.cellHeight
            AppCard {
                width: parent.width - 10; height: 118
                app: parent.modelData
                onOpen: win.openApp(parent.modelData.id)
            }
        }
        footer: Item { width: 1; height: 16 }
    }
    ScrollBar { flickable: grid; anchors.right: parent.right; anchors.top: grid.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }

    Component {
        id: gamesHead
        Item {
            width: grid.width; height: games.implicitHeight + 14
            GamesHero {
                id: games
                width: parent.width - 10
                onGetSteam: steamSheet.show()
            }
        }
    }
    GetSteamSheet { id: steamSheet; anchors.fill: parent; z: 70 }
}
