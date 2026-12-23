import QtQuick
import Zirah.Ui
import Zirah.Shell

// Switching to Alex (the board LendStart, step Switching): Zirah's crest, as
// at the sign-in and logging out (0.9.7; the board drew a vault door), and
// five lines that tick as each part is done. If one fails nothing more
// happens: the service undoes what it made, and your screen stays locked
// until you unlock it yourself.
Item {
    id: card
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var plan: LendDesk.plan
    readonly property var st: Lend.status
    readonly property string phase: LendDesk.phase
    readonly property bool failed: phase === "failed"
    readonly property string who: String(plan.name || st.name || "")
    readonly property double until: Number(plan.until !== undefined ? plan.until : (st.until || 0))
    readonly property string kind: String(plan.kind || st.kind || "")
    readonly property string step: Lend.step
    readonly property bool started: phase === "keeping" || phase === "locking" || phase === "switching"
    readonly property string space: String(st.space || "")
    readonly property double spaceBytes: Number(st.spaceBytes || 0)
    width: 520
    height: col.implicitHeight + 52
    focus: true
    Keys.onEscapePressed: if (card.failed) LendDesk.closeFace()

    // Each line: done, now (a spinner) or still to come
    readonly property var lines: [
        { text: qsTr("Your apps wait behind, locked"), done: LendDesk.appsLocked, now: phase === "locking" && LendDesk.keyringLocked },
        { text: qsTr("Your keyring locked: passwords encrypted again, keys out of memory"), done: LendDesk.keyringLocked,
          now: (phase === "keeping" || phase === "locking") && !LendDesk.keyringLocked },
        { text: spaceLine(), done: started || step === "walls" || step === "desktop", now: phase === "starting" && (step === "" || step === "space") },
        { text: wallsLine(), done: started || step === "desktop", now: phase === "starting" && step === "walls" },
        { text: qsTr("Opening %1’s desktop…").arg(who), done: false, now: phase === "switching" || (phase === "starting" && step === "desktop") }
    ]
    function spaceLine() {
        if (space === "kept" || (plan.keptId || "") !== "") return qsTr("%1’s kept desktop, opened with its own key").arg(who)
        if (spaceBytes > 0 && space === "memory") return qsTr("A space for %1: %2 in memory, gone at a restart").arg(who).arg(LendDesk.sizeText(spaceBytes))
        if (spaceBytes > 0) return qsTr("A space for %1: %2 in the swap part, with a key of its own").arg(who).arg(LendDesk.sizeText(spaceBytes))
        return qsTr("A space for %1, with a key of its own").arg(who)
    }
    function wallsLine() {
        const sw = st.switches || {}
        const internet = plan.internet !== undefined ? plan.internet : sw.internet
        const home = plan.homeDevices !== undefined ? plan.homeDevices : sw.homeDevices
        if (kind === "child") return qsTr("%1’s walls up: an account of their own, only the sites you ticked").arg(who)
        if (internet === false) return qsTr("%1’s walls up: an account of their own, no internet").arg(who)
        if (home === true) return qsTr("%1’s walls up: an account of their own, with your home devices").arg(who)
        return qsTr("%1’s walls up: an account of their own, the internet only").arg(who)
    }

    Glass { anchors.fill: parent; kind: "menu"; radius: LendLook.sheetRadius }

    Column {
        id: col
        x: 28; y: 26
        width: parent.width - 56
        spacing: 16

        Row {
            spacing: 22
            CrestMark { id: crest; size: 120 }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: col.width - crest.width - 22
                spacing: 6
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: card.failed ? qsTr("It wasn’t lent") : qsTr("Switching to %1").arg(card.who)
                    color: Theme.c.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: card.failed ? qsTr("Nothing changed. Unlock your screen as usual.") : qsTr("About 3 seconds. No restart.")
                    color: Theme.c.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                }
                Item { width: 1; height: 2 }
                LendTagPill {
                    visible: !card.failed && card.who !== ""
                    fontSize: 12
                    text: card.until > 0 ? qsTr("Lent to %1 · until %2").arg(card.who).arg(Lend.timeText(card.until))
                                         : qsTr("Lent to %1 · until you take it back").arg(card.who)
                }
            }
        }

        Column {
            visible: !card.failed
            width: parent.width
            spacing: 9
            Repeater {
                model: card.lines
                delegate: Row {
                    id: line
                    required property var modelData
                    width: col.width
                    spacing: 10
                    Item {
                        width: 16; height: 18
                        PathIcon {
                            visible: line.modelData.done
                            anchors.centerIn: parent
                            size: 16; lineWidth: 2.6
                            color: LendLook.tone("ok").ink
                            path: LendLook.checkPath
                        }
                        // In hand: a turning arc
                        Rectangle {
                            visible: !line.modelData.done && line.modelData.now
                            anchors.centerIn: parent
                            width: 14; height: 14; radius: 7
                            color: "transparent"
                            border.width: 2
                            border.color: LendLook.mono ? LendLook.pen : Qt.alpha(Theme.c.muted, 0.45)
                            Rectangle {
                                width: 5; height: 5; radius: 2.5
                                x: 4.5; y: -1.5
                                color: LendLook.mono ? LendLook.pen : Theme.c.accent
                            }
                            RotationAnimation on rotation { running: parent.visible; from: 0; to: 360; duration: 900; loops: Animation.Infinite }
                        }
                        Rectangle {
                            visible: !line.modelData.done && !line.modelData.now
                            anchors.centerIn: parent
                            width: 6; height: 6; radius: LendLook.square ? 0 : 3
                            color: Theme.c.muted
                            opacity: 0.4
                        }
                    }
                    Text {
                        width: parent.width - 26
                        wrapMode: Text.Wrap
                        text: line.modelData.text
                        opacity: line.modelData.done || line.modelData.now ? 1 : 0.55
                        color: Theme.c.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Medium
                    }
                }
            }
        }

        // What went wrong, and Close
        Column {
            visible: card.failed
            width: parent.width
            spacing: 12
            Row {
                width: parent.width
                spacing: 10
                LendStatusIcon { tone: "bad"; size: 20 }
                Text {
                    width: parent.width - 30
                    wrapMode: Text.Wrap
                    text: LendDesk.problem !== "" ? LendDesk.problem : Lend.problem
                    color: Theme.c.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Medium
                }
            }
            Item {
                width: parent.width; height: 30
                PushButton { anchors.right: parent.right; text: qsTr("Close"); onClicked: LendDesk.closeFace() }
            }
        }

        Text {
            visible: !card.failed
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("Only your password ends the lending or gives more time.")
            color: Theme.c.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }
}
