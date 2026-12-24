import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// Runs (0.9.7, board "Runs"): every run of every workflow on one page. The
// week as a chart, each workflow in its colour; then each run with what
// started it, how long it took and how far it got, box by box. A run picked
// shows its boxes, Look inside one of them, and Run again from here.
Item {
    id: page
    required property var app
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var all: Workflows.allRuns
    property string tab: "all"
    property string search: ""
    property var pickedRun: null          // {flow, run}
    property var detail: ({})
    property string look: ""
    readonly property int problems: (all.runs || []).filter((r) => r.tone !== "ok").length
    readonly property var rows: (all.runs || []).filter((r) => (tab === "all" || (tab === "bad" && r.tone !== "ok"))
        && (search === "" || (r.name + " " + r.byText).toLowerCase().indexOf(search.toLowerCase()) >= 0))
    readonly property var lookBox: (detail.boxes || []).find((b) => b.id === look) || ({})

    function pick(r) {
        pickedRun = r ? { flow: r.flow, run: r.run } : null
        detail = r ? Workflows.runDetail(r.flow, r.run) : ({})
        look = detail.look || ""
    }
    function firstToShow() { return (all.runs || []).find((r) => r.tone === "bad") || (all.runs || [])[0] || null }
    Connections {
        target: Workflows
        function onAllRunsChanged() {
            if (page.pickedRun) {
                const still = (page.all.runs || []).find((r) => r.flow === page.pickedRun.flow && r.run === page.pickedRun.run)
                page.pick(still || page.firstToShow())
            } else page.pick(page.firstToShow())
        }
    }
    onVisibleChanged: if (visible) Workflows.refreshAllRuns()
    Component.onCompleted: if (visible) Workflows.refreshAllRuns()

    // ---- the header
    Item {
        id: header
        x: 22; y: 16
        width: parent.width - 44; height: 46
        Column {
            spacing: 2
            Text { text: qsTr("Runs"); color: page.c.text; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold; font.family: page.t.font }
            Text {
                text: qsTr("%1 runs in the last 7 days").arg(page.all.total || 0) + ((page.all.failed || 0) > 0 ? qsTr(" · %1 didn’t finish").arg(page.all.failed) : "")
                color: page.c.muted; font.pixelSize: Theme.fs(12.5); font.family: page.t.font
            }
        }
        Field { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; width: 220; placeholder: qsTr("Search runs"); onEdited: page.search = text }
    }

    // ---- the week
    Rectangle {
        id: chart
        x: 22; y: header.y + header.height + 12
        width: parent.width - 44; height: 128
        radius: Tokens.square ? 0 : 12
        color: page.c.card
        border.width: 1; border.color: page.c.cardBorder
        Column {
            id: big
            x: 16; y: 14
            width: 168
            spacing: 3
            Text { text: qsTr("LAST 7 DAYS"); color: page.c.muted; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6; font.family: page.t.font }
            Row {
                spacing: 6
                Text { id: bigN; text: page.all.total || 0; color: page.c.text; font.pixelSize: Theme.fs(30); font.weight: Font.Bold; font.family: page.t.font }
                Text { anchors.baseline: bigN.baseline; text: qsTr("runs"); color: page.c.text; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; font.family: page.t.font }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
                text: (page.all.total || 0) === 0 ? qsTr("None yet this week.")
                    : qsTr("%1 in all").arg(page.all.took || "") + (page.all.slowest ? "\n" + qsTr("Slowest: %1").arg(page.all.slowest) : "")
                color: page.c.muted; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1; font.family: page.t.font
            }
        }
        Row {
            id: bars
            x: big.x + big.width + 16
            anchors.bottom: parent.bottom; anchors.bottomMargin: 12
            width: legend.x - x - 20
            spacing: 6
            readonly property int peak: Math.max(1, ...((page.all.days || []).map((d) => d.n)))
            Repeater {
                model: page.all.days || []
                delegate: Column {
                    required property var modelData
                    anchors.bottom: parent.bottom
                    width: (bars.width - 36) / 7
                    spacing: 3
                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 2
                        Text { text: modelData.n; color: page.c.muted; font.pixelSize: Theme.fs(10.5); font.family: page.t.font }
                        Text { visible: modelData.bad > 0; text: "· " + modelData.bad + "×"; color: Tokens.toneInk("bad"); font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.family: page.t.font }
                    }
                    // Stacked: the busiest workflows in their colours
                    Column {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(34, parent.width)
                        height: Math.max(3, modelData.n / bars.peak * 62)
                        Repeater {
                            model: modelData.parts.slice().reverse()
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                width: parent.width
                                height: modelData.n / Math.max(1, parent.parent.modelData.n) * parent.height
                                color: Tokens.mono ? (index % 2 ? Tokens.paper : Tokens.ink) : Tokens.dark ? Tokens.mix(modelData.hue, "#FFFFFF", 0.15) : modelData.hue
                                border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
                            }
                        }
                        Rectangle { visible: modelData.n === 0; width: parent.width; height: 3; color: page.c.divider }
                    }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.day; color: modelData.today ? page.c.text : page.c.muted; font.pixelSize: Theme.fs(11); font.weight: modelData.today ? Font.DemiBold : Font.Normal; font.family: page.t.font }
                }
            }
        }
        Column {
            id: legend
            anchors.right: parent.right; anchors.rightMargin: 16; y: 16
            width: Math.min(190, chart.width * 0.24)
            spacing: 5
            Repeater {
                model: page.all.legend || []
                delegate: Row {
                    required property var modelData
                    spacing: 7
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 9; height: 9; radius: Tokens.square ? 0 : 5; color: Tokens.mono ? Tokens.ink : modelData.hue }
                    Text { width: legend.width - 16; elide: Text.ElideRight; text: modelData.name; color: page.c.text; font.pixelSize: Theme.fs(11.5); font.family: page.t.font }
                }
            }
        }
    }

    // ---- each run
    Rectangle {
        id: listCard
        x: 22; y: chart.y + chart.height + 12
        width: Math.round((parent.width - 44 - 14) * 0.5); height: parent.height - y - 14
        radius: Tokens.square ? 0 : 12
        color: page.c.card
        border.width: 1; border.color: page.c.cardBorder
        clip: true
        Segmented {
            id: tabs
            x: 12; y: 10
            options: [{ value: "all", label: qsTr("All") }, { value: "bad", label: qsTr("Didn’t work · %1").arg(page.problems) }]
            current: page.tab
            onPicked: (v) => page.tab = v
        }
        Text { anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: tabs.verticalCenter; text: qsTr("Newest first"); color: page.c.muted; font.pixelSize: Theme.fs(11.5); font.family: page.t.font }
        Rectangle { y: tabs.y + tabs.height + 9; width: parent.width; height: 1; color: page.c.divider }
        Text {
            visible: page.rows.length === 0
            anchors.centerIn: parent
            text: (page.all.runs || []).length === 0 ? qsTr("No runs in the last 7 days.") : qsTr("None here.")
            color: page.c.muted; font.pixelSize: Theme.fs(12.5); font.family: page.t.font
        }
        ListView {
            id: view
            y: tabs.y + tabs.height + 10
            width: parent.width; height: parent.height - y
            clip: true
            model: page.rows
            boundsBehavior: Flickable.StopAtBounds
            delegate: Rectangle {
                required property var modelData
                required property int index
                readonly property bool on: page.pickedRun !== null && page.pickedRun.run === modelData.run && page.pickedRun.flow === modelData.flow
                width: view.width; height: 48
                color: on ? Tokens.rgba(page.t.accent, Tokens.dark ? 0.18 : 0.07) : hover.containsMouse ? page.c.hover : "transparent"
                Rectangle { visible: parent.on; width: 3; height: parent.height; color: Tokens.mono ? Tokens.ink : page.t.accent }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider; opacity: 0.6 }
                Text { x: 12; anchors.verticalCenter: parent.verticalCenter; width: 42; text: modelData.time; color: page.c.muted; font.pixelSize: Theme.fs(11.5); font.family: page.t.monoFont }
                Rectangle { x: 58; anchors.verticalCenter: parent.verticalCenter; width: 9; height: 9; radius: Tokens.square ? 0 : 5; color: Tokens.mono ? Tokens.ink : modelData.hue }
                Column {
                    x: 74; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - right.width - 12
                    spacing: 1
                    Text { width: parent.width; elide: Text.ElideRight; text: modelData.name; color: page.c.text; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.family: page.t.font }
                    Row {
                        spacing: 5
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Icons.starter(modelData.by); size: 11; lineWidth: 2; color: page.c.muted }
                        Text { anchors.verticalCenter: parent.verticalCenter; width: 150; elide: Text.ElideRight; text: modelData.byText; color: page.c.muted; font.pixelSize: Theme.fs(11); font.family: page.t.font }
                    }
                }
                Row {
                    id: right
                    anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    Row {
                        visible: view.width > 380
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        Repeater {
                            model: modelData.steps
                            delegate: Rectangle {
                                required property string modelData
                                width: 9; height: 9; radius: Tokens.square ? 0 : 2
                                color: modelData === "ok" ? Tokens.ok : modelData === "bad" ? Tokens.bad : modelData === "part" ? (Tokens.mono ? Tokens.ink : "#F59E0B") : page.c.divider
                                border.width: Tokens.mono && modelData !== "ok" ? 1 : 0; border.color: Tokens.ink
                            }
                        }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; width: 52; horizontalAlignment: Text.AlignRight; text: modelData.took; color: page.c.muted; font.pixelSize: Theme.fs(11.5); font.family: page.t.font }
                    Pill {
                        anchors.verticalCenter: parent.verticalCenter
                        tone: modelData.tone
                        icon: modelData.tone === "ok" ? Icons.check : Icons.warn
                        text: modelData.status
                    }
                }
                MouseArea { id: hover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.pick(parent.modelData) }
            }
        }
    }

    // ---- the run picked
    Item {
        id: detailPane
        visible: page.detail.run !== undefined
        x: listCard.x + listCard.width + 14; y: listCard.y
        width: parent.width - x - 22; height: listCard.height
        Item {
            id: dhead
            width: parent.width; height: 24
            Text {
                width: parent.width - status.width - 10; elide: Text.ElideRight
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("%1 · %2").arg(page.detail.name || "").arg(page.detail.when || "")
                color: page.c.text; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; font.family: page.t.font
            }
            Pill {
                id: status
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                readonly property var row: (page.all.runs || []).find((r) => page.pickedRun && r.run === page.pickedRun.run) || ({})
                tone: row.tone || "ok"
                icon: row.tone === "ok" ? Icons.check : Icons.warn
                text: row.tone === "ok" ? qsTr("Done in %1").arg(page.detail.took || "") : row.tone === "bad" ? qsTr("Didn’t finish") : (row.status || "")
            }
        }
        // Its boxes, in order
        Rectangle {
            id: strip
            y: dhead.height + 8
            width: parent.width; height: 112
            radius: Tokens.square ? 0 : 10
            color: Tokens.board
            border.width: 1; border.color: Tokens.boardEdge
            clip: true
            Flickable {
                anchors.fill: parent; anchors.margins: 10
                contentWidth: boxRow.width
                clip: true
                flickableDirection: Flickable.HorizontalFlick
                boundsBehavior: Flickable.StopAtBounds
                // The wire between the boxes, showing in the gaps
                Rectangle { y: 44; width: boxRow.width; height: 2; color: Tokens.kind("files") }
                Row {
                    id: boxRow
                    spacing: 12
                    readonly property int n: (page.detail.boxes || []).length
                    readonly property real each: Math.max(100, Math.min(150, (strip.width - 20 - (n - 1) * spacing) / Math.max(1, n)))
                    Repeater {
                        model: page.detail.boxes || []
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            readonly property bool on: page.look === modelData.id
                            readonly property bool bad: modelData.tone === "bad" || modelData.tone === "part"
                            width: boxRow.each; height: 90
                            radius: Tokens.nodeRadius
                            color: Tokens.node
                            border.width: on || bad ? 2 : 1
                            border.color: bad ? Tokens.bad : on ? (Tokens.mono ? Tokens.ink : page.t.accent) : Tokens.nodeEdge
                            clip: true
                            opacity: modelData.tone === "none" ? 0.6 : 1
                            HazardStripes { visible: modelData.hazard === true; width: parent.width; height: 5 }
                            Rectangle {
                                id: bhead
                                y: modelData.hazard ? 5 : 0
                                width: parent.width; height: 26
                                color: modelData.isStart ? Tokens.deep(page.detail.hue || "#0F766E") : modelData.hazard ? Tokens.hazardHead : Tokens.head("#64748B")
                                Row {
                                    x: 7; anchors.verticalCenter: parent.verticalCenter
                                    spacing: 5
                                    PathIcon { visible: modelData.isStart || (modelData.fx || "") === ""; anchors.verticalCenter: parent.verticalCenter; path: modelData.isStart ? Icons.starter(modelData.starter || "start") : Icons.diamond; size: 13; lineWidth: 2.2; color: modelData.isStart || modelData.hazard ? Tokens.deepInk : page.c.text }
                                    FxIcon { visible: !modelData.isStart && (modelData.fx || "") !== ""; anchors.verticalCenter: parent.verticalCenter; iconId: modelData.fx || ""; size: 15 }
                                    Text { anchors.verticalCenter: parent.verticalCenter; width: boxRow.each - 34; elide: Text.ElideRight; text: modelData.title; color: modelData.isStart || modelData.hazard ? Tokens.deepInk : page.c.text; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.family: page.t.font }
                                }
                            }
                            Text {
                                x: 7; y: bhead.y + bhead.height + 4; width: parent.width - 14
                                wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                                text: modelData.sub; color: page.c.muted; font.pixelSize: Theme.fs(10.5); font.family: modelData.hazard ? page.t.monoFont : page.t.font
                            }
                            Rectangle {
                                anchors.bottom: parent.bottom; width: parent.width; height: 20
                                color: Tokens.soft(modelData.tone === "part" ? "bad" : modelData.tone)
                                Row {
                                    x: 7; anchors.verticalCenter: parent.verticalCenter
                                    spacing: 4
                                    PathIcon { anchors.verticalCenter: parent.verticalCenter; path: modelData.tone === "ok" ? Icons.check : modelData.tone === "none" ? Icons.minus : Icons.warn; size: 10; lineWidth: 2.6; color: Tokens.toneInk(modelData.tone === "part" ? "bad" : modelData.tone) }
                                    Text { anchors.verticalCenter: parent.verticalCenter; width: boxRow.each - 26; elide: Text.ElideRight; text: modelData.foot; color: Tokens.toneInk(modelData.tone === "part" ? "bad" : modelData.tone); font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold; font.family: page.t.font }
                                }
                            }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.look = parent.modelData.id }
                        }
                    }
                }
            }
        }
        Text {
            id: lookTitle
            y: strip.y + strip.height + 12
            width: parent.width; elide: Text.ElideRight
            text: page.look !== "" ? qsTr("LOOK INSIDE “%1”").arg(page.lookBox.title || "").toUpperCase() + ((page.lookBox.items || []).length > 1 ? qsTr(": ONCE FOR EACH") : "") : ""
            color: page.c.muted; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6; font.family: page.t.font
        }
        LookInside {
            y: lookTitle.y + lookTitle.height + 8
            width: parent.width; height: Math.max(80, againLine.y - y - 10)
            box: page.lookBox
            copied: page.detail.copied === true
        }
        Text {
            id: againLine
            anchors.bottom: actions.top; anchors.bottomMargin: 8
            width: parent.width; wrapMode: Text.Wrap
            visible: page.detail.ok === false
            text: page.detail.kept ? qsTr("Run again from here redoes only what didn’t finish; what’s done stays done.")
                                   : qsTr("Its files aren’t kept any more: run it from the start.")
            color: page.c.muted; font.pixelSize: Theme.fs(11.5); font.family: page.t.font
        }
        Row {
            id: actions
            anchors.right: parent.right; anchors.bottom: parent.bottom
            spacing: 8
            PushButton { text: qsTr("Copy the log"); visible: (page.lookBox.items || []).length > 0; onClicked: { Workflows.copyText(page.lookBox.items.map((i) => i.log || "").join("\n\n")); page.app.toast(qsTr("The log is on the clipboard")) } }
            PushButton { text: qsTr("Open the workflow"); onClicked: { Workflows.open(page.detail.flow); page.app.showRun(Workflows.editor.runs.find((r) => r.run === page.detail.run) || null) } }
            PushButton {
                visible: page.detail.ok === false && page.detail.kept === true
                primary: true
                text: qsTr("Run again from here")
                onClicked: Workflows.runAgain(page.detail.flow, page.detail.run)
            }
        }
    }
}
