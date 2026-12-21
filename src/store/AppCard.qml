import QtQuick
import Zirah.Ui
import Zirah.Store

// An app on a card (Discover's "New and updated", a category, search): its
// icon, name, maker with the checked mark, what it is, the rating and size,
// and its labels. Opens the app's page.
Rectangle {
    id: card
    property var app: ({})
    signal open()
    readonly property var t: Theme.t
    readonly property var job: Store.jobs[app.id]
    height: 118
    radius: Look.ir
    color: hover.containsMouse && !Look.mono ? (Look.dark ? Qt.rgba(1, 1, 1, 0.08) : Look.cardSolid) : Look.card
    border.width: 1
    border.color: Look.cardBorder

    AppTile {
        id: icon
        x: 12; y: 12
        size: 40
        icon: card.app.icon || ""
        appId: card.app.id || ""
        name: card.app.name || ""
    }
    Column {
        anchors.left: icon.right; anchors.leftMargin: 10
        anchors.right: parent.right; anchors.rightMargin: 12
        y: 14
        spacing: 1
        Text {
            width: parent.width; elide: Text.ElideRight
            text: card.app.name || ""
            color: Theme.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        Row {
            spacing: 5
            width: parent.width
            Text {
                id: dev
                width: Math.min(implicitWidth, parent.width - 20)
                elide: Text.ElideRight
                text: card.app.developer || ""
                color: Theme.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
            }
            PathIcon {
                visible: !!card.app.checked
                anchors.verticalCenter: parent.verticalCenter
                path: Look.icons.checked; size: 12; lineWidth: 2.2; color: Look.accent
            }
        }
    }
    Text {
        x: 12; y: 60
        width: parent.width - 24
        text: card.app.summary || ""
        wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
        color: Theme.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1
    }
    Stars {
        x: 12; anchors.bottom: parent.bottom; anchors.bottomMargin: 10
        visible: !card.job
        rating: card.app.rating || ""
        after: card.app.installed ? qsTr("Installed") : (card.app.size && card.app.size !== "—" ? card.app.size : "")
    }
    ProgressLine {
        visible: !!card.job
        x: 12; anchors.bottom: parent.bottom; anchors.bottomMargin: 15
        width: parent.width - 24 - labels.width - 8
        value: card.job ? card.job.progress : 0
    }
    Row {
        id: labels
        anchors.right: parent.right; anchors.rightMargin: 10
        anchors.bottom: parent.bottom; anchors.bottomMargin: 8
        spacing: 5
        Label { visible: !!card.app.community; kind: "community"; fontSize: 10.5 }
        Label { visible: !!card.app.proprietary; kind: "prop"; fontSize: 10.5 }
    }
    MouseArea {
        id: hover
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: card.open()
    }
    Accessible.role: Accessible.Button
    Accessible.name: (app.name || "") + ", " + (app.summary || "")
}
