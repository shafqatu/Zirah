import QtQuick
import Zirah.Ui
import Zirah.Audio
import "AudioIcons.js" as Icons

// Sound: where it plays (this computer's outputs, Bluetooth headphones, a TV
// or speaker by Cast), the equalizer, evening out loudness (the songs'
// ReplayGain), speed, and the sleep timer.
Item {
    id: panel
    signal measureClicked()
    readonly property var player: AudioApp.player
    readonly property var cast: AudioApp.cast
    readonly property var sleep: AudioApp.sleep

    Component.onCompleted: cast.look(true)
    Component.onDestruction: cast.look(false)

    component Title: Text {
        color: Tokens.sideText
        font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
    }
    component Choice: Rectangle {
        id: choice
        property string icon: ""
        property string label: ""
        property string detail: ""
        property bool on: false
        signal clicked()
        width: parent.width; height: 36
        radius: Tokens.square ? 0 : 7
        color: on ? Tokens.sideAccentSoft : (mouse.containsMouse ? Tokens.rowHover : "transparent")
        border.width: on && Tokens.mono ? 1 : 0; border.color: "#000000"
        Rectangle {
            x: 10; anchors.verticalCenter: parent.verticalCenter
            width: 14; height: 14; radius: Tokens.square ? 0 : 7
            color: "transparent"
            border.width: choice.on ? 4 : 1.5
            border.color: choice.on ? Tokens.sideAccent : Tokens.sideMuted
        }
        PathIcon { x: 34; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 1.9; path: choice.icon; color: Tokens.sideText }
        Column {
            x: 58; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 64
            Text { width: parent.width; elide: Text.ElideRight; text: choice.label; color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width; elide: Text.ElideRight; visible: text !== ""; text: choice.detail; color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
        }
        Accessible.role: Accessible.RadioButton
        Accessible.name: choice.detail !== "" ? choice.label + ", " + choice.detail : choice.label
        Accessible.onPressAction: choice.clicked()
        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: choice.clicked() }
    }

    function kindIcon(kind) {
        return ({ bluetooth: Icons.headphones, headphones: Icons.headphones, hdmi: Icons.tv, usb: Icons.speaker, computer: Icons.computer })[kind] || Icons.speaker
    }
    function kindText(kind) {
        return ({ computer: qsTr("Follows the computer's Sound settings"), bluetooth: qsTr("Bluetooth"), headphones: qsTr("Headphones"),
                  hdmi: qsTr("HDMI"), usb: qsTr("USB"), speakers: qsTr("Built-in") })[kind] || ""
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.height + 24
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            x: 14; y: 16
            width: flick.width - 28
            spacing: 6

            Text { text: qsTr("Plays on", "over the speakers and headphones the sound can come out of"); color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold; bottomPadding: 2 }
            Repeater {
                model: panel.player.devices
                Choice {
                    required property var modelData
                    icon: panel.kindIcon(modelData.kind)
                    label: modelData.name === "auto" ? qsTr("Same as the computer") : modelData.description
                    detail: panel.kindText(modelData.kind)
                    on: !AudioApp.casting && panel.player.device === modelData.name
                    onClicked: { if (AudioApp.casting) panel.cast.stop(); panel.player.setDevice(modelData.name) }
                }
            }
            Repeater {
                model: panel.cast.devices
                Choice {
                    required property var modelData
                    icon: modelData.speaker || modelData.group ? Icons.speakerBox : Icons.tv
                    label: modelData.name
                    detail: modelData.group ? qsTr("Cast · a group of speakers") : modelData.speaker ? qsTr("Cast") : qsTr("Cast · plays from this computer")
                    on: panel.cast.deviceId === modelData.id
                    onClicked: panel.cast.deviceId === modelData.id ? panel.cast.stop() : panel.cast.castTo(modelData.id, false)
                }
            }
            Rectangle {
                visible: panel.cast.problem.text !== undefined
                width: parent.width; height: problemCol.height + 16
                radius: Tokens.r
                color: Tokens.warnSoft
                Column {
                    id: problemCol
                    x: 10; y: 8; width: parent.width - 20
                    spacing: 6
                    Text { width: parent.width; wrapMode: Text.WordWrap; text: panel.cast.problem.text || ""; color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    Row {
                        spacing: 6
                        ChoiceChip { visible: panel.cast.problem.notProven === true; text: qsTr("Cast anyway"); onClicked: panel.cast.castTo(panel.cast.problem.deviceId, true) }
                        ChoiceChip { text: qsTr("OK"); onClicked: panel.cast.dismissProblem() }
                    }
                }
            }

            Item {
                width: parent.width; height: 24
                Title { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Equalizer") }
                FSwitch {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    checked: panel.player.eqEnabled
                    onToggled: (on) => panel.player.setEqEnabled(on)
                }
            }
            Flow {
                width: parent.width
                spacing: 6
                Repeater {
                    model: panel.player.eqPresets
                    ChoiceChip {
                        required property string modelData
                        text: modelData === "Custom" ? qsTr("Mine") : qsTranslate("Audio", modelData)
                        on: panel.player.eqEnabled && panel.player.eqPreset === modelData
                        onClicked: { panel.player.setEqEnabled(true); panel.player.setEqPreset(modelData) }
                    }
                }
            }
            EqCurve { width: parent.width; player: panel.player }

            Item { width: 1; height: 6 }
            Item {
                width: parent.width; height: 18
                Title { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Even out loudness") }
                Text {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    visible: (AudioApp.nowPlaying.title || "") !== ""
                    text: qsTr("Measure…")
                    color: Tokens.sideAccent
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Button; Accessible.name: qsTr("Measure…")
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: panel.measureClicked() }
                }
            }
            Row {
                width: parent.width
                spacing: 6
                Repeater {
                    model: [{ id: "off", label: qsTr("Off"), detail: qsTr("as recorded"), bars: [0.55, 0.95, 0.7] },
                            { id: "track", label: qsTr("By song"), detail: qsTr("every song alike"), bars: [0.7, 0.7, 0.7] },
                            { id: "album", label: qsTr("By album"), detail: qsTr("albums keep their shape"), bars: [0.75, 0.55, 0.7] }]
                    Rectangle {
                        id: card
                        required property var modelData
                        readonly property bool on: panel.player.replayGain === modelData.id
                        width: (parent.width - 12) / 3; height: 82
                        radius: Tokens.r
                        color: on ? Tokens.sideAccentSoft : Tokens.sideCard
                        border.width: on ? 2 : 1
                        border.color: on ? Tokens.sideAccent : Tokens.sideCardBorder
                        Row {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 12
                            spacing: 3
                            Repeater {
                                model: card.modelData.bars
                                Rectangle {
                                    required property var modelData
                                    width: 7; height: 20 * modelData
                                    y: 20 - height
                                    radius: Tokens.square ? 0 : 1
                                    color: Tokens.mono ? "#000000" : Tokens.sideAccent
                                    opacity: card.on ? 1 : 0.75
                                }
                            }
                        }
                        Text {
                            y: 38; width: parent.width; horizontalAlignment: Text.AlignHCenter
                            text: card.modelData.label
                            color: card.on ? Tokens.sideAccent : Tokens.sideText
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold
                        }
                        Text {
                            y: 54; x: 4; width: parent.width - 8; horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight
                            text: card.modelData.detail
                            color: Tokens.sideMuted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(10)
                        }
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: qsTr("Loudness: %1").arg(card.modelData.label)
                        Accessible.onPressAction: panel.player.setReplayGain(card.modelData.id)
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: panel.player.setReplayGain(card.modelData.id) }
                    }
                }
            }

            Item { width: 1; height: 4 }
            Row {
                spacing: 4
                Title { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Speed"); rightPadding: 2 }
                Repeater {
                    model: [0.75, 1, 1.25, 1.5, 2]
                    ChoiceChip {
                        required property real modelData
                        pad: 11
                        text: modelData + "×"
                        on: Math.abs(panel.player.speed - modelData) < 0.01
                        onClicked: panel.player.setSpeed(modelData)
                    }
                }
            }

            Item { width: 1; height: 4 }
            Rectangle {
                width: parent.width; height: sleepCol.height + 20
                radius: Tokens.r
                color: Tokens.mono ? "#FFFFFF" : Theme.t.dark ? Qt.rgba(139 / 255, 92 / 255, 246 / 255, 0.14) : Qt.rgba(139 / 255, 92 / 255, 246 / 255, 0.08)
                border.width: 1
                border.color: Tokens.mono ? "#000000" : Qt.rgba(139 / 255, 92 / 255, 246 / 255, 0.3)
                Column {
                    id: sleepCol
                    x: 10; y: 10; width: parent.width - 20
                    spacing: 8
                    Item {
                        width: parent.width; height: panel.sleep.active ? 34 : 20
                        PathIcon { y: 2; size: 16; lineWidth: 2; path: Icons.moon; color: Tokens.mono ? "#000000" : "#7C3AED" }
                        Title { x: 24; y: 1; text: qsTr("Sleep timer") }
                        Text {
                            x: 24; y: 19
                            width: parent.width - 24; elide: Text.ElideRight
                            visible: panel.sleep.active
                            text: panel.sleep.endsAt !== "" ? qsTr("fades out · stops at %1").arg(panel.sleep.endsAt) : qsTr("fades out at the end")
                            color: Tokens.sideMuted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    Flow {
                        width: parent.width
                        spacing: 6
                        Repeater {
                            model: [{ id: "15", label: qsTr("15 min") }, { id: "30", label: qsTr("30 min") }, { id: "60", label: qsTr("1 hour") },
                                    { id: "song", label: qsTr("End of song") }, { id: "album", label: qsTr("End of album") }]
                            ChoiceChip {
                                required property var modelData
                                text: modelData.label
                                on: panel.sleep.active && (panel.sleep.mode === modelData.id
                                                           || (panel.sleep.mode === "minutes" && Math.round(panel.sleep.minutes) === Number(modelData.id)))
                                onClicked: {
                                    if (on) panel.sleep.cancel()
                                    else if (modelData.id === "song") panel.sleep.endOfSong()
                                    else if (modelData.id === "album") panel.sleep.endOfAlbum()
                                    else panel.sleep.startMinutes(Number(modelData.id))
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
}
