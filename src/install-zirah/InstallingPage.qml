import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.InstallZirah

// Step 4, Installing (and Repair's rewrite): the helper's progress, the disk
// drawn as it fills (start-up part, the copy in use, the spare for updates,
// the room for files made at the first start), and what's happening
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property bool repairing: Setup.runKind === "repair"
    readonly property bool failed: Setup.error !== ""
    readonly property var deep: Look.deep(failed ? Look.tone.bad.fill : Look.installHue)
    readonly property string model: host && host.disk ? host.disk.model : ""
    readonly property string version: Setup.version || Setup.facts.version || ""
    readonly property var order: ["prepare", "copy", "check", "bootsetup", "done"]
    readonly property int at: Math.max(0, order.indexOf(Setup.stage))
    function stateOf(i) { return at > i || Setup.finished ? "done" : at === i ? (failed ? "failed" : "now") : "later" }
    readonly property var stages: repairing
        ? [qsTr("Setting the copies aside"), qsTr("Writing Zirah again"), qsTr("Checking the copy"), qsTr("Setting up start-up")]
        : [qsTr("Preparing the disk"), qsTr("Copying Zirah"), qsTr("Checking the copy"), qsTr("Setting up start-up")]
    readonly property string leftText: Setup.secondsLeft < 0 ? qsTr("Starting") : Setup.secondsLeft < 60 ? qsTr("Under a minute") : qsTr("%1 min left").arg(Math.round(Setup.secondsLeft / 60))

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        Column {
            width: parent.width
            spacing: 14

            Deep {
                width: parent.width
                height: 218
                hue: page.failed ? Look.tone.bad.fill : Look.installHue
                rings: [{ right: -70, top: -100, size: 280, width: 28 }]
                // Overall progress, as a ring
                Item {
                    id: ring
                    x: 26; anchors.verticalCenter: parent.verticalCenter
                    width: 136; height: 136
                    Shape {
                        preferredRendererType: Shape.CurveRenderer
                        anchors.fill: parent
                        ShapePath {
                            fillColor: "transparent"
                            strokeColor: page.deep.track
                            strokeWidth: 12
                            PathAngleArc { centerX: 68; centerY: 68; radiusX: 54; radiusY: 54; startAngle: 0; sweepAngle: 360 }
                        }
                        ShapePath {
                            fillColor: "transparent"
                            strokeColor: page.deep.fill
                            strokeWidth: 12
                            capStyle: Look.square ? ShapePath.FlatCap : ShapePath.RoundCap
                            PathAngleArc { centerX: 68; centerY: 68; radiusX: 54; radiusY: 54; startAngle: -90; sweepAngle: 360 * Math.max(0.005, Setup.pct / 100) }
                        }
                    }
                    Column {
                        anchors.centerIn: parent
                        spacing: 1
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: page.failed ? "!" : qsTr("%1%").arg(Setup.pct)
                            color: page.deep.text
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(30); font.weight: Font.DemiBold
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: page.failed ? qsTr("Stopped") : Setup.finished ? qsTr("Done") : page.leftText
                            color: page.deep.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                }
                Column {
                    x: 26 + 136 + 28
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 26
                    spacing: 4
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: (page.repairing ? qsTr("REPAIRING ZIRAH %1 ON %2") : qsTr("INSTALLING ZIRAH %1 ON %2")).arg(page.version).arg(page.model.toUpperCase())
                        color: page.deep.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                    }
                    Text {
                        text: page.failed ? (page.repairing ? qsTr("Repair stopped") : qsTr("Zirah wasn’t installed")) : page.stages[Math.min(3, page.at)]
                        color: page.deep.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(23); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        text: page.failed ? Setup.error : page.repairing ? (Setup.medium === "disc" ? qsTr("About 4 minutes. Your files aren’t touched. Don’t take out the DVD.")
                                                                                                 : qsTr("About 4 minutes. Your files aren’t touched. Don’t take out the stick."))
                                                                         : Setup.medium === "disc" ? qsTr("About 6 minutes. Don’t take out the DVD.") : qsTr("About 6 minutes. Don’t take out the stick.")
                        color: page.deep.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Item { width: 1; height: 8 }
                    Repeater {
                        model: 4
                        delegate: Item {
                            id: stageRow
                            required property int index
                            readonly property string s: page.stateOf(index)
                            width: parent.width; height: 18
                            opacity: s === "later" ? 0.62 : 1
                            Rectangle {
                                width: 18; height: 18
                                radius: Look.square ? 0 : 9
                                color: stageRow.s === "done" ? page.deep.fill : "transparent"
                                border.width: stageRow.s === "done" ? 0 : stageRow.s === "later" ? 1.5 : 2
                                border.color: stageRow.s === "later" ? page.deep.muted : page.deep.fill
                                PathIcon {
                                    visible: stageRow.s === "done" || stageRow.s === "failed"
                                    anchors.centerIn: parent
                                    size: 11; lineWidth: 3.4
                                    path: stageRow.s === "done" ? "M5 12.5l4.5 4.5L19 7.5" : "M6 6l12 12 M18 6L6 18"
                                    color: stageRow.s === "done" ? (Look.mono ? Look.ink : Look.mix(Look.installHue, "#0F172A", 0.4)) : page.deep.fill
                                }
                                Rectangle {
                                    visible: stageRow.s === "now"
                                    anchors.centerIn: parent
                                    width: 8; height: 8; radius: Look.square ? 0 : 4
                                    color: page.deep.fill
                                }
                            }
                            Text {
                                x: 28; width: 220
                                anchors.verticalCenter: parent.verticalCenter
                                text: page.stages[stageRow.index]
                                color: page.deep.text
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: stageRow.s === "now" ? Font.DemiBold : Font.Medium
                            }
                            Rectangle {
                                visible: stageRow.s === "now"
                                x: 258; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 258 - 50; height: 6
                                radius: Look.square ? 0 : 3
                                color: page.deep.track
                                Rectangle { width: parent.width * Setup.stagePct / 100; height: parent.height; radius: parent.radius; color: page.deep.fill }
                            }
                            Text {
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                text: stageRow.s === "done" ? qsTr("Done") : stageRow.s === "now" ? qsTr("%1%").arg(Setup.stagePct) : ""
                                color: page.deep.muted
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                            }
                        }
                    }
                }
            }

            // The disk as it fills (not to scale)
            Tile {
                id: map
                big: true
                width: parent.width
                height: 158
                readonly property var parts: [
                    { label: qsTr("Start-up"), size: qsTr("1 GB"), w: 0.11, fill: page.at >= 1 ? 1 : 0, bg: Look.dsk.gold, soft: Look.mono ? Look.paper : Look.alpha("#D9A93B", 0.2),
                      state: page.at === 0 ? qsTr("Making room") : page.at === 3 ? qsTr("Setting up") : qsTr("Ready"), ink: page.at === 0 || page.at === 3 ? page.k.acc : Look.tone.ok.ink },
                    { label: page.repairing ? qsTr("Zirah, in use") : qsTr("Zirah, copy 1"), size: qsTr("4 GB"), w: 0.22,
                      fill: page.at < 1 ? 0 : page.at === 1 ? Setup.stagePct / 100 : 1, bg: Look.dsk.zirah, soft: Look.dsk.zirahSoft,
                      state: page.at < 1 ? qsTr("Waiting") : page.at === 1 ? qsTr("Copying · %1%").arg(Setup.stagePct) : page.at === 2 ? qsTr("Checking · %1%").arg(Setup.stagePct) : qsTr("Copied and checked"),
                      ink: page.at <= 2 ? page.k.acc : Look.tone.ok.ink },
                    { label: qsTr("Zirah, copy 2 (spare)"), size: qsTr("4 GB"), w: 0.22, fill: 0, bg: Look.dsk.zirah, soft: Look.dsk.zirahSoft,
                      state: page.at < 1 ? qsTr("Waiting") : qsTr("Kept for the first update"), ink: page.k.muted },
                    { label: qsTr("Your files"), size: qsTr("the rest"), w: 0.45, fill: 0, bg: Look.dsk.zirah, soft: "transparent", hatch: true,
                      state: page.repairing ? qsTr("Not touched") : qsTr("Made at the first start, encrypted"), ink: page.repairing ? Look.tone.ok.ink : page.k.muted }
                ]
                Row {
                    x: 16; y: 14
                    spacing: 10
                    Text { text: qsTr("On %1").arg(page.model); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Text { anchors.baseline: parent.children[0].baseline; text: qsTr("What goes where (not to scale)"); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
                Row {
                    id: blocks
                    x: 16; y: 41
                    width: parent.width - 32
                    spacing: 5
                    Repeater {
                        model: map.parts
                        delegate: Rectangle {
                            required property var modelData
                            width: (blocks.width - 15) * modelData.w
                            height: 46
                            radius: Look.dsk.r
                            color: modelData.soft
                            clip: true
                            border.width: Look.mono || modelData.hatch ? 1 : 0
                            border.color: modelData.hatch ? page.k.dashed : Look.ink
                            Rectangle { width: parent.width * parent.modelData.fill; height: parent.height; radius: parent.radius; color: parent.modelData.bg }
                            Canvas {
                                visible: parent.modelData.hatch === true
                                anchors.fill: parent
                                onPaint: {
                                    const ctx = getContext("2d")
                                    ctx.reset()
                                    ctx.strokeStyle = Look.dsk.hatch
                                    ctx.lineWidth = Look.mono ? 1 : 2
                                    for (let x = -height; x < width + height; x += 8) {
                                        ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x + height, height); ctx.stroke()
                                    }
                                    // the dashed edge
                                    ctx.setLineDash([4, 3])
                                    ctx.strokeStyle = Look.k.dashed
                                    ctx.lineWidth = 1.5
                                    ctx.strokeRect(0.75, 0.75, width - 1.5, height - 1.5)
                                }
                                onWidthChanged: requestPaint()
                            }
                        }
                    }
                }
                Row {
                    x: 16; y: 41 + 46 + 10
                    width: parent.width - 32
                    spacing: 5
                    Repeater {
                        model: map.parts
                        delegate: Column {
                            required property var modelData
                            width: (blocks.width - 15) * modelData.w
                            spacing: 1
                            Text { width: parent.width; elide: Text.ElideRight; text: parent.modelData.label; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            Text { text: parent.modelData.size; color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                            Text { width: parent.width; elide: Text.ElideRight; text: parent.modelData.state; color: parent.modelData.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        }
                    }
                }
            }

            // What's happening, in words
            Tile {
                big: true
                width: parent.width
                height: happening.implicitHeight + 25
                Column {
                    id: happening
                    x: 16; y: 12
                    width: parent.width - 32
                    spacing: 8
                    Text { text: qsTr("WHAT’S HAPPENING"); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.letterSpacing: 0.5 }
                    Repeater {
                        model: page.repairing
                            ? [qsTr("Set both copies aside: the ones that didn’t start won’t start again."),
                               (Setup.medium === "disc" ? qsTr("Writing Zirah %1 from this DVD into the first copy; the spare waits for updates.")
                                                        : qsTr("Writing Zirah %1 from this stick into the first copy; the spare waits for updates.")).arg(page.version),
                               qsTr("Checking the copy against Zirah’s signature."),
                               qsTr("Setting up start-up again. Your files stay as they are.")]
                            : [qsTr("Made room: a start-up part, and two places for Zirah."),
                               qsTr("Copying Zirah into the first place; the second stays free for updates."),
                               qsTr("Checking the copy against Zirah’s signature."),
                               page.host && page.host.mode === "beside" ? qsTr("Setting up start-up: the menu that starts Zirah or Windows.")
                               : page.host && page.host.mode === "own" && (page.host.own.systemsKept().length > 0 || (!!page.host.own.win && !page.host.own.windowsGoes))
                               ? qsTr("Setting up start-up: the menu that starts Zirah or the other systems.")
                               : qsTr("Setting up start-up: the menu that starts either copy.")]
                        delegate: Row {
                            id: line
                            required property string modelData
                            required property int index
                            readonly property string s: page.stateOf(index)
                            spacing: 10
                            opacity: s === "later" ? 0.7 : 1
                            Item {
                                width: 16; height: 16
                                anchors.verticalCenter: parent.verticalCenter
                                PathIcon { visible: line.s === "done"; anchors.centerIn: parent; size: 15; lineWidth: 3; path: "M5 12.5l4.5 4.5L19 7.5"; color: Look.tone.ok.ink }
                                PathIcon { visible: line.s === "failed"; anchors.centerIn: parent; size: 14; lineWidth: 3; path: "M6 6l12 12 M18 6L6 18"; color: Look.tone.bad.ink }
                                Rectangle {
                                    visible: line.s === "now"
                                    anchors.centerIn: parent
                                    width: 15; height: 15; radius: Look.square ? 0 : 7.5
                                    color: Look.mono ? Look.paper : Look.alpha(page.k.acc, 0.22)
                                    Rectangle { anchors.centerIn: parent; width: 9; height: 9; radius: Look.square ? 0 : 4.5; color: page.k.acc }
                                }
                                Rectangle {
                                    visible: line.s === "later"
                                    anchors.centerIn: parent
                                    width: 10; height: 10; radius: Look.square ? 0 : 5
                                    color: "transparent"
                                    border.width: 1.5
                                    border.color: Look.mono ? Look.ink : Look.dk ? Qt.rgba(1, 1, 1, 0.4) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.35)
                                }
                            }
                            Text { text: line.modelData; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                        }
                    }
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: page.failed ? "" : "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v5 M12 7.5h.01"
        // Until 4% (making Windows smaller, or erasing at 8%) the helper has only
        // looked: say so plainly, the disk is as it was
        text: page.failed ? (page.repairing ? qsTr("Your files weren’t touched.")
                             : Setup.stage === "prepare" && Setup.pct < 4 ? (page.model ? qsTr("Nothing on %1 was changed.").arg(page.model) : qsTr("Nothing on the disk was changed."))
                             : qsTr("Nothing on the disk will start from a half-finished copy."))
                          : Setup.medium === "disc" ? qsTr("You can keep using Zirah from the DVD meanwhile. The window can be closed; installing goes on.")
                          : qsTr("You can keep using Zirah from the stick meanwhile. The window can be closed; installing goes on.")
        Btn {
            visible: page.failed
            text: qsTr("Back")
            onClicked: { Setup.reset(); page.host.step = page.repairing ? "repair" : "where" }
        }
        Btn {
            visible: page.failed
            text: qsTr("Try again")
            kind: "primary"
            onClicked: page.repairing ? page.host.startRepair(page.host.diskPath) : page.host.startInstall()
        }
    }
}
