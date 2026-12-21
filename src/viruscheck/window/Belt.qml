import QtQuick
import Zirah.Ui

// Files go along under the lens, where their pattern is compared with the list's.
HeroCard {
    id: hero
    property string middle: ""         // what's happening under the lens
    property bool moving: false
    property bool over: false           // everything has been looked into: nothing waits on the left
    readonly property bool single: Check.what.kind === "file"
    readonly property var art: VirusLook.art
    Accessible.role: Accessible.Graphic
    Accessible.name: hero.middle
    VirusArt {
        id: pic
        anchors.fill: parent
        anchors.leftMargin: 10; anchors.rightMargin: 10; anchors.topMargin: 18; anchors.bottomMargin: 36
        vw: 1000; vh: 262
        // ---- the belt ----
        property int step: 0
        property real shift: 0             // 0…1 of the way to the next place
        readonly property bool smooth: !Theme.reduceMotion && Theme.level !== "Basic"
        Timer {
            interval: 1500; repeat: true; running: hero.moving
            onTriggered: { if (pic.smooth) glide.restart(); else pic.step += 1 }
        }
        NumberAnimation { id: glide; target: pic; property: "shift"; from: 0; to: 1; duration: 620; easing.type: Easing.InOutCubic; onFinished: { pic.shift = 0; pic.step += 1 } }
        VirusPath { d: "M166 204H968"; stroke: hero.art.line; line: 5 }
        Repeater {
            model: [190, 260, 330, 400, 690, 760, 830, 900]
            delegate: Rectangle { required property int modelData; x: modelData - 6.5; y: 209.5; width: 13; height: 13; radius: 6.5; color: hero.art.line }
        }
        Repeater {
            // four on the way in (the first behind the stick), five on the way out (the first behind the lens)
            model: [128, 196, 264, 332, 596, 664, 732, 800, 868]
            delegate: VirusPage {
                required property int modelData
                required property int index
                readonly property bool last: index === 3 || index === 8
                readonly property bool first: index === 0 || index === 4
                x: modelData + pic.shift * 68; y: 134
                foot: hero.art.f[(index * 3 - pic.step * 3 + 400000) % 4]
                visible: opacity > 0.01
                opacity: hero.single ? 0 : hero.over && index < 4 ? 0 : last ? 1 - pic.shift : first ? pic.shift : 1
            }
        }
        // One file by itself: it waits on the left, and has come out on the right when it's done
        VirusPage { visible: hero.single; x: hero.over ? 766 : 196; y: 134; foot: hero.art.f[0] }
        // What's checked: a stick or a folder
        Item {
            x: 28; y: 96
            visible: !hero.single
            Item {
                visible: Check.what.kind === "drive"
                VirusPath { d: "M0 12a12 12 0 0 1 12-12h92v72H12A12 12 0 0 1 0 60z"; fill: hero.art.stick; stroke: hero.art.line; line: 2.6 }
                VirusPath { d: "M104 12h34v48h-34z"; fill: hero.art.metal; stroke: hero.art.line; line: 2.6 }
                VirusPath { d: "M114 23h12v9h-12z M114 40h12v9h-12z"; fill: hero.art.line }
                VirusPath { d: "M14.5 36a5.5 5.5 0 1 0 11 0a5.5 5.5 0 1 0 -11 0z"; fill: hero.art.paper; stroke: hero.art.line; line: 2 }
            }
            Item {
                visible: Check.what.kind !== "drive"
                VirusPath { d: "M6 4h40l12 14h66a6 6 0 0 1 6 6v68a6 6 0 0 1-6 6H6a6 6 0 0 1-6-6V10a6 6 0 0 1 6-6z"; fill: hero.art.stick; stroke: hero.art.line; line: 2.6 }
                VirusPath { d: "M0 34h130"; stroke: hero.art.line; line: 2.2; opacity: 0.5 }
            }
        }
        // The lens, and the patterns under it: the file's, and one of the list's
        VirusPath { d: "M566 172l54 54"; stroke: hero.art.line; line: 22 }
        VirusPath { d: "M566 172l54 54"; stroke: hero.art.v; line: 15 }
        VirusPath { d: "M408 106a92 92 0 1 0 184 0a92 92 0 1 0 -184 0z"; fill: hero.art.paper; stroke: hero.art.line; line: 3 }
        VirusPath { d: "M414 106a86 86 0 1 0 172 0a86 86 0 1 0 -172 0z"; fill: hero.art.vSoft; stroke: hero.art.v; line: 9 }
        Repeater {
            model: [[-46, 46, 26], [-58, 18, 36], [-62, 40, 30], [-52, 8, 48], [-34, 34, 22]]
            delegate: Item {
                id: bars
                required property var modelData
                required property int index
                readonly property var w: [[0, 0], [8, -10], [-6, 6], [4, -4]][(pic.step + index) % 4]
                readonly property real x0: 500 + modelData[0]
                readonly property real gap: modelData[1] + w[0] + 4
                y: 62 + index * 22 - 3.5
                Rectangle { x: bars.x0 - 3.5; width: Math.max(7, bars.gap * 0.62 + 7); height: 7; radius: 3.5; color: hero.art.line }
                Rectangle { x: bars.x0 + bars.gap - 3.5; width: bars.modelData[2] + bars.w[1] + 7; height: 7; radius: 3.5; color: VirusLook.mono ? hero.art.line : hero.art.v }
            }
        }
    }
    Text { x: Math.max(16, pic.px(28) + 10); width: hero.width * 0.22; anchors.bottom: parent.bottom; anchors.bottomMargin: 15; text: Check.what.name || ""; textFormat: Text.PlainText; elide: Text.ElideMiddle; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
    Text { anchors.horizontalCenter: parent.horizontalCenter; width: hero.width * 0.5; horizontalAlignment: Text.AlignHCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 15; text: hero.middle; elide: Text.ElideRight; color: VirusLook.vInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
    Text { anchors.right: parent.right; anchors.rightMargin: Math.max(16, hero.width - pic.px(968) - 10); width: hero.width * 0.2; horizontalAlignment: Text.AlignRight; anchors.bottom: parent.bottom; anchors.bottomMargin: 15; text: qsTr("Looked into"); elide: Text.ElideRight; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
}
