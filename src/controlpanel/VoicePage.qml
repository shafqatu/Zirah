import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Voice typing & reading (canvas "Voice typing & read
// aloud", board "Control Panel"), between Language & Region and
// Accessibility:
//   - the try-it strip: the microphone button (or Ctrl twice) types into
//     its box, and "Read it back" reads it aloud;
//   - Start and stop (Ctrl twice, Super+Y or another key; only while the
//     key is held) and What gets typed (As heard, With commands, Tidied: the
//     professor's tidying, only with his model);
//   - the listening model, as three cards (Small, Turbo, Base), shared with
//     live captions (CaptionsModels: downloads, in use);
//   - the reading voices for the person's languages, each with a sample,
//     the speed and "mark each word as it's said" (VoiceSettings);
//   - the privacy line.
// The shell keeps the settings (prefs voice.start, voice.hold, voice.typed,
// voice.model, read.speed, read.mark; voicetyping.h, readaloud.h).
Column {
    id: page
    property var host
    spacing: 18
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color blue: c.mono ? c.text : "#2563EB"
    readonly property color violet: c.mono ? c.text : "#7C3AED"
    readonly property color green: c.mono ? c.text : (t.dark ? "#4ADE80" : "#15803D")
    readonly property color amber: c.mono ? c.text : (t.dark ? "#FBBF24" : "#92400E")
    readonly property var hue: Paint.hue("#2563EB", t, c)
    readonly property var prefs: Appearance.prefs
    function pref(key, fallback) { const v = prefs[key]; return v === undefined ? fallback : v }
    function set(key, value) { const why = ControlPanel.setPref(key, value); if (why && host) host.toast(why) }

    Component.onCompleted: { CaptionsModels.refresh(); VoiceSettings.refresh() }
    Connections { target: CaptionsModels; function onMessage(text) { if (page.host) page.host.toast(text) } }
    Connections { target: VoiceSettings; function onMessage(text) { if (page.host) page.host.toast(text) } }

    // ---- the person's languages (Language & Region), for the voices ----
    readonly property var languages: {
        const own = String(pref("region.languages", "") || "").split(":").filter(l => l !== "")
        // (no choice made yet: the system's language; "C" is English)
        if (own.length === 0) own.push(Qt.locale().name === "C" || Qt.locale().name === "POSIX" ? "en_US" : Qt.locale().name)
        return own
    }
    readonly property bool english: String(languages[0]).split("_")[0] === "en"

    // ---- the listening models: Small, Turbo, Base (live captions' list) ----
    readonly property var allModels: CaptionsModels.models
    function model(id) { return allModels.find(m => m.id === id) || ({ id: id, mb: 0, present: false }) }
    readonly property bool turboFits: VoiceSettings.cores >= 4 && VoiceSettings.memoryGB >= 7.5
    readonly property string best: turboFits ? "large-v3-turbo-q5_0" : "small-q5_1"
    // Base: captions' own; English speakers' captions have the English one
    readonly property string baseId: english && model("base.en").present && !model("base").present ? "base.en" : "base"
    readonly property string chosenModel: pref("voice.model", "auto")
    // The one voice typing uses, as voicetyping.cpp picks it
    readonly property string inUse: {
        const order = []
        if (chosenModel !== "auto" && chosenModel !== "") order.push(chosenModel === "base" ? baseId : chosenModel)
        order.push(best, "large-v3-turbo-q5_0", "small-q5_1", "base")
        if (english) order.push("base.en")
        for (const id of order) if (model(id).present) return id
        return ""
    }
    readonly property var cards: [
        { id: "small-q5_1", name: qsTr("Small"), tag: best === "small-q5_1" ? qsTr("best for this computer") : qsTr("quick"),
          about: qsTr("Under a second per sentence on most computers. Fewer mistakes than captions’ Base. The pick on small ARM boards.") },
        { id: "large-v3-turbo-q5_0", name: qsTr("Turbo"), tag: best === "large-v3-turbo-q5_0" ? qsTr("best for this computer") : qsTr("needs 4 cores and 8 GB"),
          about: qsTr("Near the best Whisper there is, in every language. Needs 4 cores and 8 GB; about 1 s per sentence on a recent laptop.") },
        { id: baseId, name: qsTr("Base"), tag: model(baseId).present ? qsTr("already here") : qsTr("captions’ model"),
          about: qsTr("The captions model. Works today, but makes about twice the mistakes of Small outside English.") }
    ]
    readonly property real biggest: Math.max(1, ...cards.map(k => model(k.id).mb || 0))

    // ---- the voices ----
    // (the revision is really used: Qt's compiler drops a bare read, and the rows would never change)
    readonly property var rows: VoiceSettings.revision >= 0 ? VoiceSettings.rows(languages) : []
    readonly property string speed: String(pref("read.speed", "1.25"))
    readonly property bool markWords: pref("read.mark", true) === true
    // (as the AI's own pages read it: the compiled lookup on (Ai.status || {}).model fell over in Qt 6.8
    // when the AI's status arrived)
    readonly property var aiStatus: Ai.status || ({})
    readonly property bool tidyReady: Ai.present && !!aiStatus.model

    // ---- try it --------------------------------------------------------------------------
    Rectangle {
        id: tryStrip
        width: parent.width
        height: tryRow.implicitHeight + 36
        radius: c.square ? 0 : 14
        color: c.mono ? c.bg : "#0F172A"
        border.width: c.mono ? 2 : 0; border.color: c.text
        readonly property color ink: c.mono ? c.text : "#E2E8F0"
        readonly property color dim: c.mono ? c.text : "#94A3B8"
        Row {
            id: tryRow
            x: 22; y: 18
            width: parent.width - 44
            spacing: 18
            // The microphone: voice typing into the box beside it
            Rectangle {
                id: micButton
                width: 54; height: 54
                anchors.verticalCenter: parent.verticalCenter
                radius: c.square ? 0 : 27
                color: c.mono ? c.bg : (micArea.containsMouse ? "#1D4ED8" : "#2563EB")
                border.width: c.mono ? 2 : 0; border.color: c.text
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Try voice typing")
                PathIcon { anchors.centerIn: parent; size: 24; lineWidth: 2; color: c.mono ? c.text : "#FFFFFF"
                           path: "M12 3a3 3 0 0 1 3 3v6a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3z M5.5 11a6.5 6.5 0 0 0 13 0 M12 17.5V21" }
                MouseArea {
                    id: micArea
                    anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { tryBox.forceActiveFocus(); tryBox.cursorPosition = tryBox.length; VoiceSettings.startVoiceTyping() }
                }
                HoverTip { target: micButton; hovered: micArea.containsMouse; text: qsTr("Try voice typing") }
            }
            Column {
                width: parent.width - 54 - readBack.width - 36
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: qsTr("Try it here: press the button or Ctrl twice and say something")
                    color: tryStrip.dim; font.family: t.font; font.pixelSize: Theme.fs(13)
                }
                Item {
                    width: parent.width
                    height: Math.max(26, tryBox.contentHeight, tryHint.visible ? tryHint.contentHeight : 0)
                    TextEdit {
                        id: tryBox
                        width: parent.width
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        color: tryStrip.ink
                        selectionColor: c.mono ? c.text : "#2563EB"
                        selectedTextColor: c.mono ? c.bg : "#FFFFFF"
                        font.family: t.font; font.pixelSize: Theme.fs(18)
                        Accessible.role: Accessible.EditableText
                        Accessible.name: qsTr("Try voice typing here")
                        SpellCheck { field: "controlpanel/voice-try"; place: qsTr("the try-it box"); app: "Control Panel" }
                    }
                    Text {
                        id: tryHint
                        visible: tryBox.length === 0 && !tryBox.activeFocus
                        width: parent.width; wrapMode: Text.Wrap
                        text: "“" + qsTr("Testing one two three. New paragraph this works.") + "”"
                        color: tryStrip.dim; font.family: t.font; font.pixelSize: Theme.fs(18); font.italic: true
                    }
                }
            }
            Rectangle {
                id: readBack
                height: 38; width: rbRow.implicitWidth + 28
                anchors.verticalCenter: parent.verticalCenter
                radius: c.square ? 0 : 9
                color: c.mono ? c.bg : (rbArea.containsMouse ? "#273449" : "#1E293B")
                border.width: c.mono ? 2 : 1; border.color: c.mono ? c.text : "#334155"
                opacity: tryBox.length > 0 ? 1 : 0.55
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Read it back")
                Row {
                    id: rbRow
                    anchors.centerIn: parent
                    spacing: 8
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2; color: c.mono ? c.text : "#C4B5FD"
                               path: "M4 9.5h3.5L12 6v12l-4.5-3.5H4z M15.5 9a4 4 0 0 1 0 6" }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Read it back"); color: tryStrip.ink
                           font.family: t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                }
                MouseArea { id: rbArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: VoiceSettings.readBack(tryBox.text) }
            }
        }
    }

    // ---- start and stop; what gets typed ---------------------------------------------------------
    Row {
        width: parent.width
        spacing: 18
        Card {
            id: startCard
            width: (parent.width - 18) / 2
            height: Math.max(implicitHeight, typedCard.implicitHeight)
            padding: 14
            spacing: 12
            Text { text: qsTr("Start and stop"); color: c.text; font.family: t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold }
            Segmented {
                width: startCard.width - 28
                fontSize: 13
                itemHeight: 30
                options: [{ label: qsTr("Ctrl twice"), value: "ctrl" }, { label: qsTr("Super+Y"), value: "key" }, { label: qsTr("Other…"), value: "other" }]
                current: page.pref("voice.start", "ctrl")
                onPicked: (v) => {
                    if (v === "other") { page.set("voice.start", "key"); if (page.host) page.host.open("input/shortcuts") }
                    else page.set("voice.start", v)
                }
            }
            Row {
                spacing: 8
                Toggle { anchors.verticalCenter: parent.verticalCenter; name: qsTr("Only while the key is held")
                         checked: page.pref("voice.hold", false) === true; onToggled: (on) => page.set("voice.hold", on) }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Only while the key is held"); color: c.text
                       font.family: t.font; font.pixelSize: Theme.fs(13.5) }
            }
            Text {
                width: startCard.width - 28; wrapMode: Text.Wrap
                text: qsTr("Ctrl twice or Esc stops it, and so do 8 seconds of quiet. The microphone key on the on-screen keyboard and “Start voice typing” in Zirah’s apps work too.")
                color: c.muted; font.family: t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Card {
            id: typedCard
            width: (parent.width - 18) / 2
            height: Math.max(implicitHeight, startCard.implicitHeight)
            padding: 14
            spacing: 12
            Text { text: qsTr("What gets typed"); color: c.text; font.family: t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold }
            Segmented {
                width: typedCard.width - 28
                fontSize: 13
                itemHeight: 30
                options: [{ label: qsTr("As heard"), value: "heard" }, { label: qsTr("With commands"), value: "commands" },
                          { label: qsTr("Tidied"), value: "tidied" }]
                current: page.pref("voice.typed", "commands") === "tidied" && !page.tidyReady ? "commands" : page.pref("voice.typed", "commands")
                onPicked: (v) => {
                    if (v === "tidied" && !page.tidyReady) { if (page.host) page.host.toast(qsTr("Tidied needs the Professor’s model (Professor page).")); return }
                    page.set("voice.typed", v)
                }
            }
            Text {
                width: typedCard.width - 28; wrapMode: Text.Wrap
                text: {
                    const v = page.pref("voice.typed", "commands")
                    if (v === "heard") return qsTr("Every word as it was said, with Whisper’s own commas and full stops.")
                    if (v === "tidied" && page.tidyReady) return qsTr("The Professor tidies each round on this computer; the plain words show first. Say “make it shorter”, “more polite” or “as a list”.")
                    return qsTr("Drops um and uh. Say “new line”, “new paragraph”, “full stop”, “comma”, “question mark” or “scratch that”.")
                }
                color: c.muted; font.family: t.font; font.pixelSize: Theme.fs(12)
            }
            Text {
                visible: !page.tidyReady
                width: typedCard.width - 28; wrapMode: Text.Wrap
                text: qsTr("Tidied needs the Professor’s model (Professor page).")
                color: c.muted; font.family: t.font; font.pixelSize: Theme.fs(12.5)
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: if (page.host) page.host.open("ai") }
            }
        }
    }

    // ---- the listening model ---------------------------------------------------------------------
    Column {
        width: parent.width
        spacing: 10
        Row {
            spacing: 10
            Text { text: qsTr("Listening model"); color: c.text; font.family: t.font; font.pixelSize: Theme.fs(15.5); font.weight: Font.DemiBold }
            Text { anchors.baseline: parent.children[0].baseline; text: qsTr("one download serves every language; shared with live captions")
                   color: c.muted; font.family: t.font; font.pixelSize: Theme.fs(13) }
        }
        Row {
            width: parent.width
            spacing: 14
            Repeater {
                model: page.cards
                delegate: Rectangle {
                    id: mc
                    required property var modelData
                    readonly property var m: page.model(modelData.id)
                    readonly property bool used: page.inUse === modelData.id
                    readonly property bool bestOne: modelData.id === page.best
                    width: (parent.width - 28) / 3
                    height: mcCol.implicitHeight + 28
                    radius: c.square ? 0 : 12
                    color: used ? (c.mono ? c.bg : Paint.alpha("#2563EB", 0.06)) : (c.mono ? c.bg : c.card)
                    border.width: used || (bestOne && !page.inUse) ? 2 : 1
                    border.color: used || (bestOne && !page.inUse) ? page.blue : (c.mono ? c.text : c.cardBorder)
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.name + ", " + (m.mb || 0) + " MB"
                    Accessible.checked: used
                    Column {
                        id: mcCol
                        x: 16; y: 14; width: parent.width - 32
                        spacing: 8
                        Row {
                            spacing: 8
                            Text { anchors.verticalCenter: parent.verticalCenter; text: mc.modelData.name; color: c.text
                                   font.family: t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: tagText.implicitWidth + 14; height: tagText.implicitHeight + 4
                                radius: c.square ? 0 : 6
                                color: c.mono ? c.bg : mc.bestOne ? (t.dark ? "#1E3A8A" : "#DBEAFE") : mc.m.present ? (t.dark ? "#14532D" : "#DCFCE7") : (t.dark ? "#334155" : "#F1F5F9")
                                border.width: c.mono ? 1 : 0; border.color: c.text
                                Text { id: tagText; anchors.centerIn: parent; text: mc.modelData.tag
                                       color: c.mono ? c.text : mc.bestOne ? (t.dark ? "#BFDBFE" : "#1E40AF") : mc.m.present ? (t.dark ? "#BBF7D0" : "#166534") : (t.dark ? "#E2E8F0" : "#334155")
                                       font.family: t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                            }
                        }
                        // Its size, as a bar against the biggest
                        Row {
                            spacing: 8
                            Rectangle { anchors.verticalCenter: parent.verticalCenter; height: 8; radius: c.square ? 0 : 4
                                        width: Math.max(8, (mcCol.width - 70) * (mc.m.mb || 0) / page.biggest); color: page.blue }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: (mc.m.mb || 0) + " MB"; color: c.text
                                   font.family: t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: mc.modelData.about; color: c.muted
                               font.family: t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.1 }
                        // Downloading: how far
                        Rectangle {
                            visible: mc.m.fetching === true
                            width: parent.width; height: 6; radius: c.square ? 0 : 3
                            color: c.mono ? c.bg : c.divider
                            border.width: c.mono ? 1 : 0; border.color: c.text
                            Rectangle { width: parent.width * (mc.m.progress || 0) / 100; height: parent.height; radius: parent.radius; color: page.blue }
                        }
                        Text {
                            id: act
                            readonly property bool fits: mc.m.fits !== false && (mc.modelData.id !== "large-v3-turbo-q5_0" || page.turboFits)
                            text: mc.m.fetching ? (mc.m.waiting ? qsTr("Waiting for a network that isn’t metered") : qsTr("Downloading… %1%  ·  Stop").arg(mc.m.progress || 0))
                                : mc.used ? qsTr("In use ✓")
                                : mc.m.present ? qsTr("Use this")
                                : !fits ? qsTr("Needs more than this computer has")
                                : qsTr("Download")
                            color: mc.used ? page.green : (!mc.m.present && !fits && !mc.m.fetching) ? c.muted : page.blue
                            font.family: t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            Accessible.role: Accessible.Button
                            Accessible.name: text
                            MouseArea {
                                anchors.fill: parent; anchors.margins: -4
                                enabled: !mc.used && (mc.m.present || mc.m.fetching || act.fits)
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: {
                                    const id = mc.modelData.id
                                    if (mc.m.fetching) CaptionsModels.cancel(id)
                                    else if (mc.m.present) page.set("voice.model", id === "base.en" ? "base" : id)
                                    else { CaptionsModels.fetch(id); page.set("voice.model", id === "base.en" ? "base" : id) }
                                }
                            }
                        }
                        Text {
                            visible: (mc.m.error || "") !== ""
                            width: parent.width; wrapMode: Text.Wrap
                            text: mc.m.error || ""
                            color: t.danger || c.text; font.family: t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                }
            }
        }
    }

    // ---- the reading voices ---------------------------------------------------------------------
    Column {
        width: parent.width
        spacing: 10
        Item {
            id: voicesTop
            // The speed and the marking beside the heading, or under it when there's no room
            readonly property bool stacked: voicesHead.implicitWidth + speedRow.width + 24 > width
            width: parent.width
            height: stacked ? voicesHead.implicitHeight + 10 + speedRow.height : Math.max(voicesHead.implicitHeight, speedRow.height)
            Row {
                id: voicesHead
                y: voicesTop.stacked ? 0 : (parent.height - height) / 2
                spacing: 10
                Text { text: qsTr("Reading voices"); color: c.text; font.family: t.font; font.pixelSize: Theme.fs(15.5); font.weight: Font.DemiBold }
                Text { anchors.baseline: parent.children[0].baseline; text: qsTr("for the languages you use"); color: c.muted
                       font.family: t.font; font.pixelSize: Theme.fs(13) }
            }
            Row {
                id: speedRow
                x: voicesTop.stacked ? 0 : parent.width - width
                y: voicesTop.stacked ? voicesHead.implicitHeight + 10 : (parent.height - height) / 2
                spacing: 8
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Speed"); color: c.muted; font.family: t.font; font.pixelSize: Theme.fs(13) }
                Segmented {
                    anchors.verticalCenter: parent.verticalCenter
                    fontSize: 12
                    options: ["0.75", "1", "1.25", "1.5", "1.75", "2"].map(s => ({ label: s + "×", value: s }))
                    current: page.speed
                    onPicked: (v) => page.set("read.speed", v)
                }
                Item { width: 6; height: 1 }
                Toggle { anchors.verticalCenter: parent.verticalCenter; name: qsTr("Mark each word as it’s said")
                         checked: page.markWords; onToggled: (on) => page.set("read.mark", on) }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Mark each word as it’s said"); color: c.text
                       font.family: t.font; font.pixelSize: Theme.fs(13) }
            }
        }
        Rectangle {
            width: parent.width
            height: voiceList.implicitHeight
            radius: c.square ? 0 : 12
            color: c.mono ? c.bg : c.card
            border.width: 1; border.color: c.mono ? c.text : c.cardBorder
            clip: true
            Column {
                id: voiceList
                width: parent.width
                Repeater {
                    model: page.rows
                    delegate: Item {
                        id: vr
                        required property var modelData
                        required property int index
                        // The voice it reads with, and the natural one it shows (picked, else the first)
                        readonly property var natural: modelData.voices
                        readonly property var shown: natural.find(v => v.id === modelData.chosen) || natural[0] || null
                        readonly property bool robotic: !shown || !shown.present || String(modelData.chosen).startsWith("espeak:")
                        readonly property bool canSay: modelData.chosen !== ""
                        width: voiceList.width
                        height: Math.max(58, vrCol.implicitHeight + 22)
                        Rectangle { visible: vr.index > 0; width: parent.width; height: 1; color: c.mono ? c.text : c.divider }
                        Row {
                            x: 16; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 32
                            spacing: 14
                            // A sample, in the voice it reads with
                            Rectangle {
                                width: 34; height: 34
                                anchors.verticalCenter: parent.verticalCenter
                                radius: c.square ? 0 : 17
                                color: c.mono ? c.bg : !vr.canSay ? "#CBD5E1" : vr.robotic ? "#64748B" : page.violet
                                border.width: c.mono ? 2 : 0; border.color: c.text
                                Accessible.role: Accessible.Button
                                Accessible.name: qsTr("Play a sample in %1").arg(vr.modelData.name)
                                Shape {
                                    anchors.centerIn: parent; anchors.horizontalCenterOffset: 1
                                    width: 12; height: 12
                                    ShapePath { strokeColor: "transparent"; fillColor: c.mono ? c.text : "#FFFFFF"
                                                PathSvg { path: "M3 1.5v9l7.5-4.5z" } }
                                }
                                MouseArea { id: sampleMouse; anchors.fill: parent; enabled: vr.canSay; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: VoiceSettings.sample(vr.modelData.chosen, vr.modelData.language) }
                                HoverTip { target: sampleMouse; hovered: sampleMouse.containsMouse; text: qsTr("Play a sample in %1").arg(vr.modelData.name) }
                            }
                            Column {
                                width: 200
                                anchors.verticalCenter: parent.verticalCenter
                                Text { width: parent.width; elide: Text.ElideRight; color: c.text; font.family: t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                                       text: vr.modelData.name + (vr.shown && vr.shown.region ? " (" + vr.shown.region + ")" : "") }
                                Text {
                                    width: parent.width; elide: Text.ElideRight
                                    color: c.muted; font.family: t.font; font.pixelSize: Theme.fs(12.5)
                                    text: !vr.canSay ? qsTr("No voice yet")
                                        : !vr.robotic ? qsTr("Natural · %1").arg(vr.shown.gender === "man" ? qsTr("man") : qsTr("woman"))
                                        : vr.modelData.soon ? qsTr("Robotic for now")
                                        : vr.natural.length > 0 ? qsTr("Robotic until the natural voice is here")
                                        : qsTr("Robotic")
                                }
                            }
                            Column {
                                id: vrCol
                                width: parent.width - 34 - 200 - sizeText.width - actItem.width - 4 * 14
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 4
                                Text {
                                    width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                                    text: vr.modelData.sample ? "“" + vr.modelData.sample + "”" : ""
                                    color: c.mono ? c.text : (t.dark ? "#CBD5E1" : "#334155"); font.family: t.font; font.pixelSize: Theme.fs(13.5); font.italic: true
                                }
                                // Whose recordings, and their licence (CC BY and CC BY-SA ask for the credit)
                                Text {
                                    visible: !!vr.shown && (vr.shown.data || "") !== ""
                                    width: parent.width; elide: Text.ElideRight
                                    text: vr.shown ? qsTr("Recordings: %1 · %2").arg(vr.shown.data || "").arg(vr.shown.licence || "") : ""
                                    color: c.muted; font.family: t.font; font.pixelSize: Theme.fs(11)
                                }
                                // A natural voice downloading: how far
                                Rectangle {
                                    visible: !!vr.shown && vr.shown.fetching === true
                                    width: parent.width; height: 5; radius: c.square ? 0 : 3
                                    color: c.mono ? c.bg : c.divider
                                    border.width: c.mono ? 1 : 0; border.color: c.text
                                    Rectangle { width: parent.width * ((vr.shown && vr.shown.progress) || 0) / 100; height: parent.height; radius: parent.radius; color: page.violet }
                                }
                                Text {
                                    visible: !!vr.shown && ((vr.shown.error || "") !== "" || vr.shown.waiting === true)
                                    width: parent.width; wrapMode: Text.Wrap
                                    text: !vr.shown ? "" : vr.shown.waiting ? qsTr("Waiting for a network that isn’t metered; it goes on from %1%.").arg(vr.shown.progress || 0) : (vr.shown.error || "")
                                    color: vr.shown && vr.shown.waiting ? c.muted : (t.danger || c.text); font.family: t.font; font.pixelSize: Theme.fs(11.5)
                                }
                                // Other natural voices for this language
                                Row {
                                    visible: vr.natural.length > 1
                                    spacing: 6
                                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Also:"); color: c.muted; font.family: t.font; font.pixelSize: Theme.fs(12) }
                                    Repeater {
                                        model: vr.natural.filter(v => !vr.shown || v.id !== vr.shown.id)
                                        delegate: Text {
                                            required property var modelData
                                            text: modelData.name + (modelData.present ? "" : " · " + modelData.mb + " MB")
                                            color: page.blue; font.family: t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                                            font.underline: otherArea.containsMouse
                                            Accessible.role: Accessible.Button
                                            Accessible.name: modelData.present ? qsTr("Read %1 with %2").arg(vr.modelData.name).arg(modelData.name)
                                                                               : qsTr("Download the voice %1").arg(modelData.name)
                                            MouseArea {
                                                id: otherArea
                                                anchors.fill: parent; anchors.margins: -3; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    VoiceSettings.choose(vr.modelData.language, modelData.id)
                                                    if (!modelData.present && !modelData.fetching) VoiceSettings.fetch(modelData.id)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                            Text {
                                id: sizeText
                                anchors.verticalCenter: parent.verticalCenter
                                text: vr.shown ? vr.shown.mb + " MB" : vr.canSay ? qsTr("in Zirah") : ""
                                color: c.muted; font.family: t.font; font.pixelSize: Theme.fs(13)
                            }
                            Item {
                                id: actItem
                                width: 150; height: 34
                                anchors.verticalCenter: parent.verticalCenter
                                Text {
                                    id: vAct
                                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                    readonly property string kind: !vr.shown ? (vr.modelData.soon ? "soon" : "none")
                                                                   : vr.shown.fetching ? "fetching" : vr.shown.present ? "here" : "download"
                                    text: kind === "soon" ? qsTr("Natural: soon")
                                        : kind === "none" ? ""
                                        : kind === "fetching" ? qsTr("Stop · %1%").arg(vr.shown.progress || 0)
                                        : kind === "here" ? (vActArea.containsMouse ? qsTr("Remove…") : qsTr("Installed ✓"))
                                        : qsTr("Download")
                                    color: kind === "here" && !vActArea.containsMouse ? page.green : kind === "soon" ? page.amber : page.blue
                                    font.family: t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                                    Accessible.role: kind === "download" || kind === "fetching" ? Accessible.Button : Accessible.StaticText
                                    Accessible.name: kind === "download" ? qsTr("Download the %1 voice, %2 MB").arg(vr.modelData.name).arg(vr.shown ? vr.shown.mb : 0) : text
                                    MouseArea {
                                        id: vActArea
                                        anchors.fill: parent; anchors.margins: -4
                                        hoverEnabled: true
                                        enabled: vAct.kind === "download" || vAct.kind === "fetching" || vAct.kind === "here"
                                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: {
                                            if (vAct.kind === "download") { VoiceSettings.choose(vr.modelData.language, vr.shown.id); VoiceSettings.fetch(vr.shown.id) }
                                            else if (vAct.kind === "fetching") VoiceSettings.cancel(vr.shown.id)
                                            else if (vAct.kind === "here") VoiceSettings.remove(vr.shown.id)   // (an administrator's password first)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("Natural voices are Piper voices, downloaded once with your OK and checked against Zirah’s list; the others are eSpeak NG’s, already in Zirah. Who made each one: /usr/share/doc/zirah/read-aloud-voices.txt")
            color: c.muted; font.family: t.font; font.pixelSize: Theme.fs(12)
        }
    }

    Text {
        width: parent.width; wrapMode: Text.Wrap
        text: qsTr("Sound you speak and text read aloud never leave this computer and are never saved. The microphone light shows while voice typing listens. Not in password boxes, lock and sign-in screens, or during help from a friend.")
        color: c.muted; font.family: t.font; font.pixelSize: Theme.fs(12.5)
    }
}
