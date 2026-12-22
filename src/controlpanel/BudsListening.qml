import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Your earbuds › Listening: each kind of noise control as a picture to click
// (the street on the left, what you hear on the right), how much gets in, what
// changes by itself, and their own sounds. Only what this model can do.
Column {
    id: part
    property var page
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var can: page ? page.can : ({})
    readonly property var now: page ? page.now : ({})
    readonly property bool ready: page ? page.ready : false
    readonly property bool apple: page ? page.apple : false
    readonly property var pr: page ? page.pr : ({})
    readonly property var art: EarbudArt.icons
    width: parent ? parent.width : 0
    spacing: 10

    readonly property var modes: {
        const l = []
        if (!can.noise) return l
        l.push({ id: 0, mode: "off", label: qsTr("Off"), sub: apple ? qsTr("The AirPods do nothing to the noise") : qsTr("They do nothing to the noise") })
        if (can.cancel) l.push({ id: 1, mode: "cancel", label: qsTr("Noise Cancellation"), sub: qsTr("You hear your music, not the room") })
        if (can.adaptive) l.push({ id: 3, mode: "adaptive", label: qsTr("Adaptive"), sub: qsTr("Quieter in noise, open in quiet") })
        if (can.open) l.push({ id: 2, mode: "open", label: apple ? qsTr("Transparency") : qsTr("Ambient sound"), sub: qsTr("You hear everything around you") })
        return l
    }

    component Words: Text { color: part.c.text; font.family: part.t.font; font.pixelSize: Theme.fs(12.5); wrapMode: Text.Wrap }
    component Small: Text { color: part.c.muted; font.family: part.t.font; font.pixelSize: Theme.fs(12); wrapMode: Text.Wrap }

    BudsGrid {
        id: tiles
        visible: part.modes.length > 0
        width: parent.width
        across: part.modes.length
        Accessible.role: Accessible.Grouping
        Accessible.name: qsTr("Noise control")
        Repeater {
            model: part.modes
            delegate: BudsTile {
                id: mode
                required property var modelData
                width: tiles.cell; height: tiles.tall
                implicitHeight: Math.max(132, words.y + words.implicitHeight + 11)
                on: part.ready && part.now.noise === modelData.id
                enabled: part.ready
                name: modelData.label
                onPicked: part.page.set("noise", modelData.id)
                EarbudNoise {
                    id: pic
                    x: 8; y: 8; width: parent.width - 16; height: 58
                    mode: mode.modelData.mode
                    shape: part.pr.shape || "stem"
                    night: Paint.isDark(part.c)
                    outside: part.c.mono ? part.c.text : Paint.isDark(part.c) ? Qt.rgba(1, 1, 1, 0.45) : part.t.bevel || part.c.square ? "#5E6373" : "#94A3B8"
                    inside: part.c.mono ? part.c.text : mode.on ? mode.accentInk : Paint.isDark(part.c) ? "#E4E4E7" : part.c.square ? "#2A2D38" : "#475569"
                }
                Column {
                    id: words
                    x: 11; y: 70; width: parent.width - 22
                    spacing: 3
                    Words { width: parent.width; text: mode.modelData.label; font.weight: Font.DemiBold }
                    Small { width: parent.width; text: mode.modelData.sub; font.pixelSize: Theme.fs(11.5) }
                }
            }
        }
    }

    // What goes with the mode in use: how much comes in, or how strong
    Item {
        id: line
        readonly property bool level: part.ready && part.can.level === true && part.now.noise === 3
        readonly property bool ambient: part.ready && part.can.ambientMax > 0 && part.now.noise === 2
        readonly property bool strength: part.ready && part.can.strength === true && part.now.noise === 1
        visible: part.modes.length > 0
        width: parent.width
        height: Math.max(36, hint.visible ? hint.implicitHeight + 10 : 0)
        Row {
            visible: line.level || line.ambient
            x: 4; width: parent.width - 8; height: parent.height
            spacing: 12
            Words { id: lTitle; anchors.verticalCenter: parent.verticalCenter; text: line.ambient ? qsTr("How loud the room is") : qsTr("How much noise comes in"); font.weight: Font.DemiBold; wrapMode: Text.NoWrap }
            Small { id: lFrom; anchors.verticalCenter: parent.verticalCenter; text: line.ambient ? qsTr("Quieter") : qsTr("More"); wrapMode: Text.NoWrap }
            ValueSlider {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - lTitle.width - lFrom.width - lTo.width - 36
                name: lTitle.text
                from: 0; to: line.ambient ? part.can.ambientMax : 100; step: line.ambient ? 1 : 5
                value: Math.max(0, line.ambient ? part.now.ambient : part.now.level)
                onMoved: (v) => part.page.set(line.ambient ? "ambient" : "level", v)
            }
            Small { id: lTo; anchors.verticalCenter: parent.verticalCenter; text: line.ambient ? qsTr("Louder") : qsTr("Less"); wrapMode: Text.NoWrap }
        }
        Row {
            visible: line.strength
            x: 4; height: parent.height
            spacing: 12
            Words { anchors.verticalCenter: parent.verticalCenter; text: qsTr("How strong"); font.weight: Font.DemiBold }
            Segmented {
                anchors.verticalCenter: parent.verticalCenter
                options: [{ value: 0, label: qsTr("Low") }, { value: 1, label: qsTr("High") }]
                current: part.now.strength
                onPicked: (v) => part.page.set("strength", v)
            }
        }
        Small {
            id: hint
            visible: !line.level && !line.ambient && !line.strength && part.can.hold === true
            x: 4; width: parent.width - 8
            anchors.verticalCenter: parent.verticalCenter
            text: part.can.headset ? qsTr("Press the button on the right one to go from one to the next. Choose which ones under Buttons.")
                : part.pr.shape === "stem" ? qsTr("Press and hold a stem to go from one to the next. Choose which ones under Buttons.")
                : qsTr("Hold a finger on one of them to go from one to the next. Choose which ones under Touch.")
        }
    }

    // What changes by itself
    component Option: Rectangle {
        id: opt
        property string title
        property string sub
        property string icon
        property color hue
        property bool checked
        property bool enabled: true
        signal toggled(bool on)
        implicitHeight: Math.max(54, oWords.implicitHeight + 24)
        radius: part.c.radius
        color: part.c.card
        border.width: 1; border.color: part.c.cardBorder
        NetIconBox { id: oIcon; x: 12; y: 12; width: 30; path: opt.icon; hue: opt.hue }
        Column {
            id: oWords
            x: 52; y: 12; width: parent.width - 52 - 38 - 22
            spacing: 2
            Words { width: parent.width; text: opt.title; font.weight: Font.DemiBold }
            Small { width: parent.width; text: opt.sub; font.pixelSize: Theme.fs(11.5); lineHeight: 1.08 }
        }
        Toggle { anchors.right: parent.right; anchors.rightMargin: 12; y: 13; name: opt.title; checked: opt.checked; enabled: opt.enabled; onToggled: (on) => opt.toggled(on) }
    }
    BudsGrid {
        id: opts
        width: parent.width
        across: Math.max(1, (o1.visible ? 1 : 0) + (o2.visible ? 1 : 0) + (o3.visible ? 1 : 0))
        Option {
            id: o1
            visible: part.can.conversation === true
            width: opts.cell; height: opts.tall
            title: qsTr("Conversation Awareness"); sub: qsTr("Speak, and music gets quieter while voices come through."); icon: part.art.talk; hue: "#0D9488"
            enabled: part.ready; checked: part.now.conversation === 1
            onToggled: (on) => part.page.set("conversation", on)
        }
        Option {
            id: o2
            visible: part.can.personal === true
            width: opts.cell; height: opts.tall
            title: part.apple ? qsTr("Personalized Volume") : qsTr("Volume that adapts"); sub: qsTr("Turns up and down with the noise around you."); icon: part.art.volume; hue: "#4F46E5"
            enabled: part.ready; checked: part.now.personal === 1
            onToggled: (on) => part.page.set("personal", on)
        }
        Option {
            id: o3
            visible: part.can.ears === true
            width: opts.cell; height: opts.tall
            title: part.can.headset ? qsTr("Pause when you take them off") : qsTr("Pause when a bud comes out")
            sub: part.can.headset ? qsTr("Goes on when you put them back on.") : qsTr("Goes on when you put it back."); icon: part.art.ear; hue: "#DB2777"
            checked: part.pr.pause === true
            onToggled: (on) => part.page.set("pause", on)
        }
    }

    // The sound itself, as Galaxy Buds keep it
    Card {
        visible: part.can.equalizer === true
        width: parent.width
        padding: 12
        Flow {
            width: parent.width
            spacing: 10
            Words { height: 30; verticalAlignment: Text.AlignVCenter; text: qsTr("Sound"); font.weight: Font.DemiBold }
            Segmented {
                enabled: part.ready
                options: [{ value: 0, label: qsTr("As made") }, { value: 1, label: qsTr("Bass") }, { value: 2, label: qsTr("Soft") }, { value: 3, label: qsTr("Lively") }, { value: 4, label: qsTr("Clear") }, { value: 5, label: qsTr("Treble") }]
                current: part.now.equalizer
                onPicked: (v) => part.page.set("equalizer", v)
            }
        }
    }

    // Their own sounds, and falling asleep
    Card {
        visible: part.can.tone === true || part.can.sleep === true
        width: parent.width
        padding: 12
        Item {
            width: parent.width; height: Math.max(24, sleepWords.implicitHeight)
            Row {
                id: tone
                visible: part.can.tone === true
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                Words { anchors.verticalCenter: parent.verticalCenter; text: part.apple ? qsTr("The AirPods’ own sounds") : qsTr("Their own sounds"); font.weight: Font.DemiBold; wrapMode: Text.NoWrap }
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2; color: part.c.muted; path: part.art.volume }
                ValueSlider {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 150; name: qsTr("The volume of their own sounds")
                    enabled: part.ready
                    from: 0; to: 100; step: 10
                    value: Math.max(0, part.now.tone === undefined ? 0 : part.now.tone)
                    onMoved: (v) => part.page.set("tone", v)
                }
            }
            Words {
                id: sleepWords
                visible: part.can.sleep === true
                anchors.right: sleep.left; anchors.rightMargin: 10
                anchors.left: tone.visible ? tone.right : parent.left; anchors.leftMargin: tone.visible ? 16 : 0
                anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: tone.visible ? Text.AlignRight : Text.AlignLeft
                text: qsTr("Pause if you fall asleep")
            }
            Toggle {
                id: sleep
                visible: part.can.sleep === true
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Pause if you fall asleep"); enabled: part.ready; checked: part.now.sleep === 1
                onToggled: (on) => part.page.set("sleep", on)
            }
        }
    }
}
