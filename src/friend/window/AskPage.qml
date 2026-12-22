import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// One question before there's a code: how did this start? Remote help is the
// favourite tool of phone tricksters; the second and third answer lead to the
// page that says so. Nothing is picked to begin with.
PageBody {
    id: page
    readonly property var a: FriendLook.art
    property string pick: ""
    function go() {
        if (pick === "asked") Asked.makeCode()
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
            title: qsTr("Someone rang or wrote to me"); text: qsTr("From a company, a bank, “support”")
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
    }
    buttons: [
        PushButton { text: qsTr("Back"); property string command: "back"; onClicked: Asked.show("start") },
        PushButton { primary: true; enabled: page.pick !== ""; text: qsTr("Make a code"); property string command: "makeCode"; onClicked: page.go() }
    ]
}
