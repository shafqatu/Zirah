import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// Someone rang or wrote first, a message popped up, or it's someone from the
// internet: this is how scams start. The stories they tell, the rules that
// always hold, and what to do if somebody is in already. No code is made, and
// there's no button on: only a quiet link to the slow way (SurePage), as a
// trickster on the phone says "press the button that says…".
PageBody {
    id: page
    readonly property var a: FriendLook.art
    readonly property color stopFill: FriendLook.mono ? FriendLook.ink : Theme.t.danger
    note: qsTr("No code was made.")
    onEnterPressed: Asked.close()

    HeroCard {
        id: hero
        Layout.fillWidth: true
        Layout.preferredHeight: Math.max(132, said.implicitHeight + 34)
        hue: FriendLook.red
        ArtBox {
            id: sign
            x: 24; anchors.verticalCenter: parent.verticalCenter
            width: 104; height: 88
            vw: 110; vh: 92
            ArtPath { d: "M38 4h34l24 24v34L72 86H38L14 62V28z"; fill: page.stopFill; stroke: FriendLook.mono ? FriendLook.ink : FriendLook.mix(page.stopFill, "#000000", 0.3); line: 3 }
            ArtPath { d: "M42 64V36a4 4 0 0 1 8 0v18 M50 34V26a4 4 0 0 1 8 0v26 M58 30a4 4 0 0 1 8 0v24 M66 38a4 4 0 0 1 8 0v20c0 10-8 18-18 18-7 0-12-3-15-9l-6-12a4 4 0 0 1 7-4l4 6"
                      fill: FriendLook.mono ? FriendLook.paper : "#FFFFFF"; stroke: FriendLook.mono ? FriendLook.paper : FriendLook.mix(page.stopFill, "#000000", 0.3); line: 2.4 }
        }
        TwoLines {
            id: said
            anchors { left: sign.right; leftMargin: 20; right: prof.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
            spacing: 6
            heading: true
            title: qsTr("Stop. This is how scams start."); titleSize: 30; titleWeight: Font.ExtraBold; titleColor: FriendLook.badInk
            text: qsTr("Put the phone down. Close the chat or the page. No code was made, and nobody can see your screen."); textSize: 14.5; textColor: Theme.c.text
        }
        Professor {
            id: prof
            anchors { right: parent.right; rightMargin: 22; bottom: parent.bottom; bottomMargin: -1 }
            width: Math.min(124, hero.height - 6); height: width
            move: "surprised"
        }
    }
    Text {
        Layout.fillWidth: true
        text: qsTr("The stories they tell"); textFormat: Text.PlainText; wrapMode: Text.Wrap
        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15.5); font.weight: Font.Bold
        Accessible.role: Accessible.Heading
    }
    GridLayout {
        Layout.fillWidth: true
        columns: 3; columnSpacing: 12; rowSpacing: 12
        Repeater {
            model: [{ d: FriendLook.icons.virus, hue: FriendLook.red, title: qsTr("“Your computer has a virus”"), text: qsTr("A call, or a page that won’t close.") },
                    { d: FriendLook.icons.bank, hue: FriendLook.blue, title: qsTr("“Your money isn’t safe”"), text: qsTr("“Move it to a safe account.”") },
                    { d: FriendLook.icons.badge, hue: FriendLook.slate, title: qsTr("“Police, tax or customs”"), text: qsTr("“Pay now, or you’ll be arrested.”") },
                    { d: FriendLook.icons.gift, hue: FriendLook.violet, title: qsTr("“A refund or a prize for you”"), text: qsTr("“Just log in, so we can send it.”") },
                    { d: FriendLook.icons.parcel, hue: FriendLook.amber, title: qsTr("“A parcel is waiting”"), text: qsTr("“Pay a small fee to deliver it.”") },
                    { d: FriendLook.icons.chart, hue: FriendLook.teal, title: qsTr("“Money, a job or love online”"), text: qsTr("“Let me show you how to invest.”") }]
            delegate: Rectangle {
                id: story
                required property var modelData
                Layout.fillWidth: true
                Layout.preferredWidth: 100
                implicitHeight: Math.max(62, tale.implicitHeight + 24)
                radius: FriendLook.cardR
                color: FriendLook.tile
                border.width: 1; border.color: FriendLook.tileBorder
                Accessible.role: Accessible.StaticText
                Accessible.name: modelData.title + " " + modelData.text
                IconBox { id: storyIcon; x: 13; anchors.verticalCenter: parent.verticalCenter; size: 40; path: story.modelData.d; hue: story.modelData.hue }
                TwoLines {
                    id: tale
                    anchors { left: storyIcon.right; leftMargin: 11; right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 2
                    title: story.modelData.title; titleSize: 13.5; titleWeight: Font.Bold
                    text: story.modelData.text; textSize: 12.5
                }
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 14
        PlainCard {
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.preferredWidth: 115
            implicitHeight: rules.implicitHeight + 32
            ColumnLayout {
                id: rules
                anchors { left: parent.left; leftMargin: 20; right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
                spacing: 12
                Text { Layout.fillWidth: true; text: qsTr("Rules that always hold"); wrapMode: Text.Wrap; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
                Repeater {
                    model: [{ ok: false, text: qsTr("<b>No real company, bank or police</b> will ever ring you to look at your screen.") },
                            { ok: false, text: qsTr("<b>Never give anyone</b> a password, a PIN, or a code sent to your phone.") },
                            { ok: true, text: qsTr("<b>Hang up, then ring back</b> on a number you already know: on your card, a letter, or their real website.") },
                            { ok: true, text: qsTr("<b>Take your time.</b> Only tricksters rush you, or tell you to keep it secret.") }]
                    delegate: RowLayout {
                        id: rule
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 11
                        Accessible.role: Accessible.StaticText
                        Accessible.name: modelData.text.replace(/<[^>]*>/g, "")
                        Rectangle {
                            Layout.preferredWidth: 24; Layout.preferredHeight: 24
                            Layout.alignment: Qt.AlignTop
                            radius: FriendLook.square ? 0 : 12
                            color: FriendLook.mono ? FriendLook.ink : rule.modelData.ok ? FriendLook.full(FriendLook.green) : FriendLook.full(FriendLook.red)
                            PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 3.2; path: rule.modelData.ok ? FriendLook.icons.check : FriendLook.icons.cross; color: FriendLook.onFill }
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.StyledText; wrapMode: Text.Wrap
                            text: rule.modelData.text
                            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5)
                            Accessible.ignored: true
                        }
                    }
                }
            }
        }
        PlainCard {
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.preferredWidth: 100
            implicitHeight: now.implicitHeight + 32
            ColumnLayout {
                id: now
                anchors { left: parent.left; leftMargin: 20; right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
                spacing: 12
                Text { Layout.fillWidth: true; text: qsTr("Is someone already in? Do this now"); wrapMode: Text.Wrap; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
                Repeater {
                    model: [{ d: FriendLook.icons.power, hue: FriendLook.red, title: qsTr("Turn the computer off"), text: qsTr("That cuts them off at once.") },
                            { d: FriendLook.icons.bank, hue: FriendLook.green, title: qsTr("Ring your bank"), text: qsTr("On the number on your card, not one they gave you.") },
                            { d: FriendLook.icons.key, hue: FriendLook.blue, title: qsTr("Change your passwords"), text: qsTr("From another computer or phone, mail first.") },
                            { d: FriendLook.icons.people, hue: FriendLook.amber, title: qsTr("Tell someone you trust"), text: qsTr("And report it to the police.") }]
                    delegate: RowLayout {
                        id: todo
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 12
                        IconBox { Layout.preferredWidth: 32; Layout.preferredHeight: 32; size: 32; path: todo.modelData.d; hue: todo.modelData.hue }
                        TwoLines { Layout.fillWidth: true; title: todo.modelData.title; titleSize: 13.5; text: todo.modelData.text; textSize: 12 }
                    }
                }
            }
        }
    }
    extra: [
        LinkText {
            text: qsTr("I rang them myself…"); property string command: "rangMyself"
            color: Theme.c.muted; font.pixelSize: Theme.fs(12); font.weight: Font.Normal
            onClicked: Asked.show("sure")
        }
    ]
    buttons: [
        PushButton { primary: true; text: qsTr("Close, and no code"); onClicked: Asked.close() }
    ]
}
