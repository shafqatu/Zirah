import QtQuick
import Zirah.Ui
import Zirah.Video
import "VideoIcons.js" as Icons

// A side panel beside the video (subtitles, sound, up next, loops and frames,
// the picture): its title, a close button, and what's in it, scrolling when
// it's taller than the window.
Item {
    id: sp
    property string title: ""
    property string note: ""
    default property alias content: column.data
    signal closeClicked()
    // The title and the note beside it share the row up to the close button:
    // the title keeps its words unless the note would get less than a third
    readonly property real headRoom: width - 60
    readonly property real noteNeed: note !== "" ? noteText.implicitWidth + 8 : 0

    Text {
        id: heading
        x: 16; y: 14
        width: Math.min(implicitWidth, sp.headRoom - Math.min(sp.noteNeed, sp.headRoom / 3))
        elide: Text.ElideRight
        text: sp.title
        color: Tokens.sideText
        font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
    }
    Text {
        id: noteText
        anchors.right: closeButton.left; anchors.rightMargin: 4
        anchors.verticalCenter: heading.verticalCenter
        width: Math.min(implicitWidth, sp.headRoom - heading.width - 8)
        elide: Text.ElideRight
        horizontalAlignment: Text.AlignRight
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
        width: parent.width; height: parent.height - y
        contentHeight: column.implicitHeight + 18
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: column
            x: 16; width: flick.width - 32
            spacing: 10
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: flick.top; anchors.bottom: flick.bottom; width: 8 }
}
