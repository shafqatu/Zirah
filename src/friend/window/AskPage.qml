import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// One question before there's a code: how did this start? Remote help is the
// favourite tool of phone tricksters. Someone the person asked leads to "make
// sure it's really them" (KnownPage), the other three to the page that says how
// scams start (StopPage). Nothing is picked to begin with, and there's always
// one more page before a code.
PageBody {
    id: page
    readonly property var a: FriendLook.art
    property string pick: ""
    function go() {
        if (pick === "asked") Asked.show("known")
        else if (pick !== "") Asked.show("stop")
    }
    note: qsTr("Nothing is shared yet.")
    link: qsTr("How the two of you meet")
    onLinkClicked: Asked.show("how")
    onEnterPressed: go()

    HeroCard {
        id: hero
        Layout.fillWidth: true
        Layout.preferredHeight: 188
        TwoLines {
            anchors { left: parent.left; leftMargin: 26; right: people.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
            spacing: 6
            heading: true
            title: qsTr("Get help from a friend"); titleSize: 25; titleWeight: Font.Bold; titleColor: FriendLook.samInk
            text: qsTr("Someone you trust sees your screen and shows you how."); textSize: 13.5; textColor: Theme.c.text
        }
        PeopleArt {
            id: people
            anchors { right: parent.right; rightMargin: 26; bottom: parent.bottom }
            width: Math.min(540, hero.width * 0.62); height: 150
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 2
        spacing: 14
        Professor { Layout.preferredWidth: 62; Layout.preferredHeight: 62; move: "talking" }
        TwoLines { Layout.fillWidth: true; heading: true; title: qsTr("How did this start?"); titleSize: 18; titleWeight: Font.Bold; text: qsTr("Answer as it was. It matters more than anything else here.") }
    }
    RowLayout {
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 14
        component Answer: PictureCard {
            property string answer
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.preferredWidth: 100
            Layout.minimumHeight: Math.min(implicitHeight, 210)
            choice: true
            on: page.pick === answer
            onPicked: page.pick = answer
        }
        Answer {
            id: asked
            answer: "asked"; hue: FriendLook.teal
            title: qsTr("I asked someone I know"); text: qsTr("Family, a friend, someone from work")
            ArtPath { d: "M39 46a17 17 0 1 0 34 0a17 17 0 1 0 -34 0z"; fill: page.a.skin; stroke: page.a.line; line: 2 }
            ArtPath { d: "M28 100c0-24 12-34 28-34s28 10 28 34z"; fill: page.a.me; stroke: page.a.line; line: 2 }
            ArtPath { d: "M119 46a17 17 0 1 0 34 0a17 17 0 1 0 -34 0z"; fill: page.a.skin2; stroke: page.a.line; line: 2 }
            ArtPath { d: "M108 100c0-24 12-34 28-34s28 10 28 34z"; fill: page.a.sam; stroke: page.a.line; line: 2 }
            ArtPath { d: "M72 10h48v22H98l-8 9v-9H72z"; fill: page.a.paper; stroke: page.a.line; line: 2 }
            ArtPath { d: "M82 21h28"; stroke: FriendLook.mono ? FriendLook.ink : FriendLook.dk ? FriendLook.teal : FriendLook.samInk; line: 3 }
        }
        Answer {
            answer: "rang"; hue: FriendLook.amber
            title: qsTr("Someone rang or wrote to me"); text: qsTr("A company, a bank, the police, “support”")
            RingingArt {}
        }
        Answer {
            answer: "popup"; hue: FriendLook.red
            title: qsTr("A message popped up"); text: qsTr("With a number to ring, or a warning")
            ArtPath { d: "M24 14h144v84H24z"; fill: page.a.paper; stroke: page.a.line; line: 2.4 }
            ArtPath { d: "M24 14h144v14H24z"; fill: page.a.mark }
            ArtPath { d: "M52 40h88v46H52z"; fill: FriendLook.full(FriendLook.red); stroke: page.a.mark; line: 2 }
            ArtPath { d: "M74 48l13 24H61z"; fill: page.a.glow; stroke: page.a.mark; line: 2 }
            ArtPath { d: "M74 56v7 M74 67.5v.1"; stroke: FriendLook.mono ? page.a.line : "#1E293B"; line: 3 }
            ArtPath { d: "M96 54h34 M96 63h34 M96 72h20"; stroke: page.a.paper; line: 3 }
        }
        Answer {
            answer: "online"; hue: FriendLook.violet
            title: qsTr("Someone I met online"); text: qsTr("A chat, a dating site, a game, a job or an investment")
            ArtPath { d: "M20 18h86v46H48l-14 12V64H20z"; fill: page.a.paper; stroke: page.a.line; line: 2.2 }
            ArtPath { d: "M50 32c-4-6-13-3-11 4 2 5 11 10 11 10s9-5 11-10c2-7-7-10-11-4z"; fill: FriendLook.full(FriendLook.red); stroke: page.a.line; line: 1.6 }
            ArtPath { d: "M70 34h24 M70 44h16"; stroke: page.a.mark; line: 2.6 }
            ArtPath { d: "M96 46h84v42h-14v12l-14-12H96z"; fill: page.a.paper; stroke: page.a.line; line: 2.2 }
            ArtPath { d: "M127 67a11 11 0 1 0 22 0a11 11 0 1 0 -22 0z"; fill: page.a.glow; stroke: page.a.line; line: 2 }
            ArtPath { d: "M138 61v12 M134 64h6a2.5 2.5 0 0 1 0 5h-4a2.5 2.5 0 0 0 0 5h6"; stroke: FriendLook.mono ? page.a.line : "#1E293B"; line: 1.8 }
        }
    }
    buttons: [
        PushButton { text: qsTr("Back"); property string command: "back"; onClicked: Asked.show("start") },
        PushButton { primary: true; enabled: page.pick !== ""; text: qsTr("Next"); property string command: "next"; onClicked: page.go() }
    ]
}
