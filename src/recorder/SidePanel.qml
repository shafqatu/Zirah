import QtQuick
import Zirah.Ui
import Zirah.Recorder
import "RecorderIcons.js" as Icons

// A side panel beside the stage (Sources, Quality & space, Reduce noise,
// Details), as Zirah Video's: its title (and a hint after it), a close
// button, and what's in it, scrolling when it's taller than the window.
// `footer` items sit at the bottom, outside the scrolling part.
Item {
    id: sp
    property string title: ""
    property string note: ""
    default property alias content: column.data
    property alias footer: foot.data
    property real footerHeight: 0
    signal closeClicked()

    Text {
        id: heading
        x: 16; y: 14
        width: parent.width - 60
        elide: Text.ElideRight
        text: sp.title
        color: Tokens.sideText
        font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
    }
    Text {
        x: heading.x + Math.min(heading.implicitWidth, heading.width) + 8
        anchors.baseline: heading.baseline
        visible: sp.note !== ""
        text: sp.note
        color: Tokens.sideMuted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
    }
    IconButton {
        id: closeButton
        anchors.right: parent.right; anchors.rightMargin: 8
        anchors.verticalCenter: heading.verticalCenter
        size: 28; iconSize: 15
        icon: Icons.close
        tip: qsTr("Close")
        ink: Tokens.sideMuted
        hoverBg: Theme.t.sideHover
        onClicked: sp.closeClicked()
    }
    Flickable {
        id: flick
        x: 0; y: heading.y + heading.height + 12
        width: parent.width; height: parent.height - y - sp.footerHeight
        contentHeight: column.implicitHeight + 18
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: column
            x: 16; width: flick.width - 32
            spacing: 10
        }
    }
    Item {
        id: foot
        x: 16; width: parent.width - 32
        anchors.bottom: parent.bottom; anchors.bottomMargin: 14
        height: sp.footerHeight > 0 ? sp.footerHeight - 14 : 0
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: flick.top; anchors.bottom: flick.bottom; width: 8 }
}
