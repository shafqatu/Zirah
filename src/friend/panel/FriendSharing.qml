import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// Control Panel › Sharing › Help from a friend: get and give help, the switch
// for help between two homes, where the two computers meet, the name the
// friend reads, and the way to the visits.
Card {
    id: card
    property var host
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    property string changing: ""            // meeting | finder | name: its field is open
    property string problem: ""
    padding: 16
    spacing: 12
    function change(what, value) { problem = ""; changing = what; field.text = value; field.input.forceActiveFocus(); field.input.selectAll() }
    function keep() {
        problem = changing === "meeting" ? FriendVisits.setMeeting(field.text) : changing === "finder" ? FriendVisits.setFinder(field.text) : FriendVisits.setName(field.text)
        if (problem === "") changing = ""
    }
    Connections {
        target: FriendVisits
        enabled: card.visible
        function onSaid(problem) { if (problem !== "" && card.host) card.host.toast(problem) }
    }

    component Words: Text {
        textFormat: Text.PlainText
        color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12)
        wrapMode: Text.Wrap
    }
    component Line: Item {
        id: row
        property string label
        property string value
        property string hint
        property string action: qsTr("Change")
        signal act()
        width: parent ? parent.width : 0
        height: words.implicitHeight + 16
        Rectangle { width: parent.width; height: 1; color: card.c.divider }
        Words { id: name; y: 9; width: 106; text: row.label; color: card.c.muted }
        Column {
            id: words
            x: 116; y: 8; width: parent.width - 116 - link.implicitWidth - 12
            spacing: 2
            Words { width: parent.width; text: row.value; wrapMode: Text.WrapAtWordBoundaryOrAnywhere; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
            Words { visible: row.hint !== ""; width: parent.width; text: row.hint; color: card.c.muted; font.pixelSize: Theme.fs(11.5) }
        }
        Words {
            id: link
            anchors.right: parent.right; y: 9
            text: row.action; wrapMode: Text.NoWrap
            color: FriendLook.accent; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
            font.underline: linkMouse.containsMouse || activeFocus || card.c.mono
            activeFocusOnTab: true
            Accessible.role: Accessible.Button; Accessible.name: text + ", " + row.label
            Accessible.onPressAction: row.act()
            Keys.onReturnPressed: row.act()
            Keys.onSpacePressed: row.act()
            MouseArea { id: linkMouse; anchors.fill: parent; anchors.margins: -5; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: row.act() }
        }
    }

    Item {
        width: parent.width; height: Math.max(40, headWords.implicitHeight)
        Rectangle {
            id: mark
            width: 40; height: 40; radius: FriendLook.square ? 0 : 10
            color: FriendLook.hue(FriendLook.teal).soft
            border.width: FriendLook.mono ? 1 : 0; border.color: FriendLook.ink
            PathIcon { anchors.centerIn: parent; size: 22; color: FriendLook.samInk; path: "M8 5a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M2.5 19c0-3.3 2.4-5.5 5.5-5.5 1.2 0 2.3.3 3.2.9 M13 8l8 3.2-3.6 1.2L16.2 16z" }
        }
        Column {
            id: headWords
            anchors { left: mark.right; leftMargin: 14; right: buttons.left; rightMargin: 14 }
            spacing: 2
            Words { width: parent.width; text: qsTr("Help from a friend"); font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
            Words { width: parent.width; text: qsTr("Someone you know sees this screen and points at it, with a code for one time. Nothing is on until you ask for help."); color: card.c.muted }
        }
        Row {
            id: buttons
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 8
            PushButton { text: qsTr("Help a friend…"); fontSize: 12; onClicked: FriendVisits.giveHelp() }
            PushButton { text: qsTr("Get help…"); fontSize: 12; onClicked: FriendVisits.getHelp() }
        }
    }
    Column {
        x: 54; width: parent.width - 54
        Item {
            width: parent.width; height: Math.max(38, apartWords.implicitHeight + 18)
            Rectangle { width: parent.width; height: 1; color: card.c.divider }
            Column {
                id: apartWords
                y: 9; width: parent.width - apart.width - 14
                spacing: 2
                Words { width: parent.width; text: qsTr("Help between two homes"); font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                Words {
                    width: parent.width; font.pixelSize: Theme.fs(11.5); color: card.c.muted
                    text: FriendVisits.apart ? qsTr("The two computers find each other at a meeting point on the internet, then talk straight to each other. The meeting point sees both internet addresses and a few sealed notes, never your screen.")
                                             : qsTr("Off: help works only when both computers are on the same network, such as your Wi-Fi at home. Nothing goes to a meeting point.")
                }
            }
            Toggle { id: apart; anchors.right: parent.right; y: 12; name: qsTr("Help between two homes"); checked: FriendVisits.apart; onToggled: (on) => FriendVisits.setApart(on) }
        }
        Line {
            visible: FriendVisits.apart
            label: qsTr("Meeting point"); value: FriendVisits.meeting
            hint: FriendVisits.ownMeeting ? qsTr("Both of you need the same one.") : qsTr("The public one of Magic Wormhole, a free program for sending files. Both of you need the same one.")
            onAct: card.change("meeting", FriendVisits.meeting)
        }
        Line {
            visible: FriendVisits.apart
            label: qsTr("Finder"); value: FriendVisits.finder
            hint: qsTr("Tells a computer its own address on the internet, and learns nothing else.")
            onAct: card.change("finder", FriendVisits.finder)
        }
        Line {
            label: qsTr("Your name"); value: FriendVisits.name
            hint: qsTr("What the other person reads.")
            onAct: card.change("name", FriendVisits.name)
        }
        Line {
            label: qsTr("Visits"); action: qsTr("See all")
            value: FriendVisits.visits.length === 0 ? qsTr("Nobody in the last 30 days") : FriendVisits.visits.length === 1 ? qsTr("1 in the last 30 days") : qsTr("%n in the last 30 days", "", FriendVisits.visits.length)
            onAct: card.host.open("security/visits")
        }
        // The field, under the rows
        Column {
            visible: card.changing !== ""
            width: parent.width
            spacing: 8
            Item { width: 1; height: 2 }
            Words {
                width: parent.width; font.weight: Font.DemiBold
                text: card.changing === "meeting" ? qsTr("The meeting point’s address") : card.changing === "finder" ? qsTr("The finder’s address") : qsTr("Your name")
            }
            Field {
                id: field
                width: parent.width; mono: card.changing !== "name"
                name: card.changing === "meeting" ? qsTr("The meeting point’s address") : card.changing === "finder" ? qsTr("The finder’s address") : qsTr("Your name")
                onAccepted: card.keep()
                Keys.onEscapePressed: card.changing = ""
            }
            Words { visible: card.problem !== ""; width: parent.width; text: card.problem; color: card.c.warn }
            Row {
                spacing: 8
                PushButton { text: qsTr("Save"); primary: true; fontSize: 12; onClicked: card.keep() }
                PushButton { text: qsTr("Cancel"); fontSize: 12; onClicked: card.changing = "" }
                PushButton {
                    visible: card.changing === "meeting" ? FriendVisits.ownMeeting : card.changing === "finder" && FriendVisits.ownFinder
                    text: qsTr("Zirah’s own again"); fontSize: 12
                    onClicked: { field.text = ""; card.keep() }
                }
            }
        }
    }
}
