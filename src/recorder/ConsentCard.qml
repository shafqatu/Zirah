import QtQuick
import Zirah.Ui
import Zirah.Recorder
import "RecorderIcons.js" as Icons

// "Record the sound this computer plays?": asked before the computer's
// sound is recorded, drawn by Zirah Recorder itself. Just this time, or
// always (kept in ~/.config/zirah/recorder.json).
Item {
    id: card
    property bool both: true          // with the microphone
    property bool always: false
    signal answered(bool allow, bool always)
    height: content.implicitHeight + 40
    readonly property var c: Theme.c
    // A hard shadow (Mono, Gray Classic) or a soft one, then the card
    Rectangle { visible: Tokens.mono || Tokens.gray; x: 3; y: 3; width: parent.width; height: parent.height; color: Tokens.mono ? Tokens.monoInk : "#000000" }
    Rectangle { visible: !Tokens.mono && !Tokens.classic; x: 0; y: 8; width: parent.width; height: parent.height; radius: Tokens.cardRadius; color: Qt.rgba(0, 0, 0, 0.35) }
    Rectangle {
        anchors.fill: parent
        radius: Tokens.cardRadius
        color: Tokens.cardBg
        border.width: 1; border.color: Tokens.cardBorder
    }

    Column {
        id: content
        x: 20; y: 20; width: parent.width - 40
        spacing: 12
        Row {
            spacing: 14
            Rectangle {
                width: 42; height: 42
                radius: Tokens.square ? 0 : 10
                gradient: Gradient {
                    GradientStop { position: 0; color: Tokens.mono ? Tokens.monoBg : "#CFF5EC" }
                    GradientStop { position: 1; color: Tokens.mono ? Tokens.monoBg : "#8ADBC8" }
                }
                border.width: Tokens.mono ? 1 : 0; border.color: Tokens.monoInk
                PathIcon { anchors.centerIn: parent; size: 24; lineWidth: 1.8; path: Icons.mic; color: Tokens.mono ? Tokens.monoInk : "#0F5C50" }
                Rectangle { visible: !Tokens.mono; x: 29; y: 5; width: 8; height: 8; radius: 4; color: "#EF4444" }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text { text: qsTr("Record the sound this computer plays?"); color: card.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold }
                Text { text: card.both ? qsTr("Zirah Recorder · with your microphone") : qsTr("Zirah Recorder"); color: card.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
            }
        }
        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            lineHeight: 1.25
            text: qsTr("Everything you hear goes into the recording: both sides of a call, videos, music and alert sounds. The top bar says “computer sound” until you stop.")
            color: card.c.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Repeater {
            model: [{ label: qsTr("Just this time"), always: false }, { label: qsTr("Always for Zirah Recorder"), always: true }]
            Item {
                id: choice
                required property var modelData
                readonly property bool on: card.always === modelData.always
                width: choiceRow.implicitWidth; height: 22
                Row {
                    id: choiceRow
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 9
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 16; height: 16; radius: 8
                        color: choice.on ? card.c.accent : "transparent"
                        border.width: choice.on ? 0 : 1.5; border.color: card.c.muted
                        Rectangle { anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: "#FFFFFF"; visible: choice.on }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: choice.modelData.label; color: card.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: choice.on ? Font.DemiBold : Font.Normal }
                }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: card.always = choice.modelData.always }
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.label
                Accessible.checked: on
            }
        }
        Row {
            anchors.right: parent.right
            spacing: 10
            FButton {
                id: noButton
                text: card.both ? qsTr("Only the microphone") : qsTr("Cancel"); onClicked: card.answered(false, false)
                HoverHandler { id: noButtonHover }
                HoverTip { target: noButton; hovered: noButtonHover.hovered; text: noButton.text + " (Esc)" }
            }
            FButton { text: card.both ? qsTr("Record both") : qsTr("Record it"); primary: true; onClicked: card.answered(true, card.always) }
        }
    }
}
