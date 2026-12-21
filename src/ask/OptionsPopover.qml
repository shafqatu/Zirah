import QtQuick
import Zirah.Ui

// Style and options for this chat (board AIWindowMore "Options"): how the
// professor writes (Plain, Short, Teacher, Formal, or Your own words), Think
// it through, how inventive, which language the answers are in, and a
// private chat; for this chat, or as the default for new ones.
Pop {
    id: opts
    cardWidth: 560
    alignEnd: false
    property var view: null                 // ChatView
    property ContextMenu menu: null
    readonly property var o: view ? view.options : ({})
    property bool editingOwn: false
    // Your own words: saved 600 ms after the last key, on leaving the box and on
    // closing; only while the box is being edited (it may hold nothing else)
    function saveOwn() {
        ownTimer.stop()
        if (editingOwn && ownField.text !== AiHistory.ownStyle) AiHistory.setProfile(AiHistory.about, ownField.text)
    }
    onClosed: { saveOwn(); editingOwn = false }
    // A style card: Your own opens its words to edit; another closes them (saved)
    function pickStyle(v) {
        view.setOption("style", v)
        if (v === "own") { editingOwn = true; ownField.text = AiHistory.ownStyle; ownField.forceActiveFocus() }
        else if (editingOwn) { saveOwn(); editingOwn = false }
    }
    Component.onDestruction: saveOwn()
    Timer { id: ownTimer; interval: 600; onTriggered: opts.saveOwn() }

    // The answer languages: the one they write in, English, and Zirah's own
    readonly property var languages: {
        const codes = ["en", "ur", "ps", "ar", "hi", "zh_CN", "af", "ca", "cs", "da", "de", "et", "es", "fil", "fr", "hr", "id", "it", "lv", "lt", "hu",
                       "ms", "nl", "nb", "pl", "pt", "pt_BR", "ro", "sk", "sl", "fi", "sv", "sw", "tr", "vi"]
        const out = [{ value: "", label: qsTr("The language I write in") }]
        for (const c of codes) {
            const l = Qt.locale(c)
            let n = l.nativeLanguageName || c
            if (c === "pt_BR") n += " (Brasil)"
            if (c === "pt") n += " (Portugal)"
            out.push({ value: c, label: n.charAt(0).toUpperCase() + n.slice(1) })
        }
        return out
    }

    Column {
        width: parent.width
        spacing: 12
        Row {
            leftPadding: 4; topPadding: 2
            spacing: 8
            Text { id: styleHead; text: qsTr("Style"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold }
            Text { anchors.baseline: styleHead.baseline; text: qsTr("how the professor writes, shown on this chat’s answer"); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        // Five ways of writing, each with how it sounds
        Row {
            width: parent.width
            spacing: 6
            Repeater {
                model: [
                    { v: "plain", label: qsTr("Plain"), sample: qsTr("“Peas, lettuce and carrots can go in now.”") },
                    { v: "short", label: qsTr("Short", "answer style"), sample: qsTr("“Now: peas, lettuce, carrots.”") },
                    { v: "teacher", label: qsTr("Teacher"), sample: qsTr("“March soil is cold but workable, so seeds that like the cool…”") },
                    { v: "formal", label: qsTr("Formal"), sample: qsTr("“The following may be sown in March: peas, lettuce…”") },
                    { v: "own", label: qsTr("Your own", "answer style"), sample: AiHistory.ownStyle !== "" ? "“" + AiHistory.ownStyle + "”" : qsTr("“Write how you like answers, in your words”") }
                ]
                delegate: Rectangle {
                    id: styleCard
                    required property var modelData
                    objectName: "style_" + modelData.v
                    readonly property bool on: opts.o.style === modelData.v
                    width: (parent.width - 24) / 5
                    height: 104
                    radius: Look.square ? 0 : 8
                    color: on ? (Look.mono ? Look.paper : Look.rgba(Look.primary, Look.dark ? 0.2 : 0.08)) : styleMouse.containsMouse ? Look.hover : "transparent"
                    border.width: on ? 2 : 1
                    border.color: on ? (Look.mono ? Look.ink : Look.primary) : Look.tileBorder
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.label + ": " + modelData.sample
                    Accessible.checked: on
                    Column {
                        x: 9; y: 9
                        width: parent.width - 18
                        spacing: 4
                        Row {
                            spacing: 5
                            Text { text: styleCard.modelData.label; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            PathIcon { visible: styleCard.modelData.v === "own"; anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2; color: Look.ink; path: Look.icons.edit }
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap; maximumLineCount: 4; elide: Text.ElideRight
                            text: styleCard.modelData.sample
                            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                            lineHeight: 1.1
                        }
                    }
                    MouseArea {
                        id: styleMouse
                        anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: opts.pickStyle(styleCard.modelData.v)
                    }
                }
            }
        }
        // Your own: in the person's words, kept sealed with "About you"
        Rectangle {
            visible: opts.editingOwn || (opts.o.style === "own" && AiHistory.ownStyle === "")
            width: parent.width
            height: 64
            radius: Look.square ? 0 : 8
            color: Theme.c.fieldBg
            border.width: ownField.activeFocus ? 1.5 : 1
            border.color: ownField.activeFocus ? Look.primary : Theme.c.fieldBorder
            // the frame's edge too: a click anywhere in it starts typing at the end
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.IBeamCursor
                onPressed: { ownField.forceActiveFocus(); ownField.cursorPosition = ownField.length }
            }
            Flickable {
                id: ownFlick
                x: 10; y: 8
                width: parent.width - 20; height: parent.height - 16
                contentHeight: ownField.height
                clip: true
                TextEdit {
                    id: ownField
                    objectName: "ownStyle"
                    width: ownFlick.width
                    // the whole frame: a click below the last line still lands in it
                    height: Math.max(implicitHeight, ownFlick.height)
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    color: Theme.c.fieldText
                    selectByMouse: true
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    Accessible.name: qsTr("Your own style")
                    onTextChanged: { if (length > 500) remove(500, length); if (activeFocus) ownTimer.restart() }
                    // typing keeps the box open, also once the words are saved
                    onActiveFocusChanged: if (activeFocus) opts.editingOwn = true; else opts.saveOwn()
                    SpellCheck { field: "ask/own-style"; place: qsTr("Ask Professor’s own answer style"); app: "Ask Professor" }
                    Text { anchors.fill: parent; visible: ownField.text === ""; wrapMode: Text.Wrap; text: qsTr("How you like answers, e.g. “Warm and short, with a list when there are steps. Call me Sam.”"); color: Look.muted; font: ownField.font }
                }
            }
        }
        Rectangle { width: parent.width; height: 1; color: Look.line }
        OptRow {
            icon: Look.icons.bulb
            title: qsTr("Think it through")
            sub: opts.view && opts.view.modelCanThink ? qsTr("Thinks before answering, and shows it: slower, better at sums, plans and tricky questions")
                                                       : qsTr("This model can’t think it through first. Qwen3 and gpt-oss can.")
            FSwitch {
                objectName: "optionThink"
                anchors.verticalCenter: parent.verticalCenter
                checked: opts.o.think === true
                enabled: opts.view ? opts.view.modelCanThink : false
                onToggled: (on) => opts.view.setOption("think", on)
            }
        }
        OptRow {
            icon: Look.icons.palette
            title: qsTr("Creativity")
            sub: qsTr("Steady for facts and steps, Inventive for stories and names")
            Segmented {
                objectName: "optionCreativity"
                anchors.verticalCenter: parent.verticalCenter
                options: [{ label: qsTr("Steady", "creativity of answers"), value: "steady" }, { label: qsTr("Balanced"), value: "balanced" }, { label: qsTr("Inventive"), value: "inventive" }]
                current: opts.o.creativity || "balanced"
                onPicked: (v) => opts.view.setOption("creativity", v)
            }
        }
        OptRow {
            icon: Look.icons.translate
            title: qsTr("Answers in")
            sub: qsTr("the language you write in, unless you choose one")
            Dropdown {
                objectName: "optionAnswerIn"
                anchors.verticalCenter: parent.verticalCenter
                width: 190
                menu: opts.menu
                options: opts.languages
                current: opts.o.answerIn || ""
                onPicked: (v) => opts.view.setOption("answerIn", v)
            }
        }
        OptRow {
            icon: Look.icons.lock
            title: qsTr("Private chat")
            sub: qsTr("Not kept and not in the list: gone when you close it")
            FSwitch {
                objectName: "optionPrivate"
                anchors.verticalCenter: parent.verticalCenter
                checked: opts.view ? opts.view.privateChat : false
                onToggled: (on) => opts.view.setPrivate(on)
            }
        }
        Rectangle { width: parent.width; height: 1; color: Look.line }
        Item {
            width: parent.width
            height: 32
            Text {
                x: 4; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - makeDefault.width - 16
                elide: Text.ElideRight
                text: qsTr("For this chat. New chats start with your default.")
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
            PushButton {
                id: makeDefault
                objectName: "optionsMakeDefault"
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Make it my default")
                fontSize: 12.5
                onClicked: { AiHistory.chatDefaults = opts.o; opts.view.toast(qsTr("New chats start like this one now.")) }
            }
        }
    }

    component OptRow: Item {
        id: orow
        property string icon: ""
        property string title: ""
        property string sub: ""
        default property alias control: slot.data
        width: parent.width
        height: Math.max(42, words.implicitHeight + 4)
        PathIcon { x: 4; y: 3; size: 16; lineWidth: 1.8; color: Look.mono ? Look.ink : Look.primary; path: orow.icon }
        Column {
            id: words
            x: 32
            width: parent.width - 32 - slot.childrenRect.width - 16
            spacing: 1
            Text { width: parent.width; text: orow.title; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: orow.sub; color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Item {
            id: slot
            anchors.right: parent.right
            width: childrenRect.width
            height: parent.height
        }
    }
}
