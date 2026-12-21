import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// When it didn't work, or is over: the professor, one big sentence and a plain
// explanation; the two of them with what stood between; and what to do now.
// A blocked way shows the other ways instead.
PageBody {
    id: page
    property string move: "thinking"
    property string title: ""
    property string text: ""
    property string sign: ""
    property color signHue: FriendLook.amber
    property bool cut: true
    property bool turned: false
    property string todo: ""            // the heading of what to do
    property var rows: []               // (ToDoCard)
    property bool ways: false           // blocked
    property bool openNetwork: false
    signal networkWanted()

    ProfCard {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.max(176, implicitWords + 32)
        indent: 28
        move: page.move
        title: page.title; titleSize: 27
        text: page.text; textSize: 14
        wordsWidth: 640
    }
    Rectangle {
        visible: !page.ways
        Layout.fillWidth: true; Layout.fillHeight: true
        Layout.minimumHeight: 150
        radius: FriendLook.cardR
        color: FriendLook.card
        border.width: 1; border.color: FriendLook.cardBorder
        clip: true
        PeopleArt {
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 1 }
            width: Math.min(740, parent.width - 60); height: Math.min(206, parent.height - 16)
            cut: page.cut; sign: page.sign; signHue: page.signHue; turned: page.turned
        }
    }
    ToDoCard {
        visible: !page.ways && page.rows.length > 0
        Layout.fillWidth: true
        title: page.todo
        rows: page.rows
    }
    Text {
        visible: page.ways
        Layout.fillWidth: true; Layout.topMargin: 2
        text: qsTr("Three other ways"); wrapMode: Text.Wrap
        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold
        Accessible.role: Accessible.Heading
    }
    RowLayout {
        visible: page.ways
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 14
        readonly property var a: FriendLook.art
        id: other
        component Way: PictureCard {
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.preferredWidth: 100
            Layout.minimumHeight: 220
            footHeight: 122; titleSize: 14.5; textSize: 12.5
            artWidth: 220; artHeight: 124
        }
        Way {
            hue: FriendLook.teal
            title: qsTr("The same Wi-Fi"); text: qsTr("If one of you can visit the other: on one network nothing stands in the way.")
            // two laptops under one roof
            ArtPath { d: "M22 50L96 12l74 38"; stroke: FriendLook.samFill; line: 7 }
            ArtPath { d: "M34 48v50h124V48"; stroke: other.a.line; line: 2.4 }
            ArtPath { d: "M46 70h36v22H46z"; fill: other.a.me; stroke: other.a.line; line: 2 }
            ArtPath { d: "M40 94h48"; stroke: other.a.line; line: 4 }
            ArtPath { d: "M110 70h36v22h-36z"; fill: other.a.sam; stroke: other.a.line; line: 2 }
            ArtPath { d: "M104 94h48"; stroke: other.a.line; line: 4 }
            ArtPath { d: "M78 44a26 26 0 0 1 36 0 M86 53a14 14 0 0 1 20 0"; stroke: FriendLook.hue(FriendLook.teal).ink; line: 3.4 }
            ArtPath { d: "M96 61h.1"; stroke: FriendLook.hue(FriendLook.teal).ink; line: 5 }
        }
        Way {
            hue: FriendLook.amber
            title: qsTr("A phone’s hotspot"); text: qsTr("Often only one of the two networks is in the way. Join your phone’s instead, and make a new code.")
            ArtPath { d: "M44 14h40v80H44z"; fill: FriendLook.full(FriendLook.amber); stroke: other.a.line; line: 2.4 }
            ArtPath { d: "M49 24h30v54H49z"; fill: other.a.paper; stroke: other.a.line; line: 2 }
            ArtPath { d: "M60 86h8"; stroke: other.a.paper; line: 3 }
            ArtPath { d: "M55 48a12 12 0 0 1 18 0"; stroke: FriendLook.full(FriendLook.amber); line: 3.2 }
            ArtPath { d: "M64 56h.1"; stroke: FriendLook.full(FriendLook.amber); line: 5.5 }
            ArtPath { d: "M94 36a24 24 0 0 1 0 34 M104 26a38 38 0 0 1 0 54"; stroke: FriendLook.hue(FriendLook.amber).ink; line: 3.4 }
            ArtPath { d: "M124 56h44v28h-44z"; fill: other.a.me; stroke: other.a.line; line: 2 }
            ArtPath { d: "M116 87h60"; stroke: other.a.line; line: 4.4 }
            ArtPath { d: "M132 66h20 M132 74h12"; stroke: other.a.paper; line: 3 }
        }
        Way {
            hue: FriendLook.blue
            title: qsTr("Tailscale"); text: qsTr("A network of your own for both computers. Each of you turns it on once, and you both join the same one.")
            link: page.openNetwork ? qsTr("Open Network") : ""
            onLinkClicked: page.networkWanted()
            ArtPath { d: "M60 30L132 30L132 78L60 78ZM60 30L132 78 M132 30L60 78"; stroke: other.a.thin; line: 2.6; dash: [2, 7] }
            ArtPath { d: "M36 18h48v24H36z"; fill: other.a.me; stroke: other.a.line; line: 2.2 }
            ArtPath { d: "M108 66h48v24h-48z"; fill: other.a.sam; stroke: other.a.line; line: 2.2 }
            ArtPath { d: "M120 30a12 12 0 1 0 24 0a12 12 0 1 0 -24 0z M48 78a12 12 0 1 0 24 0a12 12 0 1 0 -24 0z"; fill: other.a.paper; stroke: other.a.line; line: 2.2 }
            ArtPath { d: "M84 46L108 62"; stroke: FriendLook.samFill; line: 5 }
        }
    }
}
