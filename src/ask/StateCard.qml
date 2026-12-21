import QtQuick
import Zirah.Ui
import Zirah.App

// When the assistant can't answer at all: not installed, off, no model yet,
// or broken. The assistant's drawing, what's going on in plain words, and the
// way to Control Panel › Professor.
Item {
    id: card
    // absent | off | nomodel | broken
    property string kind: "off"
    property string why: ""
    signal openSettings()
    implicitHeight: col.implicitHeight

    readonly property var words: ({
        absent: [qsTr("The professor’s AI isn’t installed on this computer"),
                 qsTr("This copy of Zirah came without the AI service, so there’s nothing to ask. Past answers stay readable in History.")],
        off: [qsTr("The professor’s AI is off"),
              qsTr("It answers questions here on this computer, with no internet. Turn it on and choose a model in Control Panel › Professor.")],
        nomodel: [qsTr("No model on this computer yet"),
                  qsTr("The professor’s AI is on, but it needs a model to answer with. Choose one that fits this computer in Control Panel › Professor.")],
        broken: [qsTr("The professor’s AI can’t start"),
                 qsTr("Something stops it from starting. Control Panel › Professor says more.")]
    })

    Column {
        id: col
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(parent.width - 40, 420)
        spacing: 12
        // The professor, asleep while the assistant is off (Control Panel ›
        // Notifications switches him off: its own drawing then)
        Professor {
            id: him
            visible: Appearance.prefs["professor.show"] !== false
            anchors.horizontalCenter: parent.horizontalCenter
            width: 176; height: 176
            move: card.kind === "broken" ? "sad" : card.kind === "nomodel" ? "books" : "sleepy"
        }
        Item {
            visible: !him.visible
            anchors.horizontalCenter: parent.horizontalCenter
            width: 112; height: 112
            Rectangle {
                anchors.centerIn: parent
                width: 112; height: 112; radius: Look.square ? 0 : 56
                color: Look.mono ? Look.paper : Look.aiSoft
                border.width: 1; border.color: Look.mono ? Look.ink : Look.aiLine
                opacity: card.kind === "off" || card.kind === "absent" ? 0.6 : 1
            }
            FxIcon {
                id: fx
                anchors.centerIn: parent
                size: 64; iconId: "ai"
                opacity: card.kind === "off" || card.kind === "absent" ? 0.55 : 1
            }
            Sparkle { anchors.centerIn: parent; visible: !fx.available; size: 52; color: Look.aiInk }
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: (card.words[card.kind] || card.words.off)[0]
            color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: card.kind === "broken" && card.why !== "" ? card.why : (card.words[card.kind] || card.words.off)[1]
            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            lineHeight: 1.15
        }
        Item { width: 1; height: 4 }
        PushButton {
            visible: card.kind !== "absent"
            anchors.horizontalCenter: parent.horizontalCenter
            primary: true
            text: qsTr("Open Control Panel › Professor")
            onClicked: card.openSettings()
        }
    }
}
