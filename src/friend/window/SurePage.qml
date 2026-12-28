import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// The slow way on from the Stop page, for someone who really rang a company
// themselves: half a minute to read before anything works, three things to
// tick for themselves, the responsibility, and a button that must be held. A
// trickster can still talk someone through it, but only by keeping them on the
// line through every warning. The friend may then see and point, never more.
PageBody {
    id: page
    readonly property int wait: 30
    property int waited: 0
    readonly property int secondsLeft: Math.max(0, wait - waited)
    readonly property bool ticked: rang.on && alone.on && money.on && duty.on
    Timer { running: page.visible && page.secondsLeft > 0; interval: 1000; repeat: true; onTriggered: page.waited++ }
    note: qsTr("No code was made yet.")
    onEnterPressed: Asked.close()

    RowLayout {
        Layout.fillWidth: true
        spacing: 18
        Professor { Layout.preferredWidth: 100; Layout.preferredHeight: 100; move: "waiting" }
        TwoLines {
            Layout.fillWidth: true
            heading: true; spacing: 5
            title: qsTr("Only if you rang them yourself"); titleSize: 24; titleWeight: Font.Bold
            text: qsTr("Take a minute. A real helper will wait for you. A trickster doesn’t want you to stop and think."); textSize: 13.5
        }
        ReadRing { Layout.preferredWidth: 88; Layout.preferredHeight: 88; secondsLeft: page.secondsLeft; total: page.wait }
    }
    StripCard {
        Layout.fillWidth: true
        icon: FriendLook.icons.phone
        text: qsTr("<b>If someone is on the phone now, telling you what to do: hang up.</b> These questions are for you alone, not for them.")
    }
    PlainCard {
        Layout.fillWidth: true
        implicitHeight: asks.implicitHeight + 32
        ColumnLayout {
            id: asks
            anchors { left: parent.left; leftMargin: 20; right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
            spacing: 14
            Text { Layout.fillWidth: true; text: qsTr("Answer for yourself"); wrapMode: Text.Wrap; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
            TickRow { id: rang; Layout.fillWidth: true; titleSize: 14.5; title: qsTr("I rang them myself, on a number I already had"); text: qsTr("Not a number from a call, a message, an e-mail or a pop-up.") }
            TickRow { id: alone; Layout.fillWidth: true; titleSize: 14.5; title: qsTr("Nobody is on the phone with me, telling me what to press"); text: qsTr("Not a friend, not “support”, not the bank.") }
            TickRow { id: money; Layout.fillWidth: true; titleSize: 14.5; title: qsTr("Nobody asked me for money, a payment, a password or a code from my phone"); text: qsTr("Someone who helps never needs them.") }
        }
    }
    PlainCard {
        Layout.fillWidth: true
        implicitHeight: dutyRow.implicitHeight + 28
        border.width: FriendLook.mono ? 2 : 1.5
        border.color: FriendLook.mono ? FriendLook.ink : FriendLook.alpha(FriendLook.accent, 0.5)
        RowLayout {
            id: dutyRow
            anchors { left: parent.left; leftMargin: 18; right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter }
            spacing: 16
            TickRow {
                id: duty
                Layout.fillWidth: true
                strong: true
                title: qsTr("I understand that Zirah can’t check who this is. I decide whom I let in, and the responsibility is mine.")
                text: qsTr("Zirah comes with no warranty, and its makers aren’t liable for what someone you let in does.")
            }
            LinkText { Layout.alignment: Qt.AlignVCenter; text: qsTr("Who’s responsible"); font.pixelSize: Theme.fs(12.5); property string command: "responsible"; onClicked: Asked.showWords() }
        }
    }
    PlainCard {
        Layout.fillWidth: true
        implicitHeight: only.implicitHeight + 24
        RowLayout {
            id: only
            anchors { left: parent.left; leftMargin: 18; right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter }
            spacing: 13
            IconBox { Layout.preferredWidth: 34; Layout.preferredHeight: 34; size: 34; path: FriendLook.icons.eye; hue: FriendLook.teal }
            TwoLines {
                Layout.fillWidth: true
                title: qsTr("This visit: see and point only"); titleSize: 14; titleWeight: Font.Bold
                text: qsTr("Your helper can see and circle things. Their mouse and keys stay out, the whole visit."); textSize: 12.5
            }
            Row {
                spacing: 6
                Accessible.ignored: true
                IconBox { size: 28; path: FriendLook.icons.eye; hue: FriendLook.teal }
                IconBox { size: 28; path: FriendLook.icons.hand; hue: FriendLook.teal }
                Item {
                    width: 28; height: 28
                    IconBox { size: 28; path: FriendLook.icons.mouse; hue: FriendLook.slate; opacity: 0.7 }
                    Rectangle { anchors.centerIn: parent; width: 34; height: 3; radius: 1.5; rotation: -45; color: FriendLook.full(FriendLook.red) }
                }
            }
        }
    }
    Item { Layout.fillHeight: true }   // (spare room under the cards, not inside the questions)
    buttons: [
        HoldButton {
            enabled: page.secondsLeft === 0 && page.ticked
            text: page.secondsLeft > 0 ? qsTr("Hold to make a code · in %1").arg(FriendLook.clock(page.secondsLeft)) : qsTr("Hold to make a code")
            onDone: Asked.makeCode(true)
        },
        PushButton { primary: true; text: qsTr("Close, and no code"); onClicked: Asked.close() }
    ]
}
