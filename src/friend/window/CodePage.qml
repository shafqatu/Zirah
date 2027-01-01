import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// The code, to be read out: a number and three pictures, and how long it
// still lives.
PageBody {
    id: page
    spacing: 16
    note: qsTr("Nobody can see anything yet.")
    link: qsTr("How the two of you meet")
    onLinkClicked: Asked.show("how")

    RowLayout {
        Layout.fillWidth: true
        spacing: 18
        Professor { Layout.preferredWidth: 108; Layout.preferredHeight: 108; move: "waiting"; loop: true }
        TwoLines { Layout.fillWidth: true; heading: true; spacing: 3; title: qsTr("Read this to your friend"); titleSize: 24; titleWeight: Font.Bold; text: qsTr("I’ll wait here until they’ve typed it."); textSize: 13.5 }
        TimeRing { Layout.preferredWidth: 92; Layout.preferredHeight: 92; stays: Asked.left; total: Asked.total }
    }
    // Made by itself: the last one was tried wrongly
    Rectangle {
        id: renewed
        visible: Asked.renewed
        Layout.fillWidth: true
        implicitHeight: renewedRow.implicitHeight + 22
        radius: FriendLook.cardR
        readonly property var h: FriendLook.hue(FriendLook.red)
        color: h.wash
        border.width: 1; border.color: h.line
        RowLayout {
            id: renewedRow
            x: 16; width: parent.width - 32
            anchors.verticalCenter: parent.verticalCenter
            spacing: 13
            PathIcon { size: 20; lineWidth: 2.2; path: FriendLook.icons.refresh; color: renewed.h.ink; Layout.preferredWidth: 20; Layout.preferredHeight: 20 }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Someone tried a wrong code, so here’s a new one.")
                color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 14
        CodeTile { Layout.fillWidth: true; Layout.preferredWidth: 100; Layout.preferredHeight: tiles; number: Asked.number; readonly property real tiles: Math.max(200, Math.min(300, page.room - 108 - 32 - (near.visible ? near.implicitHeight + 16 : 0) - (renewed.visible ? renewed.implicitHeight + 16 : 0) - ways.implicitHeight)) ; id: first }
        Repeater {
            model: Asked.pictures
            delegate: CodeTile { required property string modelData; Layout.fillWidth: true; Layout.preferredWidth: 100; Layout.preferredHeight: first.tiles; picture: modelData }
        }
    }
    // Only on this network: said, and why
    Rectangle {
        id: near
        visible: !Asked.far
        Layout.fillWidth: true
        implicitHeight: nearRow.implicitHeight + 22
        radius: FriendLook.cardR
        color: FriendLook.warnSoft
        border.width: 1; border.color: FriendLook.warnLine
        RowLayout {
            id: nearRow
            x: 16; width: parent.width - 32
            anchors.verticalCenter: parent.verticalCenter
            spacing: 13
            PathIcon { size: 20; lineWidth: 2.2; path: FriendLook.icons.home; color: FriendLook.warnInk; Layout.preferredWidth: 20; Layout.preferredHeight: 20 }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: Asked.farWhy === "off" ? qsTr("This code works on the same network only: help between two homes is turned off in Control Panel › Remote access.")
                                             : qsTr("The meeting point isn’t available just now, so this code works on the same network only.")
                color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
            LinkText { visible: Asked.farWhy === "off"; text: qsTr("Open Remote access"); property string command: "openSharing"; onClicked: Asked.openSharing() }
        }
    }
    RowLayout {
        id: ways
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 14
        Repeater {
            model: [{ d: FriendLook.icons.phone, hue: FriendLook.teal, title: qsTr("Read it out"), text: qsTr("On the phone, or across the table. Four things to say.") },
                    { d: FriendLook.icons.display, hue: FriendLook.blue, title: qsTr("Your friend opens “Help a friend”"), text: Asked.site !== "" ? qsTr("On Zirah, or in any browser: %1").arg(Asked.site) : qsTr("On Zirah 0.9.3 or later.") },
                    { d: FriendLook.icons.lock, hue: FriendLook.amber, title: qsTr("For one person, once"), text: qsTr("One wrong try and this code is dead. You just make a new one.") }]
            delegate: PlainCard {
                id: way
                required property var modelData
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.preferredWidth: 100
                Layout.minimumHeight: implicitHeight
                implicitHeight: Math.max(88, words.implicitHeight + 32)
                IconBox { x: 16; y: 16; size: 38; path: way.modelData.d; hue: way.modelData.hue }
                TwoLines { id: words; x: 67; y: 16; width: parent.width - x - 14; spacing: 3; title: way.modelData.title; text: way.modelData.text }
            }
        }
    }
    buttons: [
        PushButton { text: qsTr("New code"); property string command: "newCode"; onClicked: Asked.newCode() },
        PushButton { text: qsTr("Copy as words"); property string command: "copyWords"; onClicked: Asked.copyWords() },
        PushButton { visible: Asked.site !== ""; text: qsTr("Copy a link"); property string command: "copyLink"; onClicked: Asked.copyLink() },
        PushButton { text: qsTr("Cancel"); property string command: "cancel"; onClicked: Asked.cancel() }
    ]
}
