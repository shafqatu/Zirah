import QtQuick
import Zirah.Ui
import Zirah.Clocks

// The stopwatch and its laps (board "Stopwatch"): big digits on the wine
// card, a dial with a mark where each lap ended, and the laps as bars so the
// fastest and slowest stand out. It keeps running with the window closed
// (the agent keeps it); laps stay until Reset and are saved nowhere else.
Item {
    id: page
    signal copied()
    readonly property var t: Theme.t
    readonly property var sw: Clocks.state.stopwatch || ({ state: "idle", base: 0, laps: [] })
    readonly property bool running: sw.state === "running"
    readonly property double elapsed: (sw.base || 0) + (running ? Math.max(0, (ClocksApp.sample ? Look.now : Look.fine) - (sw.runFrom || 0)) : 0)
    readonly property var totals: sw.laps || []
    readonly property var laps: totals.map((x, i) => x - (i > 0 ? totals[i - 1] : 0))
    readonly property double average: laps.length ? laps.reduce((a, b) => a + b, 0) / laps.length : 0
    readonly property double fastest: laps.length ? Math.min.apply(null, laps) : 0
    readonly property double slowest: laps.length ? Math.max.apply(null, laps) : 0
    readonly property var deep: Look.deepOf(Look.watchHue)
    Component.onCompleted: Look.fineWanted = Qt.binding(() => page.running && page.visible)
    Component.onDestruction: Look.fineWanted = false

    component DeepBtn: Rectangle {
        id: db
        property string icon: ""
        property string text: ""
        property bool solid: false
        signal clicked()
        width: dbRow.implicitWidth + 24; height: 30
        radius: Look.square ? 0 : 7
        color: solid ? "#FFFFFF" : (dbMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.2) : page.deep.chip)
        border.width: 1; border.color: solid ? "transparent" : page.deep.chipLine
        Row {
            id: dbRow
            anchors.centerIn: parent; spacing: 6
            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[db.icon]; size: 12; lineWidth: 2.4; color: db.solid ? (Look.mono ? "#000000" : Look.watchHue) : page.deep.text }
            Text { anchors.verticalCenter: parent.verticalCenter; text: db.text; color: db.solid ? (Look.mono ? "#000000" : Look.watchHue) : page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        }
        MouseArea { id: dbMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: db.clicked() }
        Accessible.role: Accessible.Button
        Accessible.name: db.text
    }
    function lapText(ms) { return Look.watchOf(ms) }
    function copyText() {
        let s = qsTr("Lap\tTime\tTotal") + "\n"
        for (let i = 0; i < laps.length; i++) s += (i + 1) + "\t" + lapText(laps[i]) + "\t" + lapText(totals[i]) + "\n"
        return s
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.implicitHeight + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            x: 22; y: 18
            width: page.width - 44
            spacing: 14

            Column {
                Text { text: qsTr("Stopwatch"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold }
                Text {
                    text: page.sw.state === "idle" ? qsTr("Laps stay until Reset and are saved nowhere else")
                        : qsTr("Started at %1").arg(Look.hm(page.sw.firstStart || 0)) + " · " + (page.running ? qsTr("keeps running in the top bar") : qsTr("paused"))
                    color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }

            Rectangle {
                id: hero
                width: parent.width; height: 214
                radius: Look.heroR
                border.width: Look.mono ? 2 : (page.deep.border === "transparent" ? 0 : 1)
                border.color: page.deep.border
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: page.deep.a }
                    GradientStop { position: 1; color: page.deep.b }
                }
                Column {
                    x: 24; y: 18
                    spacing: 2
                    Text {
                        text: qsTr("Stopwatch") + " · " + (page.running ? qsTr("running") : page.sw.state === "paused" ? qsTr("stopped") : qsTr("ready"))
                        color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    Text {
                        text: Look.watchOf(page.elapsed)
                        color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(66); font.weight: Font.Bold
                        font.features: { "tnum": 1 }
                        font.letterSpacing: 2
                    }
                    Text {
                        visible: page.laps.length > 0
                        text: qsTr("Lap %1 · %2 so far · average lap %3").arg(page.laps.length + 1).arg(page.lapText(page.elapsed - (page.totals.length ? page.totals[page.totals.length - 1] : 0))).arg(page.lapText(page.average))
                        color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Item { width: 1; height: 10 }
                    Row {
                        spacing: 8
                        DeepBtn { solid: true; visible: page.running; icon: "flag"; text: qsTr("Lap"); onClicked: Clocks.send("stopwatch", { action: "lap" }) }
                        DeepBtn { solid: !page.running; icon: page.running ? "stop" : "play"; text: page.running ? qsTr("Stop") : page.sw.state === "paused" ? qsTr("Go on") : qsTr("Start")
                                  onClicked: Clocks.send("stopwatch", { action: page.running ? "pause" : "start" }) }
                        DeepBtn { visible: page.sw.state !== "idle"; icon: "reset"; text: qsTr("Reset"); onClicked: Clocks.send("stopwatch", { action: "reset" }) }
                    }
                }
                // The dial: a mark where each lap ended, the seconds hand
                Item {
                    id: dial
                    anchors.right: parent.right; anchors.rightMargin: 30
                    anchors.verticalCenter: parent.verticalCenter
                    width: 172; height: 172
                    Rectangle { anchors.fill: parent; radius: width / 2; color: Look.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.08); border.width: 1.5; border.color: Look.mono ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.35) }
                    Repeater {
                        model: 60
                        delegate: Rectangle {
                            required property int index
                            width: index % 5 ? 1 : 2; height: index % 5 ? 4 : 9
                            color: Qt.rgba(1, 1, 1, 0.55)
                            x: 86 - width / 2; y: 14
                            transform: Rotation { origin.x: width / 2; origin.y: 72; angle: index * 6 }
                        }
                    }
                    Repeater {
                        model: page.totals
                        delegate: Rectangle {
                            required property var modelData
                            width: 3; height: 10; radius: 1
                            color: Look.mono ? "#FFFFFF" : "#FBBF24"
                            x: 86 - 1.5; y: 14
                            transform: Rotation { origin.x: 1.5; origin.y: 72; angle: (modelData / 1000 % 60) * 6 }
                        }
                    }
                    Rectangle {
                        width: 2.5; height: 68; radius: 1.2
                        color: "#FFFFFF"
                        x: 86 - 1.25; y: 86 - 68
                        transform: Rotation { origin.x: 1.25; origin.y: 68; angle: (page.elapsed / 1000 % 60) * 6 }
                    }
                    Rectangle { width: 8; height: 8; radius: 4; anchors.centerIn: parent; color: "#FFFFFF" }
                }
            }

            // ---- the laps
            Row {
                width: parent.width
                spacing: 14
                visible: page.laps.length > 0
                Rectangle {
                    id: bars
                    width: parent.width - table.width - 14
                    height: Math.max(table.height, page.laps.length * 26 + 50)
                    radius: Look.cardR; color: Look.card; border.width: 1; border.color: Look.cardBorder
                    // Bars start a little under the fastest so small differences show
                    readonly property double low: Math.max(0, page.fastest - (page.slowest - page.fastest) * 0.6 - 2000)
                    readonly property double high: page.slowest + 1000
                    Text { x: 16; y: 12; text: qsTr("Each lap"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text {
                        anchors.right: parent.right; anchors.rightMargin: 16; y: 13
                        text: qsTr("bars start at %1 so small differences show").arg(page.lapText(bars.low).replace(/\.\d$/, ""))
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                    }
                    Column {
                        x: 16; y: 40
                        width: parent.width - 32
                        spacing: 8
                        Repeater {
                            model: page.laps
                            delegate: Item {
                                id: lapRow
                                required property var modelData
                                required property int index
                                readonly property bool fast: page.laps.length > 1 && modelData === page.fastest
                                readonly property bool slow: page.laps.length > 1 && modelData === page.slowest
                                width: parent.width; height: 18
                                readonly property real track: width - 190
                                function xOf(v) { return Math.max(4, (v - bars.low) / (bars.high - bars.low) * track) }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Lap %1").arg(lapRow.index + 1); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                                Rectangle { x: 50; anchors.verticalCenter: parent.verticalCenter; width: lapRow.track; height: 10; radius: Look.square ? 0 : 5; color: Look.track }
                                Rectangle {
                                    x: 50; anchors.verticalCenter: parent.verticalCenter
                                    width: lapRow.xOf(lapRow.modelData); height: 10; radius: Look.square ? 0 : 5
                                    color: lapRow.fast ? Look.tone("ok").fill : lapRow.slow ? Look.tone("warn").fill : Look.rgba(Look.accentFill, Look.mono ? 1 : 0.5)
                                }
                                // The average
                                Rectangle { x: 50 + lapRow.xOf(page.average) - 1; anchors.verticalCenter: parent.verticalCenter; width: 2; height: 16; color: Theme.c.text; opacity: 0.5 }
                                Text {
                                    x: 50 + lapRow.track + 10; anchors.verticalCenter: parent.verticalCenter
                                    text: page.lapText(lapRow.modelData)
                                    color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.features: { "tnum": 1 }
                                }
                                Rectangle {
                                    visible: lapRow.fast || lapRow.slow
                                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                    width: tagT.implicitWidth + 10; height: 16; radius: Look.square ? 0 : 4
                                    color: Look.tone(lapRow.fast ? "ok" : "warn").soft
                                    border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                    Text { id: tagT; anchors.centerIn: parent; text: lapRow.fast ? qsTr("Fastest") : qsTr("Slowest"); color: Look.tone(lapRow.fast ? "ok" : "warn").ink; font.family: page.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold }
                                }
                            }
                        }
                    }
                }
                Rectangle {
                    id: table
                    width: 250
                    height: tableCol.implicitHeight + 24
                    radius: Look.cardR; color: Look.card; border.width: 1; border.color: Look.cardBorder
                    Column {
                        id: tableCol
                        x: 14; y: 12
                        width: parent.width - 28
                        Row {
                            height: 22
                            Text { width: 40; text: qsTr("Lap"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                            Text { width: 110; text: qsTr("Total"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                            Text { width: tableCol.width - 150; horizontalAlignment: Text.AlignRight; text: qsTr("vs average"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        }
                        Repeater {
                            model: page.laps
                            delegate: Row {
                                required property var modelData
                                required property int index
                                height: 22
                                readonly property double diff: (modelData - page.average) / 1000
                                Text { width: 40; text: String(index + 1); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                                Text { width: 110; text: page.lapText(page.totals[index]); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.features: { "tnum": 1 } }
                                Text {
                                    width: tableCol.width - 150; horizontalAlignment: Text.AlignRight
                                    text: (parent.diff > 0 ? "+" : "−") + Math.abs(parent.diff).toFixed(1)
                                    color: Look.tone(parent.diff < 0 ? "ok" : "warn").ink; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.features: { "tnum": 1 }
                                }
                            }
                        }
                        Item { width: 1; height: 8 }
                        Text {
                            text: qsTr("Copy the laps as text")
                            color: Look.accent; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                            MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: { ClocksApp.copy(page.copyText()); page.copied() } }
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }
}
