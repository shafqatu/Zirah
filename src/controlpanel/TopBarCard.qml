import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Appearance › Top bar: how the status items look (three
// styles or a custom mix), what is on the bar and in which order (the canvas
// board "TopBarYourWay", 21 Dec 2026: the bar in three lanes to drag in, every
// item with a tick and where it sits, a button to arrange on the bar itself),
// the bar's size, the keyboard's flag or letters, the activity meters. The
// previews are drawn by the same code as the bar itself; the other choices
// are small pictures of what they do.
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
    readonly property var layout: bar.layout && bar.layout.start ? bar.layout : BarItems.preset("own")
    readonly property string keyboard: bar.keyboard === "letters" ? "letters" : "flag"
    // A maximized window shares the bar's row, or keeps its own title bar under it (0.9.7)
    readonly property string join: bar.join === "own" ? "own" : "share"
    readonly property bool middleUsed: (layout.middle || []).length > 0
    // Where an item sits, in words: the start is on the right in a language read from the right
    function whereOf(id) {
        if (BarItems.pinned.indexOf(id) >= 0) return id === "start" ? qsTr("always first") : qsTr("always last")
        const zone = (layout.start || []).indexOf(id) >= 0 ? "start" : (layout.middle || []).indexOf(id) >= 0 ? "middle"
                   : (layout.end || []).indexOf(id) >= 0 ? "end" : ""
        if (zone === "") return qsTr("not on the bar")
        if (zone === "middle") return qsTr("middle")
        return (zone === "start") !== Say.rightToLeft ? qsTr("left") : qsTr("right")
    }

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
            text: qsTr("How it looks, what is on it, in which order. Changes show at once.")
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
                { value: "custom",   title: qsTr("Custom"),         note: qsTr("Choose symbol or reading for each item.") }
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


    // ---- What is on it, and in which order: the bar in three lanes ----
    Rectangle {
        id: orderBox
        width: parent.width
        height: orderCol.implicitHeight + 28
        radius: card.c.itemRadius
        color: card.c.mono ? card.c.bg : Paint.alpha(card.hue.mid, card.t.dark ? 0.10 : 0.05)
        border.width: 1
        border.color: card.c.mono ? card.c.text : Paint.alpha(card.hue.mid, 0.3)
        readonly property var sz: ({ cap: 26, font: 13, icon: 18 })
        Column {
            id: orderCol
            x: 14; y: 14
            width: parent.width - 28
            spacing: 10
            Item {
                width: parent.width
                height: Math.max(orderHead.implicitHeight, orderButtons.height)
                Head {
                    id: orderHead
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - orderButtons.width - 12
                    title: qsTr("What is on it, and in which order")
                    sub: qsTr("Drag here, or arrange on the bar itself (right-click it).")
                }
                Row {
                    id: orderButtons
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    PushButton { text: qsTr("Back to Zirah’s order"); onClicked: ControlPanel.setTopBar("preset", "own") }
                    PushButton { text: qsTr("Arrange on the bar…"); primary: true; onClicked: ControlPanel.arrangeTopBar() }
                }
            }
            Item {
                id: lanesBox
                width: parent.width
                height: 18 + 4 + 40
                // The middle lane fits its items; the other two share the rest
                readonly property real midW: Math.max(90, midLane.row.implicitWidth + 16)
                readonly property real sideW: (width - midW - 16) / 2
                component Lane: Item {
                    id: lane
                    property string zone
                    property string label
                    property int align: Text.AlignLeft
                    readonly property alias row: laneRow
                    readonly property alias rep: laneRep
                    height: lanesBox.height
                    Text {
                        width: parent.width
                        horizontalAlignment: lane.align
                        text: lane.label
                        color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
                        elide: Text.ElideRight
                    }
                    Rectangle {
                        id: strip
                        y: 22
                        width: parent.width; height: 40
                        radius: card.c.itemRadius
                        color: card.t.barSolid
                        readonly property bool hot: lanesDrag.moving && lanesDrag.hot !== null && lanesDrag.hot.zone === lane.zone
                        border.width: hot ? 2 : 1.5
                        border.color: hot ? (card.c.mono ? card.c.text : card.c.accent) : Paint.alpha(card.t.barText, card.c.mono ? 1 : 0.3)
                        clip: true
                        Row {
                            id: laneRow
                            x: lane.zone === "start" ? 6 : lane.zone === "end" ? parent.width - 6 - width : (parent.width - width) / 2
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 4
                            Repeater {
                                id: laneRep
                                model: card.layout[lane.zone] || []
                                delegate: Item {
                                    id: cell
                                    required property string modelData
                                    readonly property string item: modelData
                                    readonly property bool status: BarItems.statusIds.indexOf(modelData) >= 0
                                    width: (status ? statusPic.implicitWidth : pic.implicitWidth) + 8
                                    height: 32
                                    opacity: lanesDrag.moving && lanesDrag.item === modelData ? 0.3 : 1
                                    Rectangle {
                                        anchors.fill: parent
                                        radius: card.c.square ? 0 : 6
                                        color: "transparent"
                                        border.width: 1
                                        border.color: Paint.alpha(card.t.barText, card.c.mono ? 1 : 0.35)
                                    }
                                    StatusRow {
                                        id: statusPic
                                        visible: cell.status
                                        anchors.centerIn: parent
                                        level: 2
                                        input: Object.assign(card.sample(card.style), { order: cell.status ? [cell.modelData] : [], onBar: BarItems.all(card.layout),
                                                                                        weather: { on: true, temp: 18, icon: "sun" } })
                                    }
                                    BarPicture { id: pic; visible: !cell.status; anchors.centerIn: parent; item: cell.modelData; sz: orderBox.sz }
                                    Rectangle {
                                        visible: BarItems.pinned.indexOf(cell.modelData) >= 0
                                        anchors { right: parent.right; rightMargin: -3; bottom: parent.bottom; bottomMargin: -3 }
                                        width: 13; height: 13; radius: card.c.square ? 2 : 6.5
                                        color: card.c.mono ? card.c.bg : card.c.card
                                        border.width: 1; border.color: card.c.mono ? card.c.text : card.c.cardBorder
                                        PathIcon { anchors.centerIn: parent; size: 9; lineWidth: 2.4; color: card.c.text; path: BarItems.icons.pin }
                                    }
                                }
                            }
                        }
                        Rectangle {
                            id: laneMarker
                            visible: strip.hot
                            readonly property real at: {
                                if (!strip.hot) return 0
                                const list = []
                                for (let i = 0; i < laneRep.count; ++i) { const c = laneRep.itemAt(i); if (c && c.item !== lanesDrag.item) list.push(c) }
                                if (!list.length) return strip.width / 2
                                const i = Math.min(lanesDrag.hot.index, list.length)
                                const ref = i < list.length ? list[i] : list[list.length - 1]
                                return laneRow.x + (i < list.length ? ref.x - 2 : ref.x + ref.width + 2)
                            }
                            x: at - 1.5; y: 4
                            width: 3; height: parent.height - 8
                            color: card.c.mono ? card.c.text : card.c.accent
                        }
                    }
                }
                Lane { id: startLane; zone: "start"; x: 0; width: lanesBox.sideW
                       label: (Say.rightToLeft ? qsTr("Right") : qsTr("Left")) + " · " + qsTr("Start stays first") }
                Lane { id: midLane; zone: "middle"; x: lanesBox.sideW + 8; width: lanesBox.midW; align: Text.AlignHCenter; label: qsTr("Middle") }
                Lane { id: endLane; zone: "end"; x: lanesBox.sideW + lanesBox.midW + 16; width: lanesBox.sideW; align: Text.AlignRight
                       label: (Say.rightToLeft ? qsTr("Left") : qsTr("Right")) + " · " + qsTr("Power stays last") }

                // Dragging along and between the lanes (Start and Power stay put)
                MouseArea {
                    id: lanesDrag
                    anchors.fill: parent
                    preventStealing: true
                    property string item: ""
                    property bool moving: false
                    property var hot: null
                    property point grab
                    cursorShape: moving ? Qt.ClosedHandCursor : Qt.ArrowCursor
                    function laneAt(x) { return x < midLane.x - 4 ? startLane : x < endLane.x - 4 ? midLane : endLane }
                    function itemAt(x, y) {
                        const lane = laneAt(x)
                        for (let i = 0; i < lane.rep.count; ++i) {
                            const c = lane.rep.itemAt(i)
                            if (!c) continue
                            const q = c.mapToItem(lanesDrag, 0, 0)
                            if (x >= q.x && x < q.x + c.width && y >= q.y && y < q.y + c.height) return c.item
                        }
                        return ""
                    }
                    function dropAt(x) {
                        const lane = laneAt(x)
                        let index = 0
                        for (let i = 0; i < lane.rep.count; ++i) {
                            const c = lane.rep.itemAt(i)
                            if (!c || c.item === item) continue
                            if (c.mapToItem(lanesDrag, 0, 0).x + c.width / 2 < x) ++index
                        }
                        return { zone: lane.zone, index: index }
                    }
                    onPressed: (m) => {
                        const what = itemAt(m.x, m.y)
                        if (what === "" || !BarItems.canMove(what)) { m.accepted = false; return }
                        item = what; moving = false; grab = Qt.point(m.x, m.y)
                    }
                    onPositionChanged: (m) => {
                        if (item === "") return
                        if (!moving && Math.abs(m.x - grab.x) + Math.abs(m.y - grab.y) < 5) return
                        moving = true
                        hot = m.y > -20 && m.y < height + 20 ? dropAt(m.x) : null
                    }
                    onReleased: {
                        if (moving && hot !== null) ControlPanel.setTopBar("layout", JSON.stringify(BarItems.moved(card.layout, item, hot.zone, hot.index)))
                        item = ""; hot = null; moving = false
                    }
                    onCanceled: { item = ""; hot = null; moving = false }
                }
            }
        }
    }

    // ---- Every item: on the bar or not, and where ----
    Rectangle {
        width: parent.width
        height: itemsCol.implicitHeight + 24
        radius: card.c.itemRadius
        color: card.c.mono ? card.c.bg : card.c.card
        border.width: 1; border.color: card.c.cardBorder
        Column {
            id: itemsCol
            x: 14; y: 12
            width: parent.width - 28
            spacing: 6
            Text { text: qsTr("Items"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Grid {
                id: itemGrid
                width: parent.width
                columns: 2
                columnSpacing: 24
                Repeater {
                    // (not Start and Power, which never move; not the app's menus until the bar has them)
                    model: BarItems.startOwn.concat(BarItems.endOwn, BarItems.extras).filter(k => BarItems.pinned.indexOf(k) < 0 && k !== "menus")
                    delegate: Item {
                        id: row
                        required property string modelData
                        readonly property bool locked: !BarItems.canLeave(modelData)
                        readonly property bool on: BarItems.onBar(card.layout, modelData)
                        width: (itemGrid.width - itemGrid.columnSpacing) / 2
                        height: 30
                        Line { anchors.bottom: parent.bottom; opacity: 0.6 }
                        Rectangle {
                            id: box
                            anchors.verticalCenter: parent.verticalCenter
                            width: 16; height: 16
                            radius: card.c.square ? 0 : 4
                            color: row.on && !row.locked ? (card.c.mono ? card.c.text : card.c.accent) : "transparent"
                            border.width: row.on && !row.locked ? 0 : 1.5
                            border.color: card.c.mono ? card.c.text : Paint.alpha(card.c.text, 0.35)
                            PathIcon {
                                anchors.centerIn: parent
                                visible: row.on
                                size: 11; lineWidth: 2.6
                                color: row.locked ? card.c.text : (card.c.mono ? card.c.bg : card.t.onAccent)
                                path: row.locked ? BarItems.icons.lock : "M5 12.5l4.5 4.5L19 7.5"
                            }
                        }
                        PathIcon { x: 26; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 1.9; color: card.c.text; path: BarItems.iconOf(row.modelData) }
                        Text {
                            x: 50; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - whereText.implicitWidth - 12
                            text: BarItems.name(row.modelData)
                            color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
                            elide: Text.ElideRight
                        }
                        Text {
                            id: whereText
                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            text: row.locked ? qsTr("always on the bar") : card.whereOf(row.modelData)
                            color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: !row.locked
                            cursorShape: Qt.PointingHandCursor
                            onClicked: ControlPanel.setTopBar("show." + row.modelData, row.on ? "off" : "on")
                        }
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: BarItems.name(modelData) + ", " + whereText.text
                        Accessible.checked: on
                    }
                }
            }
        }
    }

    // ---- The bar's height, and the keyboard's flag or letters ----
    Grid {
        id: twoCards
        width: parent.width
        columns: 2
        spacing: 12
        Rectangle {
            width: (twoCards.width - twoCards.spacing) / 2
            height: Math.max(sizeCol.implicitHeight, kbCol.implicitHeight) + 24
            radius: card.c.itemRadius
            color: card.c.mono ? card.c.bg : card.c.card
            border.width: 1; border.color: card.c.cardBorder
            Column {
                id: sizeCol
                x: 14; y: 12
                width: parent.width - 28
                spacing: 8
                Head { title: qsTr("Size"); sub: qsTr("The bar's height. Large is easier to read and to click.") }
                Segmented {
                    width: parent.width
                    itemHeight: 28; fontSize: 12
                    options: [{ label: qsTr("Compact"), value: "compact" }, { label: qsTr("Standard"), value: "standard" }, { label: qsTr("Large"), value: "large" }]
                    current: card.size
                    onPicked: (v) => ControlPanel.setTopBar("size", v)
                }
            }
        }
        Rectangle {
            width: (twoCards.width - twoCards.spacing) / 2
            height: Math.max(sizeCol.implicitHeight, kbCol.implicitHeight) + 24
            radius: card.c.itemRadius
            color: card.c.mono ? card.c.bg : card.c.card
            border.width: 1; border.color: card.c.cardBorder
            Column {
                id: kbCol
                x: 14; y: 12
                width: parent.width - 28
                spacing: 8
                Text { text: qsTr("The keyboard on the bar shows"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Row {
                    width: parent.width
                    spacing: 8
                    Repeater {
                        model: [{ value: "flag", label: qsTr("Its flag") }, { value: "letters", label: qsTr("Letters") }]
                        delegate: Choice {
                            id: kb
                            required property var modelData
                            width: (parent.width - 8) / 2; height: 62
                            on: card.keyboard === modelData.value
                            name: modelData.label
                            onPicked: ControlPanel.setTopBar("keyboard", kb.modelData.value)
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 8
                                width: kbPic.width + 16; height: 26
                                radius: card.c.square ? 0 : 5
                                color: card.t.barSolid
                                border.width: 1; border.color: Paint.alpha(card.t.barText, card.c.mono ? 1 : 0.25)
                                Item {
                                    id: kbPic
                                    anchors.centerIn: parent
                                    width: kb.modelData.value === "flag" && flagPic.ready ? flagPic.width : letters.width
                                    height: 18
                                    FlagPicture {
                                        id: flagPic
                                        visible: kb.modelData.value === "flag" && ready
                                        anchors.centerIn: parent
                                        // (the flag of where this computer is set)
                                        code: "here"
                                        mono: card.c.mono
                                        height: 15; width: Math.round(height * aspect)
                                    }
                                    Rectangle {
                                        id: letters
                                        visible: !flagPic.visible
                                        anchors.centerIn: parent
                                        width: lettersText.implicitWidth + 10; height: 18
                                        radius: card.c.square ? 0 : 4
                                        color: "transparent"
                                        border.width: 1; border.color: Paint.alpha(card.t.barText, card.c.mono ? 1 : 0.45)
                                        Text { id: lettersText; anchors.centerIn: parent; text: Say.rightToLeft ? "اردو" : "EN"; color: card.t.barText
                                               font.family: card.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                                    }
                                }
                            }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; y: 40; text: kb.modelData.label; color: card.c.text
                                   font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: kb.on ? Font.DemiBold : Font.Medium }
                        }
                    }
                }
                Small { width: parent.width; text: qsTr("Ways to type with no flag, like Traditional Chinese, show letters either way. Two from one country get a small tag.") }
            }
        }
    }

    // ---- Maximized windows: up in the bar's row, or under it (the board "Window headroom") ----
    Rectangle {
        width: parent.width
        height: joinCol.implicitHeight + 24
        radius: card.c.itemRadius
        color: card.c.mono ? card.c.bg : card.c.card
        border.width: 1; border.color: card.c.cardBorder
        Column {
            id: joinCol
            x: 14; y: 12
            width: parent.width - 28
            spacing: 8
            Head { title: qsTr("Maximized windows"); sub: qsTr("A maximized window can share the top bar's row: its buttons, title and tools go between the bar's ends, and the page gets the room.") }
            Row {
                width: parent.width
                spacing: 8
                Repeater {
                    model: [{ value: "share", label: qsTr("Share the top bar's row") }, { value: "own", label: qsTr("Keep their own row") }]
                    delegate: Choice {
                        id: jc
                        required property var modelData
                        readonly property bool shared: modelData.value === "share"
                        width: (parent.width - 8) / 2; height: 104
                        on: card.join === modelData.value
                        name: modelData.label
                        onPicked: ControlPanel.setTopBar("join", jc.modelData.value)
                        // A small screen: the bar, the window's row (in it or under it), the page
                        Rectangle {
                            id: screenPic
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 10
                            width: 150; height: 62
                            radius: card.c.square ? 0 : 4
                            clip: true
                            color: card.c.mono ? card.c.bg : Paint.mix(card.c.card, card.c.text, 0.06)
                            border.width: 1; border.color: Paint.alpha(card.c.text, card.c.mono ? 1 : 0.25)
                            readonly property real barH: 10
                            Rectangle {   // the top bar, or the shared row
                                x: 1; y: 1; width: parent.width - 2; height: screenPic.barH
                                color: card.t.barSolid
                                Row {   // the bar's start and end
                                    x: 4; anchors.verticalCenter: parent.verticalCenter; spacing: 3
                                    Repeater { model: 2; delegate: Rectangle { width: 5; height: 5; radius: card.c.square ? 0 : 1; color: card.t.barText; opacity: 0.7 } }
                                }
                                Row {
                                    anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter; spacing: 3
                                    Repeater { model: 4; delegate: Rectangle { width: 5; height: 5; radius: card.c.square ? 0 : 1; color: card.t.barText; opacity: 0.7 } }
                                }
                                Row {   // the window's buttons and title, in the row
                                    visible: jc.shared
                                    x: 26; anchors.verticalCenter: parent.verticalCenter; spacing: 2
                                    Repeater { model: 3; delegate: Rectangle { width: 4; height: 4; radius: card.c.square ? 0 : 2; color: card.c.accent } }
                                }
                                Rectangle { visible: jc.shared; anchors.centerIn: parent; width: 30; height: 3; radius: 1.5; color: card.t.barText; opacity: 0.6 }
                            }
                            Rectangle {   // the window's own row, under the bar
                                visible: !jc.shared
                                x: 1; y: 1 + screenPic.barH; width: parent.width - 2; height: 11
                                color: card.c.mono ? card.c.bg : Paint.mix(card.c.card, card.c.accent, 0.10)
                                Row {
                                    x: 6; anchors.verticalCenter: parent.verticalCenter; spacing: 2
                                    Repeater { model: 3; delegate: Rectangle { width: 4; height: 4; radius: card.c.square ? 0 : 2; color: card.c.accent } }
                                }
                                Rectangle { anchors.centerIn: parent; width: 30; height: 3; radius: 1.5; color: card.c.text; opacity: 0.5 }
                                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Paint.alpha(card.c.text, 0.2) }
                            }
                            Rectangle {   // the page
                                x: 1; y: 1 + screenPic.barH + (jc.shared ? 0 : 11); width: parent.width - 2; height: parent.height - y - 1
                                color: card.c.mono ? card.c.bg : card.c.bg
                                Column {
                                    x: 8; y: 6; spacing: 4
                                    Repeater { model: jc.shared ? 6 : 5; delegate: Rectangle { width: 70 - index * 6; height: 3; radius: 1.5; color: card.c.text; opacity: 0.25 } }
                                }
                            }
                        }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; y: 80; text: jc.modelData.label; color: card.c.text
                               width: parent.width - 12; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                               font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: jc.on ? Font.DemiBold : Font.Medium }
                    }
                }
            }
            Small {
                width: parent.width
                text: card.middleUsed && card.join === "share"
                      ? qsTr("Items in the middle of the bar keep it whole: take them off the middle for maximized windows to share the row.")
                      : qsTr("Drag the row down or double-click it to make the window smaller again. Some apps draw their own title bar and keep it under the bar.")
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

    // ---- Custom: each item as a symbol or a reading (whether it is on the bar: Items, above) ----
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
                Segmented {
                    id: seg
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    itemHeight: 24; fontSize: 11
                    options: [{ label: qsTr("Symbol"), value: "symbol" }, { label: qsTr("Reading"), value: "reading" }]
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
        text: qsTr("On small screens the bar fits itself and keeps your order: readings shorten first, then less important items keep only their symbol, then they move into a » menu. The bar never wraps onto a second line.")
    }
}
