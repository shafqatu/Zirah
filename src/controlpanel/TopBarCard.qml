import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Appearance › Top bar: how the status items at the top
// right look (three styles or a custom mix), the activity meters, the bar's
// size. The previews are drawn by the same code as the bar itself; the other
// choices are small pictures of what they do.
Card {
    id: card
    padding: 16
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var hue: Paint.hue("#EC4899", t, c)
    readonly property var bar: Appearance.topBar || {}
    readonly property string style: bar.style || "island"
    // As chosen (Auto by default), and what the bar shows: Auto is graphs with a
    // GPU and off without one, where every reading redraws the bar in software
    readonly property string activityChoice: bar.activity || "auto"
    readonly property string autoActivity: Appearance.gpu ? "graphs" : "off"
    readonly property string activity: activityChoice === "auto" ? autoActivity : activityChoice
    readonly property string size: bar.size || "standard"
    readonly property var meters: bar.meters || ({ cpu: true, gpu: true, mem: true, swap: true, net: true })
    readonly property var custom: bar.custom || ({})

    // A believable laptop for the previews
    function sample(styleName) {
        const hist = (base) => { const out = []; for (let i = 0; i < 16; ++i) out.push(Math.max(3, Math.min(97, base + 12 * Math.sin(i * 0.9 + base) + 6 * Math.sin(i * 2.3)))); return out }
        return {
            style: styleName, size: "standard", activity: card.activity === "graphs" ? "bars" : card.activity, meters: card.meters, custom: card.custom,
            net: { up: true, type: "wifi", signal: 3, ssid: "Home", vpn: false }, sound: { present: true, percent: 60, muted: false },
            bat: { present: true, percent: 82, charging: false, left: "5 h 10 min" }, bt: { present: true, connected: 1, names: ["Headphones"] },
            sec: { checks: 0 }, privacy: { camera: false, mic: false }, notes: 0, notesPresent: false, updates: 0,
            act: { cpu: 18, gpu: 7, mem: 41, swap: 2, cpuHist: hist(18), gpuHist: hist(7), memHist: hist(41), swapHist: hist(2),
                   net: 22, netHist: hist(22), netShort: "↓2.4M", netText: "↓ 2.4 MB/s  ↑ 96 KB/s" },
            time: "9:41", date: qsTr("Tue 1 Dec"), longDate: "", day: 1
        }
    }

    component Small: Text { color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: card.c.divider }
    component Tick: Rectangle {
        property bool on
        width: 16; height: 16; radius: card.c.square ? 0 : 8
        color: on ? (card.c.mono ? card.c.text : card.c.accent) : (card.c.mono ? card.c.bg : card.c.card)
        border.width: on ? 0 : 1.5; border.color: card.c.mono ? card.c.text : Paint.alpha(card.c.text, 0.35)
        Text { anchors.centerIn: parent; visible: parent.on; text: "✓"; color: card.c.mono ? card.c.bg : card.t.onAccent; font.pixelSize: 10; font.bold: true }
    }
    component Choice: Rectangle {
        id: choice
        property bool on
        property string name
        property bool active: true
        signal picked()
        radius: card.c.itemRadius
        color: on ? (card.c.mono ? card.c.bg : Paint.alpha(card.c.accent, card.t.dark ? 0.16 : 0.07))
                  : choiceMouse.containsMouse && active ? Paint.mix(card.c.mono ? card.c.bg : card.c.card, card.c.text, 0.04) : (card.c.mono ? card.c.bg : card.c.card)
        border.width: on ? 2 : 1
        border.color: on ? (card.c.mono ? card.c.text : card.c.accent) : card.c.cardBorder
        opacity: active ? 1 : 0.5
        activeFocusOnTab: active
        Keys.onReturnPressed: if (active) picked()
        Keys.onSpacePressed: if (active) picked()
        MouseArea { id: choiceMouse; anchors.fill: parent; hoverEnabled: true; enabled: choice.active; cursorShape: Qt.PointingHandCursor; onClicked: choice.picked() }
        Accessible.role: Accessible.RadioButton
        Accessible.name: name
        Accessible.checked: on
    }
    // A title, and a line of help on the baseline beside it or under it
    component Head: Column {
        property string title
        property string sub
        width: parent ? parent.width : 0
        spacing: 2
        Text { text: parent.title; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
        Small { visible: text !== ""; width: parent.width; text: parent.sub }
    }

    Row {
        spacing: 10
        Text {
            id: barTitle
            text: qsTr("Top bar")
            color: card.c.text
            font.family: card.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Text {
            anchors.baseline: barTitle.baseline
            text: qsTr("How the status items at the top right look. Changes show at once.")
            color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    // ---- The style, each drawn by the bar's own code ----
    Grid {
        id: tiles
        width: parent.width
        columns: width > 1100 ? 4 : 2
        spacing: 10
        Repeater {
            model: [
                { value: "symbols",  title: qsTr("Colour symbols"), note: qsTr("One colour per status; the symbol shows the reading.") },
                { value: "readings", title: qsTr("Readings"),       note: qsTr("Each item in a capsule with words and numbers.") },
                { value: "island",   title: qsTr("Status island"),  note: qsTr("Grouped capsules, a security badge, live meters.") },
                { value: "custom",   title: qsTr("Custom"),         note: qsTr("Choose symbol, reading or hidden for each item.") }
            ]
            delegate: Choice {
                id: tile
                required property var modelData
                width: (tiles.width - tiles.spacing * (tiles.columns - 1)) / tiles.columns
                height: 106
                on: card.style === modelData.value
                name: modelData.title
                onPicked: ControlPanel.setTopBar("style", tile.modelData.value)
                // The bar's right end, drawn for real, on the theme's wallpaper colour
                Item {
                    id: strip
                    x: 7; y: 7
                    width: parent.width - 14; height: 36
                    clip: true
                    Rectangle {
                        anchors.fill: parent
                        radius: card.c.square ? 0 : 5
                        gradient: Gradient {
                            GradientStop { position: 0; color: card.c.mono ? "#FFFFFF" : Paint.mix(card.t.wall, card.hue.mid, 0.18) }
                            GradientStop { position: 1; color: card.c.mono ? "#FFFFFF" : card.t.wallKind === "gradient" ? card.t.wall2 : card.t.wall }
                        }
                        border.width: card.c.mono ? 1 : 0; border.color: "#000000"
                    }
                    Item {
                        anchors.fill: parent
                        Glass { kind: "bar"; anchors.fill: parent; shadow: false }
                        StatusRow {
                            anchors.right: parent.right; anchors.rightMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            level: 2
                            input: card.sample(tile.modelData.value)
                        }
                    }
                }
                Column {
                    x: 12; y: strip.y + strip.height + 8
                    width: parent.width - 24 - 24
                    spacing: 1
                    Text { text: tile.modelData.title; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { width: parent.width; text: tile.modelData.note; color: card.c.muted; elide: Text.ElideRight
                           font.family: card.t.font; font.pixelSize: Theme.fs(11) }
                }
                Tick { on: tile.on; anchors.right: parent.right; anchors.rightMargin: 10; y: strip.y + strip.height + 10 }
            }
        }
    }

    Line {}

    // ---- Activity meters: how they show, drawn ----
    Head {
        title: qsTr("Activity meters")
        sub: qsTr("Processor, graphics, memory, swap and network. Click a meter to open Task Manager, or the network meter for Network Monitor. A meter turns amber at 75% and red at 90%.")
    }
    Row {
        width: parent.width
        spacing: 10
        Accessible.role: Accessible.Grouping
        Accessible.name: qsTr("Activity meters")
        Repeater {
            model: [{ label: qsTr("Auto"), value: "auto" }, { label: qsTr("Off"), value: "off" }, { label: qsTr("Bars"), value: "bars" },
                    { label: qsTr("Graphs"), value: "graphs" }, { label: qsTr("Numbers"), value: "numbers" }]
            delegate: Choice {
                id: act
                required property var modelData
                // What the picture shows: Auto shows what it chose
                readonly property string look: modelData.value === "auto" ? card.autoActivity : modelData.value
                width: (parent.width - 40) / 5; height: 76
                on: card.activityChoice === modelData.value
                name: modelData.label
                onPicked: ControlPanel.setTopBar("activity", act.modelData.value)
                // A piece of the bar, with the meters as chosen
                Rectangle {
                    id: actPic
                    x: 6; y: 6; width: parent.width - 12; height: 40
                    radius: card.c.square ? 0 : 5
                    color: card.c.mono ? card.c.bg : card.hue.wash
                    border.width: card.c.mono ? 1 : 0; border.color: card.c.text
                    Row {
                        anchors.centerIn: parent
                        spacing: 7
                        visible: act.look !== "off"
                        Repeater {
                            model: [{ k: "CPU", v: 0.34, h: [0.2, 0.3, 0.25, 0.5, 0.4, 0.34] }, { k: "MEM", v: 0.62, h: [0.55, 0.58, 0.6, 0.61, 0.6, 0.62] }, { k: "NET", v: 0.18, h: [0.1, 0.4, 0.15, 0.2, 0.6, 0.18] }]
                            delegate: Row {
                                id: meter
                                required property var modelData
                                spacing: 3
                                Text { anchors.verticalCenter: parent.verticalCenter; text: meter.modelData.k; color: card.c.muted; font.family: card.t.font; font.pixelSize: 7; font.weight: Font.Bold }
                                // Bars: a level; graphs: the last minute; numbers: the reading
                                Rectangle {
                                    visible: act.look === "bars"
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 5; height: 16; radius: card.c.square ? 0 : 1
                                    color: Paint.alpha(card.c.text, 0.12)
                                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: parent.height * meter.modelData.v; radius: parent.radius; color: card.c.mono ? card.c.text : card.hue.mid }
                                }
                                Row {
                                    visible: act.look === "graphs"
                                    anchors.verticalCenter: parent.verticalCenter
                                    height: 16
                                    spacing: 1
                                    Repeater {
                                        model: meter.modelData.h
                                        delegate: Rectangle { required property real modelData; anchors.bottom: parent.bottom; width: 2; height: Math.max(1, 16 * modelData); color: card.c.mono ? card.c.text : card.hue.mid }
                                    }
                                }
                                Text {
                                    visible: act.look === "numbers"
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: Math.round(meter.modelData.v * 100) + "%"
                                    color: card.c.text; font.family: card.t.font; font.pixelSize: 9; font.weight: Font.DemiBold
                                }
                            }
                        }
                    }
                    Text { visible: act.look === "off"; anchors.centerIn: parent; text: "—"; color: card.c.muted; font.pixelSize: 14 }
                    // Auto: what it chose, as the Effects choice shows it
                    Rectangle {
                        visible: act.modelData.value === "auto"
                        anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 3
                        width: autoText.implicitWidth + 8; height: 13; radius: card.c.square ? 0 : 6.5
                        color: card.c.mono ? card.c.bg : card.c.card
                        border.width: 1; border.color: card.c.mono ? card.c.text : card.c.cardBorder
                        Text { id: autoText; anchors.centerIn: parent; text: card.autoActivity === "off" ? qsTr("Off") : qsTr("Graphs"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(8.5); font.weight: Font.DemiBold }
                    }
                }
                Text { x: 10; y: actPic.y + actPic.height + 7; text: act.modelData.label; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: act.on ? Font.DemiBold : Font.Medium }
                Tick { on: act.on; anchors.right: parent.right; anchors.rightMargin: 8; y: actPic.y + actPic.height + 7 }
            }
        }
    }
    Small {
        visible: card.activityChoice === "auto"
        width: parent.width
        text: Appearance.gpu ? qsTr("Auto follows the graphics hardware: this computer has a GPU, so the meters are graphs.")
                             : qsTr("Auto follows the graphics hardware: without a GPU every reading redraws the bar on the processor, so the meters are off.")
    }

    // ---- Which meters ----
    Column {
        width: parent.width
        spacing: 8
        opacity: card.activity === "off" ? 0.55 : 1
        Head {
            title: qsTr("Meters to show")
            sub: qsTr("Graphics shows only when the graphics driver reports how busy it is (most Intel and AMD drivers do). Swap shows when this computer has swap.")
        }
        Flow {
            width: parent.width
            spacing: 8
            Repeater {
                model: [{ key: "cpu", label: qsTr("Processor") }, { key: "gpu", label: qsTr("Graphics") },
                        { key: "mem", label: qsTr("Memory") }, { key: "swap", label: qsTr("Swap") }, { key: "net", label: qsTr("Network") }]
                delegate: Rectangle {
                    id: chip
                    required property var modelData
                    readonly property bool on: card.meters[modelData.key] !== false
                    readonly property bool active: card.activity !== "off"
                    width: chipRow.implicitWidth + 24; height: 30
                    radius: card.c.square ? 0 : 15
                    color: on ? (card.c.mono ? card.c.bg : Paint.alpha(card.c.accent, card.t.dark ? 0.18 : 0.09)) : "transparent"
                    border.width: on ? 1.5 : 1
                    border.color: on ? (card.c.mono ? card.c.text : card.c.accent) : card.c.cardBorder
                    Row {
                        id: chipRow
                        anchors.centerIn: parent
                        spacing: 7
                        Tick { anchors.verticalCenter: parent.verticalCenter; on: chip.on; width: 15; height: 15 }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: chip.modelData.label; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: chip.on ? Font.DemiBold : Font.Normal }
                    }
                    MouseArea { anchors.fill: parent; enabled: chip.active; cursorShape: Qt.PointingHandCursor
                                onClicked: ControlPanel.setTopBar("meter." + chip.modelData.key, chip.on ? "off" : "on") }
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: modelData.label
                    Accessible.checked: on
                }
            }
        }
    }

    Line {}

    // ---- The bar's height, drawn ----
    Item {
        width: parent.width; height: sizes.height
        Head {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - sizes.width - 16
            title: qsTr("Size")
            sub: qsTr("The bar's height. Large is easier to read and to click.")
        }
        Row {
            id: sizes
            anchors.right: parent.right
            spacing: 8
            Accessible.role: Accessible.Grouping
            Accessible.name: qsTr("Size")
            Repeater {
                model: [{ label: qsTr("Compact"), value: "compact", h: 12 }, { label: qsTr("Standard"), value: "standard", h: 16 }, { label: qsTr("Large"), value: "large", h: 21 }]
                delegate: Choice {
                    id: sz
                    required property var modelData
                    width: 92; height: 64
                    on: card.size === modelData.value
                    name: modelData.label
                    onPicked: ControlPanel.setTopBar("size", sz.modelData.value)
                    Rectangle {
                        x: 6; y: 6; width: parent.width - 12; height: 30
                        radius: card.c.square ? 0 : 4
                        clip: true
                        color: card.c.mono ? card.c.bg : card.hue.wash
                        border.width: card.c.mono ? 1 : 0; border.color: card.c.text
                        Rectangle {
                            width: parent.width; height: sz.modelData.h
                            color: card.c.mono ? card.c.bg : card.t.barSolid
                            border.width: 1; border.color: card.c.mono ? card.c.text : card.c.divider
                            Text { anchors.right: parent.right; anchors.rightMargin: 5; anchors.verticalCenter: parent.verticalCenter
                                   text: "9:41"; color: card.c.mono ? card.c.text : card.t.barText; font.family: card.t.font; font.pixelSize: Math.round(sz.modelData.h * 0.55); font.weight: Font.DemiBold }
                            Rectangle { x: 5; anchors.verticalCenter: parent.verticalCenter; width: Math.round(sz.modelData.h * 0.45); height: width; radius: width / 2; color: card.c.mono ? card.c.text : card.t.barText; opacity: 0.6 }
                        }
                    }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; y: 42; text: sz.modelData.label; color: sz.on ? (card.c.mono ? card.c.text : card.c.accent) : card.c.text
                           font.family: card.t.font; font.pixelSize: Theme.fs(11.5); font.weight: sz.on ? Font.DemiBold : Font.Medium }
                }
            }
        }
    }

    Line {}

    // ---- Custom: each item as a symbol, a reading or hidden ----
    Column {
        width: parent.width
        spacing: 0
        Head {
            title: card.style === "custom" ? qsTr("Custom: each item") : qsTr("Custom: each item (pick a choice here to switch to Custom)")
            sub: ""
        }
        Item { width: 1; height: 6 }
        Repeater {
            model: [
                { key: "priv",  label: qsTr("Camera and microphone"), hide: false, d: "M3 7h12v10H3z M15 10l6-3v10l-6-3" },
                { key: "sec",   label: qsTr("Security"),              hide: false, d: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M9 12l2 2 4-4" },
                { key: "upd",   label: qsTr("Updates"),               hide: true,  d: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4h-4" },
                { key: "act",   label: qsTr("Activity meters"),       hide: true,  d: "M3 12h4l3-8 4 16 3-8h4" },
                { key: "net",   label: qsTr("Network"),               hide: false, d: "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01" },
                { key: "sound", label: qsTr("Sound"),                 hide: true,  d: "M4 10v4h4l5 4V6L8 10z M16 9a4 4 0 0 1 0 6" },
                { key: "bt",    label: qsTr("Bluetooth"),             hide: true,  d: "M7 7l10 10-5 4V3l5 4L7 17" },
                { key: "bat",   label: qsTr("Battery"),               hide: false, d: "M4 7h14a1 1 0 0 1 1 1v8a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V8a1 1 0 0 1 1-1z M22 10v4 M6 10h7v4H6z" },
                { key: "bell",  label: qsTr("Notifications"),         hide: true,  d: "M6 16V11a6 6 0 0 1 12 0v5l2 2H4z M10 20a2 2 0 0 0 4 0" }
            ]
            delegate: Item {
                id: item
                required property var modelData
                required property int index
                width: parent.width; height: 38
                opacity: card.style === "custom" ? 1 : 0.6
                Line { visible: item.index > 0; opacity: 0.6 }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 26; height: 26; radius: card.c.square ? 0 : 7
                    color: card.c.mono ? card.c.bg : card.hue.soft
                    border.width: card.c.mono ? 1 : 0; border.color: card.c.text
                    PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2; color: card.hue.ink; path: item.modelData.d }
                }
                Text {
                    x: 38; anchors.verticalCenter: parent.verticalCenter
                    text: item.modelData.label; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Text {
                    visible: !item.modelData.hide
                    anchors.right: seg.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("always shown"); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11)
                }
                Segmented {
                    id: seg
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    itemHeight: 24; fontSize: 11
                    options: item.modelData.hide
                             ? [{ label: qsTr("Symbol"), value: "symbol" }, { label: qsTr("Reading"), value: "reading" }, { label: qsTr("Hidden"), value: "hidden" }]
                             : [{ label: qsTr("Symbol"), value: "symbol" }, { label: qsTr("Reading"), value: "reading" }]
                    current: card.custom[item.modelData.key] || "symbol"
                    onPicked: (v) => {
                        if (card.style !== "custom") ControlPanel.setTopBar("style", "custom")
                        ControlPanel.setTopBar("item." + item.modelData.key, v)
                    }
                }
            }
        }
    }
    Small {
        width: parent.width
        font.pixelSize: Theme.fs(11)
        text: qsTr("On small screens the bar fits itself: readings shorten first, then less important items keep only their symbol, then they move into a » menu. Camera and microphone, security, network, battery and the clock always stay. The bar never wraps onto a second line.")
    }
}
