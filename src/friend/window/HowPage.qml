import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// How two computers in two homes find each other, what the meeting point can
// know, and what happens if the way is blocked.
PageBody {
    id: page
    readonly property var a: FriendLook.art
    readonly property string who: Asked.friendName       // "" until somebody is at the door
    footless: true
    onEnterPressed: Asked.show("")

    RowLayout {
        Layout.fillWidth: true
        spacing: 16
        TwoLines { Layout.fillWidth: true; heading: true; title: qsTr("How the two of you meet"); titleSize: 22; titleWeight: Font.Bold; text: qsTr("Nothing of Zirah’s own stands in between."); textSize: 13; spacing: 2 }
        PushButton { text: qsTr("Back"); property string command: "back"; onClicked: Asked.show("") }
    }
    HeroCard {
        id: hero
        Layout.fillWidth: true
        Layout.preferredHeight: 338
        ArtBox {
            id: pic
            anchors.fill: parent
            vw: 1000; vh: 270
            readonly property color wire: FriendLook.samFill
            ArtPath { d: "M236 96C330 40 400 36 462 40 M764 96C670 40 600 36 538 40"; stroke: page.a.thin; line: 3; dash: [3, 9] }
            ArtPath { d: "M240 176H760"; stroke: pic.wire; line: 13 }
            ArtPath { d: "M262 176H738"; stroke: page.a.paper; line: 3; dash: [14, 12]; flat: true }
            Item {
                x: 500; y: 176
                ArtPath { d: "M-24 0a24 24 0 1 0 48 0a24 24 0 1 0 -48 0z"; fill: page.a.paper; stroke: pic.wire; line: 5 }
                ArtPath { d: "M-9 -2h18v12h-18z"; fill: pic.wire }
                ArtPath { d: "M-5 -2v-4a5 5 0 0 1 10 0v4"; stroke: pic.wire; line: 3.4; flat: true }
            }
            Item {
                x: 500; y: 10
                ArtPath { d: "M-30 62V22a30 18 0 0 1 60 0v40z"; fill: page.a.post; stroke: page.a.line; line: 2.4 }
                ArtPath { d: "M-18 32h36"; stroke: page.a.line; line: 6 }
                ArtPath { d: "M-5 62h10v20h-10z"; fill: page.a.line }
            }
            Repeater {
                model: [340, 622]
                delegate: Item {
                    id: letter
                    required property int modelData
                    x: modelData; y: 40
                    ArtPath { d: "M0 0h38v25H0z"; fill: page.a.paper; stroke: page.a.line; line: 2.2 }
                    ArtPath { d: "M0 0l19 14L38 0"; stroke: page.a.mark; line: 2.2 }
                }
            }
            Repeater {
                model: [{ at: 150, hue: FriendLook.meFill }, { at: 850, hue: FriendLook.samFill }]
                delegate: Item {
                    id: house
                    required property var modelData
                    x: modelData.at
                    ArtPath { d: "M-62 92L0 44l62 48v74H-62z"; fill: page.a.paper; stroke: page.a.line; line: 2.4 }
                    ArtPath { d: "M-76 96L0 36l76 60"; stroke: house.modelData.hue; line: 11 }
                    ArtPath { d: "M-32 100h64v40h-64z"; fill: house.modelData.hue; stroke: page.a.line; line: 2.4 }
                    ArtPath { d: "M-44 144h88v7h-88z"; fill: page.a.mark }
                    ArtPath { d: "M-20 113h28 M-20 124h18"; stroke: page.a.paper; line: 3.4 }
                }
            }
        }
        component Label: Text {
            horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
        }
        Label { width: 270 * pic.unit; x: pic.px(150) - width / 2; y: pic.height - 30 - height; text: qsTr("Your computer") }
        Label { width: 270 * pic.unit; x: pic.px(850) - width / 2; y: pic.height - 30 - height; text: page.who ? qsTr("%1’s computer").arg(page.who) : qsTr("Your friend’s computer") }
        Label { width: 220 * pic.unit; x: pic.px(500) - width / 2; y: pic.py(104); text: qsTr("The meeting point"); color: Theme.c.muted; font.pixelSize: Theme.fs(12.5); font.weight: Font.Normal }
        Label { width: 380 * pic.unit; x: pic.px(500) - width / 2; y: pic.py(223); text: qsTr("Your screen goes this way"); color: FriendLook.samInk; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
    }
    RowLayout {
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 14
        Repeater {
            model: [{ n: 1, hue: FriendLook.amber, title: qsTr("You’re introduced"), text: qsTr("A small public server passes on two sealed notes. Only the code opens them.") },
                    { n: 2, hue: FriendLook.teal, title: qsTr("Then it’s just you two"), text: page.who ? qsTr("The picture goes straight from your computer to %1’s, locked on the way.").arg(page.who) : qsTr("The picture goes straight from your computer to your friend’s, locked on the way.") },
                    { n: 3, hue: FriendLook.slate, title: qsTr("If the way is blocked"), text: qsTr("About one time in five, a network won’t allow it. Zirah says so and shows other ways: the same Wi-Fi, a phone’s hotspot or Tailscale.") }]
            delegate: PlainCard {
                id: card
                required property var modelData
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.preferredWidth: 100
                Layout.minimumHeight: words.implicitHeight + 41
                Rectangle {
                    x: 18; y: 18; width: 34; height: 34; radius: 17
                    color: FriendLook.full(card.modelData.hue)
                    Text { anchors.centerIn: parent; text: Say.number(card.modelData.n); color: FriendLook.onFill; font.family: Theme.t.font; font.pixelSize: 16; font.weight: Font.Bold }
                }
                TwoLines { id: words; x: 66; y: 23; width: parent.width - x - 14; spacing: 5; title: card.modelData.title; titleSize: 15; titleWeight: Font.Bold; text: card.modelData.text; textSize: 13 }
            }
        }
    }
    PlainCard {
        Layout.fillWidth: true
        implicitHeight: known.implicitHeight + 32
        Column {
            id: known
            x: 20; y: 15; width: parent.width - 40
            spacing: 12
            Text { width: parent.width; text: qsTr("What the meeting point can know"); wrapMode: Text.Wrap; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
            Flow {
                width: parent.width
                spacing: 10
                Repeater {
                    model: [{ yes: true, wide: 0.307, text: qsTr("Your two internet addresses, and when") },
                            { yes: true, wide: 0.307, text: Asked.number !== "" ? qsTr("The number %1, not the three pictures").arg(Say.digits(Asked.number)) : qsTr("The number, not the three pictures") },
                            { yes: false, wide: 0.15, text: qsTr("Your names") },
                            { yes: false, wide: 0.2, text: qsTr("What’s on your screen") }]
                    delegate: Row {
                        id: fact
                        required property var modelData
                        // as drawn, or as wide as its words
                        width: Math.max(implicitWidth, (known.width - 30) * modelData.wide)
                        spacing: 9
                        Accessible.role: Accessible.StaticText
                        Accessible.name: modelData.yes ? qsTr("It can know: %1").arg(modelData.text) : qsTr("It can’t know: %1").arg(modelData.text)
                        PathIcon { size: 16; lineWidth: 2.8; path: FriendLook.icons[fact.modelData.yes ? "check" : "cross"]; color: fact.modelData.yes ? FriendLook.warnInk : FriendLook.okInk; y: 1 }
                        Text { text: fact.modelData.text; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); Accessible.ignored: true }
                    }
                }
            }
        }
    }
}
