import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// How the virus check works: a checker that opens hostile files, in a room
// with nothing else in it.
PageBody {
    id: page
    readonly property var art: VirusLook.art
    PageHead { Layout.fillWidth: true; title: qsTr("A room with nothing else in it"); text: qsTr("The checker opens files that may be made to attack it. So it works in a sealed room.") }
    HeroCard {
        id: hero
        Layout.fillWidth: true
        Layout.preferredHeight: 372
        Layout.fillHeight: true
        Layout.minimumHeight: 372      // (its words under the picture need it; a short window scrolls the page)
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("Your file goes in to read, never to change. The answer that comes out is a name on the list, or nothing.")
        VirusArt {
            id: pic
            anchors.fill: parent
            anchors.leftMargin: 10; anchors.rightMargin: 10; anchors.topMargin: 14; anchors.bottomMargin: 18
            vw: 1000; vh: 340
            readonly property var a: page.art
            VirusPath { d: "M376 108h276v188H376z"; fill: pic.a.paper; stroke: pic.a.wall; line: 16 }
            // its three doors: the file's, the answer's, the list's
            Rectangle { x: 366; y: 181; width: 20; height: 30; color: pic.a.paper }
            Rectangle { x: 642; y: 181; width: 20; height: 30; color: pic.a.paper }
            Rectangle { x: 500; y: 98; width: 28; height: 20; color: pic.a.paper }
            VirusPath { d: "M468 196a46 46 0 1 0 92 0a46 46 0 1 0 -92 0z"; fill: pic.a.vSoft; stroke: pic.a.v; line: 9 }
            VirusPath { d: "M548 230l30 30"; stroke: pic.a.v; line: 13 }
            VirusPath { d: "M492 182h44 M492 196h30 M492 210h38"; stroke: pic.a.line; line: 5 }
            VirusPage { x: 112; y: 152; size: 1.35; foot: pic.a.f[0] }
            VirusPath { d: "M204 196H440 M424 184l16 12-16 12"; stroke: pic.a.v; line: 5 }
            VirusPath { d: "M600 196H776 M760 184l16 12-16 12"; stroke: pic.a.v; line: 5 }
            VirusPath { d: "M800 158h150v76h-96l-22 20v-20h-32z"; fill: pic.a.paper; stroke: pic.a.line; line: 2.6 }
            VirusPath { d: "M514 64v84 M502 134l12 16 12-16"; stroke: pic.a.line; line: 5 }
            VirusPath { d: "M478 12h72v52h-72z"; fill: pic.a.stick; stroke: pic.a.line; line: 2.6 }
            VirusPath { d: "M490 26h48 M490 38h48 M490 50h30"; stroke: VirusLook.mono ? pic.a.line : pic.a.paper; line: 4 }
            VirusPath { d: "M770 38H584"; stroke: pic.a.line; line: 3.6; dash: [0.8, 2.5] }
            VirusPath { d: "M588 26l-16 12 16 12"; stroke: pic.a.line; line: 3.6 }
            VirusPath { d: "M812 62a22 22 0 0 1 2-44 32 32 0 0 1 60-4 25 25 0 0 1 22 48z"; fill: pic.a.paper; stroke: pic.a.line; line: 2.6 }
            // no internet in there
            Item {
                x: 618; y: 128
                VirusPath { d: "M-17 0a17 17 0 1 0 34 0a17 17 0 1 0 -34 0z"; fill: pic.a.paper; stroke: pic.a.line; line: 2.2 }
                VirusPath { d: "M-12 0h24 M0 -12v24"; stroke: pic.a.line; line: 1.8 }
                VirusPath { d: "M-13 13L13 -13"; stroke: pic.a.no; line: 5 }
            }
        }
        component Label: Column {
            id: label
            property string title
            property string text
            property int align: Text.AlignHCenter
            width: 230
            spacing: 1
            Text { width: parent.width; horizontalAlignment: label.align; text: label.title; wrapMode: Text.Wrap; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
            Text { width: parent.width; horizontalAlignment: label.align; text: label.text; wrapMode: Text.Wrap; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        }
        Label { width: 190; x: pic.x + pic.px(144) - width / 2; y: pic.y + pic.py(250); title: qsTr("Your file"); text: qsTr("Handed in to read, never to change") }
        Label { width: 320; x: pic.x + pic.px(514) - width / 2; y: pic.y + pic.py(310); title: qsTr("The checker"); text: qsTr("No internet, none of your other files") }
        Label { width: Math.min(190, pic.px(466)); x: pic.x + pic.px(466) - width; y: pic.y + pic.py(18); align: Text.AlignRight; title: qsTr("The list"); text: qsTr("Fetched by another program") }
        Label { width: 200; x: pic.x + pic.px(855) - width / 2; y: pic.y + pic.py(72); title: qsTr("ClamAV’s server"); text: qsTr("The list is signed") }
        Label { width: 240; x: Math.min(hero.width - width - 6, pic.x + pic.px(875) - width / 2); y: pic.y + pic.py(262); title: qsTr("Its answer"); text: qsTr("A name on the list, or nothing") }
        Text { width: 150 * pic.unit - 12; x: pic.x + pic.px(806); y: pic.y + pic.py(196) - height / 2; horizontalAlignment: Text.AlignHCenter; text: qsTr("None known"); wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; color: VirusLook.vInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 14
        Repeater {
            model: [{ d: VirusLook.icons.hidden, hue: VirusLook.green, title: qsTr("Your files stay here"), text: qsTr("ClamAV’s server sees your internet address and which list you have. Nothing about your files.") },
                    { d: VirusLook.icons.clock, hue: VirusLook.violet, title: qsTr("Nothing in the background"), text: qsTr("It starts when you ask and ends when it’s done. The list is fetched before a check, at most once a day.") },
                    { d: VirusLook.icons.lock, hue: VirusLook.red, title: qsTr("If a file attacks it"), text: qsTr("It breaks into an empty room: no internet, no password, no other file.") }]
            delegate: PlainCard {
                id: card
                required property var modelData
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.preferredWidth: 100
                implicitHeight: words.implicitHeight + 34
                IconBox { id: box; x: 18; y: 17; size: 40; path: card.modelData.d; hue: card.modelData.hue }
                Column {
                    id: words
                    x: 72; y: 17; width: parent.width - 88
                    spacing: 5
                    Text { width: parent.width; text: card.modelData.title; wrapMode: Text.Wrap; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.Bold }
                    Text { width: parent.width; text: card.modelData.text; wrapMode: Text.Wrap; lineHeight: 1.2; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
                }
            }
        }
    }
    buttons: [ PushButton { height: 32; primary: true; text: qsTr("Done"); onClicked: Check.closeHow() } ]
}
