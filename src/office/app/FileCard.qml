import QtQuick
import Zirah.Ui
import Zirah.Office

// A file on the home page: its first page (from the sealed reader), its
// name, when it changed, and where it came from when that's someone else.
Item {
    id: card
    property var file: ({})
    signal open()
    signal look()
    readonly property var t: Theme.t
    readonly property string kind: file.kind || "document"
    readonly property bool wide: kind === "slides" || kind === "sheet"
    width: 196; height: 236
    Accessible.role: Accessible.Button
    Accessible.name: (file.name || "") + (file.originText ? ", " + file.originText : "")

    Rectangle {
        anchors.fill: parent
        radius: Look.boxR + 2
        color: mouse.containsMouse ? Look.card : "transparent"
        border.width: mouse.containsMouse && !Look.mono ? 1 : (Look.mono && mouse.containsMouse ? 1 : 0)
        border.color: Look.cardBorder
    }
    // The first page, on a sheet of paper
    Item {
        id: paperArea
        x: 12; y: 10
        width: parent.width - 24; height: 150
        Rectangle {
            id: paper
            anchors.centerIn: parent
            width: card.wide ? parent.width : Math.round(parent.height * 0.72)
            height: card.wide ? Math.round(parent.width * 0.6) : parent.height
            color: "#FFFFFF"
            border.width: 1
            border.color: Look.mono ? "#000000" : (Look.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.12))
            Rectangle {
                z: -1
                anchors.fill: parent; anchors.topMargin: Look.classic || Look.mono ? 3 : 2; anchors.leftMargin: Look.classic || Look.mono ? 3 : 0
                anchors.rightMargin: Look.classic || Look.mono ? -3 : 0; anchors.bottomMargin: Look.classic || Look.mono ? -3 : -3
                color: Look.mono ? "#000000" : Qt.rgba(0, 0, 0, Look.dark ? 0.35 : 0.08)
            }
            Image {
                id: thumb
                anchors.fill: parent; anchors.margins: 1
                asynchronous: true
                fillMode: Image.PreserveAspectFit
                sourceSize: Qt.size(256, 256)
                source: card.file.path ? "image://officethumb/" + card.file.modified + "/" + encodeURIComponent(card.file.path) : ""
                smooth: true
            }
            // Until the reader answers, or when it can't: the kind's picture
            OfficeIcon { visible: thumb.status !== Image.Ready; anchors.centerIn: parent; kind: card.kind; size: 40; opacity: 0.7 }
        }
    }
    Row {
        x: 12; y: paperArea.y + paperArea.height + 10
        spacing: 7
        OfficeIcon { size: 18; kind: card.kind; anchors.top: parent.top; anchors.topMargin: 1 }
        Column {
            width: card.width - 24 - 25
            spacing: 2
            Text {
                width: parent.width
                text: card.file.name || ""
                maximumLineCount: 2; wrapMode: Text.Wrap; elide: Text.ElideRight
                color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
            Text {
                text: card.file.modified ? Office.when(card.file.modified) : ""
                color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11)
            }
            Rectangle {
                visible: (card.file.origin || "") !== ""
                width: originText.implicitWidth + 16; height: 18
                radius: Look.square ? 0 : 9
                color: Look.mono ? "#FFFFFF" : Look.tone("warn").soft
                border.width: Look.mono ? 1 : 0
                Row {
                    anchors.centerIn: parent; spacing: 4
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 10; lineWidth: 2.4; color: Look.tone("warn").ink
                               path: Look.icons[card.file.origin === "mail" ? "mail" : card.file.origin === "drive" ? "drive" : "download"] }
                    Text { id: originText; text: card.file.originText || ""; color: Look.tone("warn").ink; font.family: card.t.font; font.pixelSize: Theme.fs(10.5) }
                }
            }
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: (m) => { if (m.button === Qt.RightButton) card.look(); else card.open() }
    }
}
