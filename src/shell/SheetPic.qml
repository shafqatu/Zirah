import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// What a key of the shortcut sheet does, as a small picture: an app's icon, the
// professor, a screen with the part a window takes ("pic:left"), or a line icon.
//   SheetPic { what: "app:org.zirah.Files"; px: 25 }
Item {
    id: pic
    property string what: ""
    property int px: 25
    property color ink: Theme.t.sText
    property color fill: Theme.t.accent
    readonly property string kind: what.startsWith("app:") ? "app" : what === "face" ? "face" : what.startsWith("pic:") ? (screens[what.slice(4)] !== undefined ? "screen" : "line") : ""
    readonly property string name: what.slice(4)
    readonly property bool still: Theme.t.style === "mono"
    implicitWidth: kind === "screen" ? Math.round(px * 1.2) : px
    implicitHeight: px

    // In a 30 × 22 box: [a frame around it?, filled parts [x, y, w, h], lines]
    readonly property var screens: ({
        left: [1, [[3.5, 3.5, 10.5, 15]], ""], right: [1, [[16, 3.5, 10.5, 15]], ""],
        fill: [1, [[3.5, 3.5, 23, 15]], ""], back: [1, [[8, 6.5, 14, 9]], ""],
        arrange: [1, [[3.5, 3.5, 14.5, 15], [19.5, 3.5, 7, 15]], ""],
        tl: [1, [[3.5, 3.5, 10.5, 6.5]], ""], tr: [1, [[16, 3.5, 10.5, 6.5]], ""],
        bl: [1, [[3.5, 12, 10.5, 6.5]], ""], br: [1, [[16, 12, 10.5, 6.5]], ""],
        max: [1, [[1.5, 1.5, 27, 4.5]], "M1 6.5h28"], min: [1, [[9, 15.5, 12, 3]], "M15 4.5v7M12 9l3 3l3 -3"],
        full: [1, [], "M5 8.5V5h4M21 5h4v3.5M25 13.5V17h-4M9 17H5v-3.5"],
        windows: [0, [[2, 2, 12, 8], [16, 2, 12, 8], [2, 12, 12, 8], [16, 12, 12, 8]], ""],
        desktops: [0, [[11, 5, 8, 12]], "M2 6h6a1 1 0 0 1 1 1v8a1 1 0 0 1 -1 1h-6a1 1 0 0 1 -1 -1v-8a1 1 0 0 1 1 -1zM22 6h6a1 1 0 0 1 1 1v8a1 1 0 0 1 -1 1h-6a1 1 0 0 1 -1 -1v-8a1 1 0 0 1 1 -1z"],
        bare: [1, [[8, 16, 14, 2.5]], ""],
        next: [0, [[18, 5, 11, 12]], "M2 5h9a1 1 0 0 1 1 1v10a1 1 0 0 1 -1 1h-9a1 1 0 0 1 -1 -1v-10a1 1 0 0 1 1 -1zM13.5 11h3"],
        prev: [0, [[1, 5, 11, 12]], "M19 5h9a1 1 0 0 1 1 1v10a1 1 0 0 1 -1 1h-9a1 1 0 0 1 -1 -1v-10a1 1 0 0 1 1 -1zM13.5 11h3"],
        take: [0, [[2, 5.5, 10, 11]], "M14 11h13M23 7l4 4l-4 4"], takeback: [0, [[18, 5.5, 10, 11]], "M16 11H3M7 7l-4 4l4 4"],
        close: [1, [], "M11 7l8 8M19 7l-8 8"], top: [1, [[5, 9, 14, 9]], "M22 4v6M19.5 4h5M20 10h4M22 10v4"]
    })
    readonly property var lines: ({
        find: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 0 0 0 -13M15.5 15.5L20 20",
        lock: "M6 11h12v9H6zM8.5 11V8a3.5 3.5 0 0 1 7 0v3M12 14.5v2", clip: "M8 5H5v16h14V5h-3M8 3h8v4H8zM8.5 12h7M8.5 16h5",
        smile: "M12 3a9 9 0 1 0 0 18a9 9 0 0 0 0 -18M8.5 14.5a4.5 4.5 0 0 0 7 0M9 9.5v.01M15 9.5v.01",
        widgets: "M4 4h7v7H4zM13 4h7v7h-7zM4 13h7v7H4zM16.5 13v7M13 16.5h7",
        pick: "M13.5 6.5l4 4M11.5 8.5l4 4L8 20H4v-4zM14.5 5.5a2.8 2.8 0 0 1 4 4l-2 2l-4 -4z",
        invert: "M12 3a9 9 0 1 0 0 18a9 9 0 0 0 0 -18M12 3v18M12 7h6.5M12 11h8.5M12 15h8M12 19h4",
        ear: "M4 9.5v5h3.5L12 18.5v-13L7.5 9.5zM16 8h5M16 12h5M16 16h3",
        record: "M12 3a9 9 0 1 0 0 18a9 9 0 0 0 0 -18M12 8.5a3.5 3.5 0 1 0 0 7a3.5 3.5 0 0 0 0 -7",
        mic: "M9 6a3 3 0 0 1 6 0v5a3 3 0 0 1 -6 0zM6 11a6 6 0 0 0 12 0M12 17v3.5",
        speak: "M4 9.5v5h3.5L12 18.5v-13L7.5 9.5zM15.5 9a4 4 0 0 1 0 6M18.5 6.5a7.5 7.5 0 0 1 0 11", stay: "M9 4h6M10 4v6l-3 4h10l-3 -4V4M12 14v6"
    })

    Loader {
        anchors.centerIn: parent
        active: pic.kind !== ""
        sourceComponent: pic.kind === "app" ? app : pic.kind === "face" ? face : pic.kind === "screen" ? small : line
    }
    Component { id: app; AppIcon { appId: pic.name; size: pic.px } }
    Component {
        id: face
        Image {
            width: pic.px; height: pic.px
            source: "file:///usr/share/zirah/professor/face-" + (pic.still ? "pen" : "ink") + ".webp"
            sourceSize: Qt.size(pic.px * 2, pic.px * 2)
            smooth: true; mipmap: true
        }
    }
    Component { id: line; PathIcon { path: pic.lines[pic.name] || ""; color: pic.ink; size: Math.round(pic.px * 0.86); lineWidth: 1.8 } }
    Component {
        id: small
        Item {
            id: box
            readonly property var d: pic.screens[pic.name] || [0, [], ""]   // empty while the picture changes
            readonly property real k: width / 30
            width: Math.round(pic.px * 1.2); height: Math.round(width * 22 / 30)
            Rectangle {
                visible: box.d[0] === 1
                x: Math.round(box.k); y: x
                width: box.width - 2 * x; height: box.height - 2 * x
                radius: Theme.t.popRadius === 0 ? 0 : 2
                color: "transparent"
                border.width: Math.max(1, Math.round(1.5 * box.k)); border.color: pic.ink
            }
            Repeater {
                model: box.d[1]
                Rectangle {
                    required property var modelData
                    x: modelData[0] * box.k; y: modelData[1] * box.k
                    width: modelData[2] * box.k; height: modelData[3] * box.k
                    radius: Theme.t.popRadius === 0 ? 0 : box.k
                    color: pic.fill
                }
            }
            Shape {
                preferredRendererType: Shape.CurveRenderer
                anchors.fill: parent
                visible: box.d[2] !== ""
                ShapePath {
                    strokeColor: pic.ink; strokeWidth: 1.5 * box.k; fillColor: "transparent"
                    capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                    scale: Qt.size(box.k, box.k)
                    PathSvg { path: box.d[2] }
                }
            }
        }
    }
}
