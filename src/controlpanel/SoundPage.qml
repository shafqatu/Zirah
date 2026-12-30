import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Sound (the canvas board "Connectivity"): where sound
// plays, each speaker and headset drawn as a picture to pick, and how loud;
// what listens, with the microphone's live level while the page is open;
// and each app's own volume. Built on PipeWire. Bluetooth headphones appear
// here once paired.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#DB2777"
    readonly property var hue: Paint.hue(hueColor, t, c)
    // What PipeWire says (one place to read it)
    readonly property bool present: Audio.present
    readonly property var outputs: Audio.outputs
    readonly property var inputs: Audio.inputs
    readonly property var apps: Audio.apps
    readonly property var out: Audio.output
    readonly property var inp: Audio.input

    // Devices are re-read every second, and the microphone measured, only
    // while the page is open
    Component.onCompleted: { Audio.watching = true; Audio.startMeter() }
    Component.onDestruction: { Audio.stopMeter(); Audio.watching = false }
    // A new microphone chosen: measure that one
    readonly property string inputName: inp.name || ""
    onInputNameChanged: if (inputName !== "") Audio.startMeter()

    function kindWords(d) {
        switch (d.kind) {
        case "bluetooth": return qsTr("Bluetooth")
        case "hdmi": return qsTr("Display, over HDMI or DisplayPort")
        case "usb": return qsTr("USB")
        case "headphones": return qsTr("Headphones jack")
        default: return qsTr("Built in")
        }
    }
    readonly property var drawings: ({
        speakers: "M7 3h10a1 1 0 0 1 1 1v16a1 1 0 0 1-1 1H7a1 1 0 0 1-1-1V4a1 1 0 0 1 1-1z M12 10.5a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M12 6.5h.01",
        headphones: "M4 15v-3a8 8 0 0 1 16 0v3 M4 15a2 2 0 0 1 2-2h1v7H6a2 2 0 0 1-2-2z M20 15a2 2 0 0 0-2-2h-1v7h1a2 2 0 0 0 2-2z",
        bluetooth: "M4 15v-3a8 8 0 0 1 16 0v3 M4 15a2 2 0 0 1 2-2h1v7H6a2 2 0 0 1-2-2z M20 15a2 2 0 0 0-2-2h-1v7h1a2 2 0 0 0 2-2z",
        hdmi: "M3 4h18v12H3z M8 20h8 M12 16v4 M7.5 8.5v3h2l2.5 2v-7l-2.5 2z M14.5 8.5a2.5 2.5 0 0 1 0 3",
        usb: "M12 3v13 M9.5 5.5L12 3l2.5 2.5 M12 16a2.2 2.2 0 1 0 0 4.4a2.2 2.2 0 1 0 0-4.4z M7 8v3l5 3 M17 7.5v3.5l-5 3 M6 6.5h2v2H6z M17 6.5a1 1 0 1 0 0 2a1 1 0 1 0 0-2z",
        mic: "M12 3a3 3 0 0 1 3 3v5a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3z M5 11a7 7 0 0 0 14 0 M12 18v3 M9 21h6",
        other: "M4 10v4h4l5 4V6L8 10z M16 9a4 4 0 0 1 0 6 M19 6a8 8 0 0 1 0 12"
    })

    component SectionTitle: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.letterSpacing: 0.5 }
    component Small: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Tick: Rectangle {
        property bool on
        width: 16; height: 16; radius: page.c.square ? 0 : 8
        color: on ? (page.c.mono ? page.c.text : page.c.accent) : (page.c.mono ? page.c.bg : page.c.card)
        border.width: on ? 0 : 1.5; border.color: page.c.mono ? page.c.text : Paint.alpha(page.c.text, 0.35)
        Text { anchors.centerIn: parent; visible: parent.on; text: "✓"; color: page.c.mono ? page.c.bg : page.t.onAccent; font.pixelSize: 10; font.bold: true }
    }
    // A speaker, headset or microphone, drawn; the one in use has a ring
    component Device: Rectangle {
        id: dev
        property var d: ({})
        property string title
        property string sub
        property bool checked
        signal picked()
        width: 172; height: 116
        radius: page.c.itemRadius
        color: checked ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.accent, page.t.dark ? 0.16 : 0.07))
                       : devMouse.containsMouse ? Paint.mix(page.c.mono ? page.c.bg : page.c.card, page.c.text, 0.04) : (page.c.mono ? page.c.bg : page.c.card)
        border.width: checked ? 2 : 1
        border.color: checked ? (page.c.mono ? page.c.text : page.c.accent) : page.c.cardBorder
        Accessible.role: Accessible.RadioButton
        Accessible.name: title
        Accessible.checked: checked
        activeFocusOnTab: true
        Keys.onReturnPressed: picked()
        Keys.onSpacePressed: picked()
        Rectangle {
            id: art
            x: 12; y: 12
            width: 44; height: 44; radius: page.c.square ? 0 : 22
            color: page.c.mono ? page.c.bg : dev.checked ? page.hue.soft : Paint.alpha(page.c.text, 0.06)
            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
            PathIcon { anchors.centerIn: parent; size: 24; lineWidth: 1.8; color: dev.checked ? page.hue.ink : page.c.text; path: page.drawings[dev.d.kind] || page.drawings.other }
            // Bluetooth's rune
            Rectangle {
                visible: dev.d.kind === "bluetooth"
                x: parent.width - 14; y: parent.height - 16
                width: 18; height: 18; radius: page.c.square ? 0 : 9
                color: page.c.mono ? page.c.bg : "#4F46E5"
                border.width: page.c.mono ? 1 : 2; border.color: page.c.mono ? page.c.text : (page.c.mono ? page.c.bg : page.c.card)
                PathIcon { anchors.centerIn: parent; size: 11; lineWidth: 2.6; color: page.c.mono ? page.c.text : "#FFFFFF"; path: "M7 7l10 10-5 4V3l5 4L7 17" }
            }
        }
        Tick { on: dev.checked; anchors.right: parent.right; anchors.rightMargin: 10; y: 12 }
        Column {
            x: 12; y: art.y + art.height + 8
            width: parent.width - 24
            spacing: 1
            Text { width: parent.width; elide: Text.ElideRight; text: dev.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: dev.checked ? Font.DemiBold : Font.Medium }
            Text { width: parent.width; elide: Text.ElideRight; text: dev.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
        }
        MouseArea { id: devMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: dev.picked() }
    }
    // A label, a slider and what it reads
    component SliderRow: Row {
        id: sr
        property string label
        property string lowText      // "left" and "right" are Item's anchor lines
        property string highText
        property real value
        property real from: 0
        property real to: 100
        property real step: 5
        property bool centered: false
        signal moved(real value)
        width: parent ? parent.width : 0
        height: 34
        spacing: 10
        Text { width: 70; anchors.verticalCenter: parent.verticalCenter; text: sr.label; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
        Text { width: 12; anchors.verticalCenter: parent.verticalCenter; text: sr.lowText; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        ValueSlider { width: sr.width - 70 - 12 - 54 - 30; anchors.verticalCenter: parent.verticalCenter; name: sr.label
                      value: sr.value; from: sr.from; to: sr.to; step: sr.step; centered: sr.centered; onMoved: (v) => sr.moved(v) }
        Text { width: 54; anchors.verticalCenter: parent.verticalCenter; text: sr.highText; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.features: { "tnum": 1 } }
    }

    // ---- Nothing to play on ----
    PageHero {
        visible: !page.present
        width: parent.width
        hue: page.hueColor
        padding: 18
        Row {
            width: parent.width
            spacing: 16
            Rectangle {
                width: 56; height: 56; radius: page.c.square ? 0 : 28
                color: page.c.mono ? page.c.bg : page.c.card
                border.width: page.c.mono ? 1 : 2; border.color: page.c.mono ? page.c.text : page.hue.line
                PathIcon { anchors.centerIn: parent; size: 28; lineWidth: 1.9; color: page.c.muted; path: "M4 10v4h4l5 4V6L8 10z M16 9.5l5 5 M21 9.5l-5 5" }
            }
            Column {
                width: parent.width - 72
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text { text: qsTr("No sound devices"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("No sound devices found. If this computer has speakers, the sound service may not be running yet.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }
    }

    // ---- Output: where sound plays, and how loud ----
    PageHero {
        visible: page.outputs.length > 0
        width: parent.width
        hue: page.hueColor
        padding: 18
        Column {
            width: parent.width
            spacing: 14
            Item {
                width: parent.width; height: Math.max(headCol.implicitHeight, loud.implicitHeight)
                Column {
                    id: headCol
                    width: parent.width - loud.width - 20
                    spacing: 2
                    Text { text: qsTr("PLAYING ON"); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Text { width: parent.width; elide: Text.ElideRight; text: page.out.desc || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
                    Small { width: parent.width; text: page.out.kind ? page.kindWords(page.out) : "" }
                }
                Column {
                    id: loud
                    anchors.right: parent.right
                    Text { anchors.right: parent.right; text: page.out.muted ? qsTr("Muted") : (page.out.volume || 0) + "%"; color: page.out.muted ? page.c.muted : page.hue.ink
                           font.family: page.t.font; font.pixelSize: Theme.fs(30); font.weight: Font.DemiBold; font.features: { "tnum": 1 } }
                    Text { anchors.right: parent.right; text: qsTr("volume"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                }
            }
            Flow {
                id: outFlow
                width: parent.width
                spacing: 10
                Repeater {
                    model: page.outputs
                    delegate: Device {
                        required property var modelData
                        width: (outFlow.width - 30) / 4
                        d: modelData
                        title: modelData.desc
                        sub: page.kindWords(modelData)
                        checked: modelData.current === true
                        onPicked: Audio.setDefault(modelData.id)
                    }
                }
            }
            Rectangle {
                width: parent.width; height: volCol.implicitHeight + 24
                radius: page.c.itemRadius
                color: page.c.mono ? page.c.bg : page.c.card
                border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
                Column {
                    id: volCol
                    x: 14; y: 12
                    width: parent.width - 28
                    spacing: 2
                    Row {
                        width: parent.width
                        spacing: 12
                        // Mute, as the speaker itself
                        Rectangle {
                            id: muteButton
                            anchors.verticalCenter: parent.verticalCenter
                            width: 36; height: 36; radius: page.c.square ? 0 : 18
                            color: page.c.mono ? page.c.bg : page.out.muted ? Paint.alpha(page.c.bad, 0.12) : page.hue.soft
                            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                            PathIcon {
                                anchors.centerIn: parent; size: 20; lineWidth: 2
                                color: page.c.mono ? page.c.text : page.out.muted ? page.c.bad : page.hue.ink
                                path: page.out.muted ? "M4 10v4h4l5 4V6L8 10z M16 9.5l5 5 M21 9.5l-5 5"
                                    : (page.out.volume || 0) < 34 ? "M4 10v4h4l5 4V6L8 10z M16 10a2.8 2.8 0 0 1 0 4"
                                    : (page.out.volume || 0) < 67 ? "M4 10v4h4l5 4V6L8 10z M16 9a4 4 0 0 1 0 6"
                                    : "M4 10v4h4l5 4V6L8 10z M16 9a4 4 0 0 1 0 6 M19 6a8 8 0 0 1 0 12"
                            }
                            MouseArea { id: muteMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Audio.setMuted(page.out.id, !page.out.muted) }
                            HoverTip { target: muteButton; hovered: muteMouse.containsMouse; text: page.out.muted ? qsTr("Unmute") : qsTr("Mute") }
                            Accessible.role: Accessible.Button
                            Accessible.name: page.out.muted ? qsTr("Unmute") : qsTr("Mute")
                        }
                        SliderRow {
                            width: parent.width - muteButton.width - 12
                            label: qsTr("Volume")
                            highText: page.out.muted ? qsTr("Muted") : (page.out.volume || 0) + "%"
                            value: Math.min(100, page.out.volume || 0)
                            onMoved: (v) => Audio.setVolume(page.out.id, Math.round(v))
                        }
                    }
                    Row {
                        visible: page.out.balance !== undefined
                        width: parent.width
                        spacing: 12
                        Item { width: 36; height: 1 }
                        SliderRow {
                            width: parent.width - 48
                            label: qsTr("Balance")
                            lowText: qsTr("L"); highText: qsTr("R")
                            from: -1; to: 1; step: 0.1
                            centered: true
                            value: page.out.balance || 0
                            onMoved: (v) => Audio.setBalance(page.out.id, v)
                        }
                    }
                    Row {
                        topPadding: 6
                        leftPadding: 48
                        spacing: 10
                        PushButton { fontSize: 12; text: qsTr("Play a test sound"); onClicked: Audio.testSound() }
                        PushButton { fontSize: 12; text: page.out.muted ? qsTr("Unmute") : qsTr("Mute"); onClicked: Audio.setMuted(page.out.id, !page.out.muted) }
                    }
                }
            }
        }
    }

    // ---- Input: what listens, and its live level ----
    Card {
        visible: page.inputs.length > 0
        width: parent.width
        padding: 16
        spacing: 12
        Row {
            width: parent.width
            spacing: 10
            Text { id: inTitle; text: qsTr("Microphone"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                   Accessible.role: Accessible.Heading; Accessible.name: text }
            Text { anchors.baseline: inTitle.baseline; width: Math.max(0, Math.min(implicitWidth, parent.width - inTitle.width - 10)); elide: Text.ElideRight; text: qsTr("What listens when an app asks"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Flow {
            id: inFlow
            width: parent.width
            spacing: 10
            Repeater {
                model: page.inputs
                delegate: Device {
                    required property var modelData
                    width: (inFlow.width - 30) / 4
                    d: modelData.kind === "bluetooth" ? modelData : { kind: "mic" }
                    title: modelData.desc
                    sub: modelData.kind === "bluetooth" ? qsTr("Bluetooth headset microphone (lower quality while in use)") : page.kindWords(modelData)
                    checked: modelData.current === true
                    onPicked: Audio.setDefault(modelData.id)
                }
            }
        }
        SliderRow {
            label: qsTr("Volume")
            highText: page.inp.muted ? qsTr("Muted") : (page.inp.volume || 0) + "%"
            value: Math.min(100, page.inp.volume || 0)
            onMoved: (v) => Audio.setVolume(page.inp.id, Math.round(v))
        }
        // The level: 24 lights, the last six warn of too loud
        Item {
            width: parent.width
            height: 30
            Text { width: 70; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Level"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
            Row {
                id: lights
                x: 92; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 92 - 64
                spacing: 3
                readonly property int n: 24
                readonly property real w: (width - (n - 1) * spacing) / n
                Accessible.role: Accessible.ProgressBar
                Accessible.name: qsTr("Microphone level")
                Repeater {
                    model: lights.n
                    delegate: Rectangle {
                        required property int index
                        readonly property bool lit: index < Math.round(Audio.level * lights.n)
                        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                        width: lights.w; height: 8 + Math.round(10 * index / lights.n)
                        radius: page.c.square ? 0 : 2
                        color: !lit ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.1)) : page.c.mono ? page.c.text : index >= 18 ? page.c.warn : page.hue.mid
                        border.width: page.c.mono && !lit ? 1 : 0; border.color: page.c.text
                    }
                }
            }
            Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: page.inp.muted ? qsTr("Muted") : Audio.level > 0.02 ? qsTr("Hearing you") : qsTr("Quiet")
                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
        }
        Small {
            width: parent.width
            text: qsTr("Speak to see the level. The top bar shows a microphone light while an app listens.")
        }
    }

    // ---- Apps playing now ----
    Card {
        width: parent.width
        padding: 16
        spacing: 8
        Row {
            width: parent.width
            spacing: 10
            Text { id: appsTitle; text: qsTr("Apps playing now"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                   Accessible.role: Accessible.Heading; Accessible.name: text }
            Text { anchors.baseline: appsTitle.baseline; width: Math.max(0, Math.min(implicitWidth, parent.width - appsTitle.width - 10)); elide: Text.ElideRight; text: qsTr("Each with its own volume"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Item {
            visible: page.apps.length === 0
            width: parent.width; height: 44
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 32; height: 32; radius: page.c.square ? 0 : 16
                color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.05)
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2; color: page.c.muted; path: "M9 18V5l12-2v13 M9 18a3 3 0 1 1-6 0a3 3 0 0 1 6 0z M21 16a3 3 0 1 1-6 0a3 3 0 0 1 6 0z" }
            }
            Text { x: 44; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Nothing is playing."); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
        }
        Repeater {
            model: page.apps
            delegate: Item {
                id: app
                required property var modelData
                required property int index
                width: parent.width
                height: 44
                Rectangle { visible: app.index > 0; width: parent.width; height: 1; color: page.c.divider; opacity: 0.7 }
                Rectangle {
                    id: appLetter
                    anchors.verticalCenter: parent.verticalCenter
                    width: 30; height: 30; radius: page.c.square ? 0 : 8
                    color: page.c.mono ? page.c.bg : page.hue.soft
                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                    Text { anchors.centerIn: parent; text: (app.modelData.name || "?").charAt(0).toUpperCase(); color: page.hue.ink
                           font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                }
                Text { x: 42; width: 140; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: app.modelData.name
                       color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                ValueSlider {
                    x: 192
                    width: parent.width - 192 - 64
                    anchors.verticalCenter: parent.verticalCenter
                    name: qsTr("Volume of %1").arg(app.modelData.name)
                    value: Math.min(100, app.modelData.volume || 0)
                    onMoved: (v) => Audio.setVolume(app.modelData.id, Math.round(v))
                }
                Text { anchors.right: parent.right; width: 54; anchors.verticalCenter: parent.verticalCenter; text: app.modelData.muted ? qsTr("Muted") : (app.modelData.volume || 0) + "%"
                       color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.features: { "tnum": 1 } }
            }
        }
    }

    Text {
        width: parent.width; wrapMode: Text.Wrap
        text: qsTr("Mono sound is in Accessibility, under Hearing. Alert sounds and a click when the volume changes come next.")
        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
    }
}
