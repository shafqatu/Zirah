import QtQuick
import Zirah.Ui
import Zirah.Doctor

// The speakers and microphone test (the repair shop's Hardware page): a beep
// on the left, one on the right, then three seconds through the microphone
// played back. The shop says what it heard each time: Hardware.soundDone.
Sheet {
    id: sheet
    title: qsTr("Speakers and microphone")
    text: qsTr("Turn the sound up a little. Each step plays something; say what you heard.")
    sheetWidth: 560
    signal finished()
    property int step: 0                  // 0 left, 1 right, 2 echo, 3 done
    property bool heardLeft: false
    property bool heardRight: false
    property bool heardEcho: false
    readonly property string now: Hardware.soundStep
    readonly property bool echoDone: step === 2 && now === "" && Hardware.micBars.length > 0

    function begin() {
        step = 0; heardLeft = false; heardRight = false; heardEcho = false
        open()
        Hardware.playSide("left")
    }
    function answer(yes) {
        if (step === 0) { heardLeft = yes; step = 1; Hardware.playSide("right") }
        else if (step === 1) { heardRight = yes; step = 2; Hardware.stopSound() }
        else if (step === 2) {
            heardEcho = yes
            Hardware.soundDone(heardLeft, heardRight, heardEcho)
            step = 3
            close()
        }
    }
    onClosed: {
        if (step < 3) Hardware.stopSound()
        finished()
    }

    Column {
        width: parent.width
        spacing: 14
        // Where it is: three dots
        Row {
            spacing: 18
            Repeater {
                model: [qsTr("Left"), qsTr("Right"), qsTr("Echo")]
                delegate: Row {
                    id: stepMark
                    required property string modelData
                    required property int index
                    spacing: 6
                    StatusIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 16
                        tone: stepMark.index < sheet.step ? "ok" : stepMark.index === sheet.step ? "now" : "none"
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: stepMark.modelData
                        color: stepMark.index === sheet.step ? DoctorLook.text : DoctorLook.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                        font.weight: stepMark.index === sheet.step ? Font.Bold : Font.Normal
                    }
                }
            }
        }
        // A speaker, drawn: the side that plays lights
        Item {
            visible: sheet.step < 2
            width: parent.width; height: 70
            Row {
                anchors.centerIn: parent
                spacing: 60
                Repeater {
                    model: ["left", "right"]
                    delegate: Rectangle {
                        id: speaker
                        required property string modelData
                        readonly property bool on: sheet.now === modelData
                        width: 64; height: 64
                        radius: DoctorLook.square ? 0 : 32
                        color: DoctorLook.mono ? (on ? DoctorLook.ink : DoctorLook.paper) : on ? DoctorLook.accent : DoctorLook.track
                        border.width: DoctorLook.mono ? 1 : 0
                        border.color: DoctorLook.ink
                        PathIcon {
                            anchors.centerIn: parent
                            size: 28; lineWidth: 2
                            path: speaker.modelData === "left" ? "M11 5L6 9H3v6h3l5 4z M15.5 8.5a5 5 0 0 1 0 7"
                                                                : "M13 5l5 4h3v6h-3l-5 4z M8.5 8.5a5 5 0 0 0 0 7"
                            color: DoctorLook.mono ? (speaker.on ? DoctorLook.paper : DoctorLook.ink) : speaker.on ? DoctorLook.onAccent : DoctorLook.muted
                        }
                    }
                }
            }
        }
        // The microphone's level, a bar each tenth of a second
        Item {
            visible: sheet.step === 2
            width: parent.width; height: 70
            Row {
                anchors.centerIn: parent
                spacing: 3
                Repeater {
                    model: 30
                    delegate: Rectangle {
                        required property int index
                        readonly property real level: index < Hardware.micBars.length ? Hardware.micBars[index] : 0
                        anchors.verticalCenter: parent.verticalCenter
                        width: 6
                        height: 4 + level * 60
                        radius: DoctorLook.square ? 0 : 3
                        color: DoctorLook.mono ? DoctorLook.ink : index < Hardware.micBars.length ? DoctorLook.accent : DoctorLook.track
                    }
                }
            }
        }
        Text {
            width: parent.width
            text: sheet.step === 0 ? (sheet.now === "left" ? qsTr("Three beeps on the left…") : qsTr("Did the beeps come from the left?"))
                : sheet.step === 1 ? (sheet.now === "right" ? qsTr("Three beeps on the right…") : qsTr("Did the beeps come from the right?"))
                : sheet.now === "listening" ? qsTr("Say something for three seconds…")
                : sheet.now === "playing" ? qsTr("Playing back what the microphone heard…")
                : sheet.echoDone ? (Hardware.micHeard ? qsTr("Did you hear yourself?") : qsTr("The microphone heard nothing. Try again closer to it?"))
                : qsTr("Press Listen, then say something.")
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            color: DoctorLook.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
            Accessible.role: Accessible.StaticText
        }
    }
    buttons: [
        PushButton {
            visible: sheet.step < 2
            text: qsTr("Play again")
            enabled: sheet.now === ""
            onClicked: Hardware.playSide(sheet.step === 0 ? "left" : "right")
        },
        PushButton {
            visible: sheet.step === 2
            text: sheet.echoDone ? qsTr("Listen again") : qsTr("Listen")
            primary: !sheet.echoDone
            enabled: sheet.now === ""
            onClicked: Hardware.echo()
        },
        PushButton {
            visible: sheet.step < 2 || sheet.echoDone
            text: qsTr("No")
            enabled: sheet.now === ""
            onClicked: sheet.answer(false)
        },
        PushButton {
            visible: sheet.step < 2 || (sheet.echoDone && Hardware.micHeard)
            text: qsTr("Yes")
            primary: true
            enabled: sheet.now === ""
            onClicked: sheet.answer(true)
        }
    ]
}
