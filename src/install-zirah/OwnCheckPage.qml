import QtQuick
import Zirah.Ui
import Zirah.InstallZirah

// Choose my own, page 3 of 3: a last look before Install. The disk now and
// after, then every change in words: a part that goes is red, with how much
// is on it, and Next waits for the tick ("I have copies…").
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var plan: host ? host.own : null
    readonly property var disk: host ? host.disk : null

    // Every change, in order: what goes, Windows made smaller, Zirah's parts, the places, what stays
    readonly property var changes: {
        const pl = plan
        if (!pl || !disk) return []
        const out = []
        for (const p of pl.removed)
            out.push({ piece: "gone", x: true, title: qsTr("%1 is removed").arg(pl.nameOf(p)), size: Setup.gb(p.size),
                       detail: p.used > 0 ? qsTr("With the %1 of files on it.").arg(Setup.gb(p.used)) : qsTr("With everything on it.") })
        if (pl.windowsSmaller)
            out.push({ piece: "win", title: qsTr("%1 is made smaller").arg(pl.nameOf(pl.winPart)), size: Setup.gb(pl.windowsTo),
                       detail: qsTr("From %1 to %2. Its files stay.").arg(Setup.gb(pl.winPart.size)).arg(Setup.gb(pl.windowsTo)) })
        if (pl.needBoot)
            out.push({ piece: "gold", title: qsTr("Zirah’s own start-up part"), size: Setup.gb(pl.bootBytes),
                       detail: !pl.espKept ? qsTr("Where the computer finds Zirah when it starts.")
                               : pl.espKept.windowsBoot ? qsTr("Windows’ start-up part is too small to hold Zirah’s too.")
                               : qsTr("The start-up part that stays is too small to hold Zirah’s too.") })
        out.push({ piece: "sys", title: qsTr("Two copies of Zirah, sealed"), size: Setup.gb(2 * pl.copyBytes),
                   detail: qsTr("One runs; the other takes the next update.") })
        out.push({ piece: "files", title: qsTr("Your files · %1 · encrypted").arg(pl.kindName), size: Setup.gb(pl.files),
                   detail: Setup.facts.tpm === false ? qsTr("Made at the first start.") : qsTr("Made at the first start, and opened by this computer’s chip.") })
        if (pl.empty >= 1e9)
            out.push({ piece: "free", title: qsTr("Left empty"), size: Setup.gb(pl.empty),
                       detail: pl.format === "xfs" ? qsTr("XFS can grow into it later.") : qsTr("Disks can grow Your files into it later.") })
        if (pl.swap > 0)
            out.push({ piece: "swap", title: qsTr("Swap · encrypted"), size: Setup.gb(pl.swap),
                       detail: qsTr("A new key at every start, so nothing in it lasts.") })
        for (const p of pl.places)
            out.push(p.kind === "shared"
                     ? { piece: "shared", title: qsTr("%1 · exFAT").arg(p.name), size: Setup.gb(p.bytes), detail: qsTr("Made now, so Windows can use it from today.") }
                     : { piece: "files", title: qsTr("%1 · encrypted").arg(p.name), size: Setup.gb(p.bytes), detail: qsTr("Made now, and locked once your account is made.") })
        if (pl.win && !pl.windowsGoes && !pl.windowsSmaller)
            out.push({ piece: "win", keep: true, title: qsTr("%1, its start-up part and Recovery").arg(pl.win.version || qsTr("Windows")), size: "",
                       detail: qsTr("Stay as they are. Each start lets you pick Zirah or Windows.") })
        for (const p of pl.parts)
            if (pl.stateOf(p) === "keep" && !pl.isWin(p) && ["esp", "msr", "winre"].indexOf(p.role) < 0)
                out.push({ piece: pl.pieceKind(p), keep: true, title: qsTr("%1 stays as it is").arg(pl.nameOf(p)), size: "",
                           detail: p.system ? qsTr("Each start lets you pick Zirah or %1.").arg(p.system) : "" })
        return out
    }
    readonly property bool warn: !!plan && plan.removed.length > 0

    // The bar "Now" with its labels
    readonly property var nowLabelled: {
        if (!plan || !disk) return []
        const out = []
        let at = 0
        for (const p of plan.parts) {
            if (p.start > at + plan.mib) out.push(plan.piece("free", p.start - at, (p.start - at) / disk.size > 0.06 ? qsTr("Empty") : ""))
            const kind = plan.pieceKind(p)
            out.push(plan.piece(kind, p.size, p.size / disk.size > 0.06 && kind !== "winBoot" ? plan.nameOf(p) : ""))
            at = p.start + p.size
        }
        if (disk.size > at + plan.mib) out.push(plan.piece("free", disk.size - at, (disk.size - at) / disk.size > 0.06 ? qsTr("Empty") : ""))
        return out
    }

    PageBody {
        anchors.fill: parent
        Column {
            width: parent.width
            spacing: 12

            OwnHead {
                width: parent.width
                host: page.host
                at: 2
                title: qsTr("Is this right?")
                sub: page.disk ? qsTr("This is what Install will do on %1.").arg(page.disk.model) : ""
            }

            // Now and after
            Tile {
                big: true
                width: parent.width
                height: 2 * 30 + 8 + 26
                Column {
                    id: nowAfter
                    x: 16; y: 13
                    width: parent.width - 32
                    spacing: 8
                    // (the words' column as wide as the longer of Now and After, German's "Nachher")
                    TextMetrics { id: nowMetrics; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; text: qsTr("Now") }
                    TextMetrics { id: afterMetrics; font: nowMetrics.font; text: qsTr("After") }
                    readonly property real labelW: Math.min(76, Math.max(40, Math.ceil(Math.max(nowMetrics.advanceWidth, afterMetrics.advanceWidth)) + 1))
                    Repeater {
                        model: page.plan ? [[qsTr("Now"), null], [qsTr("After"), null]] : []
                        delegate: Row {
                            required property var modelData
                            required property int index
                            spacing: 10
                            Text { width: nowAfter.labelW; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: parent.modelData[0]; color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                            DiskBar {
                                width: page.width - 32 - nowAfter.labelW - 10; height: 30
                                separators: true
                                labelSize: 11
                                parts: parent.index === 0 ? page.nowLabelled : page.plan.afterBar
                            }
                        }
                    }
                }
            }

            // Every change in words
            Tile {
                big: true
                width: parent.width
                readonly property real wanted: list.implicitHeight + 4
                height: Math.min(wanted, Math.max(100, page.height - y - (alert.visible ? alert.height + 12 : 0) - 47 - 8))
                Flickable {
                    anchors.fill: parent
                    anchors.topMargin: 2; anchors.bottomMargin: 2
                    clip: true
                    contentHeight: list.implicitHeight
                    interactive: contentHeight > height
                    boundsBehavior: Flickable.StopAtBounds
                    Column {
                        id: list
                        width: parent.width
                        Repeater {
                            model: page.changes
                            delegate: Item {
                                id: change
                                required property var modelData
                                required property int index
                                width: list.width
                                height: Math.max(38, words.implicitHeight + 12)
                                Rectangle { visible: change.index > 0; x: 16; width: parent.width - 32; height: 1; color: page.k.line }
                                Text {
                                    x: 16; width: 16
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: String(change.index + 1)
                                    color: page.k.muted
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold
                                }
                                DiskBar {
                                    x: 16 + 16 + 12
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 14; height: 14; radius: Look.square ? 0 : 3
                                    parts: [Look.piece(change.modelData.piece, 1)]
                                }
                                Flow {
                                    id: words
                                    x: 16 + 16 + 12 + 14 + 12
                                    width: parent.width - x - 16 - 80
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 8
                                    Text {
                                        text: change.modelData.title
                                        color: change.modelData.x ? Look.tone.bad.ink : page.k.text
                                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                                    }
                                    Text {
                                        visible: text !== ""
                                        width: Math.min(implicitWidth, words.width)
                                        wrapMode: Text.Wrap
                                        text: change.modelData.detail
                                        color: page.k.muted
                                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                                    }
                                }
                                Text {
                                    anchors.right: parent.right; anchors.rightMargin: 16
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: change.modelData.size
                                    color: page.k.text
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                                }
                            }
                        }
                    }
                }
            }

            // What goes, and the tick
            Rectangle {
                id: alert
                visible: page.warn
                width: parent.width
                height: alertCol.implicitHeight + 22
                radius: page.k.ir
                color: Look.tone.bad.soft
                border.width: 1; border.color: Look.tone.bad.line
                Accessible.role: Accessible.AlertMessage
                Accessible.name: alertLine.text
                Column {
                    id: alertCol
                    x: 14; y: 11
                    width: parent.width - 28
                    spacing: 8
                    Row {
                        spacing: 10
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2.2; path: "M12 3l9.5 17h-19z M12 10v4.5 M12 17.5h.01"; color: Look.tone.bad.ink }
                        Text {
                            id: alertLine
                            anchors.verticalCenter: parent.verticalCenter
                            width: alertCol.width - 28
                            wrapMode: Text.Wrap
                            text: {
                                const r = page.plan ? page.plan.removed : []
                                if (r.length === 1) return r[0].used > 0 ? qsTr("%1 is removed: the %2 of files on it go.").arg(page.plan.nameOf(r[0])).arg(Setup.gb(r[0].used))
                                                                         : qsTr("%1 is removed, with everything on it.").arg(page.plan.nameOf(r[0]))
                                return qsTr("%1 parts are removed, with everything on them.").arg(r.length)
                            }
                            color: Look.tone.bad.ink
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        }
                    }
                    Item {
                        width: parent.width; height: Math.max(20, tickText.implicitHeight)
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: tickText.text
                        Accessible.checked: !!page.plan && page.plan.ticked
                        Rectangle {
                            x: 28; anchors.verticalCenter: parent.verticalCenter
                            width: 17; height: 17
                            radius: page.k.boxR
                            readonly property bool on: !!page.plan && page.plan.ticked
                            color: on ? (Look.mono ? Look.ink : Look.tone.bad.fill) : (Look.mono ? Look.paper : Look.dk ? Qt.rgba(1, 1, 1, 0.08) : "#FFFFFF")
                            border.width: on ? 0 : 1.5
                            border.color: Look.mono ? Look.ink : Look.tone.bad.line
                            PathIcon { visible: parent.on; anchors.centerIn: parent; size: 12; lineWidth: 3.4; path: "M5 12.5l4.5 4.5L19 7.5"; color: Look.mono ? Look.paper : "#FFFFFF" }
                        }
                        Text {
                            id: tickText
                            x: 28 + 17 + 9; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x
                            wrapMode: Text.Wrap
                            text: {
                                const r = page.plan ? page.plan.removed : []
                                return r.length === 1 ? qsTr("I have copies of what I need from %1").arg(page.plan.nameOf(r[0])) : qsTr("I have copies of what I need from them")
                            }
                            color: page.k.text
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.plan.ticked = !page.plan.ticked }
                    }
                }
            }
        }

    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        text: qsTr("Nothing changes yet: Install comes after the next step.")
        Btn { text: qsTr("Back"); onClicked: page.host.backward("check") }
        Btn {
            text: qsTr("Next")
            kind: "primary"
            enabled: !!page.plan && page.plan.canGoOn && page.plan.placesOk && (!page.warn || page.plan.ticked)
            onClicked: page.host.forward("check")
        }
    }
}
