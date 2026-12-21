import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// A page that waits: the professor, one sentence, three dots that go by.
PageBody {
    id: page
    property string title: ""
    property string text: ""
    property string move: "waiting"
    property string sign: ""            // the two at their tables, with this between them
    property color signHue: FriendLook.teal
    property bool people: false
    Item { Layout.fillHeight: true }
    Professor {
        Layout.alignment: Qt.AlignHCenter
        Layout.preferredWidth: size; Layout.preferredHeight: size
        readonly property int size: Math.max(90, Math.min(page.people ? 190 : 230, page.room * 0.4))
        move: page.move; loop: true
    }
    TwoLines {
        Layout.alignment: Qt.AlignHCenter
        Layout.maximumWidth: 620
        Layout.fillWidth: true
        heading: true
        spacing: 6
        centered: true
        title: page.title; titleSize: 24; titleWeight: Font.Bold; titleColor: FriendLook.samInk
        text: page.text; textSize: 13.5
    }
    Row {
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: 2
        spacing: 9
        Accessible.ignored: true
        Repeater {
            model: 3
            delegate: Rectangle {
                id: dot
                required property int index
                width: 9; height: 9; radius: FriendLook.square ? 0 : 4.5
                color: FriendLook.samFill
                opacity: beat.at === index ? 1 : 0.28
            }
        }
        Timer {
            id: beat
            property int at: 0
            interval: 450; repeat: true
            running: page.visible && !Theme.reduceMotion
            onTriggered: at = (at + 1) % 3
        }
    }
    PeopleArt {
        visible: page.people
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: 4
        Layout.preferredWidth: 540; Layout.preferredHeight: 150
        Layout.minimumHeight: 100
        turned: true
        sign: page.sign; signHue: page.signHue
        going: page.sign === ""
    }
    Item { Layout.fillHeight: true }
}
