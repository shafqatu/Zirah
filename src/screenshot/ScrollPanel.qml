import QtQuick
import Zirah.Ui

// Scrolling capture's side panel: the joined picture growing as the person
// scrolls (newest at the bottom), how far it has got, and Scroll for me,
// Cancel and Done.
Item {
    id: panel
    readonly property var t: Theme.t
    readonly property var s: ScreenshotApp.scroll
    readonly property string state_: s.state || "start"
    width: 340
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Scrolling capture")

    function grouped(n) { return Number(n || 0).toLocaleString(Qt.locale(), "f", 0) }

    Glass { anchors.fill: parent; kind: "pop"; fill: Look.panel }
    MouseArea { anchors.fill: parent }

    Item {
        id: head
        x: 16; y: 16
        width: parent.width - 32
        height: 40
        Text {
            id: title
            text: qsTr("Scrolling capture")
            color: panel.t.text
            font.family: panel.t.font
            font.pixelSize: Theme.fs(15)
            font.weight: Font.DemiBold
        }
        Text {
            anchors.right: parent.right
            anchors.baseline: title.baseline
            text: (panel.s.screens || 0) === 1 ? qsTr("1 screen") : qsTr("%1 screens").arg(panel.s.screens || 0)
            color: panel.t.muted
            font.family: panel.t.font
            font.pixelSize: Theme.fs(12)
            font.features: { "tnum": 1 }
        }
        Text {
            y: title.height + 3
            text: qsTr("%1 × %2 so far").arg(panel.grouped(panel.s.width)).arg(panel.grouped(panel.s.height))
            color: panel.t.muted
            font.family: panel.t.font
            font.pixelSize: Theme.fs(12)
            font.features: { "tnum": 1 }
        }
    }

    Rectangle {
        id: box
        x: 16
        y: head.y + head.height + 12
        width: parent.width - 32
        height: Math.max(80, foot.y - 12 - y)
        radius: Look.irR
        color: Look.previewBg
        clip: true
        Image {
            id: picture
            anchors.horizontalCenter: parent.horizontalCenter
            width: 200
            fillMode: Image.PreserveAspectFit
            source: (panel.s.gen !== undefined && ScreenshotApp.phase === "scrolling") ? "image://shot/scroll?" + panel.s.gen : ""
            cache: false
            // Short pictures sit at the top; tall ones show their newest part
            y: Math.min(14, box.height - 14 - paintedHeight)
            Rectangle {
                anchors.fill: parent
                color: "transparent"
                border.width: 1
                border.color: Look.glass ? Qt.rgba(1, 1, 1, 0.25) : panel.t.divider
            }
            Pill {
                visible: panel.state_ === "joining"
                anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.margins: 6
                height: 20
                fontSize: 11
                bold: true
                text: qsTr("Joining…")
            }
        }
    }

    Column {
        id: foot
        x: 16
        width: parent.width - 32
        y: panel.height - 16 - height
        spacing: 12
        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            lineHeight: 1.3
            text: panel.state_ === "lost" ? qsTr("Zirah lost its place: scroll back up a little, to where it stopped joining.")
                : panel.state_ === "full" ? qsTr("That’s as tall as a picture can get. Press Done to keep it.")
                : panel.state_ === "end" ? qsTr("It stopped moving: that looks like the end. Press Done to keep it.")
                : qsTr("Each new screen is joined where it overlaps the last. A header that stays put is kept once, at the top.")
            color: panel.state_ === "lost" ? panel.t.text : panel.t.muted
            font.family: panel.t.font
            font.pixelSize: Theme.fs(12)
        }
        Item {
            width: parent.width
            height: 32
            FButton {
                height: 32; padding: 12
                text: panel.s.auto ? qsTr("Stop scrolling") : qsTr("Scroll for me")
                font.weight: Font.Normal
                onClicked: ScreenshotApp.setAutoScroll(!panel.s.auto)
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                FButton {
                    id: cancelButton
                    height: 32; padding: 12; text: qsTr("Cancel"); font.weight: Font.Normal; onClicked: ScreenshotApp.cancel()
                    HoverHandler { id: cancelHover }
                    HoverTip { target: cancelButton; hovered: cancelHover.hovered; text: cancelButton.text + " (Esc)" }
                }
                FButton {
                    id: doneButton
                    height: 32; padding: 16; text: qsTr("Done"); primary: true; onClicked: ScreenshotApp.finishScrolling()
                    HoverHandler { id: doneHover }
                    HoverTip { target: doneButton; hovered: doneHover.hovered; text: doneButton.text + " (Enter)" }
                }
            }
        }
    }
}
