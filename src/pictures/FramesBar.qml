import QtQuick
import Zirah.Ui
import Zirah.Pictures
import "PicIcons.js" as Icons

// A moving picture's frames (board step Moving): back, play or pause, on,
// loop; which frame and how long it's shown; the speed; save this frame; and
// the frames themselves, the one shown ringed.
Item {
    id: fb
    required property PictureView view
    signal action(string id)             // a command of the window's list
    height: 92
    Rectangle {
        anchors.fill: parent
        radius: Tokens.square ? 0 : 10
        color: Tokens.pill
        border.width: 1; border.color: Tokens.pillBorder
    }
    Row {
        x: 10; y: 8
        spacing: 4
        PillButton { path: Icons.ic.frameBack; label: qsTr("Back one frame (,)"); command: "previousFrame"; onClicked: fb.action(command) }
        // (Space goes to the next picture: no key here)
        PillButton { path: fb.view.playing ? Icons.ic.pause : Icons.ic.play; label: fb.view.playing ? qsTr("Pause") : qsTr("Play"); command: "playFrames"; on: fb.view.playing; onClicked: fb.action(command) }
        PillButton { path: Icons.ic.frameFwd; label: qsTr("On one frame (.)"); command: "nextFrame"; onClicked: fb.action(command) }
        Item { width: 8; height: 1 }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Frame %1 of %2").arg(fb.view.frame + 1).arg(fb.view.frameCount)
            font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; color: Tokens.pillInk
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: "  " + qsTr("shown %1 ms").arg(fb.view.frameDelay) + " · " + (fb.view.loops < 0 || fb.view.loops === 0 ? qsTr("plays forever") : qsTr("plays %n times", "", fb.view.loops))
            font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.pillMuted
        }
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 10; y: 8
        spacing: 4
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Speed") + "  "; font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.pillMuted }
        Repeater {
            model: [{ v: 0.5, t: "½×" }, { v: 1, t: "1×" }, { v: 2, t: "2×" }]
            delegate: PillButton {
                required property var modelData
                text: modelData.t
                command: "speed:" + modelData.v
                on: Math.abs(fb.view.speed - modelData.v) < 0.01
                onClicked: fb.action(command)
            }
        }
        PillSep {}
        PillButton { text: qsTr("Save this frame…"); command: "saveFrame"; onClicked: fb.action(command) }
    }
    ListView {
        id: list
        x: 10; y: 44; width: parent.width - 20; height: 40
        orientation: ListView.Horizontal
        spacing: 5
        clip: true
        model: fb.view.frameCount
        currentIndex: fb.view.frame
        highlightFollowsCurrentItem: true
        highlightMoveDuration: Theme.reduceMotion ? 0 : 120
        delegate: Item {
            required property int index
            width: 62; height: 40
            Rectangle {
                anchors.fill: parent; anchors.margins: -2
                visible: index === fb.view.frame
                radius: Tokens.square ? 0 : 6
                color: "transparent"; border.width: 2; border.color: Tokens.acc
            }
            Image {
                anchors.fill: parent
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                sourceSize: Qt.size(124, 80)
                source: "image://frame/" + index + "/" + encodeURIComponent(PicturesApp.path)
            }
            Text {
                anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 2
                text: index + 1
                font.family: Tokens.font; font.pixelSize: Theme.fs(9); font.weight: Font.Bold
                color: "#FFFFFF"; style: Text.Outline; styleColor: "#000000"
            }
            MouseArea { anchors.fill: parent; onClicked: { fb.view.playing = false; fb.view.frame = index } }
        }
    }
}
