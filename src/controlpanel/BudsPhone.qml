import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// AirPods › With your iPhone: who they're connected to, as a picture, and how
// to move them between this computer and an iPhone by hand. Zirah takes no part
// in Apple's own switching between Apple devices (the legal check of 21 Dec
// 2026: it would mean saying this computer is from Apple), so it never takes
// them from the iPhone, nor gives them to it.
Column {
    id: part
    property var page
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var pr: page ? page.pr : ({})
    readonly property bool dark: Paint.isDark(c)
    readonly property string phoneName: pr.elsewhere && pr.elsewhere.name ? pr.elsewhere.name : qsTr("Your iPhone")
    readonly property bool phoneHere: pr.elsewhere !== undefined
    readonly property var ink: EarbudArt.inks(t, c, dark)
    readonly property string playing: { const a = Audio.apps.find((x) => !x.muted); return a && page && page.out ? a.name : "" }
    width: parent ? parent.width : 0
    spacing: 10

    component Words: Text { color: part.c.text; font.family: part.t.font; font.pixelSize: Theme.fs(12.5); wrapMode: Text.Wrap }
    component Small: Text { color: part.c.muted; font.family: part.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Node: Column {
        id: node
        property string title
        property string sub
        default property alias picture: pic.data
        width: 150
        spacing: 4
        Item { id: pic; width: parent.width; height: 84 }
        Words { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: node.title; font.weight: Font.DemiBold }
        Small { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: node.sub }
    }
    component Link: Column {
        id: link
        property bool on
        property string label
        y: 38
        spacing: 5
        Item {
            width: parent.width; height: 3
            clip: true
            Row {
                spacing: link.on ? 0 : 5
                Repeater { model: link.on ? 1 : Math.ceil(link.width / 12); delegate: Rectangle { width: link.on ? link.width : 7; height: 2.5; color: part.c.mono ? part.c.text : link.on ? part.c.accent : part.c.muted } }
            }
        }
        Small { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: link.label; font.pixelSize: Theme.fs(11) }
    }

    Rectangle {
        width: parent.width
        height: Math.max(nHere.implicitHeight, nPods.implicitHeight, nPhone.implicitHeight) + 32
        radius: part.c.radius; color: part.c.card; border.width: 1; border.color: part.c.cardBorder
        Item {
            x: 18; y: 16; width: parent.width - 36; height: parent.height - 32
            readonly property real gap: Math.max(20, (width - 450) / 2)
            Node {
                id: nHere
                title: qsTr("This computer")
                sub: !part.pr.connected ? qsTr("Not connected") : part.playing !== "" ? qsTr("Playing: %1").arg(part.playing) : qsTr("Nothing plays now")
                Item {
                    anchors.centerIn: parent; width: 112; height: 78
                    Rectangle { x: 14; y: 4; width: 84; height: 56; radius: part.c.square ? 0 : 6; color: part.ink.dark; border.width: 2; border.color: part.ink.line }
                    Rectangle { x: 20; y: 10; width: 72; height: 44; radius: part.c.square ? 0 : 3; color: part.c.mono ? part.c.text : "#4F46E5" }
                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath { fillColor: part.ink.shade; strokeColor: part.ink.line; strokeWidth: 2; joinStyle: ShapePath.RoundJoin; PathSvg { path: "M2 64h108l-6 10H8z" } }
                        ShapePath { fillColor: "transparent"; strokeColor: part.c.mono ? part.c.bg : "#FFFFFF"; strokeWidth: 3; capStyle: ShapePath.RoundCap; PathSvg { path: "M43 29v6 M49 24v16 M55 18v28 M61 26v12 M67 22v20" } }
                    }
                }
            }
            Link {
                x: 150; width: parent.gap
                on: part.pr.connected === true && part.pr.elsewhere === undefined
                label: on ? qsTr("Music and microphone") : part.pr.connected ? qsTr("Waiting") : qsTr("Not connected")
            }
            Node {
                id: nPods
                x: 150 + parent.gap
                title: part.pr.name || ""
                sub: part.pr.connected && part.phoneHere ? qsTr("Connected to both") : part.pr.connected ? qsTr("Connected here") : qsTr("Not connected here")
                Row {
                    anchors.centerIn: parent
                    spacing: part.pr.shape === "headset" ? 0 : -8
                    Earbud { visible: part.pr.shape !== "headset"; tall: 76; mirrored: true; shape: part.pr.shape || "stem"; night: part.dark }
                    Earbud { tall: 76; shape: part.pr.shape || "stem"; night: part.dark }
                }
            }
            Link {
                x: 300 + parent.gap; width: parent.gap
                on: part.phoneHere
                label: part.pr.elsewhere !== undefined ? (part.pr.elsewhere.call ? qsTr("In a call") : qsTr("Plays there now")) : part.phoneHere ? qsTr("Waiting") : qsTr("Not connected")
            }
            Node {
                id: nPhone
                x: 300 + 2 * parent.gap
                title: part.phoneName
                sub: part.phoneHere ? qsTr("Has them now") : qsTr("Connects only after you leave here")
                Item {
                    anchors.centerIn: parent; width: 50; height: 84
                    opacity: part.phoneHere || part.c.mono ? 1 : 0.5
                    Rectangle { x: 3; y: 1; width: 44; height: 81; radius: part.c.square ? 0 : 10; color: part.ink.dark; border.width: 2; border.color: part.ink.line }
                    Rectangle { x: 8; y: 8; width: 34; height: 68; radius: part.c.square ? 0 : 3; color: part.c.mono ? part.c.text : "#0EA5E9" }
                    Rectangle { x: 18; y: 69; width: 14; height: 2.4; radius: 1.2; color: part.c.mono ? part.c.bg : "#FFFFFF" }
                }
            }
        }
    }

    Rectangle {
        width: parent.width
        height: Math.max(60, byHand.implicitHeight + 24)
        radius: part.c.radius; color: part.c.card; border.width: 1; border.color: part.c.cardBorder
        NetIconBox { x: 14; anchors.verticalCenter: parent.verticalCenter; width: 36; path: EarbudArt.icons.share; hue: "#4F46E5" }
        Column {
            id: byHand
            x: 62; width: parent.width - 62 - 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Words { width: parent.width; text: qsTr("You move them between this computer and your iPhone"); font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
            Small { width: parent.width; font.pixelSize: Theme.fs(12); text: qsTr("They don’t switch by themselves here: they stay where you put them.") }
        }
    }

    BudsGrid {
        id: steps
        width: parent.width
        across: 3
        component Step: Rectangle {
            id: step
            property string title
            property string sub
            property string icon
            property color ink
            default property alias extra: stepCol.data
            width: steps.cell; height: steps.tall
            implicitHeight: stepCol.implicitHeight + 24
            radius: part.c.radius; color: part.c.card; border.width: 1; border.color: part.c.cardBorder
            Column {
                id: stepCol
                x: 13; y: 11; width: parent.width - 26
                spacing: 5
                Item {
                    width: parent.width; height: Math.max(18, stepTitle.implicitHeight)
                    PathIcon { y: (parent.height - height) / 2; size: 17; lineWidth: 2.1; color: part.c.mono ? part.c.text : step.ink; path: step.icon }
                    Words { id: stepTitle; x: 25; width: parent.width - 25; anchors.verticalCenter: parent.verticalCenter; text: step.title; font.weight: Font.DemiBold }
                }
                Small { width: parent.width; text: step.sub; font.pixelSize: Theme.fs(12); lineHeight: 1.1 }
            }
        }
        Step {
            icon: EarbudArt.icons.share; ink: part.c.accent; title: qsTr("To your iPhone")
            sub: qsTr("Disconnect them here, then choose them on your iPhone, in Control Centre or Bluetooth.")
            PushButton {
                visible: part.pr.connected === true
                enabled: !part.pr.busy
                height: 28; fontSize: 12.5
                text: part.pr.busy === "disconnecting" ? qsTr("Disconnecting…") : qsTr("Disconnect")
                onClicked: Earbuds.disconnectPair(part.pr.address)
            }
        }
        Step {
            icon: EarbudArt.icons.again; ink: part.c.accent; title: qsTr("Back to this computer")
            sub: qsTr("Pause what plays on your iPhone, then connect them here.")
            PushButton {
                visible: part.pr.connected !== true
                enabled: !part.pr.busy
                primary: true; height: 28; fontSize: 12.5
                text: part.pr.busy === "connecting" ? qsTr("Connecting…") : qsTr("Connect")
                onClicked: Earbuds.connectPair(part.pr.address)
            }
        }
        Step { icon: EarbudArt.icons.rune; ink: part.c.muted; title: qsTr("Why not by themselves")
               sub: qsTr("AirPods switch by themselves only between Apple’s own devices, and Zirah doesn’t pretend to be one.") }
    }
}
