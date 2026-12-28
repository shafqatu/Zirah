import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// "I asked someone I know": still a warning, as tricksters pretend to be family
// or friends. Three checks, and the person ticks that they asked themselves and
// that the choice is theirs before there's a code.
PageBody {
    id: page
    readonly property var a: FriendLook.art
    readonly property bool sure: duty.on
    function make() { if (sure) Asked.makeCode(false) }
    note: qsTr("Nothing is shared yet.")
    onEnterPressed: make()

    ProfCard {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.max(132, implicitWords + 36)
        hue: FriendLook.amber
        move: "thinking"
        indent: 24; picture: 124; sunk: 10
        title: qsTr("Make sure it’s really them"); titleSize: 24; titleColor: FriendLook.hue(FriendLook.amber).ink
        text: qsTr("Tricksters pretend to be a son, a daughter or a friend. They write from a new number, use someone’s stolen account, or copy a voice on the phone.")
        wordsWidth: Theme.fs(640)
    }
    RowLayout {
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 14
        component Check: PictureCard {
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.preferredWidth: 100
            Layout.minimumHeight: Math.min(implicitHeight, 190)
            footHeight: 84; titleSize: 14.5; textSize: 12.5
        }
        Check {
            hue: FriendLook.blue
            title: qsTr("You asked them first"); text: qsTr("Not the other way round. Be careful when someone offers to look at your screen.")
            ArtPath { d: "M40 30a14 14 0 1 0 28 0a14 14 0 1 0 -28 0z"; fill: page.a.skin; stroke: page.a.line; line: 2.2 }
            ArtPath { d: "M30 96c0-22 10-32 24-32s24 10 24 32z"; fill: page.a.me; stroke: page.a.line; line: 2.2 }
            ArtPath { d: "M82 18h56v26h-30l-10 10V44H82z"; fill: page.a.paper; stroke: page.a.line; line: 2.2 }
            ArtPath { d: "M94 31h32"; stroke: FriendLook.mono ? FriendLook.ink : FriendLook.hue(FriendLook.blue).ink; line: 3 }
            ArtPath { d: "M150 54a12 12 0 1 0 24 0a12 12 0 1 0 -24 0z"; fill: page.a.skin2; stroke: page.a.line; line: 2.2 }
            ArtPath { d: "M142 96c0-18 8-26 20-26s20 8 20 26z"; fill: page.a.sam; stroke: page.a.line; line: 2.2 }
        }
        Check {
            hue: FriendLook.green
            title: qsTr("Ring them back yourself"); text: qsTr("On the number you’ve always had for them, not one from a message.")
            ArtPath { d: "M64 18h40a6 6 0 0 1 6 6v66a6 6 0 0 1-6 6H64a6 6 0 0 1-6-6V24a6 6 0 0 1 6-6z"; fill: page.a.paper; stroke: page.a.line; line: 2.2 }
            ArtPath { d: "M66 28h36v50H66z"; fill: page.a.pane; stroke: page.a.line; line: 1.6 }
            ArtPath { d: "M74 40h20 M74 50h14"; stroke: page.a.mark; line: 2.6 }
            ArtPath { d: "M74 60h20v10H74z"; fill: FriendLook.full(FriendLook.green); stroke: page.a.line; line: 1.6 }
            ArtPath { d: "M124 30a14 14 0 0 1 14 14 M124 18a26 26 0 0 1 26 26"; stroke: FriendLook.full(FriendLook.green); line: 3.4 }
            ArtPath { d: "M128 64l10 10 20-22"; stroke: FriendLook.full(FriendLook.green); line: 5 }
        }
        Check {
            hue: FriendLook.violet
            title: qsTr("Nothing about money"); text: qsTr("A helper never needs your bank, a payment, a gift card or a code sent to your phone.")
            ArtPath { d: "M40 34h90v52H40z"; fill: FriendLook.full(FriendLook.violet); stroke: page.a.line; line: 2.2 }
            ArtPath { d: "M70 60a15 15 0 1 0 30 0a15 15 0 1 0 -30 0z"; fill: page.a.paper; stroke: page.a.line; line: 2.2 }
            ArtPath { d: "M50 44h.1 M120 44h.1 M50 76h.1 M120 76h.1"; stroke: page.a.paper; line: 7 }
            ArtPath { d: "M110 52a28 28 0 1 0 56 0a28 28 0 1 0 -56 0z"; fill: page.a.paper; stroke: FriendLook.full(FriendLook.red); line: 5 }
            ArtPath { d: "M118 32l40 40"; stroke: FriendLook.full(FriendLook.red); line: 5 }
            ArtPath { d: "M134 46h8v12h-8z M136 46v-3a2 2 0 0 1 4 0v3"; stroke: page.a.line; line: 1.8 }
        }
    }
    StripCard {
        Layout.fillWidth: true
        icon: FriendLook.icons.phone
        text: qsTr("<b>Is someone on the phone now, telling you what to press?</b> Hang up. Someone who cares about you won’t mind waiting.")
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
                title: qsTr("I know this person, and I asked them for help myself.")
                text: qsTr("Zirah can’t check who is on the other side. You decide whom you let in and what they may do, and that is your responsibility. Zirah comes with no warranty.")
            }
            LinkText { Layout.alignment: Qt.AlignVCenter; text: qsTr("Who’s responsible"); font.pixelSize: Theme.fs(12.5); property string command: "responsible"; onClicked: Asked.showWords() }
        }
    }
    buttons: [
        PushButton { text: qsTr("Back"); property string command: "back"; onClicked: Asked.show("ask") },
        PushButton { primary: true; enabled: page.sure; text: qsTr("Make a code"); property string command: "makeCode"; onClicked: page.make() }
    ]
}
