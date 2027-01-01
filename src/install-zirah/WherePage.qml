import QtQuick
import Zirah.Ui
import Zirah.InstallZirah

// Step 2, Where: the disks, each drawn with what's on it (the stick Zirah
// runs from greyed out), then the whole disk (the red choice, saying plainly
// what goes), beside Windows (a handle shares the disk) or Choose my own
// (the room, Zirah's parts and a check follow: OwnRoomPage, OwnPartsPage,
// OwnCheckPage)
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var disk: host ? host.disk : null
    readonly property var wi: disk && disk.windows ? disk.windows : ({})
    readonly property bool beside: host && host.mode === "beside"
    readonly property bool own: host && host.mode === "own"
    readonly property bool canBeside: !!disk && disk.canInstallBeside === true
    readonly property bool canOwn: !!disk && disk.canInstallOwn !== false
    readonly property string model: disk ? disk.model : ""
    readonly property real size: disk ? disk.size : 1
    // Beside Windows: Zirah's own start-up part when Windows' is too small
    readonly property real bootPart: wi.espFree !== undefined && wi.espFree < 300e6 ? 1e9 : 0
    readonly property real zirah: host ? host.zirahBytes : 0
    readonly property real winSize: wi.size || 0
    readonly property real winKeeps: Math.max(0, winSize - Math.max(0, zirah + bootPart - (wi.gapAfter || 0)))
    readonly property real winUsed: wi.used || 0
    // Where Windows' partition starts on the disk
    readonly property real winStart: {
        for (const p of (disk && disk.partitions) || []) if (p.path === wi.partition) return p.start
        return 0
    }
    // What's on the disk now: Windows (or whatever is there) and free space
    readonly property real used: wi.found ? winUsed : (disk ? Math.max(0, disk.size - (disk.freeBytes || 0)) : 0)

    function seg(f, color, label, extra) {
        const s = { f: f, color: color, label: label || "", hatch: Look.dsk.winUsedHatch && color === Look.dsk.winUsed }
        return Object.assign(s, extra || {})
    }
    readonly property var nowBar: used <= 0 ? [seg(1, Look.dsk.winFree, qsTr("Empty"), { label: "" })]
        : [seg(used / size, Look.dsk.winUsed, wi.found ? (wi.version || qsTr("Windows")) : qsTr("In use")), seg(1 - used / size, Look.dsk.winFree)]
    // The swap part (0.9.6): its own piece at the end of Zirah's room, out of Zirah's number; it follows the slider
    // (with Choose my own picked, the other cards still show Zirah's usual choice)
    readonly property real swap: !host ? 0 : host.ownMode ? (Math.min(Setup.facts.memoryBytes || 0, Math.floor(size / 4)) >= 1e9 ? Math.min(Setup.facts.memoryBytes || 0, Math.floor(size / 4)) : 0)
                                                          : host.swapBytes
    readonly property real swapF: swap > 0 ? Math.max(0.025, swap / size) : 0
    readonly property var eraseAfter: [seg(0.015, Look.dsk.gold), seg(0.985 - swapF, Look.dsk.zirah, qsTr("Zirah · %1").arg(Setup.gb(size - 1e9 - swap)))]
                                      .concat(swap > 0 ? [Look.piece("swap", swapF, "")] : [])
    readonly property var besideAfter: [seg(used / size, Look.dsk.winUsed, qsTr("Windows")),
                                        seg(Math.max(0.03, (winKeeps - winUsed) / size), Look.dsk.winFree),
                                        seg(0.015, Look.dsk.gold), seg(Math.max(0.05, (zirah - swap) / size), Look.dsk.zirah, qsTr("Zirah"))]
                                       .concat(swap > 0 ? [Look.piece("swap", swapF, "")] : [])
    // Choose my own, drawn: what stays, then Zirah's start-up, its two copies, Your files, empty space and a shared place
    readonly property var ownAfter: {
        const keep = wi.found ? Math.min(0.5, used / size + 0.02) : 0
        const out = keep > 0 ? [Look.piece("win", keep, "")] : []
        const rest = 1 - keep
        return out.concat([Look.piece("gold", 0.02, ""), Look.piece("sys", 0.03, ""), Look.piece("files", rest * 0.6, ""),
                           Look.piece("free", rest * 0.08, ""), Look.piece("swap", rest * 0.04, ""), Look.piece("shared", rest * 0.2, "")])
    }

    // ===== The whole disk =====
    PageBody {
        anchors.fill: parent
        Column {
            visible: !page.beside
            width: parent.width
            spacing: 14

            StepHeader {
                width: parent.width
                eyebrow: page.host ? page.host.eyebrow(2, qsTr("Where")) : ""
                title: qsTr("Where should Zirah go?")
                sub: qsTr("Pick the disk, then how Zirah shares it. Nothing changes until you press Install.")
            }

            // The disks: the chosen one wider, the stick greyed out
            Row {
                id: disks
                width: parent.width
                spacing: 10
                readonly property var list: {
                    const all = (Setup.disks || []).slice()
                    // The chosen disk, the others Zirah could use, then the stick it runs from
                    const rank = (d) => d.path === page.host.diskPath ? 0 : d.canInstall ? 1 : d.isBootDisk && d.removable ? 2 : 3
                    all.sort((a, b) => rank(a) - rank(b))
                    const out = all.filter(d => rank(d) < 3).slice(0, 3)
                    return out.length > 1 ? out : all.slice(0, 2)
                }
                readonly property real unit: (width - spacing * (list.length - 1)) / Math.max(1, list.length + 0.35)
                Repeater {
                    model: disks.list
                    delegate: Tile {
                        id: card
                        required property var modelData
                        readonly property bool chosen: modelData.path === page.host.diskPath
                        readonly property bool isStick: modelData.isBootDisk === true
                        readonly property var w: modelData.windows || {}
                        readonly property real u: w.found ? (w.used || 0) / modelData.size : Math.max(0, modelData.size - (modelData.freeBytes || 0)) / modelData.size
                        width: disks.unit * (chosen ? 1.35 : 1)
                        height: 80
                        opacity: isStick || !modelData.canInstall ? 0.55 : 1
                        color: chosen ? page.k.accSoft : page.k.card
                        edge: chosen ? page.k.acc : page.k.ringOff
                        edgeWidth: chosen ? 2 : 1
                        SsdPic { visible: !card.isStick; x: 14; anchors.verticalCenter: parent.verticalCenter }
                        StickPic { visible: card.isStick; lying: true; size: 56; x: 14; anchors.verticalCenter: parent.verticalCenter }
                        Column {
                            x: 14 + 56 + 13
                            width: parent.width - x - 14
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 5
                            Item {
                                width: parent.width; height: 20
                                // The name's full width, measured apart (an elided Text's own follows its width)
                                TextMetrics { id: nameMetrics; text: card.modelData.model; font: diskName.font }
                                // (the pill steps aside in a narrow card before the name shrinks to "…":
                                // the card's own edge and colour still say which one is chosen)
                                readonly property bool pillFits: width - diskPill.width - 10 >= Math.min(Math.ceil(nameMetrics.advanceWidth) + 1, 90)
                                readonly property real room: width - (pillFits ? diskPill.width + 10 : 0)
                                readonly property bool sizeFits: Math.ceil(nameMetrics.advanceWidth) + 6 + diskSize.implicitWidth <= room
                                Text {
                                    id: diskName
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Math.max(0, Math.min(Math.ceil(nameMetrics.advanceWidth) + 1, parent.room))
                                    elide: Text.ElideRight
                                    text: card.modelData.model
                                    color: page.k.text
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                                }
                                Text {
                                    id: diskSize
                                    visible: parent.sizeFits
                                    x: diskName.width + 6
                                    anchors.baseline: diskName.baseline
                                    text: Setup.gb(card.modelData.size)
                                    color: page.k.muted
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                                }
                                Pill {
                                    id: diskPill
                                    visible: parent.pillFits
                                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                    kind: card.chosen ? "info" : "none"
                                    text: card.chosen ? qsTr("Chosen") : card.isStick ? qsTr("This stick") : card.modelData.canInstall ? qsTr("Choose") : qsTr("Too small")
                                }
                            }
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                text: card.isStick ? qsTr("USB stick · Zirah runs from it")
                                      : card.w.found && card.w.bitlocker ? qsTr("%1 · BitLocker on").arg(card.w.version || qsTr("Windows"))
                                      : card.w.found ? qsTr("%1 · %2 used").arg(card.w.version || qsTr("Windows")).arg(Setup.gb(card.w.used || 0))
                                      : card.u > 0.01 ? qsTr("%1 in use").arg(Setup.gb(card.u * card.modelData.size)) : qsTr("Empty")
                                color: page.k.muted
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            DiskBar {
                                visible: !card.isStick
                                width: parent.width; height: 8
                                radius: Look.square ? 0 : 4
                                parts: [{ f: Math.max(0.01, card.u), color: Look.dsk.winUsed, hatch: Look.dsk.winUsedHatch }, { f: 1 - card.u, color: Look.dsk.winFree }]
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: !card.isStick && card.modelData.canInstall && !card.chosen
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: page.host.choose(card.modelData.path)
                        }
                    }
                }
            }

            // No disk here can take Zirah (on the stick, Where comes before the
            // computer's checks): say so, instead of the choices for none
            Tile {
                visible: !page.disk
                big: true
                width: parent.width
                height: noDiskText.implicitHeight + 36
                IconBox { x: 16; y: 18; width: 40; height: 40; iconSize: 20; color: Look.mono ? Look.paper : Look.tone.bad.soft; ink: Look.tone.bad.ink; path: "M3 7h18v10H3z M7 12h.01 M17 12h2" }
                Column {
                    id: noDiskText
                    x: 70; y: 18
                    width: parent.width - x - 20
                    spacing: 4
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: qsTr("No disk here has room for Zirah")
                        color: page.k.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        lineHeight: 1.2
                        // an SSD the firmware's RAID mode hides: why, and the way to it (0.9.12).
                        // Read as the other pages read the facts: Qt's compiled form of
                        // "(Setup.facts || {}).hiddenSsds" crashed the page (a lookup on a map)
                        readonly property int hiddenSsds: Setup.facts.hiddenSsds || 0
                        text: hiddenSsds > 0 ? qsTr("The firmware’s RAID mode (Intel RST) hides %n SSD(s) from Linux.", "", hiddenSsds) + " "
                                           + qsTr("Set the storage mode to AHCI in the computer’s start-up settings; if Windows is on this computer, prepare Windows for it first.")
                              : qsTr("Zirah needs a disk of %1 or more, besides the USB stick. Plug one in, and it shows here; or try Zirah from the stick instead.")
                                .arg(Setup.gb(((Setup.disks || []).find(d => d.minBytes) || {}).minBytes || 40e9))
                        color: page.k.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }

            Text {
                visible: !!page.disk
                text: qsTr("How should Zirah use %1?").arg(page.model)
                color: page.k.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
            }

            // Erase it, go beside Windows, or choose my own
            Row {
                id: choices
                visible: !!page.disk
                width: parent.width
                spacing: 12
                readonly property real cell: (width - 2 * spacing) / 3
                // As tall as the tallest
                readonly property real tall: {
                    let h = 212
                    for (let i = 0; i < children.length; ++i) if (children[i].wanted) h = Math.max(h, children[i].wanted)
                    return h
                }
                Repeater {
                    model: [{ way: "erase" }, { way: "beside" }, { way: "own" }]
                    delegate: Tile {
                        id: choice
                        required property var modelData
                        readonly property bool isBeside: modelData.way === "beside"
                        readonly property bool isOwn: modelData.way === "own"
                        readonly property bool on: page.host.mode === modelData.way
                        readonly property bool usable: isBeside ? page.canBeside : isOwn ? page.canOwn : true
                        readonly property bool red: !isBeside && !isOwn
                        readonly property real wanted: 126 + 13 + choiceText.implicitHeight + 16
                        width: choices.cell
                        height: choices.tall
                        clip: true
                        opacity: usable ? 1 : 0.55
                        color: on ? (red ? Look.tone.bad.soft : page.k.accSoft) : page.k.card
                        edge: on ? (red ? Look.tone.bad.fill : page.k.acc) : page.k.ringOff
                        edgeWidth: on ? 2 : 1
                        // Now and after, drawn
                        TopRounded {
                            x: Math.ceil(choice.edgeWidth); y: x
                            width: parent.width - 2 * x; height: 126 - x
                            radius: Math.max(0, choice.radius - choice.edgeWidth)
                            color: Look.mono ? Look.paper : choice.on && choice.red ? (Look.dk ? Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.08) : Look.alpha("#DC2626", 0.05))
                                   : Look.dk ? Qt.rgba(1, 1, 1, 0.03) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.03)
                            Column {
                                id: bars
                                x: 20; y: 20
                                width: parent.width - 40
                                spacing: 6
                                // (the words' column as wide as the longer of Now and After, German's "Nachher")
                                TextMetrics { id: nowMetrics; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold; text: qsTr("Now") }
                                TextMetrics { id: afterMetrics; font: nowMetrics.font; text: qsTr("After") }
                                readonly property real labelW: Math.min(72, Math.max(34, Math.ceil(Math.max(nowMetrics.advanceWidth, afterMetrics.advanceWidth)) + 1))
                                readonly property real barW: choice.width - 48 - labelW
                                Row {
                                    spacing: 8
                                    Text { width: bars.labelW; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Now"); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                                    DiskBar { width: bars.barW; height: 30; parts: page.nowBar }
                                }
                                Item {
                                    width: parent.width; height: 16
                                    PathIcon {
                                        x: bars.labelW + 8 + bars.barW * 0.3 - 7
                                        size: 16; lineWidth: 1.8
                                        path: "M12 2v16 M5 11l7 8 7-8"
                                        color: page.k.muted
                                    }
                                }
                                Row {
                                    spacing: 8
                                    Text { width: bars.labelW; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: qsTr("After"); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                                    DiskBar {
                                        width: bars.barW; height: 30
                                        separators: choice.isOwn
                                        parts: choice.isBeside ? page.besideAfter : choice.isOwn ? page.ownAfter : page.eraseAfter
                                    }
                                }
                            }
                        }
                        Row {
                            x: 16; y: 126 + 13
                            spacing: 10
                            Radio { y: 1; on: choice.on; fill: choice.red ? Look.tone.bad.fill : page.k.accFill }
                            Column {
                                id: choiceText
                                spacing: 3
                                width: choice.width - 16 - 16 - 28
                                Flow {
                                    width: parent.width
                                    spacing: 7
                                    Text {
                                        width: Math.min(implicitWidth, parent.width)
                                        wrapMode: Text.Wrap
                                        text: choice.isBeside ? qsTr("Beside Windows") : choice.isOwn ? qsTr("Choose my own") : qsTr("Erase the disk and install Zirah")
                                        color: choice.on && choice.red ? Look.tone.bad.ink : page.k.text
                                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                                    }
                                    // The third way's badge
                                    Rectangle {
                                        visible: choice.isOwn
                                        width: badge.implicitWidth + 14; height: 18
                                        radius: page.k.pillR
                                        color: page.k.accSoft
                                        border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                        Text { id: badge; anchors.centerIn: parent; text: qsTr("More choices"); color: page.k.acc; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                                    }
                                }
                                Text {
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    lineHeight: 1.15
                                    text: choice.isBeside ? (choice.usable ? qsTr("Keeps Windows and its files. Each start lets you pick which one.") : page.disk ? page.disk.besideWhy : "")
                                          : choice.isOwn ? (choice.usable ? qsTr("Which parts Zirah may use, the kind of Your files, its size, and extra places.") : page.disk ? page.disk.ownWhy : "")
                                          : page.wi.found ? qsTr("Everything on it goes: Windows, its files, all of it. Zirah gets all %1.").arg(Setup.gb(page.size))
                                          : qsTr("Everything on it goes. Zirah gets all %1.").arg(Setup.gb(page.size))
                                    color: page.k.muted
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                                }
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: choice.usable && !choice.on
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: page.host.mode = choice.modelData.way
                        }
                    }
                }
            }

            // What the colours are (Choose my own: its parts too)
            Flow {
                visible: !!page.disk
                width: parent.width
                spacing: 16
                Repeater {
                    model: page.own ? [[qsTr("Windows"), Look.piece("win", 1)], [qsTr("Another Linux"), Look.piece("linux", 1)], [qsTr("Empty"), Look.piece("free", 1)],
                                       [qsTr("Zirah’s start-up"), Look.piece("gold", 1)], [qsTr("Zirah, two copies"), Look.piece("sys", 1)],
                                       [qsTr("Your files"), Look.piece("files", 1)], [qsTr("Swap"), Look.piece("swap", 1)], [qsTr("A shared place"), Look.piece("shared", 1)]]
                           : [[qsTr("Windows"), { color: Look.dsk.winUsed }], [qsTr("Free"), { color: Look.dsk.winFree }], [qsTr("Zirah"), { color: Look.dsk.zirah }],
                              [qsTr("Zirah’s start-up, 1 GB"), { color: Look.dsk.gold }]].concat(page.swap > 0 ? [[qsTr("Swap"), Look.piece("swap", 1)]] : [])
                    delegate: Row {
                        required property var modelData
                        spacing: 6
                        height: 16
                        DiskBar {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 11; height: 11; radius: Look.square ? 0 : 2
                            parts: [Object.assign({}, parent.modelData[1], { f: 1, label: "", icon: "" })]
                        }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: parent.modelData[0]; color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }

            // The swap part (0.9.6): Zirah's choice, or smaller, or none
            SwapSize {
                visible: !!page.disk && !page.own && page.disk.canInstall === true
                width: parent.width
                value: page.host ? page.host.swapBytes : 0
                most: page.host ? page.host.swapAuto : 0
                choice: most
                onMoved: (bytes) => page.host.swapAsked = bytes
                onReset: page.host.swapAsked = -1
            }

            // Plainly: what goes (Choose my own: what comes next)
            Rectangle {
                visible: !!page.disk
                readonly property var tone: page.own ? Look.tone.info : Look.tone.bad
                width: parent.width
                height: 42
                radius: page.k.ir
                color: tone.soft
                border.width: 1
                border.color: tone.line
                Accessible.role: Accessible.AlertMessage
                Accessible.name: alertText.text
                PathIcon {
                    x: 14; anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2.2
                    path: page.own ? "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v5 M12 7.5h.01" : "M12 3l9.5 17h-19z M12 10v4.5 M12 17.5h.01"
                    color: parent.tone.ink
                }
                Text {
                    id: alertText
                    x: 42; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - asideText.implicitWidth - 28
                    elide: Text.ElideRight
                    text: page.own ? qsTr("Next: the room Zirah may use, then its parts, then a last check.")
                          : page.wi.found ? qsTr("Everything on %1 is erased, Windows too.").arg(page.model) : qsTr("Everything on %1 is erased.").arg(page.model)
                    color: parent.tone.ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text {
                    id: asideText
                    anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                    text: page.own ? qsTr("Nothing changes until Install.") : qsTr("Copy anything you want to keep first.")
                    color: parent.tone.ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }

        // ===== Beside Windows =====
        Column {
            visible: page.beside
            width: parent.width
            spacing: 14

            StepHeader {
                width: parent.width
                eyebrow: page.host ? page.host.eyebrow(2, qsTr("Where")) : ""
                title: qsTr("Where should Zirah go?")
                sub: qsTr("Pick the disk, then how Zirah shares it. Nothing changes until you press Install.")
            }

            Row {
                width: parent.width
                spacing: 10
                Repeater {
                    model: [[qsTr("Erase the disk and install Zirah"), "erase"], [qsTr("Beside Windows"), "beside"], [qsTr("Choose my own"), "own"]]
                    delegate: Tile {
                        id: compact
                        required property var modelData
                        readonly property bool on: page.host.mode === modelData[1]
                        readonly property bool usable: modelData[1] !== "own" || page.canOwn
                        width: (parent.width - 20) / 3; height: 42
                        opacity: usable ? 1 : 0.55
                        color: on ? page.k.accSoft : page.k.card
                        edge: on ? page.k.acc : page.k.ringOff
                        edgeWidth: on ? 2 : 1
                        Row {
                            x: 14; anchors.verticalCenter: parent.verticalCenter
                            spacing: 10
                            Radio { anchors.verticalCenter: parent.verticalCenter; on: compact.on }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: compact.width - 14 - 28 - 10
                                elide: Text.ElideRight
                                text: compact.modelData[0]
                                color: page.k.text
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: compact.on ? Font.DemiBold : Font.Normal
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: !compact.on && compact.usable
                            cursorShape: Qt.PointingHandCursor
                            onClicked: page.host.mode = compact.modelData[1]
                        }
                    }
                }
            }

            // The disk, to scale, with a handle between Windows and Zirah
            Tile {
                id: share
                big: true
                width: parent.width
                // (taller when a side's words under the disk take two lines, as in Arabic)
                height: Math.max(208, 155 + Math.max(winLegend.implicitHeight, zirahLegend.implicitHeight) + 16)
                // Shares of the disk: what's before Windows, Windows used, Windows' free room, start-up, Zirah, what's after
                readonly property real pre: page.winStart / page.size
                readonly property real wu: page.winUsed / page.size
                readonly property real wf: Math.max(0, page.winKeeps - page.winUsed) / page.size
                readonly property real gold: Math.max(0.012, page.bootPart / page.size)
                readonly property real fx: page.zirah / page.size
                // What comes after Zirah's room (Windows' Recovery): drawn apart only with a swap piece before it
                readonly property real post: Math.max(0, 1 - pre - wu - wf - gold - fx)
                readonly property real sw: page.swap > 0 ? Math.min(fx * 0.5, Math.max(0.012, page.swap / page.size)) : 0
                readonly property real handleAt: pre + wu + wf
                Row {
                    x: 18; y: 16
                    spacing: 10
                    Text { text: qsTr("%1 · %2").arg(page.model).arg(Setup.gb(page.size)); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Text { anchors.baseline: parent.children[0].baseline; text: qsTr("Drag the handle to share the disk."); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
                Item {
                    id: track
                    x: 18; y: 51
                    width: parent.width - 36; height: 60
                    DiskBar {
                        anchors.fill: parent
                        labelSize: 12.5
                        parts: [
                            { f: Math.max(0.006, share.pre), color: Look.mix(Look.dk ? "#71717A" : "#64748B", "#000000", 0.3), label: "" },
                            { f: share.wu, color: Look.dsk.winUsed, label: qsTr("%1 · %2 used").arg(page.wi.version || qsTr("Windows")).arg(Setup.gb(page.winUsed)), hatch: Look.dsk.winUsedHatch, pad: 14 },
                            { f: share.wf, color: Look.dsk.winFree, label: "" },
                            { f: share.gold, color: Look.dsk.gold, label: "" },
                            { f: Math.max(0.01, 1 - share.pre - share.wu - share.wf - share.gold - (share.sw > 0 ? share.sw + share.post : 0)), color: Look.dsk.zirah, label: qsTr("Zirah"), pad: 22 }
                        ].concat(share.sw > 0 ? [Look.piece("swap", share.sw, "")] : [])
                         .concat(share.sw > 0 && share.post > 0 ? [{ f: share.post, color: Look.mix(Look.dk ? "#71717A" : "#64748B", "#000000", 0.3), label: "" }] : [])
                    }
                    // The handle
                    Item {
                        id: handle
                        x: track.width * share.handleAt
                        y: -9; height: track.height + 18; width: 0
                        Rectangle { x: -2; width: 4; height: parent.height; radius: Look.square ? 0 : 2; color: Look.dsk.handle }
                        Rectangle {
                            id: handleKnob
                            x: -15; y: parent.height / 2 - 15
                            width: 30; height: 30
                            radius: Look.square ? 0 : 15
                            color: Look.mono ? Look.paper : "#FFFFFF"
                            border.width: 2; border.color: Look.dsk.handleRing
                            PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.6; path: "M9 7l-5 5 5 5 M15 7l5 5-5 5"; color: Look.dsk.handleInk }
                        }
                    }
                    MouseArea {
                        id: shareMouse
                        anchors.fill: parent
                        anchors.margins: -10
                        enabled: page.canBeside
                        hoverEnabled: true
                        cursorShape: Qt.SplitHCursor
                        Accessible.role: Accessible.Slider
                        Accessible.name: qsTr("Drag the handle to share the disk.")
                        function pick(mx) {
                            // Zirah gets what's right of the handle (less the start-up part and what comes after Windows' room)
                            const after = 1 - share.pre - share.wu - share.wf - share.gold - share.fx
                            const at = Math.max(0, Math.min(1, (mx - 10) / track.width))
                            const want = (1 - at - share.gold - Math.max(0, after)) * page.size
                            const lo = (page.disk && page.disk.minBytes) || 40e9
                            const hi = (page.disk && page.disk.besideMaxBytes) || lo
                            page.host.zirahBytes = Math.round(Math.max(lo, Math.min(hi, want)) / 1e9) * 1e9
                        }
                        onPressed: (e) => pick(e.x)
                        onPositionChanged: (e) => { if (pressed) pick(e.x) }
                    }
                    // On the handle: what it does
                    HoverTip { target: handleKnob; hovered: shareMouse.containsMouse && !shareMouse.pressed && Math.abs(shareMouse.mouseX - 10 - handle.x) <= 18; text: qsTr("Drag the handle to share the disk.") }
                }
                // The scale
                Item {
                    x: 18; y: 51 + 60 + 4 + 8
                    width: parent.width - 36; height: 14
                    Repeater {
                        model: 5
                        delegate: Text {
                            required property int index
                            readonly property real step: page.size / 4
                            x: parent.width * index / 4 - (index === 0 ? 0 : index === 4 ? implicitWidth : implicitWidth / 2)
                            text: index === 4 ? Setup.gb(page.size) : String(Math.round(step * index / 1e9))
                            color: page.k.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                        }
                    }
                }
                Rectangle { x: 18; y: 145; width: parent.width - 36; height: 1; color: page.k.line }
                // Each side's words in its own half, never over the other's
                Column {
                    id: winLegend
                    x: 18; y: 155
                    width: (parent.width - 36 - 16) / 2
                    spacing: 2
                    Row {
                        spacing: 7
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 10; height: 10; radius: Look.square ? 0 : 2; color: Look.dsk.winUsed; border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                        Text { text: qsTr("Windows keeps %1").arg(Setup.gb(page.winKeeps)); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                           text: qsTr("%1 of it used. Its own start-up part stays as it is.").arg(Setup.gb(page.winUsed)); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Column {
                    id: zirahLegend
                    anchors.right: parent.right; anchors.rightMargin: 18
                    y: 155
                    width: (parent.width - 36 - 16) / 2
                    spacing: 2
                    Row {
                        anchors.right: parent.right
                        spacing: 7
                        Text { text: qsTr("Zirah gets %1").arg(Setup.gb(page.zirah - page.swap)); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 10; height: 10; radius: Look.square ? 0 : 2; color: Look.dsk.zirah; border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                    }
                    Text {
                        anchors.right: parent.right
                        width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                        horizontalAlignment: Text.AlignRight
                        text: page.bootPart > 0 ? qsTr("Plus a 1 GB start-up part of its own, by the handle.") : qsTr("Its start files go beside Windows’ own.")
                        color: page.k.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }

            // The swap part (0.9.6), out of Zirah's share
            SwapSize {
                visible: page.canBeside
                width: parent.width
                value: page.host ? page.host.swapBytes : 0
                most: page.host ? page.host.swapAuto : 0
                choice: most
                onMoved: (bytes) => page.host.swapAsked = bytes
                onReset: page.host.swapAsked = -1
            }

            // Windows' checks, as tall as the tallest
            Row {
                id: checksRow
                width: parent.width
                spacing: 10
                readonly property real tall: {
                    let h = 100
                    for (let i = 0; i < children.length; ++i) if (children[i].wanted) h = Math.max(h, children[i].wanted)
                    return h
                }
                Repeater {
                    model: [
                        ["M12 3v9 M6.3 7.3a8 8 0 1 0 11.4 0", qsTr("Windows shut down fully"),
                         page.wi.hibernated ? qsTr("It’s asleep (Fast Startup). In Windows, hold Shift while you choose Shut down.") : qsTr("Not hibernated or fast-started. Zirah checked."),
                         page.wi.hibernated ? "bad" : "ok", page.wi.hibernated ? qsTr("No") : qsTr("Yes")],
                        ["M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z", page.wi.bitlocker ? qsTr("BitLocker is on") : qsTr("BitLocker is off"),
                         qsTr("If it’s on: turn BitLocker off in Windows first. Zirah can’t shrink a locked disk."),
                         page.wi.bitlocker ? "bad" : "ok", page.wi.bitlocker ? qsTr("On") : qsTr("Off")],
                        ["M12 3l9 16H3z M12 10v4 M12 17h.01", qsTr("Keep a copy"), qsTr("Shrinking a disk is safe, but keep a copy of anything you can’t lose."), "warn", qsTr("Worth it")]
                    ]
                    delegate: Tile {
                        id: check
                        required property var modelData
                        readonly property var tone: Look.tone[modelData[3]]
                        width: (parent.width - 20) / 3
                        height: checksRow.tall
                        readonly property real wanted: checkCol.implicitHeight + 24
                        Column {
                            id: checkCol
                            x: 14; y: 12
                            width: parent.width - 28
                            spacing: 5
                            Item {
                                width: parent.width; height: 32
                                IconBox { width: 30; height: 30; iconSize: 16; path: check.modelData[0]; color: check.tone.soft; ink: check.tone.ink }
                                Pill { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; kind: check.modelData[3]; text: check.modelData[4] }
                            }
                            Text { text: check.modelData[1]; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                lineHeight: 1.2
                                text: check.modelData[2]
                                color: page.k.muted
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                    }
                }
            }

            // The start menu, drawn
            Tile {
                big: true
                width: parent.width
                height: 106
                Rectangle {
                    id: menu
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    width: 176; height: 80
                    radius: page.k.rowR
                    color: Look.mono ? "#000000" : "#16181D"
                    border.width: 1
                    border.color: Look.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.08)
                    Column {
                        x: 8; y: 8
                        width: parent.width - 16
                        spacing: 2
                        Rectangle {
                            width: parent.width; height: 20
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0; color: Look.mono ? "#FFFFFF" : Qt.rgba(227 / 255, 182 / 255, 77 / 255, 0.32) }
                                GradientStop { position: 1; color: Look.mono ? "#FFFFFF" : Qt.rgba(227 / 255, 182 / 255, 77 / 255, 0.08) }
                            }
                            Rectangle { visible: !Look.mono; width: 2; height: parent.height; color: "#DDAE48" }
                            Text {
                                x: 8; anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Zirah %1").arg(Setup.facts.version || "")
                                color: Look.mono ? "#000000" : "#FBE6A0"
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                            }
                        }
                        Item {
                            width: parent.width; height: 22
                            Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Windows"); color: Look.mono ? "#FFFFFF" : "#C9CED6"; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                        }
                        Text { x: 10; text: qsTr("Starts Zirah in 5 s"); color: Look.mono ? "#FFFFFF" : "#8B929C"; font.family: Theme.t.font; font.pixelSize: Theme.fs(9.5) }
                    }
                }
                Column {
                    x: menu.x + menu.width + 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 16
                    spacing: 3
                    Text { text: qsTr("Each start lets you pick Zirah or Windows"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: qsTr("Zirah starts unless you choose. Windows stays as it was, only smaller.")
                        color: page.k.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        text: page.beside ? qsTr("Windows is shrunk when you press Install, after the next step.")
                          : qsTr("Nothing is erased yet: that happens when you press Install, after the next step.")
        Btn { text: qsTr("Back"); onClicked: page.host.backward("where") }
        Btn {
            text: qsTr("Next")
            kind: "primary"
            enabled: !!page.disk && (page.beside ? page.canBeside : page.own ? page.canOwn : page.disk.canInstall)
            onClicked: page.host.forward("where")
        }
    }
}
