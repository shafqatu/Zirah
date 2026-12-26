import QtQuick
import Zirah.Ui
import Zirah.Pictures
import "PicIcons.js" as Icons

// No picture to show: an empty folder, or started on its own
Column {
    id: empty
    signal openPictures()
    signal findPictures()
    spacing: 12
    width: 380
    FxIcon { anchors.horizontalCenter: parent.horizontalCenter; iconId: "imageviewer"; size: 72 }
    Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("No pictures here"); font.family: Tokens.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold; color: Tokens.stageInk }
    Text {
        width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
        text: qsTr("Open a picture from Files, or drop one here. Zirah Pictures shows the rest of its folder too.")
        font.family: Tokens.font; font.pixelSize: Theme.fs(13); color: Tokens.stageMuted
    }
    PushButton { property string command: "openPicturesFolder"; anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Show my Pictures folder"); primary: true; onClicked: empty.openPictures() }
    PushButton {
        id: findButton
        property string command: "find"
        anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Find by what’s in it"); onClicked: empty.findPictures()
        // (Ctrl+F: the window's tipOf)
        HoverHandler { id: findHover }
        HoverTip { target: findButton; hovered: findHover.hovered; command: findButton.command; text: findButton.text }
    }
}
