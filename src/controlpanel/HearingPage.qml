import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Accessibility › Hearing (canvas board AccessibilityMore,
// step "Hearing"): live captions with a picture of the bar over a call, which
// sound they listen to, the speech model (whisper.cpp, downloaded only with
// your OK, run in the AI engine's walls with no network: src/captions), the
// visual alerts (flash the window or the screen when a sound would alert you:
// pref a11y.alert, drawn by the shell's AlertFlash.qml), mono sound and
// balance. The shell keeps captions and mono sound (prefs a11y.captions,
// a11y.mono; src/shell/captions.cpp); which sound and which model are in
// ~/.config/zirah/captions.json (CaptionsModels, captionsmodels.h); balance
// is the output's own (Sound). Loaded by AccessibilityPage.qml for the
// sub-page "hearing" (`page.go("")` goes back).
Column {
    id: hp
    property var host
    property var page
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#0D9488"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var prefs: Appearance.prefs
    function pref(key, fallback) { const v = prefs[key]; return v === undefined ? fallback : v }
    function set(key, value) { const why = ControlPanel.setPref(key, value); if (why && host) host.toast(why) }
    readonly property bool captions: pref("a11y.captions", false) === true
    readonly property string alert: pref("a11y.alert", "none")
    readonly property bool mono: pref("a11y.mono", false) === true
    readonly property color ink: c.mono ? c.text : hue.ink
    readonly property color teal: c.mono ? c.text : hueColor

    // The person's first language: English gets the English-only models
    readonly property string language: {
        const first = String(pref("region.languages", "") || "").split(":")[0] || Qt.locale().name
        return first.split("_")[0].toLowerCase()
    }
    readonly property bool english: language === "en"
    // (voice typing's own models, Small and Turbo, are on the Voice typing & reading page)
    readonly property var models: CaptionsModels.models.filter(m => !m.voice && (english ? m.language === "en" : m.language !== "en"))
    readonly property var present: models.filter(m => m.present)
    // The one captions use: the one picked, else the best one here, else the first
    readonly property string inUse: {
        if (CaptionsModels.chosen !== "" && models.some(m => m.id === CaptionsModels.chosen && m.present)) return CaptionsModels.chosen
        if (present.length) return present[0].id
        return models.length ? models[0].id : ""
    }
    readonly property bool needsModel: present.length === 0
    property bool askDownload: false
    readonly property var out: Audio.output

    Component.onCompleted: { Audio.watching = true; CaptionsModels.refresh() }
    Component.onDestruction: Audio.watching = false
    Connections { target: CaptionsModels; function onMessage(text) { if (hp.host) hp.host.toast(text) } }

    function turnOn(on) {
        set("a11y.captions", on)
        askDownload = on && needsModel && !models.some(m => m.fetching)
    }

    // ---- the way back -------------------------------------------------------------------
    Row {
        spacing: 4
        visible: hp.page !== undefined && hp.page !== null
        Text {
            text: qsTr("Accessibility")
            color: backMouse.containsMouse ? hp.c.accent : hp.c.muted
            font.family: hp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
            font.underline: hp.c.mono && backMouse.containsMouse
            Accessible.role: Accessible.Link
            Accessible.name: qsTr("Back to Accessibility")
            MouseArea { id: backMouse; anchors.fill: parent; anchors.margins: -3; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: if (hp.page && hp.page.go) hp.page.go("") }
        }
        Text { text: "›  " + qsTr("Hearing"); color: hp.c.muted; font.family: hp.t.font; font.pixelSize: Theme.fs(12.5) }
    }

    // ---- live captions: the switch, the sound, a picture ------------------------------------
    PageHero {
        width: parent.width
        hue: hp.hueColor
        padding: 16
        Row {
            width: parent.width
            spacing: 20
            Column {
                width: 300
                spacing: 10
                Item {
                    width: parent.width; height: 30
                    Rectangle {
                        id: ccBox
                        width: 30; height: 30
                        radius: hp.c.square ? 0 : 8
                        color: hp.c.mono ? hp.c.bg : hp.hueColor
                        border.width: hp.c.mono ? 1 : 0; border.color: hp.c.text
                        PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 2; color: hp.c.mono ? hp.c.text : "#FFFFFF"
                                   path: "M3 6h18v12H3z M10.5 10.2a2.5 2.5 0 1 0 0 3.6 M17 10.2a2.5 2.5 0 1 0 0 3.6" }
                    }
                    Text { x: 40; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Live captions"); color: hp.c.text
                           font.family: hp.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                    Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: qsTr("Live captions")
                             checked: hp.captions; onToggled: (on) => hp.turnOn(on) }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Words for any sound this computer plays: calls, videos, the web. Worked out on this computer; nothing is saved or sent.")
                    color: hp.c.muted; font.family: hp.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.15
                }
                Row {
                    spacing: 8
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Listen to"); color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(12) }
                    Segmented {
                        anchors.verticalCenter: parent.verticalCenter
                        options: [{ label: qsTr("Computer sound"), value: "output" }, { label: qsTr("Microphone"), value: "mic" }]
                        current: CaptionsModels.source
                        fontSize: 11.5
                        onPicked: (v) => CaptionsModels.setSource(v)
                    }
                }
                Text {
                    visible: CaptionsModels.source === "mic"
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("The microphone light shows while captions listen to it, and Privacy’s microphone switch still applies.")
                    color: hp.c.muted; font.family: hp.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            // The bar over a call: what captions look like
            Rectangle {
                id: screen
                width: parent.width - 320; height: 150
                radius: hp.c.square ? 0 : 8
                clip: true
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("Picture: live captions under a video call")
                border.width: hp.c.mono ? 1 : 0; border.color: hp.c.text
                gradient: Gradient {
                    orientation: Gradient.Vertical
                    GradientStop { position: 0; color: hp.c.mono ? "#FFFFFF" : hp.t.dark ? "#18181B" : "#CBD5E1" }
                    GradientStop { position: 1; color: hp.c.mono ? "#FFFFFF" : hp.t.dark ? "#18181B" : "#94A3B8" }
                }
                // Mono: the dither of the board
                Grid {
                    visible: hp.c.mono
                    anchors.fill: parent
                    columns: Math.ceil(width / 4)
                    Repeater {
                        model: hp.c.mono ? Math.ceil(screen.width / 4) * Math.ceil(screen.height / 4) : 0
                        delegate: Item {
                            width: 4; height: 4
                            Rectangle { width: 2; height: 2; color: "#000000" }
                            Rectangle { x: 2; y: 2; width: 2; height: 2; color: "#000000" }
                        }
                    }
                }
                Rectangle { x: 24; y: 16; width: 200; height: 84; radius: hp.c.square ? 0 : 4; color: hp.c.mono ? "#FFFFFF" : "#1F2937"
                            border.width: hp.c.mono ? 1 : 0; border.color: "#000000" }
                Rectangle { x: 36; y: 30; width: 80; height: 56; radius: hp.c.square ? 0 : 4; color: hp.c.mono ? "#000000" : "#374151"
                    Rectangle { anchors.centerIn: parent; width: 22; height: 22; radius: 11; color: hp.c.mono ? "#FFFFFF" : "#0EA5E9" } }
                Rectangle { x: 124; y: 30; width: 88; height: 56; radius: hp.c.square ? 0 : 4; color: hp.c.mono ? "#000000" : "#374151"
                    Rectangle { anchors.centerIn: parent; width: 22; height: 22; radius: 11; color: hp.c.mono ? "#FFFFFF" : "#F59E0B" } }
                Rectangle {
                    x: 50; width: parent.width - 80; height: capLine.implicitHeight + 12
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 14
                    radius: hp.c.square ? 0 : 4
                    color: hp.c.mono ? "#000000" : Qt.rgba(10 / 255, 10 / 255, 12 / 255, 0.88)
                    Text {
                        id: capLine
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 20; elide: Text.ElideRight
                        textFormat: Text.StyledText
                        text: "<b><font color='" + (hp.c.mono ? "#FFFFFF" : "#5EEAD4") + "'>Sam:</font></b> " + qsTr("We could move the review to Thursday")
                        color: "#FFFFFF"; font.family: hp.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                // What captions are doing now
                Rectangle {
                    anchors { right: parent.right; top: parent.top; margins: 8 }
                    visible: hp.captions
                    width: stateText.implicitWidth + 16; height: 20
                    radius: hp.c.square ? 0 : 10
                    color: hp.c.mono ? "#000000" : hp.hueColor
                    Text { id: stateText; anchors.centerIn: parent; color: "#FFFFFF"; font.family: hp.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                           text: hp.needsModel ? qsTr("Waiting for the speech model") : CaptionsModels.source === "mic" ? qsTr("On · microphone") : qsTr("On · computer sound") }
                }
            }
        }
    }

    // ---- the model, and alerts you can see ----------------------------------------------
    Row {
        width: parent.width
        spacing: 12
        Card {
            id: modelCard
            width: (parent.width - 12) * 0.44
            height: Math.max(implicitHeight, alertCard.implicitHeight)
            padding: 14
            spacing: 8
            Text { text: qsTr("Speech model"); color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Repeater {
                model: [
                    { ok: true, title: qsTr("Whisper, on this computer."), text: qsTr("whisper.cpp with OpenAI’s Whisper model (%1), downloaded once with your OK.").arg(CaptionsModels.license || "MIT") },
                    { ok: true, title: qsTr("Walled like the AI engine."), text: qsTr("A sandboxed service of its own with no network, checked at every start; the sound never leaves.") },
                    { ok: hp.english, title: hp.english ? qsTr("English.") : qsTr("Other languages."),
                      text: hp.english ? qsTr("The English models; other languages use the multilingual ones.") : qsTr("The multilingual models; quality varies by language.") }]
                delegate: Row {
                    required property var modelData
                    width: modelCard.width - 28
                    spacing: 8
                    Rectangle {
                        width: 16; height: 16; radius: hp.c.square ? 0 : 8; y: 1
                        color: hp.c.mono ? hp.c.bg : modelData.ok ? "#DCFCE7" : "#FEF3C7"
                        border.width: hp.c.mono ? 1 : 0; border.color: hp.c.text
                        PathIcon { anchors.centerIn: parent; size: 10; lineWidth: 3; color: hp.c.mono ? hp.c.text : modelData.ok ? "#166534" : "#92400E"
                                   path: modelData.ok ? "M5 12l5 5 9-10" : "M12 7v6 M12 17h.01" }
                    }
                    Text {
                        width: parent.width - 24; wrapMode: Text.Wrap
                        textFormat: Text.StyledText
                        text: "<b>" + modelData.title + "</b> " + modelData.text
                        color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
            // Turned on with no model here: the question, once
            Rectangle {
                visible: hp.askDownload && hp.needsModel
                width: modelCard.width - 28
                height: askCol.implicitHeight + 20
                radius: hp.c.square ? 0 : 8
                color: hp.c.mono ? hp.c.bg : hp.hue.soft
                border.width: 1; border.color: hp.c.mono ? hp.c.text : hp.hue.border
                Column {
                    id: askCol
                    x: 10; y: 10; width: parent.width - 20
                    spacing: 8
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        readonly property var m: hp.models.length ? hp.models[0] : ({})
                        text: qsTr("Download the speech model? %1 MB from the whisper.cpp project, checked against Zirah’s list before it is used.").arg(m.mb || 0)
                        color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Row {
                        spacing: 8
                        PushButton { primary: true; fontSize: 12; text: qsTr("Download"); onClicked: { hp.askDownload = false; if (hp.models.length) CaptionsModels.fetch(hp.models[0].id) } }
                        PushButton { fontSize: 12; text: qsTr("Not now"); onClicked: hp.askDownload = false }
                    }
                }
            }
            // The models for this language: in use, here, downloading, or not here
            Repeater {
                model: hp.models
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    readonly property bool used: modelData.id === hp.inUse && modelData.present
                    width: modelCard.width - 28
                    height: rowCol.implicitHeight + 16
                    radius: hp.c.square ? 0 : 8
                    color: used ? (hp.c.mono ? hp.c.bg : Paint.alpha(hp.hueColor, 0.08)) : "transparent"
                    border.width: used ? 2 : 1
                    border.color: used ? hp.teal : (hp.c.mono ? hp.c.text : hp.c.cardBorder)
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.name + ", " + modelData.mb + " MB"
                    Accessible.checked: used
                    MouseArea { anchors.fill: parent; enabled: modelData.present && !row.used; cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: CaptionsModels.choose(modelData.id) }
                    Column {
                        id: rowCol
                        x: 10; y: 8; width: parent.width - 20
                        spacing: 4
                        Item {
                            width: parent.width; height: Math.max(nameCol.implicitHeight, action.height)
                            Column {
                                id: nameCol
                                width: parent.width - action.width - 8
                                Text { text: modelData.name + " · " + modelData.mb + " MB" + (row.used ? "  ·  " + qsTr("in use") : "")
                                       color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.what; color: hp.c.muted; font.family: hp.t.font; font.pixelSize: Theme.fs(11) }
                            }
                            PushButton {
                                id: action
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                fontSize: 11.5
                                primary: !modelData.present && !modelData.fetching
                                enabled: modelData.present || modelData.fetching || modelData.fits !== false
                                text: modelData.fetching ? qsTr("Stop") : modelData.present ? qsTr("Remove…") : qsTr("Download")
                                onClicked: modelData.fetching ? CaptionsModels.cancel(modelData.id)
                                         : modelData.present ? CaptionsModels.remove(modelData.id) : CaptionsModels.fetch(modelData.id)
                            }
                        }
                        // Downloading: how far
                        Rectangle {
                            visible: modelData.fetching
                            width: parent.width; height: 6; radius: hp.c.square ? 0 : 3
                            color: hp.c.mono ? hp.c.bg : hp.c.divider
                            border.width: hp.c.mono ? 1 : 0; border.color: hp.c.text
                            Rectangle { width: parent.width * (modelData.progress || 0) / 100; height: parent.height; radius: parent.radius; color: hp.teal }
                        }
                        Text {
                            visible: modelData.fetching || (modelData.error || "") !== "" || (!modelData.present && modelData.fits === false)
                            width: parent.width; wrapMode: Text.Wrap
                            text: modelData.waiting ? qsTr("Waiting for a network that isn’t metered; it goes on from %1%.").arg(modelData.progress || 0)
                                  : modelData.fetching ? qsTr("Downloading… %1%").arg(modelData.progress || 0)
                                  : (!modelData.present && modelData.fits === false) ? qsTr("Needs more memory than this computer has to spare.")
                                  : modelData.error
                            color: modelData.fetching ? hp.c.muted : (hp.t.danger || hp.c.text)
                            font.family: hp.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                }
            }
        }

        Card {
            id: alertCard
            width: (parent.width - 12) * 0.56
            height: Math.max(implicitHeight, modelCard.implicitHeight)
            padding: 14
            spacing: 10
            Text { text: qsTr("When a sound alerts you, also"); color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Row {
                width: alertCard.width - 28
                spacing: 8
                Repeater {
                    model: [{ v: "window", label: qsTr("Flash the window") }, { v: "screen", label: qsTr("Flash the screen") }, { v: "none", label: qsTr("Nothing") }]
                    delegate: Rectangle {
                        id: choice
                        required property var modelData
                        readonly property bool on: hp.alert === modelData.v
                        width: (alertCard.width - 28 - 16) / 3; height: pic.height + label.implicitHeight + 24
                        radius: hp.c.itemRadius
                        color: on ? (hp.c.mono ? hp.c.bg : Paint.alpha(hp.c.accent, 0.08)) : (hp.c.mono ? hp.c.bg : hp.c.card)
                        border.width: on ? 2 : 1
                        border.color: on ? (hp.c.mono ? hp.c.text : hp.c.accent) : hp.c.cardBorder
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.label
                        Accessible.checked: on
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: hp.set("a11y.alert", choice.modelData.v) }
                        // A small screen with a window; what flashes is drawn lit
                        Rectangle {
                            id: pic
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 8
                            width: Math.min(108, parent.width - 16); height: 64
                            radius: hp.c.square ? 0 : 4
                            clip: true
                            color: choice.modelData.v === "screen" ? (hp.c.mono ? "#000000" : "#FDE68A") : (hp.c.mono ? "#FFFFFF" : hp.t.dark ? "#27272A" : "#E2E8F0")
                            border.width: 1; border.color: hp.c.mono ? hp.c.text : hp.c.cardBorder
                            Rectangle {
                                x: 14; y: 10; width: parent.width - 38; height: 44
                                radius: hp.c.square ? 0 : 3
                                color: "#FFFFFF"
                                border.width: choice.modelData.v === "window" ? 2 : 1
                                border.color: choice.modelData.v === "window" ? (hp.c.mono ? "#000000" : "#F59E0B") : (hp.c.mono ? "#000000" : Qt.rgba(0.06, 0.09, 0.16, 0.12))
                                Rectangle { width: parent.width; height: 9; radius: parent.radius
                                            color: choice.modelData.v === "window" ? (hp.c.mono ? "#000000" : "#F59E0B") : (hp.c.mono ? "#000000" : "#CBD5E1") }
                            }
                            // The window's glow
                            Rectangle {
                                visible: choice.modelData.v === "window" && !hp.c.mono
                                x: 11; y: 7; width: parent.width - 32; height: 50
                                radius: hp.c.square ? 0 : 5
                                color: "transparent"; border.width: 3; border.color: Qt.rgba(245 / 255, 158 / 255, 11 / 255, 0.45)
                            }
                        }
                        Text {
                            id: label
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.top: pic.bottom; anchors.topMargin: 7
                            text: choice.modelData.label
                            color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(11.5); font.weight: choice.on ? Font.DemiBold : Font.Medium
                        }
                    }
                }
            }
            Text {
                width: alertCard.width - 28; wrapMode: Text.Wrap
                text: qsTr("For Zirah’s alert sounds, notifications that ring, and Terminal’s bell.")
                color: hp.c.muted; font.family: hp.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }

    // ---- mono sound and balance ------------------------------------------------------------
    Card {
        width: parent.width
        padding: 14
        Item {
            width: parent.width - 28; height: 28
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 18
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Mono sound"); color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Toggle { anchors.verticalCenter: parent.verticalCenter; name: qsTr("Mono sound"); checked: hp.mono; onToggled: (on) => hp.set("a11y.mono", on) }
                }
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    visible: hp.out.balance !== undefined
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Balance"); color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Left"); color: hp.c.muted; font.family: hp.t.font; font.pixelSize: Theme.fs(12) }
                    ValueSlider {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 200
                        name: qsTr("Balance")
                        from: -1; to: 1; step: 0.1
                        centered: true
                        value: hp.out.balance || 0
                        onMoved: (v) => Audio.setBalance(hp.out.id, v)
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Right"); color: hp.c.muted; font.family: hp.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
            Text {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, parent.width - 640); horizontalAlignment: Text.AlignRight; elide: Text.ElideRight
                text: hp.out.name ? qsTr("For %1").arg(hp.out.desc || hp.out.name) : qsTr("No output found")
                color: hp.c.muted; font.family: hp.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }
}
