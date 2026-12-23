import QtQuick
import Zirah.Ui
import Zirah.Shell

// The Lent card, under the Lent tag (the board LendDesktop, step Lent card): the
// time left, Lock (with their PIN), their things and Copy to a stick, what is
// walled off, More time… and Give it back. The owner's password is never typed
// here (a borrower's app could draw a copy of this card): both switch to the
// owner's own lock screen, where they type it (Lend.giveBack).
Item {
    id: card
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var st: Lend.status
    readonly property double until: Number(st.until || 0)
    readonly property int minutes: Lend.minutesLeft
    readonly property int lent: Math.round(Math.max(60, Number(st.until || 0) - Number(st.since || 0)) / 60)
    readonly property string owner: Lend.ownerFirst
    width: 380
    height: main.implicitHeight + 28
    // (a panel can't grow while it's open: a problem takes the place of the line under More time…,
    // with room for a second line; without an end time nothing here can go wrong)
    readonly property real mostH: main.implicitHeight + 28 + (until > 0 && Lend.problem === "" ? 18 : 0)
    focus: true
    Keys.onEscapePressed: Shell.closePanels()

    Connections {
        target: Shell
        function onOpenPanelChanged() {
            if (Shell.openPanel !== "lent") return
            Lend.clearProblem()
            LendDesk.refreshThings()
        }
    }

    component Label: Text {
        color: Theme.c.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
        font.letterSpacing: 0.77; font.capitalization: Font.AllUppercase
        elide: Text.ElideRight
    }

    Column {
        id: main
        x: 16; y: 14
        width: parent.width - 32
        spacing: 12

        Row {
            width: parent.width
            spacing: 14
            LendRing {
                id: ring
                size: 86
                key: card.until <= 0
                value: card.until > 0 ? Math.max(0, Math.min(1, card.minutes / Math.max(1, card.lent))) : 1
                big: card.minutes >= 0 ? String(card.minutes) : ""
                small: qsTr("min left")
            }
            Column {
                width: parent.width - ring.width - 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Lent to you by %1").arg(card.owner)
                    color: Theme.c.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: card.until > 0 ? qsTr("Until %1. You’ll get a warning 10 minutes and 1 minute before.").arg(Lend.timeText(card.until))
                                         : qsTr("Until %1 takes it back.").arg(card.owner)
                    color: Theme.c.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Row {
                    spacing: 8
                    PushButton {
                        height: 28
                        fontSize: 12
                        padding: 10
                        icon: LendLook.lockPath
                        text: qsTr("Lock")
                        onClicked: Shell.lock()
                    }
                    Text {
                        visible: card.st.pin === true
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("with your PIN")
                        color: Theme.c.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
        }

        // The owner's note for them, kept here after the hello card is gone
        Text {
            visible: String(card.st.note || "").trim() !== ""
            width: parent.width
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: qsTr("%1’s note: %2").arg(card.owner).arg(String(card.st.note || "").trim())
            color: Theme.c.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }

        // A child's sites couldn't be set up (the app firewall wasn't running): no internet at all
        Row {
            visible: card.st.sitesBlocked === true
            width: parent.width
            spacing: 8
            LendStatusIcon { tone: "warn"; size: 20; anchors.verticalCenter: parent.verticalCenter }
            Text {
                width: parent.width - 28
                anchors.verticalCenter: parent.verticalCenter
                wrapMode: Text.Wrap
                text: qsTr("No internet: the sites %1 picked couldn’t be set up").arg(card.owner)
                color: LendLook.tone("warn").ink
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
        }

        // Alex's things
        LendCard {
            width: parent.width
            padX: 12; padY: 10
            Item {
                width: parent.width
                height: 34
                FxIcon { size: 30; iconId: "files"; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    x: 40
                    width: parent.width - x - copy.width - 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: qsTr("%1’s things").arg(Lend.name)
                        color: Theme.c.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: LendDesk.thingsCount === 0 ? qsTr("Nothing saved yet")
                            : LendDesk.thingsCount === 1 ? qsTr("1 item · %1").arg(LendDesk.sizeText(LendDesk.thingsBytes))
                            : qsTr("%1 items · %2").arg(LendDesk.thingsCount).arg(LendDesk.sizeText(LendDesk.thingsBytes))
                        color: Theme.c.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                PushButton {
                    id: copy
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    height: 28
                    fontSize: 12
                    padding: 10
                    icon: LendLook.stickPath
                    text: qsTr("Copy to a stick")
                    onClicked: { Shell.closePanels(); Shell.openFolder(LendDesk.home) }
                }
            }
        }

        // Sam's, walled off
        Item {
            width: parent.width; height: 22
            Label { anchors.verticalCenter: parent.verticalCenter; width: parent.width - keyring.width - 10; text: qsTr("%1’s, walled off").arg(card.owner) }
            LendPill { id: keyring; anchors.right: parent.right; tone: "ok"; icon: LendLook.lockPath; text: qsTr("Keyring locked") }
        }
        Row {
            spacing: 0
            LendSealed { size: 30; tileWidth: 76; icon: "documents"; label: qsTr("Files") }
            LendSealed { size: 30; tileWidth: 76; icon: "passwords"; label: qsTr("Passwords") }
            LendSealed { size: 30; tileWidth: 76; icon: "mail"; label: qsTr("Mail") }
            LendSealed { size: 30; tileWidth: 76; icon: "containers"; label: qsTr("Lockers") }
        }

        Item {
            width: parent.width; height: 32
            PushButton {
                visible: card.until > 0
                anchors.verticalCenter: parent.verticalCenter
                icon: LendLook.clockPath
                enabled: !Lend.busy
                text: qsTr("More time…")
                onClicked: { Shell.closePanels(); Lend.giveBack("time") }
            }
            PushButton {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                primary: true
                icon: LendLook.keyPath
                text: qsTr("Give it back", "the lent computer")
                onClicked: { Shell.closePanels(); LendDesk.openGiveBack() }
            }
        }
        // (only on the owner's own screen: nothing to type here); why it didn't work in its place
        Text {
            visible: card.until > 0
            width: parent.width; wrapMode: Text.Wrap
            text: Lend.problem !== "" ? Lend.problem : qsTr("%1 gives more time on %1’s own screen").arg(card.owner)
            color: Lend.problem !== "" ? LendLook.tone("bad").ink : Theme.c.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Lend.problem !== "" ? Font.DemiBold : Font.Normal
        }
    }
}
