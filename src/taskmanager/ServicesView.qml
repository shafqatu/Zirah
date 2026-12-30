import QtQuick
import Zirah.Ui
import Zirah.TaskManager
import "Tm.js" as Tm

// Services: Zirah's and the person's own, with each one's processor, memory
// and swap; the ones that need a look first, with a plain reason. Sorted by
// any column; grouped or one list; searched by name and by what it does.
Item {
    id: view
    property string pick: ""
    signal sortMenuAsked(Item anchor)
    property alias search: search
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tok: Tm.x(t, c)
    readonly property var widths: ({ name: 0.36, status: 0.17, cpu: 0.12, mem: 0.16, starts: 0.19 })   // mem: room for "+ 455 MB in swap"
    function w(k) { return Math.floor(list.width * widths[k]) }
    readonly property var sorts: [
        { key: "look", label: qsTr("Needs a look first"), note: qsTr("Failed, then busiest") },
        { key: "name", label: qsTr("Name"), note: qsTr("A to Z") },
        { key: "status", label: qsTr("Status"), note: "" },
        { key: "cpu", label: qsTr("Processor"), note: "" },
        { key: "mem", label: qsTr("Memory"), note: "" },
        { key: "swap", label: qsTr("Swap"), note: qsTr("Memory moved out to make room") },
        { key: "starts", label: qsTr("Starts"), note: "" },
        { key: "kind", label: qsTr("Kind"), note: qsTr("Zirah’s, then yours") }]
    function sortName(k) { for (const s of sorts) if (s.key === k) return s.label; return sorts[0].label }
    function step(by) {
        const n = list.count
        let i = list.currentIndex
        for (let k = 0; k < n; ++k) {
            i = Math.max(0, Math.min(n - 1, i + by))
            const r = Monitor.services.get(i)
            if (r && r.kind === "row") { list.currentIndex = i; view.pick = r.key; list.positionViewAtIndex(i, ListView.Contain); return }
            if (i === 0 || i === n - 1) return
        }
    }
    function show(key) {
        pick = key
        const i = Monitor.services.indexOf(key)
        if (i >= 0) { list.currentIndex = i; list.positionViewAtIndex(i, ListView.Center) }
    }
    Connections {
        target: Monitor
        function onServicesChanged() {
            const i = Monitor.services.indexOf(view.pick)
            if (i >= 0 && list.currentIndex !== i) list.currentIndex = i
        }
    }

    Item {
        id: tools
        width: parent.width; height: 48
        Field {
            id: search
            x: 12; anchors.verticalCenter: parent.verticalCenter
            // its words in full where there's room (a wide look's letters need more than 250)
            width: Math.min(Math.max(250, phWidth.advanceWidth + 16 + 28 + 10), Math.max(140, tools.width - groupRow.width - sortButton.width - 56))
            TextMetrics { id: phWidth; font: search.input.font; text: search.placeholder }
            placeholder: qsTr("Search services by name or job")
            name: qsTr("Search services")
            input.leftPadding: 28
            input.rightPadding: clear.visible ? 26 : 8
            onEdited: Monitor.serviceFilter = text
            Keys.onEscapePressed: { text = ""; Monitor.serviceFilter = "" }
            PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: Tm.glyphs.search; color: view.c.muted }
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
                MouseArea { anchors.fill: parent; onClicked: { search.text = ""; Monitor.serviceFilter = ""; search.input.forceActiveFocus() } }
            }
        }
        Row {
            id: groupRow
            anchors.right: sortButton.left; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Group")
                color: view.c.text
                font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                MouseArea { anchors.fill: parent; onClicked: Monitor.serviceGrouped = !Monitor.serviceGrouped }
            }
            Toggle {
                anchors.verticalCenter: parent.verticalCenter
                checked: Monitor.serviceGrouped
                name: qsTr("Group services")
                onToggled: (on) => Monitor.serviceGrouped = on
            }
        }
        SortButton {
            id: sortButton
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            name: view.sortName(Monitor.serviceSort)
            up: Monitor.serviceSortUp
            onClicked: view.sortMenuAsked(sortButton)
        }
    }

    Item {
        id: header
        anchors.top: tools.bottom
        x: 12; width: parent.width - 24; height: 30
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.c.divider }
        Row {
            Repeater {
                model: [["name", qsTr("Service"), false], ["status", qsTr("Status"), false], ["cpu", qsTr("Processor"), true],
                        ["mem", qsTr("Memory"), true], ["starts", qsTr("Starts"), false]]
                delegate: ListHead {
                    required property var modelData
                    width: view.w(modelData[0])
                    key: modelData[0]
                    label: modelData[1]
                    numeric: modelData[2]
                    on: Monitor.serviceSort === key || (key === "status" && Monitor.serviceSort === "look")
                        || (key === "mem" && Monitor.serviceSort === "swap")
                    up: Monitor.serviceSortUp
                    tip: on ? qsTr("%1: click to reverse").arg(Monitor.directionWords(Monitor.serviceSort, Monitor.serviceSortUp)) : qsTr("Sort by %1").arg(label)
                    onClicked: Monitor.sortColumn("services", key)
                }
            }
        }
    }

    ListView {
        id: list
        anchors.top: header.bottom; anchors.bottom: footer.top
        x: 12; width: parent.width - 24
        clip: true
        model: Monitor.services
        boundsBehavior: Flickable.StopAtBounds
        currentIndex: -1
        highlightFollowsCurrentItem: false
        keyNavigationEnabled: false
        activeFocusOnTab: true
        reuseItems: true
        Accessible.role: Accessible.Table
        Accessible.name: qsTr("Services")
        Keys.onUpPressed: view.step(-1)
        Keys.onDownPressed: view.step(1)
        WheelHandler {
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
            required property string name
            required property string sub
            required property string unit
            required property string glyph
            required property string label
            required property string names
            required property int count
            required property bool open
            required property string status
            required property string stateKind
            required property string reason
            required property string cpuText
            required property int cpuHeat
            required property string memText
            required property int memHeat
            required property string swapText
            required property string starts
            required property string hit
            required property int hitStart
            required property int hitLength
            readonly property bool picked: kind === "row" && key === view.pick
            readonly property bool failed: stateKind === "bad"
            width: ListView.view.width
            height: kind === "header" ? 30 : kind === "fold" ? 30 : (reason !== "" ? Math.max(62, reasonText.implicitHeight + 46) : 40)
            Accessible.role: kind === "row" ? Accessible.Row : Accessible.StaticText
            Accessible.name: kind === "header" ? label : kind === "fold" ? label + ": " + names
                             : [name, status, reason, cpuText, memText, starts].filter(v => v).join(", ")
            Accessible.selected: picked

            Row {
                visible: row.kind === "header"
                x: 8; y: 10
                spacing: 8
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 8; height: 8
                    radius: view.c.square ? 0 : 4
                    color: view.c.mono ? view.c.text : row.group === "look" ? view.c.bad : (Tm.groupHue[row.group] || view.c.muted)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.label.toUpperCase()
                    color: row.group === "look" && !view.c.mono ? Tm.tone("bad", view.t, view.c).ink : view.c.muted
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

            Item {
                visible: row.kind === "fold"
                anchors.fill: parent
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.tok.rowLine }
                Rectangle { anchors.fill: parent; color: foldMouse.containsMouse ? view.c.hover : "transparent" }
                Text {
                    id: foldCount
                    x: 38; anchors.verticalCenter: parent.verticalCenter
                    text: row.open ? qsTr("Hide the ones done or not running") : row.label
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
                MouseArea { id: foldMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Monitor.toggleFold(row.key.slice(5)) }
            }

            Item {
                visible: row.kind === "row"
                anchors.fill: parent
                clip: true
                Rectangle {
                    anchors.fill: parent
                    color: row.picked ? (view.c.mono ? "transparent" : view.tok.selRow)
                         : row.failed && !view.c.mono ? Tm.A(view.c.bad, view.t.dark ? 0.1 : 0.05)
                         : (rowMouse.containsMouse ? view.c.hover : "transparent")
                }
                Rectangle { visible: row.picked && view.c.mono; width: 4; height: parent.height; color: view.c.text }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.tok.rowLine }
                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: { view.pick = row.key; list.currentIndex = row.index; list.forceActiveFocus() }
                }
                // name, unit and, for one that failed, why
                Item {
                    id: nameCell
                    width: view.w("name"); height: parent.height
                    RowIcon {
                        id: pic
                        x: 8; y: row.reason !== "" ? 10 : (parent.height - height) / 2
                        size: 22
                        glyph: row.glyph !== "" ? row.glyph : "services"
                    }
                    Column {
                        anchors.left: pic.right; anchors.leftMargin: 8
                        anchors.right: parent.right; anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Item {
                            width: parent.width; height: svcName.implicitHeight
                            TextMetrics { id: before; font: svcName.font; text: row.hitStart > 0 ? row.name.slice(0, row.hitStart) : "" }
                            TextMetrics { id: found; font: svcName.font; text: row.hitStart >= 0 ? row.name.substr(row.hitStart, row.hitLength) : "" }
                            Rectangle {
                                visible: row.hitStart >= 0 && row.hitLength > 0
                                x: (row.hitStart > 0 ? before.advanceWidth : 0) - 1
                                width: found.advanceWidth + 2; height: parent.height
                                radius: view.c.square ? 0 : 2
                                color: view.tok.hitBg
                            }
                            Text {
                                id: svcName
                                width: parent.width
                                elide: Text.ElideRight
                                text: row.name
                                color: view.c.text
                                font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                            }
                        }
                        Row {
                            width: parent.width
                            spacing: 6
                            Text {
                                width: Math.min(implicitWidth, parent.width - (tag.visible ? tag.width + 6 : 0))
                                elide: Text.ElideRight
                                text: row.unit
                                color: view.c.muted
                                font.family: view.t.monoFont || "monospace"; font.pixelSize: Theme.fs(10.5)
                            }
                            Rectangle {
                                id: tag
                                visible: row.hit !== ""
                                anchors.verticalCenter: parent.verticalCenter
                                width: tagText.implicitWidth + 10; height: 15
                                radius: view.c.square ? 0 : 3
                                color: view.tok.hitBg
                                Text {
                                    id: tagText
                                    anchors.centerIn: parent
                                    text: row.hit === "what" ? qsTr("what it does") : qsTr("its programs")
                                    color: view.tok.hitInk
                                    font.family: view.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold
                                }
                            }
                        }
                        Text {
                            id: reasonText
                            visible: row.reason !== ""
                            width: parent.width
                            wrapMode: Text.WordWrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            text: row.reason
                            color: Tm.tone("bad", view.t, view.c).ink
                            font.family: view.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1
                        }
                    }
                }
                Item {
                    x: nameCell.width; width: view.w("status"); height: parent.height
                    Rectangle { anchors.fill: parent; anchors.topMargin: -100; anchors.bottomMargin: -100; visible: (Monitor.serviceSort === "status" || Monitor.serviceSort === "look") && !Monitor.serviceGrouped && !view.c.mono; color: view.tok.wash }
                    ToneChip {
                        x: 6; anchors.verticalCenter: parent.verticalCenter
                        text: row.status
                        tone: row.stateKind
                        dot: true
                    }
                }
                HeatCell {
                    x: nameCell.width + view.w("status"); width: view.w("cpu"); height: parent.height
                    text: row.cpuText; heat: row.cpuHeat; lit: Monitor.serviceSort === "cpu" && !Monitor.serviceGrouped; selected: row.picked
                }
                HeatCell {
                    x: nameCell.width + view.w("status") + view.w("cpu"); width: view.w("mem"); height: parent.height
                    text: row.memText; sub: row.swapText; heat: row.memHeat
                    lit: (Monitor.serviceSort === "mem" || Monitor.serviceSort === "swap") && !Monitor.serviceGrouped; selected: row.picked
                }
                Text {
                    x: nameCell.width + view.w("status") + view.w("cpu") + view.w("mem") + 10
                    width: view.w("starts") - 14
                    anchors.verticalCenter: parent.verticalCenter
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    text: row.starts
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.1
                }
            }
        }
    }
    ScrollBar { flickable: list; anchors.right: parent.right; anchors.rightMargin: 2; y: list.y + 2; height: list.height - 4 }

    Item {
        id: footer
        anchors.bottom: parent.bottom
        width: parent.width; height: Theme.footerHeight
        Rectangle { width: parent.width; height: 1; color: view.c.divider }
        Text {
            x: 12; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 24 - (note.visible ? note.implicitWidth + 16 : 0)
            elide: Text.ElideRight
            text: Monitor.servicesFooter
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text {
            id: note
            visible: view.width > 700
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Numbers for every service, read from its own group of programs")
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
}
