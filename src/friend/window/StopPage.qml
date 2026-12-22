import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// Someone rang, or a message said to: how the trick goes, and what to do if
// somebody is in already. No code is made.
PageBody {
    id: page
    readonly property var a: FriendLook.art
    note: qsTr("No code was made.")
    onEnterPressed: Asked.close()
    ProfCard {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.max(176, implicitWords + 36)
        hue: FriendLook.red
        move: "surprised"
        indent: 30; picture: 200; sunk: 34
        title: qsTr("Stop. Put the phone down."); titleSize: 30; titleColor: FriendLook.badInk
        text: qsTr("Banks, shops and computer companies don’t ring you to look at your screen. People who want your money do."); textSize: 14.5
        wordsWidth: Theme.fs(470)
    }
    RowLayout {
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 14
        component Step: PictureCard {
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.preferredWidth: 100
            Layout.minimumHeight: 200
            footHeight: 92; titleSize: 14.5; textSize: 12.5
            artWidth: 200; artHeight: 112
        }
        Step {
            hue: FriendLook.amber
            title: qsTr("They ring you, or a page shouts at you"); text: qsTr("Nobody can see from afar that it’s ill.")
            RingingArt {}
        }
        Step {
            id: want
            readonly property var h: FriendLook.hue(hue)
            hue: FriendLook.red
            title: qsTr("They want in, and quickly"); text: qsTr("A code, a program, “just a look”. And don’t tell anyone.")
            ArtPath { d: "M40 44h112v52H40z"; fill: page.a.paper; stroke: page.a.line; line: 2.4 }
            ArtPath { d: "M54 60h16v20H54z M78 60h16v20H78z M102 60h16v20h-16z M126 60h14v20h-14z"; fill: FriendLook.mono ? FriendLook.paper : FriendLook.mix(FriendLook.red, "#FFFFFF", FriendLook.dk ? 0.6 : 0.85); stroke: FriendLook.mono ? FriendLook.ink : FriendLook.dk ? "#B91C1C" : want.h.ink; line: 2 }
            ArtPath { d: "M96 8v26 M86 24l10 10 10-10"; stroke: FriendLook.full(FriendLook.red); line: 5 }
        }
        Step {
            id: money
            hue: FriendLook.violet
            title: qsTr("Then it’s about money"); text: qsTr("A refund, a safe account, gift cards.")
            ArtPath { d: "M30 38h100v56H30z"; fill: FriendLook.full(FriendLook.violet); stroke: page.a.line; line: 2.4 }
            ArtPath { d: "M65 66a15 15 0 1 0 30 0a15 15 0 1 0 -30 0z"; fill: page.a.paper; stroke: page.a.line; line: 2 }
            ArtPath { d: "M42 50h.1 M118 50h.1 M42 82h.1 M118 82h.1"; stroke: page.a.paper; line: 7 }
            ArtPath { d: "M110 24c20-10 44-2 50 16 M164 24l-3 18-16-8"; stroke: FriendLook.hue(money.hue).ink; line: 4.5 }
        }
    }
    ToDoCard {
        Layout.fillWidth: true
        title: qsTr("Is someone already in? Do this now")
        rows: [{ d: FriendLook.icons.power, hue: FriendLook.red, title: qsTr("Turn the computer off"), text: qsTr("That cuts them off at once.") },
               { d: FriendLook.icons.bank, hue: FriendLook.green, title: qsTr("Ring your bank"), text: qsTr("On the number on your card, not one they gave you.") },
               { d: FriendLook.icons.key, hue: FriendLook.blue, title: qsTr("Change your passwords"), text: qsTr("From another computer or phone, mail first.") }]
    }
    buttons: [
        PushButton { text: qsTr("I rang them myself"); property string command: "rangMyself"; onClicked: Asked.makeCode() },
        PushButton { primary: true; text: qsTr("Close, and no code"); onClicked: Asked.close() }
    ]
}
