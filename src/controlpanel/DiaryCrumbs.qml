import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// The top of the diary's pages: the way back, an app's icon beside its name
// (or the page's own), what the page is, and its buttons on the right.
Item {
    id: head
    property var owner                   // DiaryPage
    property var app: null               // its icon, or none
    property bool deeper: false          // under "Diary", not Security Center itself
    property string title
    property string sub
    default property alias actions: right.data
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool narrow: width / Theme.textScale < 560
    width: parent ? parent.width : 0
    implicitHeight: texts.y + Math.max(texts.implicitHeight, app ? 46 : 0, narrow ? 0 : right.height) + (narrow && right.visibleChildren.length > 0 ? right.height + 10 : 0)

    component Crumb: Row {
        id: one
        property string label
        signal activated()
        spacing: 4
        Text {
            text: one.label
            color: mouse.containsMouse ? head.c.accent : head.c.muted
            font.family: head.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
            font.underline: head.c.mono && mouse.containsMouse
            Accessible.role: Accessible.Link
            Accessible.name: qsTr("Back to %1").arg(text)
            MouseArea { id: mouse; anchors.fill: parent; anchors.margins: -3; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: one.activated() }
        }
        Text { text: "›"; color: head.c.muted; font.family: head.t.font; font.pixelSize: Theme.fs(12.5) }
    }
    Row {
        id: crumbs
        spacing: 4
        Crumb { label: qsTr("Security Center"); onActivated: head.owner.page.go("") }
        Crumb { visible: head.deeper; label: qsTr("Diary"); onActivated: head.owner.page.go("diary") }
    }
    Loader {
        id: icon
        active: head.app !== null
        visible: active
        y: texts.y + (Math.max(46, texts.implicitHeight) - 46) / 2
        width: active ? 46 : 0; height: 46
        sourceComponent: DiaryIcon { size: 46; app: head.app }
    }
    Column {
        id: texts
        anchors.left: icon.right; anchors.leftMargin: head.app ? 14 : 0
        anchors.right: head.narrow ? parent.right : right.left; anchors.rightMargin: head.narrow ? 0 : 16
        y: crumbs.height + (head.app ? 8 : 3)
        spacing: 2
        Text {
            width: parent.width; wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: head.title
            color: head.c.text
            font.family: head.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading; Accessible.name: text
        }
        Text {
            visible: head.sub !== ""
            width: parent.width; wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: head.sub
            color: head.c.muted
            font.family: head.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }
    Row {
        id: right
        anchors.right: parent.right
        y: head.narrow ? head.height - height : texts.y + Math.max(0, (Math.max(texts.implicitHeight, head.app ? 46 : 0) - height) / 2)
        spacing: 8
    }
}
