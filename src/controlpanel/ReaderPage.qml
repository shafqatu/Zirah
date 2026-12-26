import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Accessibility › Screen reader (canvas board AccessibilityMore,
// step "Reader settings"): the switch and a sample to hear the voice, the
// voice with its speed and pitch, the reader key (Caps Lock on laptops, Insert
// on desktops, each drawn), what to say while typing, how much punctuation,
// and braille displays (honestly: not yet). Zirah's own settings
// (ReaderSettings, ~/.config/zirah/reader.json); the shell turns them into
// Orca's and starts Orca (src/shell/reader.cpp). Before the add-on is here the
// page says what turning it on fetches. Loaded by AccessibilityPage.qml for the
// sub-page "reader" (`page.go("")` goes back).
Column {
    id: rp
    property var host
    property var page
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#7C3AED"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var deep: Paint.deep(hueColor, t, c)
    readonly property var s: ReaderSettings.settings
    readonly property bool on: (Appearance.prefs["a11y.reader"] === true) || ReaderSettings.state === "on" || ReaderSettings.state === "starting"
    readonly property bool busy: ReaderSettings.state === "getting" || ReaderSettings.state === "starting" || ReaderSettings.state === "stopping"
    readonly property var addon: Addons.get("orca")
    readonly property string voiceName: (s.voice && s.voice.label) ? s.voice.label : qsTr("English (UK)")
    function mb(bytes) { return bytes > 0 ? Math.max(1, Math.round(bytes / 1048576)) + " MB" : "" }
    function set(key, value) { ReaderSettings.set(key, value) }
    function turn(want) {
        const why = ControlPanel.setPref("a11y.reader", want)
        if (why && host) host.toast(why)
    }
    // How the shell's reader is: asked again every few seconds only while this page is open
    Component.onCompleted: { ReaderSettings.watching = true; ReaderSettings.refresh(); if (ReaderSettings.installed) ReaderSettings.loadVoices() }
    Component.onDestruction: ReaderSettings.watching = false

    // ---- pieces --------------------------------------------------------------------
    component KeyCap: Rectangle {
        property string label
        property bool onDeep: false
        width: capText.implicitWidth + 14; height: 22
        radius: rp.c.square ? 0 : 5
        color: onDeep ? rp.deep.chip : (rp.c.mono ? rp.c.bg : rp.c.card)
        border.width: 1
        border.color: onDeep ? rp.deep.chipBorder : (rp.c.mono ? rp.c.text : rp.c.cardBorder)
        Text { id: capText; anchors.centerIn: parent; text: parent.label; color: parent.onDeep ? rp.deep.text : rp.c.text
               font.family: rp.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
    }
    component Pill: Rectangle {
        id: pill
        property string label
        property bool picked: false
        signal chosen()
        width: pillText.implicitWidth + 22; height: 28
        radius: rp.c.square ? 0 : 14
        color: picked ? (rp.c.mono ? rp.c.text : Paint.alpha(rp.c.accent, 0.12)) : (pillMouse.containsMouse ? rp.c.hover : (rp.c.mono ? rp.c.bg : rp.c.segBg))
        border.width: 1
        border.color: picked ? (rp.c.mono ? rp.c.text : rp.c.accent) : (rp.c.mono ? rp.c.text : rp.c.cardBorder)
        Accessible.role: Accessible.RadioButton
        Accessible.name: label
        Accessible.checked: picked
        Text { id: pillText; anchors.centerIn: parent; text: pill.label
               color: pill.picked ? (rp.c.mono ? rp.c.bg : rp.c.accent) : rp.c.text
               font.family: rp.t.font; font.pixelSize: Theme.fs(12); font.weight: pill.picked ? Font.DemiBold : Font.Medium }
        MouseArea { id: pillMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pill.chosen() }
    }
    // The sample's sound, moving while it plays
    component Wave: Row {
        property color ink: "#FFFFFF"
        property bool moving: false
        spacing: 2
        height: 36
        Repeater {
            model: [10, 18, 28, 36, 24, 32, 16, 26, 12, 8]
            delegate: Rectangle {
                required property int modelData
                required property int index
                width: 3; radius: 1.5
                anchors.verticalCenter: parent.verticalCenter
                color: parent.ink
                height: modelData
                SequentialAnimation on height {
                    running: parent.moving && !Theme.reduceMotion
                    loops: Animation.Infinite
                    NumberAnimation { to: 6 + (index * 7) % 30; duration: 180 + index * 23 }
                    NumberAnimation { to: modelData; duration: 200 + index * 17 }
                }
            }
        }
    }

    // ---- the way back -------------------------------------------------------------------
    Row {
        spacing: 4
        Text {
            text: qsTr("Accessibility")
            color: backMouse.containsMouse ? rp.c.accent : rp.c.muted
            font.family: rp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
            font.underline: rp.c.mono && backMouse.containsMouse
            Accessible.role: Accessible.Link
            Accessible.name: qsTr("Back to Accessibility")
            MouseArea { id: backMouse; anchors.fill: parent; anchors.margins: -3; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: if (rp.page && rp.page.go) rp.page.go(""); else if (rp.host) rp.host.open("accessibility") }
        }
        Text { text: "›  " + qsTr("Screen reader"); color: rp.c.muted; font.family: rp.t.font; font.pixelSize: Theme.fs(12.5) }
    }

    // ---- the switch and the sample -------------------------------------------------------
    PageHero {
        width: parent.width
        hue: rp.hueColor
        deep: true
        padding: 16
        Item {
            width: parent.width
            height: Math.max(left.implicitHeight, sample.height)
            Column {
                id: left
                width: Math.min(300, parent.width * 0.4)
                spacing: 8
                Item {
                    width: parent.width; height: 26
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Screen reader"); color: rp.deep.text
                           font.family: rp.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                    Toggle {
                        id: readerSwitch
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        name: qsTr("Screen reader")
                        checked: rp.on
                        enabled: !rp.busy
                        onToggled: (want) => rp.turn(want)
                        // (its key anywhere: the caps below)
                        HoverHandler { id: readerSwitchHover }
                        HoverTip { target: readerSwitch; hovered: readerSwitchHover.hovered; text: qsTr("Screen reader") + " (Super+Alt+S)" }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Reads what has the focus and what you type, in Zirah’s apps, Firefox and the desktop.")
                    color: rp.deep.muted; font.family: rp.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.2
                }
                Flow {
                    width: parent.width
                    spacing: 4
                    KeyCap { label: qsTr("Super"); onDeep: true }
                    KeyCap { label: qsTr("Alt"); onDeep: true }
                    KeyCap { label: "S"; onDeep: true }
                    Text { height: 22; verticalAlignment: Text.AlignVCenter; leftPadding: 4; text: qsTr("turns it on or off anywhere")
                           color: rp.deep.muted; font.family: rp.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                // What's happening now, or why not (with Try again when the add-on didn't come)
                Text {
                    visible: text !== ""
                    width: parent.width; wrapMode: Text.Wrap
                    text: ReaderSettings.state === "getting" ? (ReaderSettings.progress > 0 ? qsTr("Getting the screen reader… %1%").arg(ReaderSettings.progress)
                                                                                            : qsTr("Getting the screen reader…"))
                        : ReaderSettings.state === "starting" ? qsTr("Starting…")
                        : ReaderSettings.state === "stopping" ? qsTr("Saying goodbye…")
                        : ReaderSettings.error
                    color: rp.deep.text; font.family: rp.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                }
                PushButton {
                    visible: ReaderSettings.state === "off" && ReaderSettings.error !== "" && !ReaderSettings.installed
                    text: qsTr("Try again")
                    fontSize: 12
                    onClicked: rp.turn(true)
                }
            }
            // The sample, or what turning it on fetches
            Rectangle {
                id: sample
                anchors.left: left.right; anchors.leftMargin: 20; anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: Math.max(72, sampleRow.implicitHeight + 24)
                radius: rp.c.square ? 0 : 10
                color: rp.deep.soft
                border.width: 1; border.color: rp.deep.chipBorder
                Row {
                    id: sampleRow
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 28
                    spacing: 12
                    Rectangle {
                        id: play
                        visible: ReaderSettings.installed
                        width: 40; height: 40; radius: rp.c.square ? 0 : 20
                        anchors.verticalCenter: parent.verticalCenter
                        color: rp.c.mono ? rp.c.bg : "#FFFFFF"
                        border.width: rp.c.mono ? 1 : 0; border.color: rp.c.text
                        Accessible.role: Accessible.Button
                        Accessible.name: ReaderSettings.playing ? qsTr("Stop the sample") : qsTr("Play a sample")
                        Shape {
                            anchors.centerIn: parent; width: 16; height: 16
                            preferredRendererType: Shape.CurveRenderer
                            ShapePath {
                                fillColor: rp.c.mono ? rp.c.text : "#6D28D9"; strokeColor: "transparent"
                                PathSvg { path: ReaderSettings.playing ? "M3 2h4v12H3z M9 2h4v12H9z" : "M4 2l10 6-10 6z" }
                            }
                        }
                        MouseArea { id: playMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: ReaderSettings.playSample(qsTr("Hello, this is how I sound. %1").arg(rp.voiceName), "Hello, this is how I sound.") }
                        HoverTip { target: play; hovered: playMouse.containsMouse; text: ReaderSettings.playing ? qsTr("Stop the sample") : qsTr("Play a sample") }
                    }
                    Column {
                        width: parent.width - (play.visible ? 52 : 0) - (wave.visible ? wave.width + 12 : 0)
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: ReaderSettings.installed ? qsTr("“Hello, this is how I sound.”")
                                : qsTr("The screen reader is an add-on")
                            color: rp.deep.text; font.family: rp.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: ReaderSettings.installed ? qsTr("eSpeak NG · %1 · on this computer").arg(rp.voiceName)
                                : rp.addon.downloadSize ? qsTr("Turning it on fetches it: %1 to download (Orca, speech-dispatcher and the eSpeak NG voices), with an administrator’s password. Nothing is sent anywhere.").arg(rp.mb(rp.addon.downloadSize))
                                : qsTr("Turning it on fetches it: about 24 MB to download (Orca, speech-dispatcher and the eSpeak NG voices), with an administrator’s password. Nothing is sent anywhere.")
                            color: rp.deep.muted; font.family: rp.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                    Wave {
                        id: wave
                        visible: ReaderSettings.installed
                        anchors.verticalCenter: parent.verticalCenter
                        ink: rp.c.mono ? rp.deep.text : "#C4B5FD"
                        moving: ReaderSettings.playing
                    }
                }
            }
        }
    }

    // ---- voice, speed and pitch; the reader key ----------------------------------------------
    Row {
        width: parent.width
        spacing: 12
        Card {
            width: (parent.width - 12) * 0.6
            padding: 14
            spacing: 10
            opacity: ReaderSettings.installed ? 1 : 0.6
            Text { text: qsTr("Voice"); color: rp.c.text; font.family: rp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Flow {
                width: parent.width
                spacing: 6
                Repeater {
                    // The person's language's voices first; before the add-on, the board's three
                    model: {
                        const v = ReaderSettings.voices
                        if (!v.length) return [{ label: qsTr("English (UK)"), name: "", lang: "en", dialect: "GB" }]
                        const quick = v.slice(0, 3)
                        const mine = rp.s.voice
                        if (mine && mine.name && !quick.some(x => x.name === mine.name && x.variant === mine.variant)) quick[2] = mine
                        return quick
                    }
                    delegate: Pill {
                        required property var modelData
                        label: modelData.label
                        picked: rp.s.voice ? (rp.s.voice.name === modelData.name && (rp.s.voice.variant || "") === (modelData.variant || ""))
                                           : modelData.name === ""
                        onChosen: rp.set("voice", modelData)
                    }
                }
                Pill {
                    label: qsTr("More voices…")
                    visible: ReaderSettings.voices.length > 3
                    onChosen: if (rp.host) rp.host.picker.open(qsTr("Voice"),
                                  ReaderSettings.voices.map((v, i) => ({ value: i, label: v.label, sub: v.lang + (v.dialect ? "-" + v.dialect : "") })),
                                  -1, (i) => rp.set("voice", ReaderSettings.voices[i]))
                }
            }
            Repeater {
                model: [{ key: "rate", label: qsTr("Speed"), words: [qsTr("Slow"), qsTr("Steady"), qsTr("Middle"), qsTr("Quick"), qsTr("Very quick")] },
                        { key: "pitch", label: qsTr("Pitch"), words: [qsTr("Low"), qsTr("Lower"), qsTr("Middle"), qsTr("Higher"), qsTr("High")] }]
                delegate: Item {
                    required property var modelData
                    width: parent.width; height: 26
                    readonly property int value: rp.s[modelData.key] === undefined ? 50 : rp.s[modelData.key]
                    Text { id: sliderLabel; width: 52; anchors.verticalCenter: parent.verticalCenter; text: modelData.label
                           color: rp.c.text; font.family: rp.t.font; font.pixelSize: Theme.fs(12) }
                    ValueSlider {
                        anchors.left: sliderLabel.right; anchors.right: sliderWord.left; anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        name: modelData.label
                        value: parent.value
                        enabled: ReaderSettings.installed
                        onMoved: (v) => rp.set(modelData.key, Math.round(v))
                    }
                    Text { id: sliderWord; width: 74; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                           horizontalAlignment: Text.AlignRight
                           text: modelData.words[Math.min(4, Math.floor(parent.value / 20.01))]
                           color: rp.c.muted; font.family: rp.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
        }
        Card {
            width: (parent.width - 12) * 0.4
            padding: 14
            spacing: 10
            Text { text: qsTr("Reader key"); color: rp.c.text; font.family: rp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Row {
                width: parent.width
                spacing: 8
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("Reader key")
                Repeater {
                    model: [{ v: "capslock", cap: qsTr("Caps Lock"), label: qsTr("Laptop"), sub: qsTr("Twice: Caps Lock itself") },
                            { v: "insert", cap: qsTr("Insert", "key"), label: qsTr("Desktop"), sub: qsTr("Or 0 on the number pad") }]
                    delegate: Rectangle {
                        id: keyChoice
                        required property var modelData
                        readonly property bool picked: (rp.s.key || "capslock") === modelData.v
                        width: (parent.width - 8) / 2
                        height: keyCol.implicitHeight + 20
                        radius: rp.c.itemRadius
                        color: picked ? (rp.c.mono ? rp.c.bg : Paint.alpha(rp.c.accent, 0.08)) : (rp.c.mono ? rp.c.bg : rp.c.card)
                        border.width: picked ? 2 : 1
                        border.color: picked ? (rp.c.mono ? rp.c.text : rp.c.accent) : rp.c.cardBorder
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.cap + ", " + modelData.label
                        Accessible.checked: picked
                        Column {
                            id: keyCol
                            anchors.centerIn: parent
                            width: parent.width - 16
                            spacing: 6
                            // The key itself, raised
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: Math.max(72, capLabel.implicitWidth + 22); height: 32
                                radius: rp.c.square ? 0 : 6
                                color: rp.c.mono ? rp.c.bg : rp.t.dark ? "#3F3F46" : "#FFFFFF"
                                border.width: 1; border.color: rp.c.mono ? rp.c.text : rp.t.dark ? "#52525B" : "#CBD5E1"
                                Rectangle { visible: !rp.c.mono; anchors.bottom: parent.bottom; width: parent.width; height: 3; radius: parent.radius
                                            color: rp.t.dark ? "#27272A" : "#E2E8F0"; opacity: 0.9 }
                                Text { id: capLabel; anchors.centerIn: parent; anchors.verticalCenterOffset: -1; text: keyChoice.modelData.cap
                                       color: rp.c.mono ? rp.c.text : rp.t.dark ? "#F4F4F5" : "#0F172A"
                                       font.family: rp.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            }
                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: keyChoice.modelData.label
                                   color: rp.c.text; font.family: rp.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: keyChoice.modelData.sub
                                   color: rp.c.muted; font.family: rp.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: rp.set("key", keyChoice.modelData.v) }
                    }
                }
            }
        }
    }

    // ---- while typing, punctuation, braille ---------------------------------------------------
    Row {
        width: parent.width
        spacing: 12
        Card {
            width: (parent.width - 24) / 3
            padding: 12
            spacing: 8
            Text { text: qsTr("While typing, say"); color: rp.c.text; font.family: rp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Segmented {
                fontSize: 11.5; itemHeight: 24
                options: [{ label: qsTr("Letters"), value: "letters" }, { label: qsTr("Words"), value: "words" },
                          { label: qsTr("Both"), value: "both" }, { label: qsTr("Nothing"), value: "nothing" }]
                current: rp.s.typing || "words"
                onPicked: (v) => rp.set("typing", v)
            }
        }
        Card {
            width: (parent.width - 24) / 3
            padding: 12
            spacing: 8
            Text { text: qsTr("Punctuation"); color: rp.c.text; font.family: rp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Segmented {
                fontSize: 11.5; itemHeight: 24
                options: [{ label: qsTr("None"), value: "none" }, { label: qsTr("Some"), value: "some" },
                          { label: qsTr("Most"), value: "most" }, { label: qsTr("All"), value: "all" }]
                current: rp.s.punctuation || "some"
                onPicked: (v) => rp.set("punctuation", v)
            }
        }
        // Braille: BRLTTY isn't in Zirah yet, and the page says so
        Rectangle {
            width: (parent.width - 24) / 3
            height: Math.max(brailleCol.implicitHeight + 24, 70)
            radius: rp.c.radius
            color: rp.c.mono ? rp.c.bg : rp.c.card
            border.width: 1.5; border.color: rp.c.divider
            Column {
                id: brailleCol
                x: 12; y: 12; width: parent.width - 24
                spacing: 5
                Text { text: qsTr("Braille display"); color: rp.c.text; font.family: rp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: ReaderSettings.braille !== ""
                          ? qsTr("%1 is plugged in, but Zirah can’t use braille displays yet: BRLTTY, which drives them, isn’t in Zirah.").arg(ReaderSettings.braille)
                          : qsTr("None found. Braille displays need BRLTTY, which isn’t in Zirah yet; speech works without it.")
                    color: rp.c.muted; font.family: rp.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.15
                }
            }
        }
    }

    // ---- the speech panel, and what Zirah does -------------------------------------------------
    Card {
        width: parent.width
        padding: 12
        Item {
            width: parent.width; height: Math.max(panelWords.implicitHeight, 24)
            Column {
                id: panelWords
                width: parent.width - 60
                spacing: 2
                Text { text: qsTr("Show what it says"); color: rp.c.text; font.family: rp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap
                       text: qsTr("A panel at the bottom of the screen shows the words, for anyone helping. Ctrl stops the speech; the reader key and H teaches the keys.")
                       color: rp.c.muted; font.family: rp.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: qsTr("Show what it says")
                     checked: rp.s.panel !== false; onToggled: (want) => rp.set("panel", want) }
        }
    }
    Row {
        width: parent.width
        spacing: 8
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; color: rp.c.muted; path: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v6 M12 7.5h.01" }
        Text {
            width: parent.width - 22; wrapMode: Text.Wrap
            text: qsTr("Zirah runs Orca, GNOME’s screen reader, and draws its settings and speech panel; Orca’s own windows never open. Apps opened before the reader was on may need opening again.")
            color: rp.c.muted; font.family: rp.t.font; font.pixelSize: Theme.fs(12)
        }
    }
}
