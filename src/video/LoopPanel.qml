import QtQuick
import Zirah.Ui
import Zirah.Video
import "VideoIcons.js" as Icons

// Loops and frames: repeating a stretch (L at the start, L at the end), one
// frame at a time, keeping the frame as a picture, and keeping A to B as a
// clip, cut without re-encoding.
SidePanel {
    id: panel
    required property var player
    property bool withSubtitles: VideoApp.settings.saveWithSubs !== false
    signal saved(string path)
    title: qsTr("Loops and frames")

    readonly property bool looping: player.loopA >= 0 && player.loopB > player.loopA
    component Card: Rectangle {
        default property alias inner: col.data
        width: parent ? parent.width : 200
        height: col.implicitHeight + 22
        radius: Tokens.r
        color: Tokens.sideCard
        border.width: 1; border.color: Tokens.sideCardBorder
        Column { id: col; x: 11; y: 11; width: parent.width - 22; spacing: 8 }
    }
    // A card's icon and title (and a hint after it); a long title goes on to a
    // second line instead of running under what's beside it
    component CardHead: Row {
        id: head
        property string icon: ""
        property string text: ""
        property string hint: ""
        spacing: 7
        width: parent ? parent.width : 100
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.2; path: head.icon; color: Tokens.sideAccent }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, head.width - 15 - head.spacing - (head.hint !== "" ? hintText.implicitWidth + head.spacing : 0))
            wrapMode: Text.WordWrap
            text: head.text; color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold
        }
        Text { id: hintText; anchors.verticalCenter: parent.verticalCenter; text: head.hint; color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
    }

    // A–B
    Rectangle {
        width: parent.width
        height: abCol.implicitHeight + 22
        radius: Tokens.r
        color: panel.looping ? Tokens.warnSoft : Tokens.sideCard
        border.width: 1; border.color: panel.looping ? Tokens.loop : Tokens.sideCardBorder
        Column {
            id: abCol
            x: 11; y: 11; width: parent.width - 22; spacing: 8
            CardHead { icon: Icons.loop; text: panel.looping ? qsTr("Repeating A to B") : qsTr("Repeat a stretch"); hint: panel.looping && panel.player.loopTimes > 0 ? qsTr("time %1 of %2").arg(Math.min(panel.player.loopTimes, panel.player.loopsDone + 1)).arg(panel.player.loopTimes) : "" }
            Row {
                spacing: 8
                Repeater {
                    model: [{ n: "A", t: panel.player.loopA }, { n: "B", t: panel.player.loopB }]
                    delegate: Row {
                        required property var modelData
                        spacing: 5
                        Rectangle {
                            width: 18; height: 18; radius: Tokens.square ? 0 : 3
                            color: modelData.t >= 0 ? Tokens.loop : "transparent"
                            border.width: modelData.t >= 0 ? 0 : 1; border.color: Tokens.sideMuted
                            Text { anchors.centerIn: parent; text: modelData.n; color: modelData.t >= 0 ? Tokens.loopInk : Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.t >= 0 ? VideoApp.clockMs(modelData.t) : qsTr("not set")
                            color: Tokens.sideText
                            font.family: "JetBrains Mono"; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }
            Text {
                visible: !panel.looping
                width: parent.width; wrapMode: Text.WordWrap
                text: qsTr("Press L where it should start and L again where it should end: a line of a song, a dance step, a word to learn.")
                color: Tokens.sideMuted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
            // Forever · 3 times · Once, and Clear beside them, or under them
            // when the three need the whole row (Finnish, Lithuanian…)
            Item {
                id: timesRow
                visible: panel.looping
                readonly property bool stacked: timesChoices.allNeed + 10 > width - clearText.implicitWidth - 12
                width: parent.width; height: stacked ? 26 + 6 + clearText.implicitHeight : 26
                ChoiceRow {
                    id: timesChoices
                    width: timesRow.stacked ? parent.width : parent.width - clearText.width - 12; itemHeight: 26; fontSize: 11
                    options: [{ label: qsTr("Forever"), value: 0 }, { label: qsTr("3 times"), value: 3 }, { label: qsTr("Once"), value: 1 }]
                    current: panel.player.loopTimes
                    onPicked: (v) => panel.player.setLoopTimes(v)
                }
                Text {
                    id: clearText
                    anchors.right: parent.right; y: timesRow.stacked ? 26 + 6 : (26 - height) / 2
                    text: qsTr("Clear (L)")
                    color: Tokens.sideAccent
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Button; Accessible.name: qsTr("Clear the loop")
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: panel.player.clearLoop() }
                }
            }
            PushButton {
                id: markButton
                visible: !panel.looping
                text: panel.player.loopA >= 0 ? qsTr("Mark B here") : qsTr("Mark A here")
                fontSize: 12
                onClicked: panel.player.markLoop()
                // (its key: L)
                HoverHandler { id: markHover }
                HoverTip { target: markButton; hovered: markHover.hovered; command: "markLoop"; text: markButton.text }
            }
        }
    }

    // One frame at a time
    Card {
        CardHead { icon: Icons.frameFwd; text: qsTr("One frame at a time") }
        Item {
            width: parent.width; height: 46
            IconButton {
                anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                icon: Icons.frameBack; tip: qsTr("Back one frame (,)"); size: 34
                ink: Tokens.sideText; hoverBg: Theme.t.sideHover
                onClicked: panel.player.frameStep(false)
            }
            Column {
                anchors.centerIn: parent
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: VideoApp.clockMs(panel.player.position)
                    color: Tokens.sideText
                    font.family: "JetBrains Mono"; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: panel.player.frameCount > 0 ? qsTr("frame %1 of %2 · %3 a second").arg(Number(panel.player.frameNumber).toLocaleString(Qt.locale(), "f", 0))
                                                         .arg(Number(panel.player.frameCount).toLocaleString(Qt.locale(), "f", 0))
                                                         .arg((panel.player.video.fps || 0).toFixed(3).replace(/\.?0+$/, ""))
                                                    : ""
                    color: Tokens.sideMuted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                }
            }
            IconButton {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                icon: Icons.frameFwd; tip: qsTr("On one frame (.)"); size: 34
                ink: Tokens.sideText; hoverBg: Theme.t.sideHover
                onClicked: panel.player.frameStep(true)
            }
        }
        Text {
            width: parent.width; wrapMode: Text.WordWrap
            text: qsTr(", and . step while paused")
            color: Tokens.sideMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
    }

    // Keep this frame
    Card {
        CardHead { icon: Icons.image; text: qsTr("Keep this frame") }
        ChoiceRow {
            itemHeight: 26
            options: [{ label: qsTr("With subtitles"), value: true }, { label: qsTr("Without"), value: false }]
            current: panel.withSubtitles
            onPicked: (v) => VideoApp.set("saveWithSubs", v)
        }
        Row {
            width: parent.width
            spacing: 6
            PushButton {
                width: parent.width - copyButton.width - 6
                primary: true
                text: qsTr("Save as picture")
                fontSize: 12
                onClicked: {
                    const path = panel.player.saveFrame(panel.withSubtitles)
                    panel.saved(path)
                }
            }
            PushButton { id: copyButton; text: qsTr("Copy"); fontSize: 12; onClicked: panel.player.copyFrame(panel.withSubtitles) }
        }
        Text {
            width: parent.width; wrapMode: Text.WordWrap
            text: qsTr("PNG, full size (%1 × %2), into Pictures › Video frames").arg(panel.player.video.width || 0).arg(panel.player.video.height || 0)
            color: Tokens.sideMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
    }

    // Keep A to B
    Card {
        opacity: panel.looping && !panel.player.isWeb ? 1 : 0.6
        Item {
            width: parent.width; height: Math.max(20, clipHead.implicitHeight)
            CardHead { id: clipHead; width: parent.width - saveText.implicitWidth - 10; anchors.verticalCenter: parent.verticalCenter; icon: Icons.scissors; text: qsTr("Keep A to B as a clip") }
            Text {
                id: saveText
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Save…")
                color: Tokens.sideAccent
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Save A to B as a clip")
                Accessible.onPressAction: if (panel.looping) panel.player.saveClip()
                MouseArea { anchors.fill: parent; enabled: panel.looping; cursorShape: Qt.PointingHandCursor; onClicked: panel.player.saveClip() }
            }
        }
        Text {
            width: parent.width; wrapMode: Text.WordWrap
            text: panel.looping ? qsTr("%1 seconds, cut without re-encoding: nothing lost, and it starts at the nearest whole frame. Into Videos › Clips.").arg(Math.round(panel.player.loopB - panel.player.loopA))
                                : qsTr("Mark A and B first.")
            color: Tokens.sideMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
    }
}
