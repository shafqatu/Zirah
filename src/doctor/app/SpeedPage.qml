import QtQuick
import QtQuick.Window
import Zirah.Ui

// Why is it slow? (board DoctorMain, slow()): what the computer does while the
// page is open, four lines (processor, memory, disk, heat), what uses the most,
// and what slows it, the most first, each with what would help. The lines start
// when the page shows and stop when it goes or the window is minimised: nothing
// is read or kept in the background (SpeedCheck.watch).
DocPage {
    id: page
    title: qsTr("Why is it slow?")
    text: qsTr("What the computer is doing now, and what would help, in plain words.")
    move: "watch"
    say: SpeedCheck.samples >= 2 && SpeedCheck.causes.length === 0 ? qsTr("Nothing slows it right now.") : ""

    readonly property bool watching: page.visible && Window.window !== null && Window.window.visibility !== Window.Minimized
    onWatchingChanged: SpeedCheck.watch(watching, page)
    Component.onCompleted: {
        SpeedCheck.watch(watching, page)
        if (SpeedCheck.coolTips) tips.open()
    }
    Component.onDestruction: SpeedCheck.watch(false, page)
    Connections {
        target: SpeedCheck
        function onCoolTipsChanged() { if (SpeedCheck.coolTips) tips.open() }
    }

    readonly property var lanes: SpeedCheck.lanes
    readonly property var now: SpeedCheck.now
    readonly property bool reading: SpeedCheck.samples < 2
    readonly property real contentWidth: Math.min(page.innerWidth, 1300)
    readonly property real labelWidth: Theme.fs(136)

    // ---- small pieces ----
    component Pill: Rectangle {
        id: pill
        property string tone: "info"
        property string text: ""
        readonly property var tn: DoctorLook.tone(tone)
        width: pillText.implicitWidth + 18; height: 20
        radius: DoctorLook.pillR
        color: tn.soft
        border.width: DoctorLook.mono ? 1 : 0
        border.color: DoctorLook.ink
        Text { id: pillText; anchors.centerIn: parent; text: pill.text; color: pill.tn.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
    }
    // One lane of the chart: its name, its words now, and its line
    component Lane: Item {
        id: lane
        property string name: ""
        property string words: ""
        property string area: "speed"
        property var values: []
        property real low: 0
        property real high: 100
        readonly property var hue: DoctorLook.hues[area]
        width: parent ? parent.width : 0
        height: 50
        Accessible.role: Accessible.Chart
        Accessible.name: name + ": " + words
        Column {
            id: label
            width: page.labelWidth
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Text { width: parent.width - 8; text: lane.name; elide: Text.ElideRight; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width - 8; text: lane.words; elide: Text.ElideRight; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        SparkLine {
            x: label.width; y: 3
            width: lane.width - label.width; height: 44
            values: lane.values
            low: lane.low; high: lane.high
            color: lane.hue.fill
            wash: lane.hue.wash
        }
        Rectangle { x: label.width; y: 47; width: lane.width - label.width; height: 1; color: DoctorLook.line; opacity: 0.6 }
    }

    // ---- the chart, and what uses the most ----
    Rectangle {
        id: chart
        width: page.contentWidth
        height: chartGrid.height + 26
        radius: DoctorLook.cardR
        color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.card
        border.width: 1
        border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.cardBorder
        readonly property bool side: width >= 720
        Grid {
            id: chartGrid
            x: 16; y: 12
            width: chart.width - 32
            columns: chart.side ? 2 : 1
            columnSpacing: 16
            rowSpacing: 12
            Column {
                id: lanesColumn
                width: chart.side ? chartGrid.width - most.width - chartGrid.columnSpacing : chartGrid.width
                spacing: 2
                Text {
                    visible: page.reading
                    width: parent.width
                    height: 60
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("Reading the processor, memory and disk…")
                    color: DoctorLook.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                }
                Lane { visible: !page.reading; name: qsTr("Processor"); words: page.now.cpuText || ""; area: "speed"; values: page.lanes.cpu || [] }
                Lane { visible: !page.reading; name: qsTr("Memory"); words: page.now.memText || ""; area: "space"; values: page.lanes.mem || [] }
                Lane { visible: !page.reading; name: qsTr("Disk"); words: page.now.diskText || ""; area: "disk"; values: page.lanes.disk || [] }
                Lane {
                    visible: !page.reading && page.lanes.hasHeat === true
                    name: qsTr("Heat"); words: page.now.heatText || ""; area: "heat"
                    values: page.lanes.heat || []
                    low: 40; high: 100
                }
                // The times under the lines: when they began, and now
                Item {
                    id: timesRow
                    visible: !page.reading
                    width: parent.width; height: 18
                    readonly property var times: page.lanes.times || []
                    readonly property real span: times.length > 1 ? times[times.length - 1] - times[0] : 0
                    Repeater {
                        model: timesRow.span >= 120000 ? 5 : 2
                        delegate: Text {
                            required property int index
                            readonly property real share: index / (timesRow.span >= 120000 ? 4 : 1)
                            readonly property bool last: share >= 1
                            x: page.labelWidth + share * (timesRow.width - page.labelWidth) - (last ? implicitWidth : share > 0 ? implicitWidth / 2 : 0)
                            y: 3
                            text: last ? qsTr("now") : new Date(timesRow.times[0] + share * timesRow.span).toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
                            color: DoctorLook.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                }
            }
            // Using the most (memory), as Task Manager counts it
            Item {
                id: most
                width: chart.side ? 180 : chartGrid.width
                height: Math.max(mostColumn.height, chart.side ? lanesColumn.height : 0)
                Rectangle { visible: chart.side; width: 1; height: parent.height; color: DoctorLook.line }
                Column {
                    id: mostColumn
                    x: chart.side ? 14 : 0
                    width: parent.width - x
                    spacing: 6
                    Text { text: qsTr("Using the most"); color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
                    Repeater {
                        model: SpeedCheck.apps
                        delegate: Item {
                            required property var modelData
                            width: mostColumn.width; height: nameText.implicitHeight
                            Accessible.role: Accessible.StaticText
                            Accessible.name: qsTr("%1, %2 of memory").arg(modelData.name).arg(modelData.memText)
                            Text { id: nameText; width: parent.width - sizeText.implicitWidth - 8; text: modelData.name; elide: Text.ElideRight; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                            Text { id: sizeText; anchors.right: parent.right; text: modelData.memText; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                        }
                    }
                    Text {
                        visible: SpeedCheck.apps.length === 0
                        width: parent.width
                        text: page.reading ? qsTr("Reading…") : qsTr("No app uses much.")
                        wrapMode: Text.Wrap
                        color: DoctorLook.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Text {
                        width: parent.width
                        text: qsTr("Task Manager")
                        color: DoctorLook.accent
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        font.underline: tmMouse.containsMouse || activeFocus
                        Accessible.role: Accessible.Link
                        Accessible.name: qsTr("Open Task Manager")
                        activeFocusOnTab: true
                        Keys.onReturnPressed: Doctor.openApp("org.zirah.TaskManager")
                        Keys.onSpacePressed: Doctor.openApp("org.zirah.TaskManager")
                        MouseArea { id: tmMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Doctor.openApp("org.zirah.TaskManager") }
                    }
                }
            }
        }
    }

    // A line under the chart: since when, and that nothing is kept
    Row {
        spacing: 8
        PathIcon { size: 14; path: DoctorLook.icons.clock; color: DoctorLook.muted; anchors.verticalCenter: parent.verticalCenter }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: SpeedCheck.since > 0
                  ? qsTr("Watched since %1, when you opened this page. Nothing is kept after you leave it.").arg(new Date(SpeedCheck.since).toLocaleTimeString(Qt.locale(), Locale.ShortFormat))
                  : qsTr("Watched while this page is open. Nothing is kept after you leave it.")
            color: DoctorLook.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    // ---- what slows it, the most first ----
    Column {
        visible: !page.reading && SpeedCheck.causes.length > 0
        width: page.contentWidth
        spacing: 0
        SectionHead { text: qsTr("What slows it"); note: qsTr("the most first") }
        Item { width: 1; height: 6 }
        Repeater {
            model: SpeedCheck.causes
            delegate: Item {
                id: cause
                required property var modelData
                required property int index
                width: parent.width
                height: Math.max(words.height, buttons.height) + 20
                Accessible.role: Accessible.Grouping
                Accessible.name: (index + 1) + ". " + modelData.title
                Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
                Rectangle {
                    id: badge
                    x: 0; y: 12
                    width: 24; height: 24
                    radius: DoctorLook.square ? 0 : 12
                    color: DoctorLook.accentSoft
                    border.width: 1
                    border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.tone("info").line
                    Text { anchors.centerIn: parent; text: cause.index + 1; color: DoctorLook.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                }
                Column {
                    id: words
                    x: 36; y: 10
                    width: parent.width - x - buttons.width - 16
                    spacing: 3
                    Flow {
                        width: parent.width
                        spacing: 8
                        Text {
                            width: Math.min(implicitWidth, parent.width)
                            text: cause.modelData.title
                            wrapMode: Text.Wrap
                            color: DoctorLook.text
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
                        }
                        Pill { tone: cause.modelData.tone || "info"; text: cause.modelData.how || "" }
                    }
                    Text {
                        width: parent.width
                        text: cause.modelData.text
                        wrapMode: Text.Wrap
                        color: DoctorLook.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.15
                    }
                }
                Column {
                    id: buttons
                    anchors.right: parent.right
                    y: 10
                    spacing: 6
                    Repeater {
                        model: cause.modelData.actions || []
                        delegate: PushButton {
                            required property var modelData
                            anchors.right: parent.right
                            text: modelData.label
                            primary: modelData.primary === true
                            fontSize: 12.5
                            enabled: !SpeedCheck.busy
                            onClicked: Doctor.run(modelData.id)
                        }
                    }
                }
            }
        }
        Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
    }

    // ---- nothing slows it ----
    DocCard {
        visible: !page.reading && SpeedCheck.causes.length === 0
        width: page.contentWidth
        tone: "ok"
        Row {
            width: parent.width
            spacing: 12
            StatusIcon { tone: "ok"; size: 26 }
            Column {
                width: parent.width - 38
                spacing: 3
                Text { width: parent.width; text: qsTr("Nothing is slowing it down right now"); wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                Text {
                    width: parent.width
                    text: qsTr("Memory, the processor and the disk all have room. If it feels slow again, open this page while it happens: it shows what the computer is doing at that moment.")
                    wrapMode: Text.Wrap
                    color: DoctorLook.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.15
                }
            }
        }
    }

    Text {
        width: page.contentWidth
        text: qsTr("Doctor never closes apps or frees memory behind your back, and there is no “memory booster”.")
        wrapMode: Text.Wrap
        color: DoctorLook.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }

    // ---- how to help it cool ----
    Sheet {
        id: tips
        parent: page
        title: qsTr("How to help it cool")
        text: qsTr("A hot processor slows itself down to stay safe. It isn’t harmed; it’s only slower until it cools.")
        sheetWidth: 560
        onClosed: SpeedCheck.coolTips = false
        Column {
            width: parent ? parent.width : 0
            spacing: 10
            Repeater {
                model: [
                    qsTr("Put it on a table or a stand, not on a bed, a sofa or your lap: the air goes in and out underneath."),
                    qsTr("Keep the openings on its sides and back free. Dust in them keeps the warm air in; a soft brush helps."),
                    qsTr("Close what keeps the processor busy. “What slows it” and Task Manager show what that is."),
                    qsTr("On a hot day, or in the sun, it gets warm sooner. A cooler room helps too.")
                ]
                delegate: Row {
                    required property string modelData
                    width: parent.width
                    spacing: 10
                    PathIcon { size: 16; path: DoctorLook.icons.check; color: DoctorLook.hues.heat.ink; y: 1 }
                    Text { width: parent.width - 26; text: modelData; wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.15 }
                }
            }
        }
        buttons: [
            PushButton { text: qsTr("Open Task Manager"); onClicked: Doctor.openApp("org.zirah.TaskManager") },
            PushButton { text: qsTr("Close"); primary: true; onClicked: tips.close() }
        ]
    }
}
