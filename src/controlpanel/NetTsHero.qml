import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "PqTs.js" as P

// Tailscale's hero (the board "Tailscale", steps "Your tailnet" and "Exit
// node"): this computer in the middle of its tailnet, up to four of its other
// devices around it (offline ones dashed and faint; the exit node's line
// lit), and beside it what's on in words, at a glance, with its main button.
// Before Tailscale is set up the devices are only sketched.
PageHero {
    id: th
    property var ts: NetExtras.tailscale || ({})
    property string eyebrow
    property string title
    property string sub
    property var chips: []                    // [{icon, text}]
    property string button: ""
    property bool buttonPrimary: false
    property bool buttonEnabled: true
    property bool sketch: false               // not signed in: the devices drawn faintly, as examples
    property bool dim: false                  // signed in but not connected: the devices drawn faintly, joined by dashes
    signal act()
    readonly property var dk: Paint.deep(hue, t, c)
    readonly property var peers: ts.peers || []
    readonly property string exitId: ts.exitNode || ""
    // The four drawn: the exit node first, then the ones online and in use, then the rest
    readonly property var shown: {
        if (sketch) return [{ name: qsTr("your server"), os: "linux", online: true, id: "a" }, { name: qsTr("a laptop"), os: "windows", online: true, id: "b" },
                            { name: qsTr("your phone"), os: "android", online: true, id: "c" }, { name: qsTr("and more"), os: "linux", online: false, id: "d" }]
        const rank = (p) => (p.id === exitId ? 0 : p.online && p.active ? 1 : p.online ? 2 : 3)
        return peers.slice().sort((a, b) => rank(a) - rank(b) || String(a.name).localeCompare(String(b.name))).slice(0, 4)
    }
    hue: "#0F766E"
    deep: true
    padding: 16

    // One link: solid to a device online, dashed to one offline (or sketched), lit to the exit node
    component MeshLink: ShapePath {
        id: ml
        property int index
        readonly property var p: th.shown[index] || null
        readonly property var spot: mesh.spots[index]
        readonly property real dx: spot[0] - mesh.cx
        readonly property real dy: spot[1] - mesh.cy
        readonly property real len: Math.max(1, Math.hypot(dx, dy))
        readonly property bool hot: p !== null && p.id === th.exitId && th.exitId !== ""
        readonly property bool dashed: th.sketch || th.dim || (p !== null && !p.online)
        strokeColor: p === null ? "transparent" : hot ? mesh.hot : dashed ? mesh.off : mesh.line
        strokeWidth: hot ? 2.6 : 1.6
        fillColor: "transparent"
        strokeStyle: dashed ? ShapePath.DashLine : ShapePath.SolidLine
        dashPattern: [2, 3]
        capStyle: ShapePath.FlatCap
        startX: mesh.cx + dx * 31 / len; startY: mesh.cy + dy * 31 / len
        PathLine { x: ml.spot[0] - ml.dx * 23 / ml.len; y: ml.spot[1] - ml.dy * 23 / ml.len }
    }
    component Dot: Item {
        id: dot
        property string icon
        property string label
        property bool main: false
        property bool faint: false
        property bool hot: false
        property real size: main ? 50 : 36
        width: size; height: size
        opacity: faint ? (th.sketch ? 0.4 : 0.5) : 1
        Rectangle {
            anchors.fill: parent
            radius: th.c.square ? 0 : width / 2
            color: th.c.mono ? th.dk.a : dot.main ? Paint.alpha("#FFFFFF", 0.24) : dot.hot ? Paint.alpha("#A7F3D0", 0.22) : Paint.alpha("#FFFFFF", 0.12)
            border.width: dot.main ? 2 : dot.hot ? 2 : 1
            border.color: th.c.mono ? th.dk.text : dot.main ? Paint.alpha("#FFFFFF", 0.85) : dot.hot ? "#A7F3D0" : Paint.alpha("#FFFFFF", 0.35)
            PathIcon { anchors.centerIn: parent; size: dot.main ? 24 : 17; lineWidth: 2; color: th.dk.text; path: dot.icon }
        }
        Text {
            x: (parent.width - width) / 2; y: parent.height + 3
            width: 110; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
            text: dot.label; color: th.dk.text; lineHeight: 0.95
            font.family: th.t.font; font.pixelSize: Theme.fs(dot.main ? 11 : 10.5); font.weight: Font.DemiBold
        }
    }

    Row {
        width: parent.width
        spacing: 18
        // ---- The tailnet, drawn ----
        Item {
            id: mesh
            width: 300; height: 150
            readonly property var spots: [[44, 22], [256, 22], [44, 112], [256, 112]]
            readonly property real cx: 150
            readonly property real cy: 66
            readonly property color line: th.c.mono ? th.dk.text : Paint.alpha("#FFFFFF", 0.55)
            readonly property color hot: th.c.mono ? th.dk.text : "#A7F3D0"
            readonly property color off: th.c.mono ? th.dk.text : Paint.alpha("#FFFFFF", 0.3)
            Accessible.role: Accessible.Graphic
            Accessible.name: th.exitId !== "" ? qsTr("This computer in the middle of its tailnet; everything leaves through %1").arg((th.peers.find((p) => p.id === th.exitId) || {}).name || "")
                                               : qsTr("This computer in the middle of its tailnet: %1").arg(th.shown.map((p) => p.name + (p.online ? "" : qsTr(" (offline)"))).join(", "))
            // The links, from the middle to each device's edge
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                MeshLink { index: 0 }
                MeshLink { index: 1 }
                MeshLink { index: 2 }
                MeshLink { index: 3 }
            }
            Repeater {
                model: th.shown
                delegate: Dot {
                    required property var modelData
                    required property int index
                    x: mesh.spots[index][0] - size / 2; y: mesh.spots[index][1] - size / 2
                    icon: P.deviceIcon(modelData, F)
                    label: modelData.name || ""
                    faint: th.sketch || th.dim || !modelData.online
                    hot: modelData.id === th.exitId && th.exitId !== ""
                }
            }
            Dot {
                main: true
                x: mesh.cx - size / 2; y: mesh.cy - size / 2
                icon: F.icons.laptop
                label: qsTr("%1 (you)").arg((th.ts.self || {}).name || ControlPanel.about.hostName || qsTr("this computer"))
            }
            Text {
                visible: !th.sketch && th.peers.length > 4
                anchors.horizontalCenter: parent.horizontalCenter; y: parent.height - 2
                text: qsTr("and %1 more").arg(th.peers.length - 4)
                color: th.dk.muted; font.family: th.t.font; font.pixelSize: Theme.fs(10.5)
            }
        }
        // ---- In words ----
        Column {
            width: parent.width - mesh.width - 18
            spacing: 4
            Item {
                width: parent.width
                height: Math.max(words.implicitHeight, btn.visible ? btn.height : 0)
                Column {
                    id: words
                    width: parent.width - (btn.visible ? btn.width + 14 : 0)
                    spacing: 4
                    Text { width: parent.width; wrapMode: Text.Wrap; text: th.eyebrow; color: th.dk.muted
                           font.family: th.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: th.title; color: th.dk.text
                           font.family: th.t.font; font.pixelSize: Theme.fs(23); font.weight: Font.DemiBold; lineHeight: 0.95 }
                }
                PushButton { id: btn; visible: th.button !== ""; anchors.right: parent.right; primary: th.buttonPrimary; enabled: th.buttonEnabled; text: th.button; onClicked: th.act() }
            }
            Text { width: parent.width; wrapMode: Text.Wrap; visible: th.sub !== ""; text: th.sub; color: th.dk.muted; topPadding: 2
                   font.family: th.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.1 }
            Flow {
                width: parent.width
                spacing: 6
                topPadding: 6
                Repeater {
                    model: th.chips
                    delegate: NetPill { required property var modelData; deep: th.dk; icon: modelData.icon || ""; text: modelData.text; fontSize: 11.5; implicitHeight: 24 }
                }
            }
        }
    }
}
