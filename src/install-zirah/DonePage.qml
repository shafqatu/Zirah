import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.InstallZirah

// Step 5, Done: what happens next, in order, with the one-time code again
// when Zirah's key waits for the blue screen (whenever the computer can do
// Secure Boot, on or off, unless it trusts the key already). The installer
// makes no account, protection or recovery key: Welcome does, at the first
// start (the data partition is made then, encrypted).
Item {
    id: page
    property var host
    readonly property var k: Look.k
    // The blue screen asks at the next start: the helper queued Zirah's key
    readonly property bool sb: Setup.mok === "queued"
    readonly property bool sbOn: Setup.facts.secureBoot === true
    readonly property bool repaired: Setup.runKind === "repair"
    readonly property var deep: Look.deep(Look.doneHue)
    readonly property string model: host && host.disk ? host.disk.model : ""
    readonly property string version: Setup.version || Setup.facts.version || ""
    readonly property var next: {
        const out = [["stick", Setup.medium === "disc" ? qsTr("Take out the DVD") : qsTr("Take out the stick"), qsTr("So this computer starts from its own disk.")],
                     ["restart", qsTr("Restart"), qsTr("Now, or whenever it suits you.")]]
        if (sb) out.push(["mok", qsTr("The blue screen"), qsTr("A key within 10 seconds, then Enroll MOK, Continue, Yes, the code.")])
        if (repaired) out.push(["lock", qsTr("Your files"), qsTr("Unlock as they always did, with the same PIN or key.")])
        else {
            out.push(["lock", qsTr("The disk is encrypted"), qsTr("At the first start: about a minute, once.")])
            out.push(["welcome", qsTr("Welcome"), qsTr("Your account, the security level, and your recovery key.")])
        }
        return out
    }

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        Column {
            width: parent.width
            spacing: 14

            Deep {
                width: parent.width
                height: 134
                hue: Look.doneHue
                rings: [{ right: -60, top: -90, size: 260, width: 26 }, { right: 150, top: 134 + 130 - 200, size: 200, width: 18 }]
                Rectangle {
                    id: badge
                    x: 26; anchors.verticalCenter: parent.verticalCenter
                    width: 78; height: 78
                    radius: Look.square ? 0 : 39
                    color: page.deep.chip
                    border.width: 1; border.color: page.deep.chipBorder
                    MarkPic { anchors.centerIn: parent; size: 50; light: Look.mono }
                    Rectangle {
                        x: parent.width - 24; y: parent.height - 24
                        width: 28; height: 28
                        radius: Look.square ? 0 : 14
                        color: Look.mono ? Look.paper : "#FFFFFF"
                        border.width: Look.mono ? 2 : 0; border.color: Look.ink
                        PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 3.2; path: "M5 12.5l4.5 4.5L19 7.5"; color: Look.mono ? Look.ink : Look.unix ? "#2F7D32" : "#15803D" }
                    }
                }
                Column {
                    x: 26 + 78 + 22
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 26
                    spacing: 4
                    Text {
                        text: qsTr("DONE IN %1 MIN %2 S").arg(Math.floor(Setup.elapsed / 60)).arg(Setup.elapsed % 60)
                        color: page.deep.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                    }
                    Text {
                        text: page.repaired ? qsTr("Zirah is repaired") : qsTr("Zirah is installed")
                        color: page.deep.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(25); font.weight: Font.DemiBold
                    }
                    Text {
                        width: Math.min(parent.width, 470)
                        wrapMode: Text.Wrap
                        lineHeight: 1.3
                        text: page.repaired ? (Setup.medium === "disc" ? qsTr("On %1: Zirah %2 written again from the DVD and checked; your files weren’t touched. Restart when you’re ready.")
                                                                  : qsTr("On %1: Zirah %2 written again from the stick and checked; your files weren’t touched. Restart when you’re ready.")).arg(page.model).arg(page.version)
                                            : qsTr("On %1: Zirah %2, checked, a spare place for updates, and the start-up set. Restart when you’re ready.").arg(page.model).arg(page.version)
                        color: page.deep.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }

            Row {
                spacing: 10
                Text { text: qsTr("What happens next"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text {
                    anchors.baseline: parent.children[0].baseline
                    text: page.repaired ? qsTr("Zirah starts as it did before, with your settings.") : qsTr("The first start takes a minute or two longer, once.")
                    color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            Row {
                id: tiles
                width: parent.width
                spacing: 10
                Repeater {
                    model: page.next
                    delegate: Tile {
                        id: tile
                        required property var modelData
                        required property int index
                        readonly property string kind: modelData[0]
                        width: (tiles.width - 10 * (page.next.length - 1)) / page.next.length
                        height: 228
                        clip: true
                        readonly property color arrow: Look.mono ? Look.ink : page.k.acc
                        // The picture
                        TopRounded {
                            x: 1; y: 1
                            width: parent.width - 2; height: 116
                            radius: Math.max(0, tile.radius - 1)
                            color: Look.mono ? Look.paper : Look.dk ? Qt.rgba(1, 1, 1, 0.04) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.035)
                            Rectangle { visible: Look.mono; anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.ink }
                            Rectangle {
                                x: 7; y: 7; width: 20; height: 20
                                radius: Look.square ? 0 : 10
                                color: page.k.accFill
                                Text { anchors.centerIn: parent; text: String(tile.index + 1); color: Look.mono ? Look.paper : "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                            }
                            // Take out the stick
                            Item {
                                visible: tile.kind === "stick"
                                anchors.centerIn: parent
                                width: 108; height: 75
                                readonly property real s: 108 / 86
                                Rectangle { x: 2 * parent.s; y: 30 * parent.s; width: 20 * parent.s; height: 24 * parent.s; radius: 2; color: Look.mono ? Look.paper : Look.dk ? "#3F3F46" : "#94A3B8"; border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                                Rectangle { x: 6 * parent.s; y: 38 * parent.s; width: 12 * parent.s; height: 8 * parent.s; color: Look.mono ? Look.ink : Look.dk ? "#18181B" : "#334155" }
                                Item {
                                    x: 0; y: 0; width: parent.width; height: parent.height
                                    transform: Rotation { origin.x: 50 * 108 / 86; origin.y: 30 * 108 / 86; angle: -24 }
                                    Rectangle { x: 34 * 108 / 86; y: 34 * 108 / 86; width: 10 * 108 / 86; height: 8 * 108 / 86; color: Look.pic.metal; border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                                    Rectangle { x: 44 * 108 / 86; y: 30 * 108 / 86; width: 32 * 108 / 86; height: 16 * 108 / 86; radius: 3; color: Look.pic.stick; border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                                    Rectangle { x: 68 * 108 / 86; y: 30 * 108 / 86; width: 8 * 108 / 86; height: 16 * 108 / 86; radius: 2; color: Look.pic.stickCap }
                                }
                                Shape {
                                    preferredRendererType: Shape.CurveRenderer
                                    anchors.fill: parent
                                    ShapePath {
                                        fillColor: "transparent"; strokeColor: tile.arrow; strokeWidth: 2.4
                                        capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                                        scale: Qt.size(108 / 86, 108 / 86)
                                        PathSvg { path: "M30 20l14-8 M38 10l7 2-2 7" }
                                    }
                                }
                            }
                            // Restart
                            Item {
                                visible: tile.kind === "restart"
                                anchors.centerIn: parent
                                width: 64; height: 64
                                PathIcon { anchors.fill: parent; size: 64; lineWidth: 1.8; path: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4.5h-4.5"; color: tile.arrow }
                                PathIcon { anchors.fill: parent; size: 64; lineWidth: 2.2; path: "M12 8v4"; color: tile.arrow }
                            }
                            // The blue screen, small, as the firmware draws it
                            Rectangle {
                                visible: tile.kind === "mok"
                                anchors.centerIn: parent
                                width: 124; height: 80
                                color: Look.mok.bg
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                MokScreen {
                                    anchors.fill: parent
                                    title: "Perform MOK management"
                                    items: [["Continue boot", false], ["Enroll MOK", true], ["Enroll key from disk", false]]
                                    fontSize: 6
                                }
                            }
                            // The lock
                            Item {
                                visible: tile.kind === "lock"
                                anchors.centerIn: parent
                                width: 62; height: 67
                                readonly property real s: 62 / 54
                                Shape {
                                    preferredRendererType: Shape.CurveRenderer
                                    anchors.fill: parent
                                    ShapePath {
                                        fillColor: "transparent"; strokeColor: Look.mono ? Look.ink : Look.dk ? "#E4E4E7" : "#64748B"; strokeWidth: 5
                                        scale: Qt.size(62 / 54, 62 / 54)
                                        PathSvg { path: "M15 26V18a12 12 0 0 1 24 0v8" }
                                    }
                                }
                                Rectangle { x: 8 * parent.s; y: 25 * parent.s; width: 38 * parent.s; height: 30 * parent.s; radius: Look.square ? 0 : 5; color: Look.mono ? Look.ink : "#D9A93B" }
                                Rectangle { x: 23 * parent.s; y: 33 * parent.s; width: 8 * parent.s; height: 8 * parent.s; radius: 4 * parent.s; color: Look.mono ? Look.paper : "#2A1C05" }
                                Rectangle { x: 25.5 * parent.s; y: 39 * parent.s; width: 3 * parent.s; height: 8 * parent.s; radius: 1.5; color: Look.mono ? Look.paper : "#2A1C05" }
                            }
                            // Welcome, at the first start
                            Rectangle {
                                visible: tile.kind === "welcome"
                                anchors.centerIn: parent
                                width: 116; height: 76
                                radius: page.k.rowR
                                color: Look.mono ? Look.paper : Look.dk ? "#27272A" : "#FFFFFF"
                                border.width: 1
                                border.color: Look.mono ? Look.ink : Look.dk ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.12)
                                Column {
                                    x: 10; y: 8
                                    width: parent.width - 20
                                    spacing: 4
                                    Text { text: qsTr("Welcome"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: 9; font.weight: Font.Bold }
                                    Rectangle { width: parent.width * 0.7; height: 4; radius: 2; color: page.k.track; border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                                    Rectangle { width: parent.width * 0.5; height: 4; radius: 2; color: page.k.track; border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                                }
                                Row {
                                    x: 10; y: parent.height - 12
                                    spacing: 3
                                    Rectangle { width: 14; height: 4; radius: 2; color: page.k.accFill }
                                    Rectangle { width: 14; height: 4; radius: 2; color: page.k.track; border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                                    Rectangle { width: 14; height: 4; radius: 2; color: page.k.track; border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                                }
                            }
                        }
                        Column {
                            x: 12; y: 116 + 10
                            width: parent.width - 24
                            spacing: 3
                            Text { width: parent.width; wrapMode: Text.Wrap; text: tile.modelData[1]; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15; text: tile.modelData[2]; color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                    }
                }
            }

            // The code again
            Tile {
                visible: page.sb
                big: true
                width: parent.width
                height: 66
                IconBox {
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    path: "M15 3a6 6 0 1 1-5.2 9L3 18.8V21h3v-2h2v-2h2l1.3-1.3 M16 7h.01"
                    color: page.k.accSoft
                    ink: page.k.acc
                }
                Column {
                    x: 16 + 34 + 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text { text: qsTr("Your code for the blue screen"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { text: qsTr("Take a photo of it: the installer is gone by then."); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
                Digits {
                    anchors.right: parent.right; anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    code: Setup.code
                    spacing: 6
                    boxWidth: 32; boxHeight: 40; fontSize: 20
                    radius: page.k.boxR
                    fill: page.k.tile
                    edge: page.k.tileBorder
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        text: Setup.medium === "disc" ? qsTr("Not ready? Zirah keeps running from the DVD until you restart.") : qsTr("Not ready? Zirah keeps running from the stick until you restart.")
        Btn { text: qsTr("Restart later"); onClicked: Qt.quit() }
        Btn { text: qsTr("Restart now"); kind: "primary"; onClicked: Setup.restart() }
    }
}
