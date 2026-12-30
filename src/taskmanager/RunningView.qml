import QtQuick
import Zirah.Ui
import Zirah.TaskManager
import "Tm.js" as Tm

// Running now: one list of everything that runs, as the design's board A
// draws it. Grouped (Apps, In the background, Zirah's services) or one list;
// sorted by any column, by Busiest first or by Kind; quiet rows folded into
// one line in Busiest first; searched by name, by what each one does and by
// its programs, with the services that don't run now found too.
Item {
    id: view
    signal sortMenuAsked(Item anchor)
    signal openService(string key)
    signal endAsked(string key)
    property alias search: search
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tok: Tm.x(t, c)
    readonly property var widths: ({ name: 0.35, cpu: 0.11, mem: 0.16, net: 0.13, gpu: 0.10, power: 0.15 })   // mem: room for "+ 455 MB in swap"
    readonly property real listWidth: list.width
    function w(k) { return Math.floor(listWidth * widths[k]) }
    readonly property var sorts: [
        { key: "busy", label: qsTr("Busiest first"), note: qsTr("Processor, network and graphics together") },
        { key: "name", label: qsTr("Name"), note: qsTr("A to Z") },
        { key: "cpu", label: qsTr("Processor"), note: "" },
        { key: "mem", label: qsTr("Memory"), note: "" },
        { key: "swap", label: qsTr("Swap"), note: qsTr("Memory moved out to make room") },
        { key: "net", label: qsTr("Network"), note: qsTr("Now, both ways") },
        { key: "gpu", label: qsTr("Graphics"), note: "" },
        { key: "power", label: qsTr("Est. power"), note: qsTr("Estimated") },
        { key: "kind", label: qsTr("Kind"), note: qsTr("Apps, background, Zirah’s services") }]
    function sortName(k) { for (const s of sorts) if (s.key === k) return s.label; return sorts[0].label }
    // Up and down move the pick over the rows (headers and folds are skipped)
    function step(by) {
        const n = list.count
        let i = list.currentIndex
        for (let k = 0; k < n; ++k) {
            i = Math.max(0, Math.min(n - 1, i + by))
            const r = Monitor.processes.get(i)
            if (r && (r.kind === "row" || r.kind === "service")) { list.currentIndex = i; Monitor.selected = r.key; list.positionViewAtIndex(i, ListView.Contain); return }
            if (i === 0 || i === n - 1) return
        }
    }
    // Keep the picked row the current one when the list moves under it
    Connections {
        target: Monitor
        function onUpdated() {
            const i = Monitor.processes.indexOf(Monitor.selected)
            if (i >= 0 && list.currentIndex !== i) list.currentIndex = i
        }
    }

    // ---- search, group, sort ----
    Item {
        id: tools
        width: parent.width; height: 48
        Field {
            id: search
            x: 12; anchors.verticalCenter: parent.verticalCenter
            // its words in full where there's room (a wide look's letters need more than 250)
            width: Math.min(Math.max(250, phWidth.advanceWidth + 16 + 28 + 10), Math.max(140, tools.width - groupRow.width - sortButton.width - 56))
            TextMetrics { id: phWidth; font: search.input.font; text: search.placeholder }
            placeholder: qsTr("Search by name or what it does")
            name: qsTr("Search what runs")
            input.leftPadding: 28
            input.rightPadding: clear.visible ? 26 : 8
            onEdited: Monitor.filter = text
            Keys.onEscapePressed: { text = ""; Monitor.filter = "" }
            PathIcon {
                x: 10; anchors.verticalCenter: parent.verticalCenter
                size: 14; lineWidth: 2
                path: Tm.glyphs.search
                color: view.c.muted
            }
            Rectangle {
                id: clear
                visible: search.text !== ""
                anchors.right: parent.right; anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                width: 18; height: 18; radius: view.c.square ? 0 : 9
                color: view.tok.track
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Clear the search")
                PathIcon { anchors.centerIn: parent; size: 10; lineWidth: 3; path: Tm.glyphs.x; color: view.c.text }
                MouseArea { anchors.fill: parent; onClicked: { search.text = ""; Monitor.filter = ""; search.input.forceActiveFocus() } }
            }
        }
        Row {
            id: groupRow
            anchors.right: sortButton.left; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Group by kind")
                color: view.c.text
                font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                MouseArea { anchors.fill: parent; onClicked: Monitor.grouped = !Monitor.grouped }
            }
            Toggle {
                anchors.verticalCenter: parent.verticalCenter
                checked: Monitor.grouped
                name: qsTr("Group by kind")
                onToggled: (on) => Monitor.grouped = on
            }
        }
        SortButton {
            id: sortButton
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            name: view.sortName(Monitor.sortBy)
            up: Monitor.sortUp
            onClicked: view.sortMenuAsked(sortButton)
        }
    }

    // ---- the columns ----
    Item {
        id: header
        anchors.top: tools.bottom
        x: 12; width: parent.width - 24; height: 30
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.c.divider }
        Row {
            Repeater {
                model: [["name", qsTr("Name"), false], ["cpu", qsTr("Processor"), true], ["mem", qsTr("Memory"), true],
                        ["net", qsTr("Network"), true], ["gpu", qsTr("Graphics"), true], ["power", qsTr("Est. power"), true]]
                delegate: ListHead {
                    required property var modelData
                    width: view.w(modelData[0])
                    key: modelData[0]
                    label: modelData[1]
                    numeric: modelData[2]
                    on: Monitor.sortBy === key
                    up: Monitor.sortUp
                    tip: on ? qsTr("%1: click to reverse").arg(Monitor.directionWords(key, Monitor.sortUp)) : qsTr("Sort by %1").arg(label)
                    onClicked: Monitor.sortColumn("running", key)
                }
            }
        }
    }

    // ---- the list ----
    ListView {
        id: list
        anchors.top: header.bottom; anchors.bottom: footer.top
        x: 12; width: parent.width - 24
        clip: true
        model: Monitor.processes
        boundsBehavior: Flickable.StopAtBounds
        currentIndex: -1
        highlightFollowsCurrentItem: false
        keyNavigationEnabled: false
        activeFocusOnTab: true
        reuseItems: true
        Accessible.role: Accessible.Table
        Accessible.name: qsTr("What runs now")
        Keys.onUpPressed: view.step(-1)
        Keys.onDownPressed: view.step(1)
        Keys.onDeletePressed: view.endAsked(Monitor.selected)
        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                list.contentY = Math.max(list.originY, Math.min(list.originY + list.contentHeight - list.height, list.contentY - dy))
            }
        }
        footer: Item { width: 1; height: 8 }
        delegate: Item {
            id: row
            required property int index
            required property string key
            required property string kind
            required property string group
            required property string kindWord
            required property string name
            required property string sub
            required property string appId
            required property string icon
            required property string picture
            required property string glyph
            required property string label
            required property string names
            required property int count
            required property bool open
            required property string cpuText
            required property int cpuHeat
            required property string memText
            required property int memHeat
            required property string swapText
            required property string netText
            required property string netSub
            required property int netHeat
            required property string netTip
            required property string gpuText
            required property int gpuHeat
            required property string gpuTip
            required property string powerText
            required property int powerHeat
            required property int powerBars
            required property string hit
            required property int hitStart
            required property int hitLength
            required property string quote
            required property string status
            required property string stateKind
            required property bool canEnd
            required property string unit
            readonly property bool picked: kind !== "header" && kind !== "fold" && key === Monitor.selected
            width: ListView.view.width
            height: kind === "header" ? 30 : kind === "fold" ? 30 : kind === "service" ? 52 : 38
            Accessible.role: kind === "row" || kind === "service" ? Accessible.Row : Accessible.StaticText
            Accessible.name: kind === "header" ? label : kind === "fold" ? label + ": " + names
                             : [name, sub, cpuText, memText, netText, gpuText, powerText].filter(v => v).join(", ")
            Accessible.selected: picked

            // A group's heading: its dot, its name and how many
            Row {
                visible: row.kind === "header"
                x: 8; y: 10
                spacing: 8
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 8; height: 8
                    radius: view.c.square ? 0 : 4
                    color: view.c.mono ? (row.group === "app" ? view.c.text : "transparent") : (Tm.groupHue[row.group] || view.c.muted)
                    border.width: view.c.mono ? 1 : 0
                    border.color: view.c.text
                    Hatch { anchors.fill: parent; visible: view.c.mono && row.group === "bg"; color: view.c.text; step: 3 }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.label.toUpperCase()
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold; font.letterSpacing: 0.5
                    Accessible.role: Accessible.Heading
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.count
                    color: view.tok.muted2
                    font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                }
            }

            // "+ 7 quiet apps  Music, Zirah Chat, …  Show"
            Item {
                visible: row.kind === "fold"
                anchors.fill: parent
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.tok.rowLine }
                Rectangle { anchors.fill: parent; color: foldMouse.containsMouse ? view.c.hover : "transparent" }
                Text {
                    id: foldCount
                    x: 38; anchors.verticalCenter: parent.verticalCenter
                    text: row.open ? qsTr("Hide the quiet ones") : row.label
                    color: view.c.text
                    font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                }
                Text {
                    anchors.left: foldCount.right; anchors.leftMargin: 8
                    anchors.right: foldShow.left; anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !row.open
                    elide: Text.ElideRight
                    text: row.names
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
                Text {
                    id: foldShow
                    anchors.right: parent.right; anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.open ? qsTr("Hide") : qsTr("Show")
                    color: view.tok.link
                    font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                }
                MouseArea {
                    id: foldMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: Monitor.toggleFold(row.key.slice(5))
                }
            }

            // A row: what it is, then its numbers
            Item {
                id: line
                visible: row.kind === "row"
                anchors.fill: parent
                clip: true
                Rectangle {
                    anchors.fill: parent
                    color: row.picked ? (view.c.mono ? "transparent" : view.tok.selRow) : (rowMouse.containsMouse ? view.c.hover : "transparent")
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.tok.rowLine }
                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton
                    onClicked: { Monitor.selected = row.key; list.currentIndex = row.index; list.forceActiveFocus() }
                }
                NameCell {
                    id: nameCell
                    width: view.w("name"); height: parent.height
                    rowName: row.name
                    rowSub: Monitor.grouped ? row.sub : (row.sub !== "" ? row.kindWord + " · " + row.sub : row.kindWord)
                    appId: row.appId; iconName: row.icon; picture: row.picture
                    glyph: row.glyph !== "" ? row.glyph : (row.group === "app" ? "window" : "program")
                    hit: row.hit; hitStart: row.hitStart; hitLength: row.hitLength
                    picked: row.picked
                }
                HeatCell {
                    x: nameCell.width; width: view.w("cpu"); height: parent.height
                    text: row.cpuText; heat: row.cpuHeat; lit: Monitor.sortBy === "cpu" && !Monitor.grouped; selected: row.picked
                }
                HeatCell {
                    x: nameCell.width + view.w("cpu"); width: view.w("mem"); height: parent.height
                    text: row.memText; sub: row.swapText; heat: row.memHeat
                    lit: (Monitor.sortBy === "mem" || Monitor.sortBy === "swap") && !Monitor.grouped; selected: row.picked
                }
                HeatCell {
                    x: nameCell.width + view.w("cpu") + view.w("mem"); width: view.w("net"); height: parent.height
                    text: row.netText; sub: row.netSub; heat: row.netHeat; tip: row.netTip
                    lit: Monitor.sortBy === "net" && !Monitor.grouped; selected: row.picked
                }
                HeatCell {
                    x: nameCell.width + view.w("cpu") + view.w("mem") + view.w("net"); width: view.w("gpu"); height: parent.height
                    text: row.gpuText; heat: row.gpuHeat; tip: row.gpuTip
                    lit: Monitor.sortBy === "gpu" && !Monitor.grouped; selected: row.picked
                }
                PowerCell {
                    x: nameCell.width + view.w("cpu") + view.w("mem") + view.w("net") + view.w("gpu"); width: view.w("power"); height: parent.height
                    text: row.powerText; heat: row.powerHeat; bars: row.powerBars
                    lit: Monitor.sortBy === "power" && !Monitor.grouped; selected: row.picked
                }
            }

            // Found by the search, but not running now: in Services
            Rectangle {
                visible: row.kind === "service"
                x: 0; y: 3; width: parent.width; height: parent.height - 6
                radius: view.c.itemRadius
                color: row.picked ? view.tok.selRow : (svcMouse.containsMouse ? view.c.hover : "transparent")
                border.width: 1
                border.color: view.c.mono ? view.c.text : view.c.divider
                MouseArea {
                    id: svcMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: { Monitor.selected = row.key; list.currentIndex = row.index }
                }
                NameCell {
                    width: parent.width - openLink.width - stateChip.width - 30; height: parent.height
                    rowName: row.name
                    rowSub: row.unit
                    mono: true
                    quote: row.quote !== "" && row.hit === "what" ? "“" + row.quote + "”" : ""
                    glyph: row.glyph !== "" ? row.glyph : "services"
                    hit: row.hit; hitStart: row.hitStart; hitLength: row.hitLength
                    picked: false
                }
                ToneChip {
                    id: stateChip
                    anchors.right: openLink.left; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.status
                    tone: row.stateKind
                    dot: row.stateKind !== "none"
                }
                Text {
                    id: openLink
                    anchors.right: parent.right; anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Open in Services")
                    color: view.tok.link
                    font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: view.openService(row.key) }
                }
            }
        }
    }
    ScrollBar { flickable: list; anchors.right: parent.right; anchors.rightMargin: 2; y: list.y + 2; height: list.height - 4 }

    // ---- how many, and Pause ----
    Item {
        id: footer
        anchors.bottom: parent.bottom
        width: parent.width; height: Theme.footerHeight
        Rectangle { width: parent.width; height: 1; color: view.c.divider }
        Text {
            x: 12; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - (powerWords.visible ? powerWords.implicitWidth + 16 : 0) - pause.width - 28
            elide: Text.ElideRight
            text: Monitor.footer
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text {
            id: powerWords
            visible: Monitor.filter === "" && view.width > 640
            anchors.right: pause.left; anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Est. power comes from processor, graphics and network")
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Rectangle {
            id: pause
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            width: pauseRow.implicitWidth + 16; height: Math.min(20, parent.height - 4)
            radius: view.c.square ? 0 : Math.min(view.t.pRadius, height / 2)
            color: pauseMouse.containsMouse ? Qt.tint(view.c.sBg, view.c.hover) : view.c.sBg
            border.width: 1; border.color: view.c.mono ? view.c.text : view.c.sBorder
            Accessible.role: Accessible.Button
            Accessible.name: pauseText.text
            Row {
                id: pauseRow
                anchors.centerIn: parent
                spacing: 4
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 3; path: Monitor.held ? Tm.glyphs.play : Tm.glyphs.pause; color: view.c.sText }
                Text { id: pauseText; anchors.verticalCenter: parent.verticalCenter; text: Monitor.held ? qsTr("Resume") : qsTr("Pause"); color: view.c.sText; font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
            }
            MouseArea { id: pauseMouse; anchors.fill: parent; hoverEnabled: true; onClicked: Monitor.held = !Monitor.held }
            HoverTip { target: pause; hovered: pauseMouse.containsMouse; text: Monitor.held ? qsTr("Take new readings again") : qsTr("Hold the list still to read it") }
        }
    }
}
