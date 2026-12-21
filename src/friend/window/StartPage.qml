import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// The app's first page: two doors, one for each of the two. Behind the second
// is another program (instead.h), which to the person is the same app.
PageBody {
    id: page
    readonly property var a: FriendLook.art
    note: qsTr("Nothing is shared yet.")
    link: qsTr("How the two of you meet")
    onLinkClicked: Asked.show("how")

    HeroCard {
        id: hero
        Layout.fillWidth: true
        Layout.preferredHeight: Math.max(188, words.implicitHeight + 32)      // (larger text, longer languages)
        TwoLines {
            id: words
            anchors { left: parent.left; leftMargin: 26; right: people.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
            spacing: 6
            heading: true
            title: qsTr("Help between friends"); titleSize: 25; titleWeight: Font.Bold; titleColor: FriendLook.samInk
            text: qsTr("One of you sees the other’s screen and shows the way, straight from one computer to the other."); textSize: 13.5; textColor: Theme.c.text
        }
        PeopleArt {
            id: people
            anchors { right: parent.right; rightMargin: 26; bottom: parent.bottom }
            width: Math.min(540, hero.width * 0.62); height: 150
            going: true
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 2
        spacing: 14
        Professor { Layout.preferredWidth: 62; Layout.preferredHeight: 62; move: "hello" }
        TwoLines { Layout.fillWidth: true; heading: true; title: qsTr("Who needs help?"); titleSize: 18; titleWeight: Font.Bold; text: qsTr("One reads out a code, the other types it in.") }
    }
    RowLayout {
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 14
        component Way: PictureCard {
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.preferredWidth: 100
            Layout.minimumHeight: Math.min(implicitHeight, 210)
            door: true
            artWidth: 300; artHeight: 150
            titleSize: 17; textSize: 13
        }
        Way {
            id: get
            focus: true
            hue: FriendLook.teal
            title: qsTr("Get help from a friend"); text: qsTr("They see your screen and show you how. You read out the code.")
            onPicked: Asked.show("ask")
            // This screen, and the friend's pointer on it
            ScreenArt { may: "point" }
        }
        Way {
            hue: FriendLook.blue
            title: qsTr("Help a friend"); text: qsTr("You see their screen and show them how. They read out the code.")
            onPicked: Asked.helpAFriend()
            // What they read out: a number and three pictures
            Repeater {
                model: ["", "teapot", "lantern", "anchor"]
                delegate: Rectangle {
                    id: tile
                    required property string modelData
                    required property int index
                    readonly property color hue: modelData ? Pictures.hue(modelData) : FriendLook.blue
                    x: 3 + index * 47; y: 32
                    width: 44; height: 44
                    radius: FriendLook.square ? 0 : 7
                    color: FriendLook.mono ? FriendLook.paper : FriendLook.dk ? FriendLook.mix(hue, "#18181B", 0.6) : "#FFFFFF"
                    border.width: 1.2; border.color: FriendLook.hue(hue).line
                    Text { visible: tile.modelData === ""; anchors.centerIn: parent; text: Say.digits("42"); color: FriendLook.hue(FriendLook.blue).ink; font.family: FriendLook.numberFont; font.pixelSize: 24; font.weight: Font.Bold; Accessible.ignored: true }
                    CodePicture { visible: tile.modelData !== ""; anchors.centerIn: parent; size: 34; picture: tile.modelData; sourceSize: Qt.size(136, 136) }
                }
            }
        }
    }
    buttons: [ PushButton { text: qsTr("Past visits"); property string command: "pastVisits"; onClicked: Asked.openSecurity() } ]
}
