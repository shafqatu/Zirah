import QtQuick
import Zirah.Ui
import Zirah.App

// When the assistant can't answer at all: not installed, off, no model yet,
// or broken. The assistant's drawing, what's going on in plain words, and the
// way to Control Panel › Professor, and (0.9.8) to Add a model: with none of
// Zirah's five here, the person met it nowhere. While a model is on its way,
// how far it has come.
Item {
    id: card
    // absent | off | nomodel | broken
    property string kind: "off"
    property string why: ""
    signal openSettings()
    signal addModel()
    implicitHeight: col.implicitHeight
    readonly property var dl: Ai.status.download || ({})
    readonly property string dlState: card.dl.state || ""
    readonly property bool coming: (card.kind === "off" || card.kind === "nomodel")
                                   && (card.dlState === "downloading" || card.dlState === "copying" || card.dlState === "checking" || card.dlState === "waiting")
    // An own model that didn't come and is gone from the list (0.9.9): why,
    // as the Models menu says it, till OK or the next download
    readonly property bool notAdded: card.dlState === "failed" && card.dl.dropped === true
    readonly property string notAddedWords: {
        if (!card.notAdded) return ""
        const why = card.dl.whyKey === "helper" ? qsTr("This is a helper that makes another model quicker, not a model of its own. Add the model it belongs to.") : (card.dl.error || "")
        const t = qsTr("Couldn’t add %1: %2").arg(card.dl.name || card.dl.id || "").arg(why)
        return card.dl.deleted ? t + " " + qsTr("The file was deleted.") : t
    }
    readonly property string comingName: {
        const ms = Ai.status.models || []
        for (let i = 0; i < ms.length; ++i) if (ms[i].id === card.dl.id) return ms[i].name || ""
        return card.dl.name || ""
    }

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
            move: card.kind === "broken" ? "sad" : card.kind === "nomodel" || card.coming ? "books" : "sleepy"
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
            text: card.coming ? qsTr("%1 is on its way").arg(card.comingName) : (card.words[card.kind] || card.words.off)[0]
            color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: card.coming ? qsTr("The professor answers with it once it’s here and checked.")
                : card.kind === "broken" && card.why !== "" ? card.why : (card.words[card.kind] || card.words.off)[1]
            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            lineHeight: 1.15
        }
        // How far it has come
        Column {
            visible: card.coming
            width: parent.width
            spacing: 6
            Rectangle {
                width: parent.width; height: 6
                radius: Look.square ? 0 : 3
                color: Look.mono ? Look.paper : Look.aiSoft
                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                clip: true
                Rectangle {
                    height: parent.height; radius: parent.radius
                    width: parent.width * Math.max(0, Math.min(1, (card.dl.done || 0) / Math.max(1, card.dl.total || 1)))
                    color: Look.mono ? Look.ink : Look.aiInk
                }
                Accessible.role: Accessible.ProgressBar
                Accessible.name: progressText.text
            }
            Text {
                id: progressText
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: card.dlState === "checking" ? qsTr("Checking…")
                    : (card.dlState === "copying" ? qsTr("Copying %1 of %2") : qsTr("%1 of %2")).arg(Ai.bytes(card.dl.done || 0)).arg(Ai.bytes(card.dl.total || 0))
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        // Why the last one didn't come (a wrong file, a refused password is shown by the sheet)
        Text {
            visible: !card.coming && card.kind !== "absent" && card.dlState === "failed" && (card.dl.error || "") !== ""
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: card.notAdded ? card.notAddedWords : (card.dl.error || "")
            color: Look.tone("bad").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
        PushButton {
            objectName: "stateNotAddedOk"
            visible: !card.coming && card.kind !== "absent" && card.notAdded
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("OK")
            fontSize: 12.5
            enabled: Ai.busy === ""
            onClicked: Ai.cancelDownload()
        }
        Item { width: 1; height: 4 }
        PushButton {
            objectName: "stateOpenSettings"
            visible: card.kind !== "absent"
            anchors.horizontalCenter: parent.horizontalCenter
            primary: true
            text: qsTr("Open Control Panel › Professor")
            onClicked: card.openSettings()
        }
        // Any chat model, not only Zirah's five (one at a time: not while one is on its way)
        Item { visible: addButton.visible; width: 1; height: 2 }
        PushButton {
            id: addButton
            objectName: "stateAddModel"
            visible: !card.coming && (card.kind === "off" || card.kind === "nomodel")
            anchors.horizontalCenter: parent.horizontalCenter
            icon: Look.icons.plus
            text: qsTr("Add a model…")
            onClicked: card.addModel()
        }
        Text {
            visible: addButton.visible
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: { const t = qsTr("any chat model in a .gguf file, from this computer or Hugging Face"); return t.charAt(0).toUpperCase() + t.slice(1) }
            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
}
