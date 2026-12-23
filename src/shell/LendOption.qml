import QtQuick
import Zirah.Ui
import Zirah.Shell

// One switch of what the borrower gets: its words on the left, the switch on
// the right, a line above. Something to pick beside it goes in as children
// (Partner's folder to look at)
Item {
    id: opt
    property string title: ""
    property string sub: ""
    property bool checked: false
    property bool enabled: true
    property bool divider: true
    default property alias extra: extras.data
    signal toggled(bool on)
    implicitHeight: Math.max(words.implicitHeight, extras.height, 22) + 12
    height: implicitHeight
    opacity: enabled ? 1 : 0.5

    Rectangle { visible: opt.divider; width: parent.width; height: 1; color: Theme.c.divider }
    Column {
        id: words
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: 0.5
        width: Math.max(40, parent.width - toggle.width - (extras.width > 0 ? extras.width + 10 : 0) - 12)
        spacing: 1
        Text {
            width: parent.width
            text: opt.title
            wrapMode: Text.Wrap
            color: Theme.c.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        Text {
            visible: opt.sub !== ""
            width: parent.width
            text: opt.sub
            wrapMode: Text.Wrap
            color: Theme.c.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
    Row {
        id: extras
        anchors.right: toggle.left
        anchors.rightMargin: width > 0 ? 10 : 0
        anchors.verticalCenter: parent.verticalCenter
    }
    Toggle {
        id: toggle
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        checked: opt.checked
        enabled: opt.enabled
        name: opt.title
        onToggled: (on) => opt.toggled(on)
    }
}
