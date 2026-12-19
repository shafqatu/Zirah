import QtQuick
import Ferrix.Ui
import Ferrix.Clocks

// This computer and alarms (board "Lid and power"): what happens to an alarm
// in each case, plainly, from a real test on this computer: Ferrix puts it to
// sleep, its clock should wake it a minute later (ferrix-wake-helper).
Item {
    id: page
    readonly property var t: Theme.t
    readonly property var test: ClocksApp.lastTest || ({})
    readonly property bool tested: test.didSleep !== undefined
    readonly property bool good: tested && test.onTime === true
    readonly property var wake: Clocks.state.wake || {}
    property bool asking: false
    property string problem: ""
    Connections { target: ClocksApp; function onTested(r) { page.problem = r.error || "" } }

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
                    Text { text: qsTr("This computer and alarms"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold }
                    Text { text: qsTr("What happens to an alarm in each case, from a real test on this computer"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                }
                IconBtn {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    visible: !ClocksApp.testing
                    icon: "reset"; text: page.tested ? qsTr("Test again (1 min)") : qsTr("Test waking (1 min)")
                    onClicked: page.asking = true
                }
            }

            // ---- the test
            Rectangle {
                id: hero
                width: parent.width
                height: heroCol.implicitHeight + 36
                radius: Look.heroR
                readonly property var w: Look.heroOf(ClocksApp.testing || !page.tested ? "#4338CA" : page.good ? "#16A34A" : "#D97706")
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: hero.w.a }
                    GradientStop { position: 1; color: hero.w.b }
                }
                border.width: Look.mono ? 2 : 1; border.color: hero.w.border
                Rectangle {
                    x: 22; y: 22
                    width: 46; height: 46; radius: Look.square ? 0 : 23
                    color: Look.mono ? Look.paper : (ClocksApp.testing || !page.tested ? Look.accentFill : page.good ? Look.tone("ok").fill : Look.tone("warn").fill)
                    border.width: Look.mono ? 2 : 0; border.color: Look.ink
                    PathIcon { anchors.centerIn: parent; path: Look.icons[ClocksApp.testing ? "moon" : !page.tested ? "info" : page.good ? "check" : "warn"]; size: 24; lineWidth: 2.6; color: Look.mono ? Look.ink : "#FFFFFF" }
                }
                Column {
                    id: heroCol
                    x: 84; y: 18
                    width: parent.width - 84 - (strip.visible ? strip.width + 40 : 22)
                    spacing: 5
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: ClocksApp.testing ? qsTr("Testing: the computer goes to sleep now and should wake by itself in a minute")
                            : !page.tested ? qsTr("Not tested on this computer yet")
                            : !page.test.didSleep ? qsTr("The computer didn’t go to sleep in the test")
                            : page.good ? qsTr("Woke on time in the test") : qsTr("Didn’t wake by itself in the test")
                        color: hero.w.ink; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: {
                            if (ClocksApp.testing) return qsTr("Leave it be. If it hasn’t woken after two minutes, press a key or the power button.")
                            if (!page.tested) return qsTr("Ferrix puts the computer to sleep and its clock should wake it a minute later. Then you know whether alarms will wake it here. Save your work first.")
                            const when = new Date(page.test.started * 1000)
                            const head = Look.longDate(when.getTime()) + ", " + Look.hm(when.getTime()) + ": "
                            if (!page.test.didSleep) return head + qsTr("it stayed awake (something held it, or sleeping isn’t allowed here). Alarms still ring while it’s awake.")
                            if (page.good) return head + qsTr("Ferrix put the computer to sleep, its clock woke it after %1 seconds, and it carried on as before.").arg(page.test.slept)
                            return head + qsTr("it slept %1 and didn’t wake by itself. Some computers ignore their clock while asleep. Clocks warns you at bedtime and offers to keep the computer awake until the alarm.").arg(Look.span(page.test.slept * 1000))
                        }
                        color: hero.w.ink; opacity: 0.85; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Flow {
                        visible: page.tested && !ClocksApp.testing
                        width: parent.width; spacing: 6
                        Repeater {
                            model: [page.test.sleepKind ? qsTr("Sleep kind: %1").arg(page.test.sleepKind) : "",
                                    page.good && page.test.by ? qsTr("Woken by its clock (%1)").arg(page.test.by) : "",
                                    ClocksApp.hasBattery ? qsTr("About 1% battery an hour asleep") : ""].filter(x => x)
                            delegate: Rectangle {
                                required property var modelData
                                width: ct.implicitWidth + 16; height: 22; radius: Look.square ? 0 : 11
                                color: hero.w.soft; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                Text { id: ct; anchors.centerIn: parent; text: modelData; color: hero.w.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                            }
                        }
                    }
                    // Asked first: it really sleeps
                    Row {
                        visible: page.asking && !ClocksApp.testing
                        spacing: 8
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Save your work: the computer sleeps for about a minute."); color: hero.w.ink; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        IconBtn { primary: true; icon: "moon"; text: qsTr("Sleep now"); onClicked: { page.asking = false; page.problem = ""; ClocksApp.testWaking() } }
                        IconBtn { text: qsTr("Not now"); onClicked: page.asking = false }
                    }
                    Text { visible: page.problem !== ""; text: page.problem; color: Look.tone("bad").ink; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    IconBtn { visible: !page.tested && !page.asking && !ClocksApp.testing; primary: true; icon: "moon"; text: qsTr("Test waking now…"); onClicked: page.asking = true }
                }
                // Asleep, then awake: the test as a strip
                Item {
                    id: strip
                    visible: page.good && !ClocksApp.testing
                    anchors.right: parent.right; anchors.rightMargin: 22; anchors.verticalCenter: parent.verticalCenter
                    width: 220; height: 50
                    Text { x: 0; y: 0; text: qsTr("asleep"); color: hero.w.ink; opacity: 0.7; font.family: page.t.font; font.pixelSize: Theme.fs(10) }
                    Text { x: parent.width * 0.62; y: 0; text: qsTr("awake"); color: hero.w.ink; opacity: 0.7; font.family: page.t.font; font.pixelSize: Theme.fs(10) }
                    Rectangle { y: 18; width: parent.width * 0.6; height: 8; radius: Look.square ? 0 : 4; color: Look.mono ? Look.ink : Look.rgba("#4338CA", 0.55) }
                    Rectangle { x: parent.width * 0.6; y: 18; width: parent.width * 0.4; height: 8; radius: Look.square ? 0 : 4; color: Look.mono ? Look.paper : "#F59E0B"; border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                    Text { y: 32; text: page.test.started ? Look.hm(page.test.started * 1000) + ":" + Look.two(new Date(page.test.started * 1000).getSeconds()) : ""; color: hero.w.ink; opacity: 0.7; font.family: page.t.font; font.pixelSize: Theme.fs(10) }
                    Text { x: parent.width * 0.6 - width / 2; y: 32; text: "+" + (page.test.slept || 0) + " s"; color: hero.w.ink; opacity: 0.7; font.family: page.t.font; font.pixelSize: Theme.fs(10) }
                }
            }

            // ---- each case
            Grid {
                id: cases
                width: parent.width
                columns: 2; columnSpacing: 12; rowSpacing: 12
                readonly property var list: [
                    { icon: "lock", hue: "#2563EB", title: qsTr("Awake or locked"), tag: "ok", tagText: qsTr("Rings"), text: qsTr("Rings on the screen or the lock screen, over Do Not Disturb.") },
                    { icon: "moon", hue: "#4338CA", title: qsTr("Asleep, lid open"), tag: page.tested && !page.good ? "warn" : "ok", tagText: page.tested && !page.good ? qsTr("Warns you") : qsTr("Rings"), text: qsTr("Wakes a minute early and rings on the minute.") },
                    { icon: "lid", hue: "#7C3AED", title: qsTr("Asleep, lid closed"), tag: "ok", tagText: qsTr("Rings"), laptop: true, text: qsTr("Rings through the closed lid, a little quieter. Sleeps again 30 s after you stop it.") },
                    { icon: "battery", hue: "#16A34A", title: qsTr("On battery"), tag: "ok", tagText: qsTr("Rings"), laptop: true, text: qsTr("The same. At bedtime, if the battery won’t last the night, a note says plug it in.") },
                    { icon: "batteryLow", hue: "#DC2626", title: qsTr("Battery runs flat"), tag: "bad", tagText: qsTr("Can’t ring"), laptop: true, text: qsTr("A flat computer can’t ring, and Ferrix has no hibernation to fall back on.") },
                    { icon: "power", hue: "#DC2626", title: qsTr("Shut down"), tag: "bad", tagText: qsTr("Can’t ring"), text: qsTr("Shutting down with an alarm set in the next day offers Sleep instead.") },
                    { icon: "user", hue: "#D97706", title: qsTr("Nobody logged in"), tag: "ok", tagText: qsTr("Rings"), text: qsTr("The login screen rings it, showing the time only, not its name.") },
                    { icon: "warn", hue: "#D97706", title: qsTr("Didn’t wake in the test"), tag: "warn", tagText: qsTr("Warns you"), text: qsTr("Some computers ignore their clock while asleep. Then each alarm says so and offers to keep the computer awake until it rings.") }
                ].filter(c => !c.laptop || ClocksApp.hasBattery)
                Repeater {
                    model: cases.list
                    delegate: Rectangle {
                        required property var modelData
                        width: (cases.width - cases.columnSpacing) / 2; height: 78
                        radius: Look.cardR; color: Look.card; border.width: 1; border.color: Look.cardBorder
                        Rectangle {
                            id: ib
                            x: 14; y: 14; width: 32; height: 32; radius: Look.ir
                            readonly property var b: Look.iconBox(modelData.hue)
                            color: b.bg; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            PathIcon { anchors.centerIn: parent; path: Look.icons[modelData.icon]; size: 17; lineWidth: 2; color: ib.b.ink }
                        }
                        Column {
                            x: 58; y: 12; width: parent.width - 58 - 14
                            spacing: 2
                            Item {
                                width: parent.width; height: 20
                                Text { text: modelData.title; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Rectangle {
                                    anchors.right: parent.right
                                    width: tagT.implicitWidth + 12; height: 18; radius: Look.square ? 0 : 9
                                    color: Look.tone(modelData.tag).soft; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                    Text { id: tagT; anchors.centerIn: parent; text: modelData.tagText; color: Look.tone(modelData.tag).ink; font.family: page.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold }
                                }
                            }
                            Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: modelData.text; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                    }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                textFormat: Text.StyledText
                linkColor: Look.accent
                text: qsTr("The waking is one system timer, “Wake for alarms”, set a minute before the earliest alarm or timer. <a href=\"jobs\">See it in Ferrix Jobs</a>.")
                      + (page.wake.wakeAt ? " " + qsTr("Next: %1.").arg(Look.longDate(page.wake.wakeAt * 1000) + " " + Look.hm(page.wake.wakeAt * 1000)) : "")
                color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                onLinkActivated: ClocksApp.openJobs()
                MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: parent.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }
}
