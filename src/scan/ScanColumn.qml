import QtQuick
import Zirah.Ui
import "Icons.js" as Icons

// Zirah Scan's left column, under the app's name: this scan's pages as they
// come in, each with its number and where it came from (the glass, the feeder
// or a phone), ticked once saved. Click one to pick it (Turn, Delete); double-
// click for every page, big.
Item {
    id: col
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var scan: win.scan

    function sourceIcon(s) { return s === "phone" ? Icons.phone : s === "glass" ? Icons.glass : Icons.feeder }
    function sourceName(s) { return s === "phone" ? qsTr("From the phone") : s === "glass" ? qsTr("From the glass") : qsTr("From the feeder") }

    Column {
        id: head
        x: 12; y: 14
        width: parent.width - 24
        spacing: 2
        Text {
            text: qsTr("This scan")
            color: col.t.sideText; font.family: col.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        Text {
            text: col.scan.saved !== null && col.scan.stage === "saved" ? qsTr("Saved · %1").arg(col.win.pagesText(ScanSession.count))
                : ScanSession.count === 0 ? qsTr("No pages yet")
                : col.win.readerMode ? (ScanSession.count === 1 ? qsTr("1 page to put in") : qsTr("%1 pages to put in").arg(ScanSession.count))
                : Scanner.state === "scanning" ? (ScanSession.count === 1 ? qsTr("1 page so far") : qsTr("%1 pages so far").arg(ScanSession.count))
                : col.win.pagesText(ScanSession.count)
            width: parent.width
            wrapMode: Text.Wrap      // (longer in most languages than in English)
            color: col.c.muted; font.family: col.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    ListView {
        id: list
        anchors.top: head.bottom; anchors.topMargin: 10
        anchors.bottom: parent.bottom; anchors.bottomMargin: 10
        width: parent.width
        clip: true
        spacing: 10
        model: ScanSession
        currentIndex: col.scan.picked
        Accessible.role: Accessible.List
        Accessible.name: qsTr("This scan’s pages")
        delegate: Item {
            id: cell
            required property int index
            required property string url
            required property string source
            required property int pictureWidth
            required property int pictureHeight
            required property int number
            readonly property bool on: col.scan.picked === index
            readonly property bool done: col.scan.saved !== null && col.scan.stage === "saved"
            width: list.width
            height: thumb.height + 24
            Rectangle {
                id: thumb
                anchors.horizontalCenter: parent.horizontalCenter
                readonly property real k: Math.min(96 / Math.max(1, cell.pictureWidth), 112 / Math.max(1, cell.pictureHeight))
                width: Math.max(20, cell.pictureWidth * k); height: Math.max(20, cell.pictureHeight * k)
                color: "#FFFFFF"
                border.width: cell.on ? 2 : 1
                border.color: cell.on ? col.c.accent : (col.c.mono ? "#000000" : Qt.rgba(0.06, 0.09, 0.16, 0.12))
                Image {
                    anchors.fill: parent; anchors.margins: cell.on ? 2 : 1
                    source: cell.url
                    asynchronous: true
                    fillMode: Image.PreserveAspectFit
                    sourceSize.width: 200
                }
                // Saved: a tick on each page
                Rectangle {
                    visible: cell.done
                    anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: -5
                    width: 18; height: 18; radius: 9
                    color: col.c.mono ? "#000000" : col.c.ok
                    border.width: 2; border.color: "#FFFFFF"
                    PathIcon { anchors.centerIn: parent; size: 10; lineWidth: Icons.stroke(size); path: Icons.check; color: "#FFFFFF" }
                }
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: thumb.bottom; anchors.topMargin: 4
                spacing: 5
                Rectangle {
                    width: numText.implicitWidth + 12; height: 16; radius: 8
                    color: cell.on ? col.c.accent : "transparent"
                    Text {
                        id: numText
                        anchors.centerIn: parent
                        text: cell.number
                        color: cell.on ? "#FFFFFF" : col.t.sideText
                        font.family: col.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                PathIcon {
                    id: sourceMark
                    anchors.verticalCenter: parent.verticalCenter
                    size: 13; lineWidth: Icons.stroke(size)
                    path: col.sourceIcon(cell.source)
                    color: col.c.muted
                    Accessible.name: col.sourceName(cell.source)
                    HoverHandler { id: sourceHover }
                    HoverTip { target: sourceMark; hovered: sourceHover.hovered; text: sourceMark.Accessible.name }
                }
            }
            MouseArea {
                anchors.fill: parent
                onClicked: col.scan.picked = col.scan.picked === cell.index ? -1 : cell.index
                onDoubleClicked: { col.scan.picked = cell.index; col.scan.stage = "table" }
            }
        }
        footer: Item {
            width: list.width
            height: col.scan.stage === "glass" || col.scan.stage === "feeder" ? 84 : 0
            visible: height > 0
            Rectangle {
                anchors.centerIn: parent
                width: 96; height: 70
                color: "transparent"
                radius: col.c.radius
                border.width: 1
                border.color: col.c.divider
                Text {
                    anchors.fill: parent; anchors.margins: 6
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                    wrapMode: Text.Wrap
                    text: qsTr("The next page comes here")
                    color: col.c.muted; font.family: col.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
    }
}
