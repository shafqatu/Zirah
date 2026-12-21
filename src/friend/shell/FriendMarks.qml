import QtQuick
import QtQuick.Shapes
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// What the friend points at: their pointer with their name, rings, lines and
// notes, where they put them. On the screen only while there is something;
// clicks go through it. (Lines come and go: drawn again as they grow.)
Window {
    id: win
    property bool keepSides: true
    // (drawn where things are on the screen: never turned round)
    property bool upright: true
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: Screen.width; height: Screen.height
    readonly property bool something: FriendHelp.live && (FriendHelp.pointing || FriendHelp.marks.length > 0)
    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorBottom | Layer.AnchorLeft | Layer.AnchorRight, -1, Layer.KeyboardNone, "zirah-capture-hidden-friend-marks")
        Layer.setInputRect(win, -8, -8, 1, 1)
        presence.ready = true
    }
    Presence { id: presence; window: win; linger: 400; shown: win.something }

    Repeater {
        model: FriendHelp.marks.length
        delegate: Item {
            id: mark
            required property int index
            readonly property var m: FriendHelp.marks[index] ?? ({ kind: "" })
            ArtBox {
                id: ring
                visible: mark.m.kind === "ring"
                width: mark.m.w ?? 0; height: width * 72 / 240
                x: (mark.m.x ?? 0) - width / 2; y: (mark.m.y ?? 0) - height / 2
                vw: 240; vh: 72
                readonly property string scribble: "M30 14C90 2 200 2 226 26c18 22-50 40-116 40C50 66 4 56 8 34 12 18 60 8 132 9"
                ArtPath { visible: FriendLook.mono; d: ring.scribble; stroke: FriendLook.paper; line: 9 }
                ArtPath { d: ring.scribble; stroke: FriendLook.samFill; line: 4.5 }
            }
            Shape {
                visible: mark.m.kind === "line"
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: FriendLook.samFill; strokeWidth: 4; fillColor: "transparent"
                    capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                    PathPolyline {
                        path: {
                            if (mark.m.kind !== "line") return []
                            const p = mark.m.points ?? [], out = []
                            for (let i = 0; i + 1 < p.length; i += 2) out.push(Qt.point(p[i], p[i + 1]))
                            if (out.length === 1) out.push(Qt.point(p[0] + 0.5, p[1]))
                            return out
                        }
                    }
                }
            }
            NoteBubble {
                visible: mark.m.kind === "note"
                text: mark.m.text ?? ""
                x: Math.max(8, Math.min(win.width - width - 8, mark.m.x ?? 0))
                y: Math.max(8, Math.min(win.height - height - 8, mark.m.y ?? 0))
            }
        }
    }

    Item {
        visible: FriendHelp.pointing
        x: FriendHelp.pointer.x - 4; y: FriendHelp.pointer.y - 3
        ArtBox {
            width: 38; height: 44; vw: 26; vh: 30
            ArtPath { d: "M3 2v21l5.5-5 4 9 4-1.8-4-8.7H20z"; fill: FriendLook.samFill; stroke: FriendLook.mono ? FriendLook.paper : "#FFFFFF"; line: 1.8 }
        }
        Rectangle {
            x: 30; y: 26
            width: who.implicitWidth + 20; height: who.implicitHeight + 6
            radius: FriendLook.square ? 0 : 10
            color: FriendLook.samFill
            border.width: FriendLook.mono ? 1 : 0; border.color: FriendLook.paper
            Text {
                id: who
                anchors.centerIn: parent
                text: FriendHelp.name; textFormat: Text.PlainText
                color: FriendLook.onFill
                font.family: Theme.t.font; font.pixelSize: 13; font.weight: Font.Bold
            }
        }
    }
}
