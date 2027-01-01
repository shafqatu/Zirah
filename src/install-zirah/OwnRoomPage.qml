import QtQuick
import Zirah.Ui
import Zirah.InstallZirah

// Choose my own, page 1 of 3: which parts Zirah may use. The disks (another
// can be picked here too), the chosen one drawn with Zirah's room bracketed
// over it, then a row for each part: Keep, Make smaller (Windows) or Remove.
// Windows' reserved part, Recovery and a start-up part follow the others.
// What's left in one piece is Zirah's room (OwnPlan); Next waits until it
// is big enough and nothing marked like Zirah's own stays.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var plan: host ? host.own : null
    readonly property var disk: host ? host.disk : null
    readonly property string lockD: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z"

    // A row's choice: Keep / Make smaller / Remove, Remove in red when chosen
    component Seg: Rectangle {
        id: seg
        property var options: []          // [{ label, value, bad, enabled }]
        property string current: ""
        signal picked(string value)
        width: segRow.implicitWidth + 4; height: 30
        radius: Theme.c.segRadius
        color: Theme.c.segBg
        border.width: Theme.c.segBorder === "transparent" ? 0 : 1
        border.color: Theme.c.segBorder
        Accessible.role: Accessible.PageTabList
        Row {
            id: segRow
            x: 2; y: 2
            spacing: 2
            Repeater {
                model: seg.options
                delegate: Rectangle {
                    id: opt
                    required property var modelData
                    readonly property bool on: seg.current === modelData.value
                    readonly property bool usable: modelData.enabled !== false
                    width: optText.implicitWidth + 24; height: 26
                    radius: Theme.c.segRadius
                    color: on ? (modelData.bad ? (Look.mono ? Look.ink : Look.tone.bad.fill) : Theme.c.segSelBg) : "transparent"
                    opacity: usable ? 1 : 0.42
                    Accessible.role: Accessible.PageTab
                    Accessible.name: modelData.label
                    Accessible.checked: on
                    Text {
                        id: optText
                        anchors.centerIn: parent
                        text: opt.modelData.label
                        color: opt.on ? (opt.modelData.bad ? (Look.mono ? Look.paper : "#FFFFFF") : Theme.c.segSelText) : Theme.c.segText
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: opt.on ? Font.DemiBold : Font.Normal
                    }
                    MouseArea {
                        anchors.fill: parent
                        enabled: opt.usable && !opt.on
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: seg.picked(opt.modelData.value)
                    }
                }
            }
        }
    }

    PageBody {
        anchors.fill: parent
        Column {
            width: parent.width
            spacing: 12

            OwnHead {
                width: parent.width
                host: page.host
                at: 0
                title: qsTr("Which parts may Zirah use?")
                sub: qsTr("Keep a part, make Windows smaller, or remove a part. Zirah gets the room that is free in one piece.")
            }

            // The disks: another can be picked here too
            Row {
                id: disks
                width: parent.width
                spacing: 10
                readonly property var list: {
                    const all = page.host ? page.host.candidates.slice() : []
                    all.sort((a, b) => (a.path === page.host.diskPath ? 0 : 1) - (b.path === page.host.diskPath ? 0 : 1))
                    return all.slice(0, 2)
                }
                Repeater {
                    model: disks.list
                    delegate: Tile {
                        id: card
                        required property var modelData
                        readonly property bool chosen: modelData.path === page.host.diskPath
                        readonly property bool cant: chosen && !!page.plan && (page.plan.conflicts.length > 0 || modelData.canInstallOwn === false)
                        readonly property var p: (modelData.partitions || []).slice().sort((a, b) => a.start - b.start)
                        width: (disks.width - disks.spacing) / 2
                        height: 58
                        color: cant ? Look.tone.bad.soft : chosen ? page.k.accSoft : page.k.card
                        edge: cant ? Look.tone.bad.line : chosen ? page.k.acc : page.k.ringOff
                        edgeWidth: chosen ? 2 : 1
                        opacity: modelData.canInstallOwn === false && !chosen ? 0.55 : 1
                        SsdPic { x: 13; anchors.verticalCenter: parent.verticalCenter; scale: 0.86 }
                        Column {
                            x: 13 + 56 + 8
                            width: parent.width - x - 13
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 3
                            Item {
                                width: parent.width; height: 20
                                // (in a narrow card the size goes first, then the name is cut short:
                                // never under the pill)
                                Row {
                                    id: ownName
                                    readonly property real room: parent.width - ownPill.width - 8
                                    spacing: 6
                                    anchors.verticalCenter: parent.verticalCenter
                                    Text { id: ownModel; width: Math.min(implicitWidth, ownName.room); elide: Text.ElideRight
                                           text: card.modelData.model; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                    Text { visible: ownModel.implicitWidth + 6 + implicitWidth <= ownName.room
                                           anchors.baseline: ownModel.baseline; text: Setup.gb(card.modelData.size); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                                }
                                Pill {
                                    id: ownPill
                                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                    kind: card.cant ? "bad" : card.chosen ? "info" : "none"
                                    text: card.cant ? qsTr("Can’t yet") : card.chosen ? qsTr("Chosen") : qsTr("Choose")
                                }
                            }
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                text: {
                                    const d = card.modelData
                                    const names = card.p.filter(x => x.system).map(x => x.system)
                                    if (d.windows && d.windows.found) names.unshift(d.windows.version || qsTr("Windows"))
                                    if ((d.freeBytes || 0) >= 1e9) names.push(qsTr("%1 empty").arg(Setup.gb(d.freeBytes)))
                                    return names.length ? names.join(" · ") : qsTr("Empty")
                                }
                                color: page.k.muted
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: !card.chosen && card.modelData.canInstallOwn !== false
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: page.host.choose(card.modelData.path)
                        }
                    }
                }
            }

            // The disk, Zirah's room bracketed over it
            Tile {
                big: true
                width: parent.width
                height: track.y + track.height + 12
                Row {
                    id: barHead
                    x: 16; y: 12
                    spacing: 10
                    Text { text: page.disk ? qsTr("%1 · %2").arg(page.disk.model).arg(Setup.gb(page.disk.size)) : ""; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Text { anchors.baseline: parent.children[0].baseline; text: qsTr("Choose for each part below."); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
                Item {
                    id: track
                    // Under the heading, with room for the bracket's label (taller in Nastaliq)
                    x: 16; y: Math.max(40, barHead.y + barHead.height + Math.max(0, bracketWords.implicitHeight - 17) + 4)
                    width: parent.width - 32; height: 60
                    readonly property real size: page.disk ? page.disk.size : 1
                    // The bracket over the room
                    Item {
                        visible: !!page.plan && page.plan.room.size > 0
                        x: track.width * (page.plan ? page.plan.room.start : 0) / track.size
                        width: Math.max(40, track.width * (page.plan ? page.plan.room.size : 0) / track.size)
                        height: 24
                        Text {
                            id: bracketWords
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom; anchors.bottomMargin: 24 - 17 + 2
                            width: Math.min(implicitWidth, Math.max(parent.width, 200))
                            elide: Text.ElideRight
                            text: page.plan ? qsTr("Zirah’s room · %1").arg(Setup.gb(page.plan.room.size)) : ""
                            color: Look.dsk.bracket
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold
                        }
                        Rectangle { x: 1; y: 17; width: parent.width - 2; height: 2; color: Look.dsk.bracket }
                        Rectangle { x: 1; y: 17; width: 2; height: 7; color: Look.dsk.bracket }
                        Rectangle { x: parent.width - 3; y: 17; width: 2; height: 7; color: Look.dsk.bracket }
                    }
                    DiskBar {
                        y: 26
                        width: parent.width; height: 34
                        labelSize: 12
                        separators: true
                        parts: page.plan ? page.plan.chosenBar(true) : []
                    }
                }
            }

            // A row for each part (and each empty piece)
            Tile {
                id: table
                big: true
                width: parent.width
                readonly property real wanted: rows.implicitHeight + 8
                height: Math.min(wanted, Math.max(120, page.height - y - summary.height - 12 - 47 - 8))
                Flickable {
                    anchors.fill: parent
                    anchors.topMargin: 4; anchors.bottomMargin: 4
                    clip: true
                    contentHeight: rows.implicitHeight
                    interactive: contentHeight > height
                    boundsBehavior: Flickable.StopAtBounds
                    Column {
                        id: rows
                        width: parent.width
                        Repeater {
                            model: {
                                if (!page.plan) return []
                                // Parts and the empty pieces between them, in disk order; Windows' tiny reserved part left out
                                const out = []
                                const pl = page.plan
                                let at = pl.first
                                for (const p of pl.parts) {
                                    if (p.start - at >= 1e9) out.push({ gap: true, start: at, size: p.start - at })
                                    if (!(p.role === "msr" && p.size < 128 * pl.mib)) out.push({ gap: false, part: p })
                                    at = Math.max(at, p.start + p.size)
                                }
                                if (pl.last - at >= 1e9) out.push({ gap: true, start: at, size: pl.last - at })
                                return out
                            }
                            delegate: Rectangle {
                                id: row
                                required property var modelData
                                required property int index
                                readonly property var pl: page.plan
                                readonly property var p: modelData.part
                                readonly property string act: modelData.gap ? "" : pl.stateOf(p)
                                readonly property bool locked: !modelData.gap && pl.lockText(p) !== ""
                                readonly property bool isWin: !modelData.gap && pl.isWin(p)
                                readonly property bool conflict: !modelData.gap && p.role === "conflict"
                                readonly property bool inRoom: modelData.gap && modelData.start < pl.room.start + pl.room.size && modelData.start + modelData.size > pl.room.start
                                width: rows.width
                                // Taller for Nastaliq and big text
                                readonly property real head: Math.max(44, nameCol.implicitHeight + 12)
                                height: head + (why.visible ? why.implicitHeight + 4 : 0) + (smaller.visible ? 34 : 0)
                                color: (act === "remove" && !locked) || (conflict && act !== "remove") ? Look.tone.bad.soft : "transparent"
                                Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: page.k.line }
                                Item {
                                    x: 16; width: parent.width - 32; height: row.head
                                    DiskBar {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 14; height: 14; radius: Look.square ? 0 : 3
                                        parts: [row.modelData.gap ? Look.piece("free", 1) : row.act === "remove" ? Look.piece("gone", 1) : Look.piece(row.pl.pieceKind(row.p), 1)]
                                    }
                                    Column {
                                        id: nameCol
                                        x: 26
                                        width: parent.width - x - 70 - 290
                                        anchors.verticalCenter: parent.verticalCenter
                                        Text {
                                            width: parent.width; elide: Text.ElideRight
                                            text: row.modelData.gap ? qsTr("Empty") : row.pl.nameOf(row.p)
                                            color: page.k.text
                                            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                                        }
                                        Text {
                                            visible: text !== ""
                                            width: parent.width; elide: Text.ElideRight
                                            text: row.modelData.gap ? "" : row.pl.kindOf(row.p)
                                            color: page.k.muted
                                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                        }
                                    }
                                    Text {
                                        x: parent.width - 290 - 70
                                        width: 70
                                        anchors.verticalCenter: parent.verticalCenter
                                        horizontalAlignment: Text.AlignRight
                                        text: Setup.gb(row.modelData.gap ? row.modelData.size : row.p.size)
                                        color: page.k.text
                                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                                    }
                                    // What happens: a choice, a padlock and why, or (empty space) whether it's Zirah's room
                                    Item {
                                        anchors.right: parent.right
                                        width: 280; height: parent.height
                                        Seg {
                                            visible: !row.modelData.gap && !row.locked
                                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                            current: row.pl.chosen(row.p || {}) === "smaller" && !row.pl.windowsSmaller ? "smaller" : row.act
                                            options: row.isWin ? [{ label: qsTr("Keep"), value: "keep" },
                                                                  { label: qsTr("Make smaller"), value: "smaller", enabled: row.p.canShrink === true },
                                                                  { label: qsTr("Remove"), value: "remove", bad: true }]
                                                               : [{ label: qsTr("Keep"), value: "keep" }, { label: qsTr("Remove"), value: "remove", bad: true }]
                                            onPicked: (v) => row.pl.choose(row.p, v)
                                        }
                                        Row {
                                            visible: row.locked
                                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                            spacing: 6
                                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; path: page.lockD; color: page.k.muted }
                                            Text { anchors.verticalCenter: parent.verticalCenter; text: row.locked ? row.pl.lockText(row.p) : ""; color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                                        }
                                        Pill {
                                            visible: row.modelData.gap && row.inRoom
                                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                            kind: row.pl.canGoOn ? "info" : "none"
                                            text: qsTr("Zirah’s room")
                                        }
                                    }
                                }
                                // Why a part marked like Zirah's can't stay
                                Text {
                                    id: why
                                    visible: row.conflict && row.act !== "remove"
                                    x: 42; y: row.head - 4
                                    width: parent.width - x - 16
                                    wrapMode: Text.Wrap
                                    text: qsTr("Its system part is marked the way Zirah marks its own, so Zirah’s first start would take it for Zirah’s.")
                                    color: Look.tone.bad.ink
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                                }
                                // Windows made smaller: how much it keeps
                                Row {
                                    id: smaller
                                    visible: row.isWin && row.pl.chosen(row.p) === "smaller"
                                    x: 42; y: row.head - 2
                                    spacing: 12
                                    Text {
                                        width: 170
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: qsTr("Windows keeps %1").arg(Setup.gb(row.pl.windowsTo))
                                        color: page.k.text
                                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                                    }
                                    ValueSlider {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: row.width - 42 - 170 - 12 - 16 - 200
                                        from: row.pl.windowsMin; to: row.pl.windowsMax; step: 1e9
                                        value: row.pl.windowsTo
                                        name: qsTr("Windows keeps %1").arg(Setup.gb(row.pl.windowsTo))
                                        onMoved: (v) => row.pl.windowsTo = Math.round(v / 1e9) * 1e9
                                    }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: qsTr("%1 of it used.").arg(Setup.gb(row.pl.win ? row.pl.win.used || 0 : 0))
                                        color: page.k.muted
                                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Zirah's room, or what stands in the way
            Rectangle {
                id: summary
                readonly property var pl: page.plan
                readonly property string conflictName: pl && pl.conflicts.length ? pl.nameOf(pl.conflicts[0]) : ""
                readonly property string kind: !pl || !page.disk ? "none" : page.disk.canInstallOwn === false ? "own"
                                              : pl.conflicts.length ? "conflict" : !pl.fits ? "small" : "ok"
                readonly property var tone: kind === "ok" ? Look.tone.ok : Look.tone.bad
                width: parent.width
                height: sumText.implicitHeight + 22
                radius: page.k.ir
                color: tone.soft
                border.width: 1; border.color: tone.line
                Accessible.role: Accessible.AlertMessage
                Accessible.name: big.text + " " + small.text
                PathIcon {
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    size: 20; lineWidth: 2.4
                    path: summary.kind === "ok" ? "M5 12.5l4.5 4.5L19 7.5" : "M12 3l9.5 17h-19z M12 10v4.5 M12 17.5h.01"
                    color: summary.tone.ink
                }
                Column {
                    id: sumText
                    x: 46; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 14
                    spacing: 2
                    Text {
                        id: big
                        width: parent.width; wrapMode: Text.Wrap
                        text: {
                            const pl = summary.pl
                            if (!pl) return ""
                            switch (summary.kind) {
                            case "own": return page.disk.ownWhy
                            case "conflict": return qsTr("Remove %1, or pick another disk").arg(summary.conflictName)
                            case "small": return qsTr("%1 more is needed in one piece").arg(Setup.gb(Math.max(1e9, Math.max(pl.minBytes - pl.room.size, pl.filesMin + pl.slack - pl.area))))
                            default: return qsTr("Zirah’s room: %1 in one piece").arg(Setup.gb(pl.room.size))
                            }
                        }
                        color: summary.tone.ink
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                    }
                    Text {
                        id: small
                        visible: text !== ""
                        width: parent.width; wrapMode: Text.Wrap
                        text: {
                            const pl = summary.pl
                            if (!pl) return ""
                            switch (summary.kind) {
                            case "own": return ""
                            case "conflict": return qsTr("Two systems with parts marked alike can’t share a disk. The files in %1 would go with it: copy them first.").arg(summary.conflictName)
                            case "small": return qsTr("Zirah needs %1; the biggest free piece has %2. Remove a part or make Windows smaller.").arg(Setup.gb(pl.minBytes)).arg(Setup.gb(pl.room.size))
                            default:
                                const removedIn = pl.removed.some(p => p.start < pl.room.start + pl.room.size && p.start + p.size > pl.room.start)
                                const stays = pl.systemsKept().length > 0 || (!!pl.win && !pl.windowsGoes)
                                return (removedIn ? qsTr("From what’s removed and the empty space beside it. Zirah needs %1.").arg(Setup.gb(pl.minBytes))
                                                  : qsTr("Empty space the disk has now. Zirah needs %1.").arg(Setup.gb(pl.minBytes)))
                                       + (stays ? " " + qsTr("Each start lets you pick.") : "")
                            }
                        }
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
        text: page.plan && page.plan.canGoOn ? qsTr("Nothing is removed until you press Install.") : qsTr("Next waits until the disk can take Zirah.")
        Btn { text: qsTr("Back"); onClicked: page.host.backward("room") }
        Btn {
            text: qsTr("Next")
            kind: "primary"
            enabled: !!page.plan && page.plan.canGoOn
            onClicked: page.host.forward("room")
        }
    }
}
