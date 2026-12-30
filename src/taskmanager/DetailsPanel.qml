import QtQuick
import Zirah.Ui
import Zirah.TaskManager
import "Tm.js" as Tm

// The side panel: what the picked row is, in plain words, its last five
// minutes, why it may be busy (what the service itself says, or plain general
// words: never a made-up reason), its programs, how it starts, and what can
// be done: Restart…, Stop… (an administrator's password, for the system's),
// End… (the person's own apps), Show its messages.
Item {
    id: panel
    property var d: ({})
    signal action(string id)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tok: Tm.x(t, c)
    readonly property bool has: d && d.key !== undefined && d.key !== ""
    readonly property var heat: Tm.heat(t)

    Text {
        visible: !panel.has
        anchors.centerIn: parent
        width: parent.width - 48
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: qsTr("Pick a row to see what it is and why it may be busy.")
        color: panel.c.muted
        font.family: panel.t.font; font.pixelSize: Theme.fs(13)
    }

    Flickable {
        id: flick
        visible: panel.has
        anchors.fill: parent
        anchors.bottomMargin: buttons.height + 16
        clip: true
        contentHeight: body.height + 16
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
            }
        }
        Column {
            id: body
            x: 14; y: 14
            width: flick.width - 28
            spacing: 10

            // Its picture, name and unit
            Item {
                width: parent.width; height: Math.max(40, names.height)
                RowIcon {
                    id: pic
                    size: 40
                    appId: panel.d.appId || ""; iconName: panel.d.icon || ""; picture: panel.d.picture || ""
                    glyph: panel.d.glyph || (panel.d.group === "app" ? "window" : "program")
                }
                Column {
                    id: names
                    anchors.left: pic.right; anchors.leftMargin: 10
                    anchors.right: parent.right
                    spacing: 3
                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                        text: panel.d.name || ""
                        color: panel.c.text
                        font.family: panel.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
                        Accessible.role: Accessible.Heading
                    }
                    Text {
                        width: parent.width
                        visible: text !== ""
                        wrapMode: Text.WrapAnywhere
                        text: panel.d.mono || ""
                        color: panel.c.muted
                        font.family: panel.t.monoFont || "monospace"; font.pixelSize: Theme.fs(11)
                    }
                }
            }

            // What kind, and how it is
            Flow {
                width: parent.width
                spacing: 6
                ToneChip { text: panel.d.kindWord || ""; tone: "info"; dot: false; maxWidth: parent.width }
                ToneChip { text: panel.d.stateText || ""; tone: panel.d.stateKind || "ok"; dot: (panel.d.stateKind || "ok") !== "none"; maxWidth: parent.width }
            }

            // What went wrong (a service that failed), with its tries
            Rectangle {
                visible: panel.d.failed === true
                width: parent.width
                height: wrong.height + 18
                radius: panel.c.itemRadius
                color: panel.tok.badBoxBg
                border.width: 1; border.color: panel.tok.badBoxLine
                Column {
                    id: wrong
                    x: 10; y: 9
                    width: parent.width - 20
                    spacing: 6
                    Text { text: qsTr("What went wrong").toUpperCase(); color: panel.tok.badBoxInk; font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.5 }
                    Text { width: parent.width; wrapMode: Text.WordWrap; text: panel.d.failWords || ""; color: panel.c.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.1 }
                    Text { visible: (panel.d.tries || []).length > 0; text: panel.d.triesTitle || ""; color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11) }
                    Item {
                        visible: (panel.d.tries || []).length > 0
                        width: parent.width; height: 16
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 2; color: panel.tok.badBoxLine }
                        Repeater {
                            model: panel.d.tries || []
                            delegate: Rectangle {
                                required property var modelData
                                x: Math.round(modelData.x * (parent.width - width))
                                width: 3; height: 16
                                radius: panel.c.square ? 0 : 1
                                color: modelData.ok ? panel.c.ok : panel.c.bad
                            }
                        }
                    }
                    Item {
                        visible: (panel.d.tries || []).length > 0
                        width: parent.width; height: triesWords.implicitHeight
                        Text { text: panel.d.triesFrom || ""; color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(10.5) }
                        Text { id: triesWords; anchors.horizontalCenter: parent.horizontalCenter; text: panel.d.triesWords || ""; color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(10.5) }
                        Text { anchors.right: parent.right; text: panel.d.triesTo || ""; color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                }
            }

            // Its numbers: the last five minutes of processor and memory, network, graphics
            Grid {
                id: tiles
                width: parent.width
                columns: 2
                spacing: 6
                readonly property real tileW: (width - spacing) / 2
                // (one height for all four; taller when memory has its swap line too)
                readonly property real tileH: (panel.d.swapText || "") !== "" ? 78 : 62
                Tile {
                    width: tiles.tileW
                    label: qsTr("Processor · 5 min")
                    value: panel.d.cpuText || ""
                    level: panel.d.cpuHeat || 0
                    history: panel.d.cpuHistory || []
                    max: panel.d.cpuMax || 100
                    res: "cpu"
                }
                Tile {
                    width: tiles.tileW
                    label: qsTr("Memory · 5 min")
                    value: panel.d.memText || ""
                    level: panel.d.memHeat || 0
                    history: panel.d.memHistory || []
                    max: panel.d.memMax || 1
                    small: panel.d.swapText || ""
                    res: "mem"
                }
                Tile {
                    visible: panel.d.running !== false
                    width: tiles.tileW
                    label: qsTr("Network")
                    value: panel.d.netText || ""
                    level: panel.d.netHeat || 0
                    small: panel.d.netSub || ""
                    tip: panel.d.netTip || ""
                }
                Tile {
                    visible: panel.d.running !== false
                    width: tiles.tileW
                    label: qsTr("Graphics")
                    value: panel.d.gpuText || ""
                    level: panel.d.gpuHeat || 0
                    small: panel.d.gpuSub || ""
                }
            }

            Column {
                width: parent.width
                spacing: 3
                visible: (panel.d.what || "") !== ""
                Text { text: qsTr("What it is").toUpperCase(); color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.5 }
                Text { width: parent.width; wrapMode: Text.WordWrap; text: panel.d.what || ""; color: panel.c.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.1 }
            }

            // Why it may be busy: its own words, or plain general ones
            Rectangle {
                visible: panel.d.busy === true
                width: parent.width
                height: why.height + 16
                radius: panel.c.itemRadius
                color: panel.tok.calloutBg
                border.width: 1; border.color: panel.tok.calloutLine
                Column {
                    id: why
                    x: 10; y: 8
                    width: parent.width - 20
                    spacing: 4
                    Text {
                        text: (panel.d.busyNow ? qsTr("Why it may be busy") : qsTr("Good to know")).toUpperCase()
                        color: panel.tok.calloutInk
                        font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.5
                    }
                    Text { visible: text !== ""; width: parent.width; wrapMode: Text.WordWrap; text: panel.d.why || ""; color: panel.c.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.1 }
                    Text { visible: text !== ""; width: parent.width; wrapMode: Text.WordWrap; text: panel.d.whyNote || ""; color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.1 }
                }
            }

            Column {
                width: parent.width
                spacing: 3
                visible: panel.d.failed === true
                Text { text: qsTr("What you can do").toUpperCase(); color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.5 }
                Text { width: parent.width; wrapMode: Text.WordWrap; text: panel.d.doText || ""; color: panel.c.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.1 }
            }

            Grid {
                width: parent.width
                columns: 2
                columnSpacing: 8; rowSpacing: 4
                readonly property real labelW: Math.max(progLabel.implicitWidth, startLabel.implicitWidth)
                Text { id: progLabel; visible: (panel.d.programsText || "") !== ""; text: qsTr("Programs"); color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12) }
                Text { visible: (panel.d.programsText || "") !== ""; width: parent.width - parent.labelW - 8; wrapMode: Text.WordWrap; text: panel.d.programsText || ""; color: panel.c.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12) }
                Text { id: startLabel; visible: (panel.d.startsText || "") !== ""; text: qsTr("Starts"); color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12) }
                Text { visible: (panel.d.startsText || "") !== ""; width: parent.width - parent.labelW - 8; wrapMode: Text.WordWrap; text: panel.d.startsText || ""; color: panel.c.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12) }
            }
            Text {
                visible: text !== ""
                width: parent.width
                wrapMode: Text.WordWrap
                text: panel.d.keptWhy || ""
                color: panel.c.muted
                font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }
    ScrollBar { visible: panel.has && needed; flickable: flick; anchors.right: parent.right; anchors.rightMargin: 2; y: 2; height: flick.height - 4 }

    // What can be done, at the foot
    Flow {
        id: buttons
        visible: panel.has
        x: 14; width: parent.width - 28
        anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        spacing: 6
        Repeater {
            model: panel.d.buttons || []
            delegate: PushButton {
                id: b
                required property var modelData
                text: modelData.label
                icon: modelData.lock ? Tm.glyphs.lock : ""
                danger: modelData.danger === true
                fontSize: 12.5
                padding: 11
                enabled: !Monitor.busyAction || modelData.id === "messages"
                onClicked: panel.action(modelData.id)
                HoverHandler { id: bh }
                HoverTip {
                    target: b; hovered: bh.hovered
                    text: b.modelData.lock ? qsTr("Asks for an administrator’s password")
                        : b.modelData.danger ? qsTr("Asks first: anything unsaved in it is lost")
                        : b.modelData.id === "messages" ? qsTr("Opens Console, on the newest messages") : ""
                }
            }
        }
    }

    // One of the four numbers, with its little graph
    component Tile: Rectangle {
        id: tile
        property string label: ""
        property string value: ""
        property int level: 0
        property var history: []
        property real max: 100
        property string small: ""
        property string res: ""
        property string tip: ""
        readonly property var kit: panel.heat[Math.max(0, Math.min(3, level))]
        readonly property var rc: Tm.res(res || "cpu", panel.t)
        height: tiles.tileH
        radius: panel.c.itemRadius
        color: panel.tok.tileBg
        border.width: 1; border.color: panel.c.mono ? panel.c.text : panel.c.cardBorder
        Column {
            x: 8; y: 6
            width: parent.width - 16
            spacing: 2
            Text { width: parent.width; elide: Text.ElideRight; text: tile.label; color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
            Rectangle {
                x: -5
                height: 19
                width: valueText.implicitWidth + 10
                radius: panel.tok.pillR
                color: tile.kit.bg
                border.width: tile.kit.border !== "transparent" && !tile.kit.dashed ? 1 : 0
                border.color: tile.kit.border
                Text {
                    id: valueText
                    anchors.centerIn: parent
                    text: tile.value
                    color: tile.kit.fg
                    font.family: panel.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold
                }
            }
            Graph {
                visible: tile.res !== "" && tile.history.length > 1
                width: parent.width; height: 14
                grid: false; lineWidth: 1.5; capacity: 150
                values: tile.history
                max: tile.max
                color: tile.rc.line
                fillColor: tile.rc.fill
            }
            Text {
                visible: tile.small !== ""
                width: parent.width
                elide: Text.ElideRight
                text: tile.small
                color: panel.c.muted
                font.family: panel.t.font; font.pixelSize: Theme.fs(10.5)
            }
        }
        HoverHandler { id: tileHover; enabled: tile.tip !== "" }
        HoverTip { target: tile; hovered: tileHover.hovered; text: tile.tip }
    }
}
