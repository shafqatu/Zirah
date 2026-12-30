import QtQuick
import Zirah.Ui
import Zirah.Clocks

// Timers (board "Timers"): several at once, each with a name. The one that
// ends first is a big ring on the teal card; saved ones start with one click.
Item {
    id: page
    signal newTimer()
    signal editTimer(var timer)
    readonly property var t: Theme.t
    readonly property var timers: Clocks.state.timers || []
    readonly property double now: Look.now
    readonly property var deep: Look.deepOf(Look.timerHue)
    function leftOf(x) {
        if (x.state === "running") return Math.max(0, x.endsAt - now)
        if (x.state === "paused") return x.left
        if (x.state === "ringing" || x.state === "done") return 0
        return x.seconds * 1000
    }
    readonly property var active: timers.filter(x => x.state !== "idle" && x.state !== "done").sort((a, b) => (a.state === "ringing" ? -1 : 0) - (b.state === "ringing" ? -1 : 0) || leftOf(a) - leftOf(b))
    readonly property var lead: active.length ? active[0] : null
    component DeepBtn: Rectangle {
        id: db
        property string icon: ""
        property string text: ""
        property bool solid: false
        signal clicked()
        width: dbRow.implicitWidth + 24; height: 30
        radius: Look.square ? 0 : 7
        color: solid ? (Look.mono ? "#FFFFFF" : "#FFFFFF") : (dbMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.2) : page.deep.chip)
        border.width: 1; border.color: solid ? "transparent" : page.deep.chipLine
        Row {
            id: dbRow
            anchors.centerIn: parent; spacing: 6
            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[db.icon]; size: 12; lineWidth: 2.4; color: db.solid ? (Look.mono ? "#000000" : Look.timerHue) : page.deep.text }
            Text { anchors.verticalCenter: parent.verticalCenter; text: db.text; color: db.solid ? (Look.mono ? "#000000" : Look.timerHue) : page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        }
        MouseArea { id: dbMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: db.clicked() }
        Accessible.role: Accessible.Button
        Accessible.name: db.text
    }
    readonly property int runningCount: timers.filter(x => x.state === "running").length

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

            Item {
                width: parent.width; height: Math.max(46, headWords.implicitHeight)
                Column {
                    id: headWords
                    Text { text: qsTr("Timers"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold }
                    Text {
                        text: (page.runningCount > 0 ? qsTr("%1 running").arg(page.runningCount) + " · " : "") + Look.plural(page.timers.length, qsTr("1 saved"), qsTr("%1 saved"))
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                IconBtn { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; primary: true; icon: "plus"; text: qsTr("New timer"); command: "newTimer"; keyTip: true; onClicked: page.newTimer() }
            }

            // ---- the one that ends first
            Rectangle {
                id: hero
                width: parent.width; height: 250
                radius: Look.heroR
                border.width: Look.mono ? 2 : (page.deep.border === "transparent" ? 0 : 1)
                border.color: page.deep.border
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: page.deep.a }
                    GradientStop { position: 1; color: page.deep.b }
                }
                readonly property var x0: page.lead
                readonly property double leftMs: x0 ? page.leftOf(x0) : 0
                readonly property bool ringing: !!x0 && x0.state === "ringing"
                RingProgress {
                    id: ring
                    x: 26; anchors.verticalCenter: parent.verticalCenter
                    width: 206; height: 206
                    thickness: 12
                    ticks: true
                    track: page.deep.track
                    fill: Look.mono ? "#FFFFFF" : "#FFFFFF"
                    value: hero.x0 ? hero.leftMs / (hero.x0.seconds * 1000) : 0
                    Column {
                        anchors.centerIn: parent
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: hero.x0 ? (hero.ringing ? "0:00" : Look.clockOf(hero.leftMs / 1000)) : "–:––"
                            color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(44); font.weight: Font.Bold
                            font.features: { "tnum": 1 }
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: !!hero.x0
                            text: hero.x0 ? qsTr("of %1").arg(Look.clockOf(hero.x0.seconds)) + (hero.x0.state === "running" ? qsTr(" · ends %1").arg(Look.hm(hero.x0.endsAt)) : "") : ""
                            color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                }
                Column {
                    x: ring.x + ring.width + 34
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 26
                    spacing: 6
                    Text {
                        text: !hero.x0 ? qsTr("Nothing running") : hero.ringing ? qsTr("Time’s up") : hero.x0.state === "paused" ? qsTr("Paused") : qsTr("Running")
                        color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: hero.x0 ? hero.x0.name : qsTr("Start a timer below")
                        color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: hero.x0 ? qsTr("Keeps counting with the window closed. The top bar shows it (%1 %2), and it rings over Do Not Disturb when it’s done.").arg(hero.x0.name).arg(Look.clockOf(hero.leftMs / 1000))
                                      : qsTr("Several can run at once, each with its own name. They ring like alarms, even in Do Not Disturb, and wake the computer from sleep.")
                        color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Item { width: 1; height: 6 }
                    Row {
                        visible: !!hero.x0
                        spacing: 8
                        DeepBtn {
                            solid: true
                            icon: hero.x0 && hero.x0.state === "running" ? "pause" : "play"
                            text: hero.x0 && hero.x0.state === "running" ? qsTr("Pause") : hero.ringing ? qsTr("Again") : qsTr("Go on")
                            onClicked: Clocks.send("timer", { timerId: hero.x0.id, action: hero.x0.state === "running" ? "pause" : "start" })
                        }
                        DeepBtn { icon: "plus"; text: qsTr("+1 min"); onClicked: Clocks.send("timer", { timerId: hero.x0.id, action: "add", seconds: 60 }) }
                        DeepBtn { icon: "stop"; text: qsTr("Stop"); onClicked: Clocks.send("timer", { timerId: hero.x0.id, action: "stop" }) }
                    }
                }
            }

            // ---- the saved timers
            Flow {
                id: flow
                width: parent.width
                spacing: 12
                readonly property real tileW: (width - 4 * spacing) / 5
                Repeater {
                    model: page.timers
                    delegate: Rectangle {
                        id: tile
                        required property var modelData
                        readonly property bool busy: modelData.state !== "idle"
                        readonly property double leftMs: page.leftOf(modelData)
                        width: flow.tileW; height: 124
                        radius: Look.cardR
                        color: Look.card
                        border.width: 1; border.color: tile.modelData === page.lead ? Look.rgba(Look.accentFill, 0.5) : Look.cardBorder
                        MouseArea {
                            anchors.fill: parent; acceptedButtons: Qt.LeftButton
                            cursorShape: Qt.PointingHandCursor
                            onDoubleClicked: page.editTimer(tile.modelData)
                        }
                        RingProgress {
                            id: small
                            anchors.horizontalCenter: parent.horizontalCenter; y: 10
                            width: 54; height: 54; thickness: 4
                            fill: tile.modelData.state === "ringing" || tile.modelData.state === "done" ? Look.tone("warn").fill : Look.accentFill
                            value: tile.busy ? tile.leftMs / (tile.modelData.seconds * 1000) : 1
                            Text {
                                anchors.centerIn: parent
                                text: tile.modelData.state === "done" ? qsTr("Done") : Look.clockOf(tile.leftMs / 1000)
                                color: Theme.c.text; font.family: Theme.t.monoFont || page.t.font; font.pixelSize: Theme.fs(Look.clockOf(tile.leftMs / 1000).length > 5 ? 9.5 : 11.5); font.weight: Font.DemiBold
                            }
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 70; width: parent.width - 12; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                            text: tile.modelData.name
                            color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        }
                        Row {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 94
                            spacing: 10
                            Text {
                                text: tile.modelData.state === "running" ? qsTr("Pause") : tile.modelData.state === "paused" ? qsTr("Go on") : tile.modelData.state === "ringing" || tile.modelData.state === "done" ? qsTr("Stop") : "▸ " + qsTr("Start")
                                color: Look.accent; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                                MouseArea {
                                    anchors.fill: parent; anchors.margins: -5; cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        const s = tile.modelData.state
                                        Clocks.send("timer", { timerId: tile.modelData.id, action: s === "running" ? "pause" : s === "ringing" || s === "done" ? "stop" : "start" })
                                    }
                                }
                            }
                            Text {
                                visible: !tile.busy
                                text: qsTr("Change")
                                color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                                MouseArea { anchors.fill: parent; anchors.margins: -5; cursorShape: Qt.PointingHandCursor; onClicked: page.editTimer(tile.modelData) }
                            }
                        }
                    }
                }
                // New timer
                Rectangle {
                    width: flow.tileW; height: 124
                    radius: Look.cardR
                    color: "transparent"
                    border.width: 1.5; border.color: Look.mono ? Look.ink : Theme.c.muted
                    opacity: 0.85
                    Column {
                        anchors.centerIn: parent; spacing: 6
                        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; path: Look.icons.plus; size: 22; lineWidth: 2; color: Theme.c.muted }
                        Text { text: qsTr("New timer"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.newTimer() }
                }
            }

            // ---- how timers behave: three cards as high as the longest words need
            Row {
                id: behave
                width: parent.width
                spacing: 12
                readonly property real need: {
                    let most = 0
                    for (let i = 0; i < children.length; ++i) if (children[i].need !== undefined) most = Math.max(most, children[i].need)
                    return most
                }
                Repeater {
                    model: [
                        { title: qsTr("Asleep"), text: qsTr("The computer wakes when a timer ends, just as it does for an alarm."), icon: "moon", hue: "#4338CA" },
                        { title: qsTr("Do Not Disturb"), text: qsTr("Timers ring anyway: you set them yourself."), icon: "bellOff", hue: "#475569" },
                        { title: qsTr("Several at once"), text: qsTr("Each rings with its own name; the top bar shows the one that ends first."), icon: "timer", hue: "#0F766E" }
                    ]
                    delegate: Rectangle {
                        required property var modelData
                        width: (col.width - 24) / 3; height: Math.max(70, behave.need)
                        readonly property real need: infoWords.implicitHeight + 22
                        radius: Look.cardR
                        color: Look.card; border.width: 1; border.color: Look.cardBorder
                        Rectangle {
                            id: ib
                            x: 12; y: 12; width: 30; height: 30; radius: Look.ir
                            readonly property var b: Look.iconBox(modelData.hue)
                            color: b.bg; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            PathIcon { anchors.centerIn: parent; path: Look.icons[modelData.icon]; size: 16; lineWidth: 2; color: ib.b.ink }
                        }
                        Column {
                            id: infoWords
                            x: 52; y: 11; width: parent.width - 62
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.title; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.text; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }
}
