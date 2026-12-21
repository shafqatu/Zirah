import QtQuick
import Zirah.Ui

// The two of them at their table, a laptop each, and the cord between them:
// the person at this computer on the left, the friend on the right.
ArtBox {
    id: pic
    vw: 560; vh: 156
    low: true
    property bool going: false          // the pointer goes to and fro along the cord
    property bool cut: false            // the cord is grey
    property string sign: ""            // an icon in the middle instead of the pointer
    property color signHue: FriendLook.amber
    property bool turned: false         // seen from the other side: the friend on the left
    readonly property var a: FriendLook.art

    ArtPath { d: "M0 150h560v6H0z"; fill: pic.a.desk; stroke: pic.a.line; line: 1.5 }
    component Person: Item {
        id: person
        property color shirt
        property color skin
        property color hair
        property string cut
        ArtPath { d: "M-46 150c0-30 14-44 34-44s34 14 34 44z"; fill: person.shirt; stroke: pic.a.line; line: 2 }
        ArtPath { d: "M-35 80a23 23 0 1 0 46 0a23 23 0 1 0 -46 0z"; fill: person.skin; stroke: pic.a.line; line: 2 }
        ArtPath { d: person.cut; fill: person.hair; stroke: pic.a.line; line: 2 }
        ArtPath { d: "M30 98h66l-10 46H24z"; fill: pic.a.paper; stroke: pic.a.line; line: 2 }
        ArtPath { d: "M16 144h78v6H16z"; fill: pic.a.line }
    }
    component Me: Person {
        shirt: pic.a.me; skin: pic.a.skin; hair: pic.a.hair
        cut: "M-36 88c-6-34 10-44 26-43 18 1 26 12 24 30-8-2-16-8-19-15-5 9-16 14-25 15-1 6-3 10-6 13z"
    }
    component Friend: Person {
        shirt: pic.a.sam; skin: pic.a.skin2; hair: pic.a.hair2
        cut: "M-35 76c-3-18 8-31 23-31s27 11 23 29c-5-6-8-9-11-13-10 5-22 6-30 6-2 3-4 6-5 9z"
    }
    Item { x: 80; Me { visible: !pic.turned } Friend { visible: pic.turned } }
    Item { x: 480; transform: Scale { xScale: -1 } Friend { visible: !pic.turned } Me { visible: pic.turned } }
    ArtPath { d: "M172 112C215 56 345 56 388 112"; stroke: pic.cut ? pic.a.thin : pic.a.sam; line: 3.5; dash: [2, 10] }

    // The pointer, on the cord: 0.5 is the middle
    Item {
        id: hand
        visible: pic.sign === ""
        property real at: 0.5
        function along(p0, p1, p2, p3) { const t = at, u = 1 - t; return u * u * u * p0 + 3 * u * u * t * p1 + 3 * u * t * t * p2 + t * t * t * p3 }
        x: along(172, 215, 345, 388) - 18
        y: along(112, 56, 56, 112) - 24
        ArtPath { d: "M6 4v27l7-6.4 5 11.5 5.2-2.3-5-11.2H28z"; fill: pic.a.sam; stroke: pic.a.line; line: 2 }
        SequentialAnimation {
            running: pic.going && pic.visible && !Theme.reduceMotion && Theme.level !== "Basic"
            loops: 24               // (about a minute: every picture costs a repaint)
            NumberAnimation { target: hand; property: "at"; from: 0.04; to: 0.96; duration: 1300; easing.type: Easing.InOutSine }
            NumberAnimation { target: hand; property: "at"; from: 0.96; to: 0.04; duration: 1300; easing.type: Easing.InOutSine }
        }
    }
    // … or what stands in the way
    Item {
        visible: pic.sign !== ""
        x: 280; y: 72
        property bool upright: true
        ArtPath { d: "M-27 0a27 27 0 1 0 54 0a27 27 0 1 0 -54 0z"; fill: pic.a.paper; stroke: FriendLook.full(pic.signHue); line: 4 }
        ArtPath { x: -16.8; y: -16.8; scale: 1.4; transformOrigin: Item.TopLeft; d: pic.sign; stroke: FriendLook.mono ? FriendLook.ink : FriendLook.full(pic.signHue); line: 2.4 }
    }
}
