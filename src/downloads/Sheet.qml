import QtQuick
import Zirah.Ui

// A sheet that drops from under the title bar, over a dimmed window, as in
// the design's Add downloads and Settings.
Item {
    id: sheet
    property int sheetWidth: 680
    property string title: ""
    default property alias content: body.data
    signal dismissed()
    readonly property var t: Theme.t
    anchors.fill: parent
    visible: false
    Rectangle {
        anchors.fill: parent
        // (rounded at the bottom like the window, so the dimming stays inside it)
        bottomLeftRadius: sheet.t.appRadius; bottomRightRadius: sheet.t.appRadius
        color: sheet.t.dark ? Qt.rgba(0, 0, 0, 0.45) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.28)
        MouseArea { anchors.fill: parent; onClicked: sheet.dismissed() }
    }
    Rectangle {
        id: card
        width: Math.min(sheet.sheetWidth, sheet.width - 40)
        height: Math.min(body.implicitHeight + 40, sheet.height - 10)
        x: (sheet.width - width) / 2
        radius: sheet.t.popRadius
        color: Theme.c.bg
        border.width: 1
        border.color: Theme.c.divider
        clip: true
        MouseArea { anchors.fill: parent }   // clicks on the sheet stay on it
        Rectangle { width: parent.width; height: parent.radius; color: parent.color }   // square top: it hangs from the title bar
        Flickable {
            anchors.fill: parent
            anchors.margins: 20
            contentHeight: body.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: body
                width: parent.width
                spacing: 12
                Text {
                    text: sheet.title
                    color: Theme.c.text
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                }
            }
        }
    }
}
