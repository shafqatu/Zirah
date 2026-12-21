import QtQuick
import Zirah.Ui

// The top of one of Network's own pages (VPN, Hotspot, Metered networks,
// Data used): the way back, the page's name and what it's for, and its main
// action on the right.
Item {
    id: head
    property var page                    // NetworkPage, for the way back
    property var crumbs: []              // [{label, view}]
    property string title
    property string sub
    default property alias actions: right.data
    readonly property var c: Theme.c
    readonly property var t: Theme.t
    width: parent ? parent.width : 0
    implicitHeight: Math.max(col.implicitHeight, right.childrenRect.height)

    Column {
        id: col
        width: parent.width - (right.childrenRect.width > 0 ? right.childrenRect.width + 16 : 0)
        spacing: 3
        Row {
            spacing: 4
            Repeater {
                model: head.crumbs
                delegate: Row {
                    required property var modelData
                    spacing: 4
                    Text {
                        id: crumb
                        text: modelData.label
                        color: crumbMouse.containsMouse ? head.c.accent : head.c.muted
                        font.family: head.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                        font.underline: head.c.mono && crumbMouse.containsMouse
                        Accessible.role: Accessible.Link
                        Accessible.name: qsTr("Back to %1").arg(text)
                        MouseArea { id: crumbMouse; anchors.fill: parent; anchors.margins: -3; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: head.page.go(modelData.view) }
                    }
                    Text { text: "›"; color: head.c.muted; font.family: head.t.font; font.pixelSize: Theme.fs(12.5) }
                }
            }
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: head.title
            color: head.c.text
            font.family: head.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Text {
            visible: head.sub !== ""
            width: parent.width; wrapMode: Text.Wrap
            text: head.sub
            color: head.c.muted
            font.family: head.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }
    Row {
        id: right
        anchors.right: parent.right
        anchors.verticalCenter: col.verticalCenter
        spacing: 8
    }
}
