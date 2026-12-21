import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Updates & Recovery's firmware card (the canvas board "Firmware updates"):
// the parts of this computer that have firmware, drawn and numbered, each in
// a row with how it stands (up to date, an update and when it goes in, ready
// at the next restart, updating now with a bar, updated today, didn't go in).
// Until the person says yes it asks the one question (Once a day picked) and
// draws what goes out: the whole list comes down, the same for everyone;
// which parts this computer has is never sent. A part that updates at a
// restart opens the restart sheet (FirmwareSheet); one that updates while
// Zirah runs asks for the administrator's password and shows its bar here.
// After an update that didn't go in: what happened, nothing changed, and an
// optional report to the maker, shown before anything is sent.
Rectangle {
    id: card
    property var host
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    HealthTones { id: tone }

    readonly property var parts: Firmware.parts
    readonly property var job: Firmware.job
    readonly property bool asked: Firmware.check !== ""
    property bool notNow: false
    // "Change…": the question again while it's on (Once a day, When I ask, Never)
    property bool changing: false
    Connections {
        target: Firmware
        function onChanged() { if (card.changing && Firmware.job.kind === "check" && Firmware.job.done && !Firmware.job.error) card.changing = false }
    }
    // The question: not asked yet, or turned off (never)
    readonly property bool off: !asked || Firmware.check === "never"
    readonly property var failed: parts.filter((p) => p.state === "fail")
    readonly property var ready: parts.filter((p) => p.state === "ready")
    readonly property bool running: job.kind !== undefined && !job.done && job.id
    property string choice: "daily"
    property bool reportOpen: false

    function clock(sec) { return new Date(sec * 1000).toLocaleTimeString(Qt.locale(), "HH:mm") }
    function isToday(sec) { const d = new Date(sec * 1000), n = new Date(); return d.toDateString() === n.toDateString() }
    readonly property string sub: {
        if (Firmware.check === "never") return qsTr("Off: Zirah doesn’t look")
        if (!asked) return qsTr("Off until you say yes")
        if (Firmware.listTime > 0)
            return (isToday(Firmware.listTime) ? qsTr("From the LVFS · looked today at %1").arg(clock(Firmware.listTime))
                                               : qsTr("From the LVFS · looked on %1").arg(new Date(Firmware.listTime * 1000).toLocaleDateString(Qt.locale(), "d MMM")))
                   + " · " + qsTr("nothing about this computer sent")
        return qsTr("From the LVFS · not looked yet")
    }
    readonly property var pill: {
        if (off) return { text: qsTr("Off"), kind: "none" }
        if (failed.length) return { text: qsTr("Didn’t go in"), kind: "warn" }
        if (ready.length) return { text: qsTr("At the next restart"), kind: "info" }
        if (running) return { text: qsTr("1 updating"), kind: "info" }
        if (Firmware.updateCount > 0) return { text: Firmware.updateCount === 1 ? qsTr("1 update") : qsTr("%1 updates").arg(Firmware.updateCount), kind: "warn" }
        return { text: qsTr("Up to date"), kind: "ok" }
    }
    // The numbered marks on the drawing
    readonly property var marks: {
        const out = []
        for (let i = 0; i < parts.length; ++i)
            if (["uefi", "disk", "fingerprint", "dock"].indexOf(parts[i].kind) >= 0 && !out.some((m) => m.kind === parts[i].kind))
                out.push({ kind: parts[i].kind, n: i + 1, state: rowState(parts[i]) })
        return out
    }
    function rowState(p) {
        if (running && job.id === p.id) return "run"
        return p.state
    }
    function rowSub(p) {
        const u = p.update
        const st = rowState(p)
        if (st === "run") {
            if (job.kind === "download") return qsTr("Downloading… %1%").arg(job.percent || 0)
            if (job.status === "asking") return qsTr("Waiting for the administrator’s password")
            if (job.status === "restarting") return qsTr("Restarting…")
            return (u ? p.version + " → " + u.version + " · " : "") + qsTr("about a minute left")
        }
        if (st === "done") return qsTr("Now %1").arg(p.version)
        if (st === "ready") return (p.triedVersion ? p.version + " → " + p.triedVersion + " · " : "") + qsTr("goes in at the next restart")
        if (st === "fail") return qsTr("Still %1: nothing changed").arg(p.version)
        if (u) {
            const bits = [p.version + " → " + u.version]
            if (u.security > 0) bits.push(u.security === 1 ? qsTr("one security fix") : qsTr("%1 security fixes").arg(tone.count(u.security)))
            else if (u.summary) bits.push(u.summary)
            if (u.size > 0) bits.push(tone.size(u.size))
            return bits.join(" · ")
        }
        return p.version + (p.kind === "disk" ? " · " + qsTr("from its maker") : p.kind === "dbx" ? " · " + qsTr("blocks known-bad start-up programs") : "")
    }
    function chipOf(p) {
        const st = rowState(p)
        if (st === "upd") return p.needsRestart ? { kind: "warn", text: qsTr("At a restart"), d: tone.restartD } : { kind: "warn", text: qsTr("While you work"), d: tone.clockD }
        if (st === "ready") return { kind: "info", text: qsTr("At the next restart"), d: tone.restartD }
        if (st === "done") return { kind: "ok", text: p.when ? qsTr("Updated %1").arg(clock(p.when)) : qsTr("Updated"), d: tone.checkD }
        if (st === "run") return { kind: "info", text: qsTr("Updating"), d: tone.refreshD }
        if (st === "fail") return { kind: "warn", text: qsTr("Didn’t go in"), d: tone.warnD }
        return { kind: "ok", text: qsTr("Up to date"), d: tone.checkD }
    }
    function startUpdate(p) {
        if (p.needsRestart) sheet.show(p)
        else Firmware.update(p.id)
    }

    implicitHeight: col.implicitHeight + 26
    radius: c.radius
    color: c.card
    border.width: 1; border.color: c.cardBorder

    // ---- pieces ----
    component Pill: Rectangle {
        id: pl
        property string text
        property string kind: "none"
        property string glyph: ""
        width: plRow.implicitWidth + 16; height: 22
        radius: card.c.square ? 0 : 11
        color: tone.soft(kind)
        border.width: card.mono ? 1 : 0
        border.color: card.c.text
        Row {
            id: plRow
            anchors.centerIn: parent
            spacing: 4
            PathIcon { visible: pl.glyph !== ""; anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.4; color: tone.ink(pl.kind); path: pl.glyph }
            Text { anchors.verticalCenter: parent.verticalCenter; text: pl.text; color: tone.ink(pl.kind); font.family: card.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
        }
    }
    component Link: Text {
        id: lk
        signal clicked()
        color: tone.link
        font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        font.underline: card.mono || lkMouse.containsMouse
        Accessible.role: Accessible.Link
        Accessible.name: text
        Accessible.onPressAction: lk.clicked()
        MouseArea { id: lkMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lk.clicked() }
    }

    Column {
        id: col
        x: 16; y: 14
        width: parent.width - 32
        spacing: 10

        // ---- the title row ----
        Item {
            width: parent.width
            height: Math.max(34, headTexts.implicitHeight)
            Rectangle {
                id: headIcon
                anchors.verticalCenter: parent.verticalCenter
                width: 30; height: 30
                radius: card.c.square ? 0 : 7
                color: card.mono ? card.c.bg : Paint.hue("#D97706", card.t, card.c).soft
                border.width: card.mono ? 1 : 0; border.color: card.c.text
                PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2; color: card.mono ? card.c.text : Paint.hue("#D97706", card.t, card.c).ink; path: tone.chipD }
            }
            Column {
                id: headTexts
                anchors.left: headIcon.right; anchors.leftMargin: 10
                anchors.right: headPill.left; anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text { text: qsTr("Firmware from the makers"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
                Text { width: parent.width; elide: Text.ElideRight; text: card.sub; color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            Pill {
                id: headPill
                anchors.right: lookLink.visible ? lookLink.left : parent.right
                anchors.rightMargin: lookLink.visible ? 14 : 0
                anchors.verticalCenter: parent.verticalCenter
                text: card.pill.text; kind: card.pill.kind
            }
            Link {
                id: lookLink
                visible: !card.off
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                text: Firmware.job.kind === "look" && !Firmware.job.done ? qsTr("Looking…") : qsTr("Look now")
                onClicked: Firmware.lookNow()
            }
        }

        // ---- the drawing and the rows ----
        Item {
            id: body
            readonly property bool wide: width >= 620
            width: parent.width
            height: Math.max(art.visible ? art.height : 0, rowsCol.implicitHeight)
            FirmwareArt {
                id: art
                visible: body.wide
                marks: card.marks
                dim: card.off ? 0.55 : 1
            }
            Column {
                id: rowsCol
                x: body.wide ? art.width + 16 : 0
                width: parent.width - x
                spacing: 0

                // -- off: the one question, with what goes out --
                Column {
                    visible: (card.off && !card.notNow) || card.changing
                    width: parent.width
                    spacing: 9
                    Text { text: qsTr("Look for firmware updates?"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
                        text: qsTr("The parts in your computer run small programs of their own: their firmware. Their makers publish fixes on the LVFS, the Linux Vendor Firmware Service. Zirah can look there for you.")
                        color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Row {
                        id: choices
                        width: parent.width
                        spacing: 8
                        Accessible.role: Accessible.Grouping
                        Accessible.name: qsTr("How often to look")
                        Repeater {
                            model: [{ id: "daily", label: qsTr("Once a day"), sub: qsTr("Recommended. Quietly, never on metered networks"), d: tone.clockD },
                                    { id: "manual", label: qsTr("When I ask"), sub: qsTr("Only when you press Look now"), d: tone.searchD },
                                    { id: "never", label: qsTr("Never"), sub: qsTr("A firmware file can still be opened by hand"), d: tone.crossD }]
                            delegate: Rectangle {
                                id: ch
                                required property var modelData
                                readonly property bool on: card.choice === modelData.id
                                width: (choices.width - 16) / 3
                                height: chCol.implicitHeight + 18
                                radius: card.c.square ? 0 : 8
                                color: on ? tone.soft("info") : tone.tile
                                border.width: on ? 1.5 : 1
                                border.color: on ? tone.acc : tone.line
                                activeFocusOnTab: true
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: modelData.label + ". " + modelData.sub
                                Accessible.checked: on
                                Keys.onSpacePressed: card.choice = modelData.id
                                Column {
                                    id: chCol
                                    x: 10; y: 9
                                    width: parent.width - 20
                                    spacing: 5
                                    Item {
                                        width: parent.width; height: 20
                                        PathIcon { size: 20; lineWidth: 2; color: ch.on ? tone.acc : card.c.muted; path: ch.modelData.d }
                                        Rectangle {
                                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                            width: 14; height: 14; radius: card.c.square ? 0 : 7
                                            color: ch.on ? tone.acc : "transparent"
                                            border.width: ch.on ? 0 : 1.5; border.color: tone.line
                                            Rectangle { visible: ch.on; anchors.centerIn: parent; width: 5; height: 5; radius: card.c.square ? 0 : 2.5; color: card.mono ? card.c.bg : "#FFFFFF" }
                                        }
                                    }
                                    Text { width: parent.width; wrapMode: Text.Wrap; text: ch.modelData.label; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                    Text { width: parent.width; wrapMode: Text.Wrap; text: ch.modelData.sub; color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11) }
                                }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: card.choice = ch.modelData.id }
                            }
                        }
                    }
                    // What goes out, drawn
                    Rectangle {
                        width: parent.width
                        height: 54
                        radius: card.c.square ? 0 : 8
                        color: tone.soft("none")
                        border.width: 1; border.color: tone.line
                        Column {
                            x: 8; width: 84; anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 24; lineWidth: 1.8; color: card.c.text; path: "M5 6h14v9H5z M3 18h18" }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("This computer"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                        }
                        Column {
                            x: 100; width: parent.width - 100 - 74
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 5
                            Row {
                                width: parent.width; spacing: 4
                                Text { id: inWords; text: qsTr("the whole list, 2 MB, the same for everyone"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                                Rectangle { width: Math.max(10, parent.width - inWords.implicitWidth - inArrow.implicitWidth - 8); height: 1.5; anchors.verticalCenter: parent.verticalCenter; color: tone.line }
                                Text { id: inArrow; text: "←"; color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(10.5) }
                            }
                            Row {
                                width: parent.width; spacing: 4
                                Text { id: outArrow; text: "→"; color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(10.5) }
                                Text { id: outWords; text: qsTr("your internet address, “fwupd 2.0”"); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(10.5) }
                                Rectangle { width: Math.max(10, parent.width - outWords.implicitWidth - outArrow.implicitWidth - 8); height: 1.5; anchors.verticalCenter: parent.verticalCenter; color: tone.line }
                            }
                        }
                        Column {
                            anchors.right: parent.right; anchors.rightMargin: 10; width: 54
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 24; lineWidth: 1.8; color: card.c.text; path: "M7 18a4 4 0 0 1-.6-8A6 6 0 0 1 18 9a4.5 4.5 0 0 1 0 9z" }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: "LVFS"; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                        }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Which parts you have is never sent: the list is matched here. Reports to makers stay off; if an update fails, Zirah asks first and shows what a report holds.")
                        color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Row {
                        spacing: 8
                        PushButton { primary: true; text: card.changing ? qsTr("Save") : qsTr("Turn on"); enabled: !(Firmware.job.kind === "check" && !Firmware.job.done); onClicked: Firmware.setCheck(card.choice) }
                        PushButton { visible: card.changing; text: qsTr("Cancel"); onClicked: card.changing = false }
                        PushButton { visible: !card.changing; text: qsTr("Not now"); onClicked: card.notNow = true }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Asks for the administrator’s password"); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
                // -- off, and put away: one line --
                Row {
                    visible: card.off && card.notNow
                    width: parent.width
                    spacing: 10
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Zirah doesn’t look for firmware updates now."); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12) }
                    Link { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Turn on…"); onClicked: card.notNow = false }
                }

                // -- an update that didn't go in --
                Repeater {
                    model: card.off || card.changing ? [] : card.failed.slice(0, 1)
                    delegate: Rectangle {
                        id: fail
                        required property var modelData
                        width: rowsCol.width
                        height: failCol.implicitHeight + 20
                        radius: card.c.square ? 0 : 8
                        color: tone.soft("warn")
                        border.width: 1; border.color: tone.edge("warn")
                        Column {
                            id: failCol
                            x: 12; y: 10
                            width: parent.width - 24
                            spacing: 6
                            Row {
                                spacing: 7
                                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.2; color: tone.ink("warn"); path: tone.warnD }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("The firmware update didn’t go in"); color: tone.ink("warn"); font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
                            }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap
                                text: qsTr("%1 still runs %2, so nothing changed.").arg(fail.modelData.name).arg(fail.modelData.version)
                                      + (fail.modelData.kind === "uefi" ? " " + qsTr("A charger pulled out, or a firmware that refuses an update, are the usual reasons.") : "")
                                color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12)
                            }
                            Text {
                                visible: fail.modelData.error !== ""
                                width: parent.width; wrapMode: Text.Wrap
                                text: qsTr("fwupd: %1").arg(fail.modelData.error)
                                color: card.c.muted; font.family: card.t.monoFont || "monospace"; font.pixelSize: Theme.fs(10.5)
                            }
                            Flow {
                                width: parent.width
                                spacing: 6
                                PushButton { primary: true; text: qsTr("Try again at the next restart"); visible: fail.modelData.needsRestart && fail.modelData.update; implicitHeight: 28; fontSize: 12; onClicked: sheet.show(fail.modelData) }
                                PushButton { text: qsTr("Try again"); visible: !fail.modelData.needsRestart && fail.modelData.update; implicitHeight: 28; fontSize: 12; onClicked: Firmware.update(fail.modelData.id) }
                                PushButton {
                                    text: qsTr("Save a report"); implicitHeight: 28; fontSize: 12
                                    onClicked: {
                                        const where = ControlPanel.saveText(qsTr("Firmware report.txt"), Firmware.reportText(fail.modelData.id))
                                        if (card.host) card.host.toast(where ? qsTr("Saved to %1.").arg(where.replace(/^\/home\/[^/]+/, "~")) : qsTr("Couldn’t save the report."))
                                    }
                                }
                                PushButton { text: qsTr("Send a report to the maker…"); implicitHeight: 28; fontSize: 12; onClicked: card.reportOpen = !card.reportOpen }
                                PushButton { text: qsTr("Put away"); implicitHeight: 28; fontSize: 12; onClicked: Firmware.dismiss(fail.modelData.id) }
                            }
                            Rectangle {
                                visible: card.reportOpen
                                width: parent.width
                                height: repCol.implicitHeight + 16
                                radius: card.c.square ? 0 : 6
                                color: card.c.card
                                border.width: 1; border.color: card.c.cardBorder
                                Column {
                                    id: repCol
                                    x: 10; y: 8
                                    width: parent.width - 20
                                    spacing: 6
                                    Text { text: qsTr("A report to the maker would hold"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                                    Text {
                                        width: parent.width; wrapMode: Text.Wrap
                                        text: qsTr("the update’s checksum · the firmware’s words above · Zirah’s version · a scrambled ID of this computer · your internet address. It goes to the LVFS, where the maker sees it. Nothing is sent until you press Send.")
                                        color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11)
                                    }
                                    Row {
                                        spacing: 8
                                        PushButton { primary: true; text: Firmware.job.kind === "report" && !Firmware.job.done ? qsTr("Sending…") : qsTr("Send"); implicitHeight: 28; fontSize: 12; onClicked: Firmware.sendReport() }
                                        PushButton { text: qsTr("Cancel"); implicitHeight: 28; fontSize: 12; onClicked: card.reportOpen = false }
                                    }
                                }
                            }
                        }
                    }
                }
                Item { visible: !card.off && card.failed.length > 0; width: 1; height: 8 }

                // -- the parts, one row each --
                Repeater {
                    model: card.off || card.changing ? [] : card.parts
                    delegate: Item {
                        id: row
                        required property var modelData
                        required property int index
                        readonly property string st: card.rowState(modelData)
                        readonly property var chip: card.chipOf(modelData)
                        width: rowsCol.width
                        height: Math.max(40, rowTexts.implicitHeight + 14)
                        Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: card.c.divider }
                        Rectangle {
                            id: num
                            anchors.verticalCenter: parent.verticalCenter
                            width: 20; height: 20
                            radius: card.c.square ? 0 : 10
                            readonly property string k: row.st === "upd" || row.st === "fail" ? "warn" : row.st === "ready" || row.st === "run" ? "info" : row.st === "done" ? "ok" : "none"
                            color: k === "none" ? "transparent" : tone.fill(k)
                            border.width: k === "none" || card.mono ? 1.5 : 0
                            border.color: card.mono ? card.c.text : tone.line
                            Text { anchors.centerIn: parent; text: row.index + 1; color: num.k === "none" ? card.c.text : tone.onFill(num.k); font.family: card.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
                        }
                        Column {
                            id: rowTexts
                            x: 30
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - rowRight.width - 10
                            spacing: 2
                            Text { width: parent.width; elide: Text.ElideRight; text: row.modelData.name; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: card.rowSub(row.modelData); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11) }
                            Row {
                                visible: row.st === "run" && Firmware.job.kind !== "restart"
                                spacing: 8
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 170; height: 5; radius: card.c.square ? 0 : 2.5
                                    color: tone.track
                                    border.width: card.mono ? 1 : 0; border.color: card.c.text
                                    Rectangle { width: parent.width * Math.max(0.04, (Firmware.job.percent || 0) / 100); height: parent.height; radius: parent.radius; color: tone.fill("info") }
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: Firmware.job.request ? (Firmware.job.message || qsTr("The part asks you to do something")) :
                                          Firmware.job.status === "writing" ? qsTr("Writing… keep it plugged in") :
                                          Firmware.job.status === "restarting-part" ? qsTr("The part restarts…") :
                                          Firmware.job.status === "checking" ? qsTr("Checking what was written…") : qsTr("Getting ready…")
                                    color: tone.ink("info"); font.family: card.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                                }
                            }
                        }
                        Row {
                            id: rowRight
                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            Pill { anchors.verticalCenter: parent.verticalCenter; text: row.chip.text; kind: row.chip.kind; glyph: row.chip.d }
                            PushButton {
                                visible: row.st === "upd"
                                enabled: !card.running
                                anchors.verticalCenter: parent.verticalCenter
                                implicitHeight: 26; fontSize: 12
                                text: qsTr("Update…")
                                onClicked: card.startUpdate(row.modelData)
                            }
                        }
                    }
                }
                Text {
                    visible: !card.off && card.parts.length === 0
                    width: parent.width; wrapMode: Text.Wrap
                    topPadding: 6
                    text: Firmware.service ? qsTr("fwupd knows no part of this computer whose maker publishes firmware on the LVFS.") : qsTr("fwupd isn’t on this computer.")
                    color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12)
                }
                Item { visible: !card.off && !card.changing; width: 1; height: 6 }
                Rectangle { visible: !card.off && !card.changing; width: parent.width; height: 1; color: card.c.divider }
                Text {
                    visible: !card.off && !card.changing
                    width: parent.width; wrapMode: Text.Wrap
                    topPadding: 6
                    text: (Firmware.noUpdates.length ? qsTr("No updates published for: %1.").arg(Firmware.noUpdates.join(", ")) + " " : "")
                          + qsTr("Wi-Fi and graphics firmware come with Zirah itself.")
                    color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11)
                }
                // How often Zirah looks, and the way to change it (or turn it off)
                Row {
                    visible: !card.off && !card.changing
                    topPadding: 4
                    spacing: 8
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: Firmware.check === "manual" ? qsTr("Zirah looks only when you press Look now.") : qsTr("Zirah looks once a day, never on metered networks.")
                        color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11)
                    }
                    Link {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Change…")
                        font.pixelSize: Theme.fs(11)
                        onClicked: { card.choice = Firmware.check || "daily"; card.changing = true }
                    }
                }
            }
        }
        // What went wrong just now
        Text {
            visible: !!Firmware.job.error && !(Firmware.job.kind === "restart" && Firmware.job.code === 5)
            width: parent.width; wrapMode: Text.Wrap
            text: Firmware.job.error || ""
            color: tone.ink("bad"); font.family: card.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    FirmwareSheet { id: sheet; host: card.host }
    // Pictures: the restart sheet for one part, opened at once (ZIRAH_FIRMWARE_SHEET)
    Component.onCompleted: if (Firmware.sampleSheet !== "") Qt.callLater(() => {
        for (const p of card.parts) if (p.id === Firmware.sampleSheet) sheet.show(p)
    })
}
