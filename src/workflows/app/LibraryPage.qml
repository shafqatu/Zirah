import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// Your workflows (canvas step "Your workflows"): the last 7 days as bars,
// each workflow as a card with its small diagram, what starts it, how its
// last run went and its runs per day, and the ways to start a new one.
Item {
    id: page
    required property var app
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var week: Workflows.week

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: 16
        anchors.leftMargin: 22; anchors.rightMargin: 22
        contentHeight: col.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            width: flick.width
            spacing: 12

            // ---- the header
            Item {
                width: parent.width; height: 44
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    // (the room left of the filter: longer words are cut short, not under it)
                    width: parent.width - wfFilter.width - 12
                    spacing: 1
                    Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Your workflows"); color: page.c.text; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold; font.family: page.t.font }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: (page.week.count === 1 ? qsTr("1 workflow") : qsTr("%1 workflows").arg(page.week.count || 0)) + qsTr(" · %1 runs in the last 7 days").arg(page.week.total || 0)
                        color: page.c.muted; font.pixelSize: Theme.fs(12.5); font.family: page.t.font
                    }
                }
                Segmented {
                    id: wfFilter
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    options: [{ value: "all", label: qsTr("All") }, { value: "today", label: qsTr("Ran today") }, { value: "look", label: qsTr("Need a look") }]
                    current: ["all", "today", "look"].indexOf(Workflows.filter) >= 0 ? Workflows.filter : ""
                    onPicked: (v) => Workflows.filter = v
                }
            }

            // ---- the last 7 days
            Rectangle {
                width: parent.width; height: 100
                radius: Tokens.square ? 0 : 12
                color: Tokens.mono ? Tokens.paper : Tokens.dark ? Tokens.rgba(Tokens.workflowHue, 0.18) : Tokens.miniWash(Tokens.workflowHue)
                border.width: 1; border.color: Tokens.mono ? Tokens.ink : Tokens.dark ? Tokens.rgba(Tokens.workflowHue, 0.38) : Tokens.mix(Tokens.workflowHue, "#FFFFFF", 0.7)
                Column {
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    width: 180
                    spacing: 5
                    Text { text: qsTr("Last 7 days"); color: page.c.muted; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: page.t.font }
                    Row {
                        spacing: 6
                        Text { text: page.week.total || 0; color: page.c.text; font.pixelSize: Theme.fs(30); font.weight: Font.Bold; font.family: page.t.font }
                        Text { anchors.baseline: parent.children[0].baseline; text: (page.week.total === 1) ? qsTr("run") : qsTr("runs"); color: page.c.muted; font.pixelSize: Theme.fs(13); font.family: page.t.font }
                    }
                    Row {
                        spacing: 4
                        Pill { visible: (page.week.failed || 0) > 0; tone: "bad"; icon: Icons.warn; text: qsTr("%1 didn’t finish").arg(page.week.failed || 0) }
                        Pill { visible: (page.week.waiting || 0) > 0; tone: "warn"; icon: Icons.eye; text: qsTr("%1 waiting for your OK").arg(page.week.waiting || 0) }
                    }
                }
                Row {
                    id: bars
                    x: 210; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                    // (beside the next run's card when there is one; no bars where a day's word won't fit)
                    width: Math.max(0, parent.width - x - (nextCard.visible ? nextCard.width + 14 : 0) - 26)
                    visible: (width - 60) / 7 >= 24
                    spacing: 10
                    readonly property int peak: Math.max(1, ...((page.week.bars || []).map((b) => b.n)))
                    Repeater {
                        model: page.week.bars || []
                        delegate: Column {
                            required property var modelData
                            width: (bars.width - 60) / 7
                            spacing: 3
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.n; color: page.c.muted; font.pixelSize: Theme.fs(10.5); font.family: page.t.font }
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: Math.min(34, parent.width); height: Math.max(3, modelData.n / bars.peak * 46)
                                radius: Tokens.square ? 0 : 3
                                color: Tokens.mono ? Tokens.ink : modelData.today ? Tokens.workflowHue : Tokens.rgba(Tokens.workflowHue, Tokens.dark ? 0.55 : 0.4)
                            }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.day; color: modelData.today ? page.c.text : page.c.muted; font.pixelSize: Theme.fs(11); font.family: page.t.font }
                        }
                    }
                }
                Rectangle {
                    id: nextCard
                    visible: page.week.next !== undefined && page.week.next.name !== undefined
                    anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                    width: 200; height: 62
                    radius: Tokens.square ? 0 : 10
                    color: page.c.card; border.width: 1; border.color: page.c.cardBorder
                    Row {
                        x: 11; anchors.verticalCenter: parent.verticalCenter
                        spacing: 9
                        FxIcon { iconId: "jobs"; size: 30 }
                        Column {
                            Text { text: qsTr("Next at a set time"); color: page.c.muted; font.pixelSize: Theme.fs(11); font.family: page.t.font }
                            Text { width: 140; elide: Text.ElideRight; text: (page.week.next || {}).name || ""; color: page.c.text; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.family: page.t.font }
                            Text { text: qsTr("%1 · Zirah Jobs").arg((page.week.next || {}).when || ""); color: page.c.muted; font.pixelSize: Theme.fs(11); font.family: page.t.font }
                        }
                    }
                }
            }

            // ---- the workflows
            Grid {
                id: grid
                width: parent.width
                columns: width > 700 ? 3 : 2
                spacing: 12
                Repeater {
                    model: Workflows.library
                    delegate: WorkflowCard {
                        width: (grid.width - (grid.columns - 1) * grid.spacing) / grid.columns
                        onOpened: (id) => Workflows.open(id)
                    }
                }
            }
            Text {
                visible: Workflows.library.length === 0
                width: parent.width; height: 60
                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                wrapMode: Text.Wrap
                text: Workflows.filter === "all" ? qsTr("No workflows yet. Start from one below, or make a new one.") : qsTr("None here.")
                color: page.c.muted; font.pixelSize: Theme.fs(13); font.family: page.t.font
            }

            // ---- ways to start one: say it, a few from the Gallery not added yet, the whole Gallery
            Text { text: qsTr("Start from"); color: page.c.text; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; font.family: page.t.font }
            Grid {
                id: tpls
                width: parent.width
                columns: Math.max(2, Math.min(6, Math.floor(width / 170)))
                spacing: 10
                readonly property var featured: ["receipts", "clipboard-tools", "backup-drive", "shrink-photos", "day-note", "run-tests", "phone-photos", "tidy-downloads"]
                readonly property var picks: {
                    const have = Workflows.library.map((w) => w.name)
                    const out = []
                    for (const id of featured) {
                        const t = Workflows.templates.find((x) => x.id === id)
                        if (t && have.indexOf(t.title) < 0) out.push(t)
                    }
                    return out.slice(0, Math.max(1, columns - 2))
                }
                Repeater {
                    model: [{ id: "describe", title: qsTr("Describe it"), sub: qsTr("Say it; the built-in AI draws it"), fx: "ai" }]
                           .concat(tpls.picks)
                           .concat([{ id: "gallery", title: qsTr("All %1 in the Gallery").arg(Workflows.templates.length), sub: qsTr("Ready-made, by what they’re for") }])
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool ai: modelData.id === "describe"
                        readonly property bool all: modelData.id === "gallery"
                        width: (tpls.width - (tpls.columns - 1) * tpls.spacing) / tpls.columns; height: 54
                        radius: Tokens.square ? 0 : 10
                        color: ai ? (Tokens.mono ? Tokens.paper : Tokens.dark ? Tokens.rgba("#9333EA", 0.16) : Tokens.miniWash("#9333EA"))
                             : modelData.hue ? (Tokens.mono ? Tokens.paper : Tokens.dark ? Tokens.rgba(modelData.hue, 0.14) : Tokens.miniWash(modelData.hue)) : page.c.card
                        border.width: ai && Tokens.mono ? 2 : 1
                        border.color: ai ? (Tokens.mono ? Tokens.ink : Tokens.mix("#9333EA", "#FFFFFF", 0.55)) : page.c.cardBorder
                        Row {
                            x: 10; anchors.verticalCenter: parent.verticalCenter
                            spacing: 9
                            Item {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 28; height: 28
                                FxIcon { visible: !parent.parent.parent.all; iconId: modelData.fx || ""; size: 28 }
                                PathIcon { visible: parent.parent.parent.all; anchors.centerIn: parent; path: Icons.gallery; size: 20; lineWidth: 2; color: page.c.text }
                            }
                            Column {
                                width: parent.parent.width - 58
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.title; color: page.c.text; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: page.t.font }
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.sub; color: page.c.muted; font.pixelSize: Theme.fs(11); font.family: page.t.font }
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (parent.ai) page.app.sheet = "describe"
                                else page.app.showTemplate(parent.all ? "" : parent.modelData.id)
                            }
                            Accessible.role: Accessible.Button
                            Accessible.name: parent.modelData.title
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.rightMargin: 4; y: flick.y; height: flick.height }
}
