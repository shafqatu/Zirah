import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.InstallZirah

// Repair, the stick's Repair mode (its start menu's "Repair Zirah" opens it
// after login): for a Zirah that won't start at all, even the previous
// version. Reinstall writes Zirah's system again from the stick and leaves
// the files alone; Copy your files opens the disk's files read-only with the
// recovery key or start-up password and copies them to a drive (CopyPage);
// Start over erases the disk and installs fresh.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property color orange: "#D97706"
    readonly property var h: Look.hero(orange)
    property string choice: "reinstall"          // reinstall | copy | erase
    // The disk with Zirah on it
    readonly property var disk: {
        for (const d of (Setup.disks || [])) if (!d.isBootDisk && d.zirah && d.zirah.found) return d
        return null
    }
    readonly property var fx: disk ? disk.zirah : ({})
    readonly property string stickVersion: Setup.facts.version || ""
    // What didn't start: the start files that ran out of tries, newest first
    readonly property var failed: {
        const out = []
        for (const kk of (fx.kernels || [])) if (kk.triesLeft === 0) out.push(kk)
        out.sort((a, b) => a.version < b.version ? 1 : -1)
        return out.slice(0, 2)
    }

    // Scrolls only when the cards' words run long (French, German) and
    // everything no longer fits above the foot; else it's still
    Flickable {
        id: scroller
        width: parent.width
        height: parent.height - foot.height - 4
        contentWidth: width
        contentHeight: body.height
        interactive: contentHeight > height + 1
        clip: interactive
        boundsBehavior: Flickable.StopAtBounds

    Column {
        id: body
        width: parent.width
        spacing: 14

        StepHeader {
            width: parent.width
            eyebrow: qsTr("REPAIR")
            eyebrowInk: page.h.ink
            title: qsTr("Repair Zirah on this computer")
            sub: Setup.medium === "disc" ? qsTr("Started from the DVD’s start menu (Repair Zirah), or from here.") : qsTr("Started from the stick’s start menu (Repair Zirah), or from here.")
        }

        Hero {
            width: parent.width
            height: 134
            hue: page.disk ? page.orange : "#64748B"
            Item {
                id: picture
                x: 22; anchors.verticalCenter: parent.verticalCenter
                width: 132; height: 92
                SsdPic { big: true }
                MarkPic { x: 42; y: 24; size: 46 }
                Rectangle {
                    visible: page.fx.encrypted === true
                    x: 132 - 32 + 2; y: 92 - 32 - 2
                    width: 32; height: 32
                    radius: Look.square ? 0 : 16
                    color: Look.mono ? Look.paper : "#D9A93B"
                    border.width: Look.mono ? 1.5 : 2
                    border.color: Look.mono ? Look.ink : Look.dk ? "#232326" : "#FFFFFF"
                    PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2.6; path: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z"; color: Look.mono ? Look.ink : "#2A1C05" }
                }
            }
            Column {
                x: picture.x + picture.width + 22
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 22
                spacing: 6
                Text {
                    text: page.disk ? qsTr("FOUND ON THIS COMPUTER") : Setup.loading ? qsTr("LOOKING") : qsTr("NOTHING FOUND")
                    color: Look.hero(page.disk ? page.orange : "#64748B").ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                }
                Text {
                    text: page.disk ? qsTr("Zirah on %1").arg(page.disk.model) : qsTr("No Zirah on this computer’s disks")
                    color: page.k.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
                }
                Flow {
                    visible: !!page.disk
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: {
                            if (!page.disk) return []
                            const v = page.fx.versions || []
                            const out = [qsTr("Zirah %1").arg(v[0] || "")]
                            if (page.fx.encrypted) out.push(qsTr("Encrypted"))
                            out.push(v.length > 1 ? qsTr("Two copies: %1 and %2").arg(v[0]).arg(v[1]) : qsTr("One copy, and a spare"))
                            if (page.fx.dataBytes > 0) out.push(qsTr("Your files: %1").arg(Setup.gb(page.fx.dataBytes)))
                            return out
                        }
                        delegate: Rectangle {
                            required property string modelData
                            width: chipText.implicitWidth + 18; height: 22
                            radius: page.k.chipR
                            color: page.h.chip
                            border.width: 1; border.color: page.h.chipBorder
                            Text { id: chipText; anchors.centerIn: parent; text: parent.modelData; color: page.h.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        }
                    }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: page.disk ? qsTr("Use this if Zirah doesn’t start at all, even the previous version.")
                                    : qsTr("Repair is for a Zirah that won’t start. To put Zirah on this computer, go to Before you start.")
                    color: page.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }

        // The three ways
        Row {
            id: ways
            width: parent.width
            spacing: 12
            // As tall as the longest card needs (French and German run to more
            // lines), all three the same, so the pill never sits on the text
            property real tallest: 232
            function fit() {
                let m = 232
                for (const c of children) if (c.need !== undefined) m = Math.max(m, Math.ceil(c.need))
                tallest = m
            }
            Repeater {
                model: [
                    ["reinstall", qsTr("Reinstall Zirah’s system"), Setup.medium === "disc" ? qsTr("Writes Zirah again, from this DVD. Your files and settings stay.") : qsTr("Writes Zirah again, from this stick. Your files and settings stay."), "ok", qsTr("Keeps your files")],
                    ["copy", qsTr("Copy your files to another drive"), qsTr("Asks for your recovery key or start-up password, then copies your files to a drive you plug in."), "none", qsTr("Changes nothing")],
                    ["erase", qsTr("Start over"), qsTr("Erases the disk and installs Zirah fresh. Your files go."), "bad", qsTr("Erases everything")]
                ]
                delegate: Tile {
                    id: way
                    required property var modelData
                    readonly property string kind: modelData[0]
                    readonly property bool on: page.choice === kind
                    width: (ways.width - 24) / 3
                    height: ways.tallest
                    clip: true
                    readonly property real need: wayText.y + wayText.implicitHeight + 10 + wayPill.height + 13
                    onNeedChanged: ways.fit()
                    Component.onCompleted: ways.fit()
                    opacity: page.disk ? 1 : 0.55
                    color: on ? page.k.accSoft : page.k.card
                    edge: on ? page.k.acc : kind === "erase" ? Look.tone.bad.line : page.k.ringOff
                    edgeWidth: on ? 2 : kind === "erase" ? 1.5 : 1
                    TopRounded {
                        x: Math.ceil(way.edgeWidth); y: x
                        width: parent.width - 2 * x; height: 90 - x
                        radius: Math.max(0, way.radius - way.edgeWidth)
                        color: Look.mono ? Look.paper : Look.dk ? Qt.rgba(1, 1, 1, 0.04) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.035)
                        // Reinstall: both places written again, the files untouched
                        Item {
                            visible: way.kind === "reinstall"
                            anchors.centerIn: parent
                            width: 186; height: 76
                            Repeater {
                                model: [4, 56]
                                delegate: Item {
                                    required property int modelData
                                    Rectangle { x: parent.modelData; y: 20; width: 46; height: 40; radius: Look.square ? 0 : 4; color: Look.dsk.zirah; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                        Text { anchors.centerIn: parent; text: page.stickVersion; color: Look.mono ? Look.paper : "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: 13; font.weight: Font.Bold } }
                                    Rectangle { x: parent.modelData + 34; y: 11; width: 18; height: 18; radius: 9; color: Look.mono ? Look.paper : Look.dk ? "#27272A" : "#FFFFFF"; border.width: 1.5; border.color: Look.mono ? Look.ink : page.k.acc
                                        PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.2; path: "M18 9.5a6.5 6.5 0 1 0 .8 5.9 M18.6 4.6v5h-5"; color: Look.mono ? Look.ink : page.k.acc } }
                                }
                            }
                            Rectangle {
                                x: 112; y: 20; width: 70; height: 40; radius: Look.square ? 0 : 4
                                color: Look.mono ? Look.paper : Look.dk ? "#52525B" : "#94A3B8"
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                Column {
                                    x: 12; y: 10; spacing: 5
                                    Repeater { model: [22, 34, 18]; delegate: Rectangle { required property int modelData; width: modelData; height: 3; radius: 1.5; color: Look.mono ? Look.ink : Look.dk ? "#A1A1AA" : "#FFFFFF" } }
                                }
                            }
                            Rectangle {
                                x: 167; y: 51; width: 18; height: 18; radius: Look.square ? 0 : 9
                                color: Look.tone.ok.fill
                                PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 3; path: "M5 12.5l4.5 4.5L19 7.5"; color: Look.mono ? Look.paper : "#FFFFFF" }
                            }
                        }
                        // Copy files: the files, through the key, onto a drive
                        Item {
                            visible: way.kind === "copy"
                            anchors.centerIn: parent
                            width: 186; height: 76
                            Rectangle {
                                x: 6; y: 16; width: 70; height: 44; radius: Look.square ? 0 : 4
                                color: Look.mono ? Look.paper : Look.dk ? "#52525B" : "#94A3B8"
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                Column {
                                    x: 12; y: 11; spacing: 6
                                    Repeater { model: [26, 40, 22]; delegate: Rectangle { required property int modelData; width: modelData; height: 3; radius: 1.5; color: Look.mono ? Look.ink : Look.dk ? "#A1A1AA" : "#FFFFFF" } }
                                }
                            }
                            Shape {
                                preferredRendererType: Shape.CurveRenderer
                                anchors.fill: parent
                                ShapePath {
                                    fillColor: "transparent"; strokeColor: Look.mono ? Look.ink : page.k.acc; strokeWidth: 2.4
                                    capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                                    PathSvg { path: "M84 38h36 M112 30l9 8-9 8" }
                                }
                            }
                            Rectangle { x: 164; y: 31; width: 14; height: 14; radius: 1; color: Look.pic.metal; border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                            Rectangle { x: 128; y: 24; width: 38; height: 28; radius: Look.square ? 0 : 5; color: Look.pic.stick; border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                            Rectangle { x: 128; y: 24; width: 10; height: 28; radius: Look.square ? 0 : 3; color: Look.mono ? Look.ink : "#16A34A" }
                            Rectangle {
                                x: 89; y: 9; width: 18; height: 18; radius: 9
                                color: Look.mono ? Look.paper : "#D9A93B"
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.4; path: "M15 3a6 6 0 1 1-5.2 9L3 18.8V21h3v-2h2v-2h2l1.3-1.3"; color: Look.mono ? Look.ink : "#2A1C05" }
                            }
                        }
                        // Start over: the disk, crossed out
                        Item {
                            visible: way.kind === "erase"
                            anchors.centerIn: parent
                            width: 186; height: 76
                            Canvas {
                                x: 40; y: 16; width: 106; height: 44
                                onPaint: {
                                    const ctx = getContext("2d")
                                    ctx.reset()
                                    ctx.fillStyle = Look.mono ? Look.paper : Look.dk ? Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.06) : Look.alpha("#DC2626", 0.05)
                                    ctx.fillRect(0, 0, width, height)
                                    ctx.setLineDash([5, 4])
                                    ctx.strokeStyle = Look.tone.bad.line
                                    ctx.lineWidth = 1.5
                                    ctx.strokeRect(0.75, 0.75, width - 1.5, height - 1.5)
                                }
                            }
                            Shape {
                                preferredRendererType: Shape.CurveRenderer
                                anchors.fill: parent
                                ShapePath {
                                    fillColor: "transparent"; strokeColor: Look.tone.bad.fill; strokeWidth: 4
                                    capStyle: ShapePath.RoundCap
                                    PathSvg { path: "M80 26l26 24 M106 26l-26 24" }
                                }
                            }
                        }
                    }
                    Column {
                        id: wayText
                        x: 15; y: 90 + 12
                        width: parent.width - 30
                        spacing: 6
                        Row {
                            spacing: 10
                            Radio { y: 1; on: way.on }
                            Text {
                                width: way.width - 30 - 28
                                wrapMode: Text.Wrap
                                text: way.modelData[1]
                                color: way.kind === "erase" ? Look.tone.bad.ink : page.k.text
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                            }
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            lineHeight: 1.2
                            text: way.modelData[2]
                            color: page.k.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    Pill {
                        id: wayPill
                        x: 15; anchors.bottom: parent.bottom; anchors.bottomMargin: 13
                        kind: way.modelData[3]
                        text: way.modelData[4]
                    }
                    MouseArea {
                        anchors.fill: parent
                        enabled: !!page.disk && !way.on
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: page.choice = way.kind
                    }
                }
            }
        }

        // Why: what didn't start, then the stick that did
        Tile {
            visible: !!page.disk
            big: true
            width: parent.width
            height: 56
            Row {
                x: 16; anchors.verticalCenter: parent.verticalCenter
                spacing: 12
                // Longer words in some languages: a little smaller, still on one line
                transformOrigin: Item.Left
                scale: Math.min(1, (parent.width - 32) / Math.max(1, implicitWidth))
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("WHY YOU’RE HERE")
                    color: page.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.letterSpacing: 0.5
                }
                Repeater {
                    model: {
                        const out = []
                        for (const kk of page.failed) out.push([qsTr("Zirah %1").arg(kk.version), qsTr("Didn’t start, %n attempt(s)", "", kk.triesDone > 0 ? kk.triesDone : 3), false])
                        if (out.length === 0) out.push([qsTr("Zirah %1").arg((page.fx.versions || [""])[0]), qsTr("No failed starts recorded"), "none"])
                        out.push([Setup.medium === "disc" ? qsTr("This DVD") : qsTr("This stick"), qsTr("Started, in Repair"), true])
                        return out
                    }
                    delegate: Row {
                        id: tried
                        required property var modelData
                        required property int index
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 22; height: 22; radius: Look.square ? 0 : 11
                            readonly property string tone: tried.modelData[2] === "none" ? "none" : tried.modelData[2] ? "ok" : "bad"
                            color: Look.tone[tone].fill
                            PathIcon {
                                anchors.centerIn: parent
                                size: 11; lineWidth: 3.4
                                path: parent.tone === "ok" ? "M5 12.5l4.5 4.5L19 7.5" : parent.tone === "none" ? "M6 12h12" : "M6 6l12 12 M18 6L6 18"
                                color: Look.mono ? Look.paper : "#FFFFFF"
                            }
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            Text { text: tried.modelData[0]; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { text: tried.modelData[1]; color: tried.modelData[2] === "none" ? page.k.muted : tried.modelData[2] ? Look.tone.ok.ink : Look.tone.bad.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                        }
                        PathIcon {
                            visible: tried.modelData[2] !== true
                            anchors.verticalCenter: parent.verticalCenter
                            size: 34; lineWidth: 1.1
                            path: "M2 12h19 M17 9l4 3-4 3"
                            color: page.k.muted
                        }
                    }
                }
            }
        }

        // Disks' "Make smaller…" sends people here: Your files only shrinks while it's closed
        Tile {
            visible: !!page.disk && page.fx.dataBytes > 0
            big: true
            width: parent.width
            height: 52
            PathIcon { x: 16; anchors.verticalCenter: parent.verticalCenter; size: 22; lineWidth: 1.8; color: Look.mono ? Look.ink : page.k.acc; path: "M3 7h18v10H3z M14 7v10 M18.5 10l-2.5 2l2.5 2" }
            Column {
                x: 52; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 52 - smallerBtn.width - 30
                spacing: 1
                Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Make Your files smaller"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { width: parent.width; elide: Text.ElideRight; text: Setup.medium === "disc" ? qsTr("For a place for files of its own beside it. Only from the DVD, while Your files is closed.") : qsTr("For a place for files of its own beside it. Only from the stick, while Your files is closed."); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
            Btn { id: smallerBtn; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Make smaller…"); onClicked: page.host.go("smaller") }
        }
    }
    }

    Footer {
        id: foot
        anchors.bottom: parent.bottom
        width: parent.width
        text: !page.disk ? qsTr("Nothing to repair here.")
              : page.choice === "copy" ? qsTr("Nothing on %1 changes: your files are read, not moved.").arg(page.disk.model)
              : page.choice === "erase" ? qsTr("Next, you choose how Zirah uses the disk; nothing is erased until you press Install.")
              : page.fx.encrypted ? qsTr("Your files stay encrypted the whole time. Reinstalling takes about 4 minutes.")
              : qsTr("Your files aren’t touched. Reinstalling takes about 4 minutes.")
        // Opened from the stick's first screen (Repair it…): back to it; restarting is on the power button
        Btn { text: page.disk && !page.host.stickMode ? qsTr("Restart") : qsTr("Back")
              onClicked: page.host.stickMode ? Setup.leave(11) : page.disk ? Setup.restart() : (page.host.step = "before") }
        Btn {
            text: page.choice === "copy" ? qsTr("Copy your files…") : page.choice === "erase" ? qsTr("Start over…") : qsTr("Reinstall the system")
            kind: page.choice === "erase" ? "danger" : "primary"
            pad: 20
            enabled: !!page.disk
            onClicked: {
                if (page.choice === "reinstall") page.host.startRepair(page.disk.path)
                else if (page.choice === "copy") page.host.step = "copy"
                else if (page.choice === "erase") { page.host.choose(page.disk.path); page.host.mode = "erase"; page.host.step = "where" }
            }
        }
    }
}
