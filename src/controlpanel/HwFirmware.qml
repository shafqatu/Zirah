import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint

// Hardware's firmware (the canvas board "Firmware updates", step
// "Hardware"): fwupd's security ladder (its Host Security ID, worked out on
// this computer with no network: how well the firmware is locked against
// changes) on a deep card; beside it this computer's own firmware (UEFI) as a
// line of versions with fwupd's history under it; then every part with
// firmware, its version, and where its updates come from: the maker through
// the LVFS, Ferrix itself (microcode, Wi-Fi and graphics), or nobody. All
// read from fwupd without a password (Firmware).
Column {
    id: fw
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    HealthTones { id: tone }

    readonly property var sec: Firmware.security || ({})
    readonly property int level: sec.level === undefined ? -1 : sec.level
    readonly property var checks: sec.checks || []
    readonly property var deep: Paint.deep(t.style === "unix" ? "#3A4256" : "#1E293B", t, c)
    readonly property var uefi: {
        for (const p of Firmware.parts) if (p.kind === "uefi") return p
        return null
    }
    readonly property var uefiHistory: uefi ? Firmware.history.filter((h) => h.id === uefi.id) : []

    function monthYear(sec) { return new Date(sec * 1000).toLocaleDateString(Qt.locale(), "MMM yyyy") }
    function dayMonthYear(sec) { return new Date(sec * 1000).toLocaleDateString(Qt.locale(), "d MMM yyyy") }
    function lowerFirst(s) { return s && s.length > 1 && s[1] !== s[1].toUpperCase() ? s[0].toLowerCase() + s.slice(1) : s }
    // A level's words: what its first checks are about
    function levelWords(n) {
        const at = checks.filter((k) => k.level === n)
        const words = at.slice(0, 2).map((k, i) => i === 0 ? k.words : fw.lowerFirst(k.words))
        const prefix = n === 1 ? qsTr("Basic") : n === 2 ? qsTr("Important") : ""
        if (words.length === 0) return prefix || qsTr("Level %1").arg(n)
        return (prefix ? prefix + ": " : "") + words.join(", ")
    }
    // What the next level needs: its checks that didn't pass
    readonly property string needs: {
        if (level < 0 || level >= 4) return ""
        const missing = checks.filter((k) => k.level === level + 1 && !k.ok).map((k) => fw.lowerFirst(k.words))
        return missing.length ? qsTr("Level %1 needs: %2.").arg(level + 1).arg(missing.slice(0, 3).join(", ")) : ""
    }
    // This computer's firmware as a line of versions: the ones before (from fwupd's history), now, and one ready
    readonly property var points: {
        if (!uefi) return []
        const out = []
        const done = uefiHistory.filter((h) => h.state === "ok").slice().reverse()   // oldest first
        if (done.length && done[0].from) out.push({ v: done[0].from, when: qsTr("before"), state: "past" })
        for (let i = 0; i < done.length; ++i)
            out.push({ v: done[i].to, when: fw.monthYear(done[i].when), state: i === done.length - 1 && done[i].to === uefi.version ? "now" : "past" })
        if (!out.length || out[out.length - 1].v !== uefi.version) out.push({ v: uefi.version, when: qsTr("now"), state: "now" })
        else out[out.length - 1].when += " · " + qsTr("now")
        if (uefi.update) out.push({ v: uefi.update.version, when: uefi.state === "ready" ? qsTr("next restart") : qsTr("today · ready"), state: "ready" })
        return out.slice(-4)
    }

    // ---- the ladder and this computer's firmware, side by side ----
    Grid {
        id: pair
        width: parent.width
        columns: width >= 640 ? 2 : 1
        spacing: 12
        readonly property real colW: columns === 2 ? (width - spacing) * 0.42 : width

        // fwupd's security ladder
        Rectangle {
            id: ladder
            width: pair.colW
            height: Math.max(ladderCol.implicitHeight + 32, pair.columns === 2 ? uefiCard.implicitHeight : 0)
            radius: fw.c.square ? 0 : 12
            border.width: fw.mono ? 1 : 0; border.color: fw.c.text
            gradient: Gradient {
                GradientStop { position: 0; color: fw.deep.a }
                GradientStop { position: 1; color: fw.deep.b }
            }
            Column {
                id: ladderCol
                x: 16; y: 16
                width: parent.width - 32
                spacing: 8
                Text { text: qsTr("FIRMWARE SECURITY"); color: fw.deep.muted; font.family: fw.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: fw.level > 0 ? qsTr("Level %1 of 4").arg(fw.level) + (fw.sec.runtime ? " " + qsTr("(lowered now)") : "")
                          : fw.level === 0 ? qsTr("Level 0 of 4") : qsTr("Not measured here")
                    color: fw.deep.text; font.family: fw.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading; Accessible.name: text
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: fw.level >= 0 ? qsTr("How well this computer’s firmware is locked against changes, by the checks fwupd runs here. Nothing is sent.")
                          : Firmware.service ? qsTr("fwupd works out a security level on PCs with Intel or AMD processors; this computer doesn’t give it the readings.")
                                             : qsTr("fwupd isn’t on this computer.")
                    color: fw.deep.muted; font.family: fw.t.font; font.pixelSize: Theme.fs(11.5)
                }
                Repeater {
                    model: fw.level >= 0 ? [4, 3, 2, 1] : []
                    delegate: Rectangle {
                        id: rung
                        required property int modelData
                        readonly property bool reached: modelData <= fw.level
                        width: ladderCol.width
                        height: rungText.implicitHeight + 14
                        radius: fw.c.square ? 0 : 6
                        color: reached ? fw.deep.chip : "transparent"
                        border.width: 1
                        border.color: fw.deep.chipBorder
                        // Not reached: dashed, as the board draws it
                        Shape {
                            preferredRendererType: Shape.CurveRenderer
                            visible: !rung.reached && !fw.mono
                            anchors.fill: parent
                            ShapePath { strokeColor: fw.deep.muted; strokeWidth: 1; strokeStyle: ShapePath.DashLine; dashPattern: [3, 3]; fillColor: "transparent"
                                        PathSvg { path: tone.box(0.5, 0.5, rung.width - 1, rung.height - 1, fw.c.square ? 0 : 6) } }
                        }
                        PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.4; color: rung.reached ? fw.deep.text : fw.deep.muted; path: rung.reached ? tone.checkD : tone.crossD }
                        Text { x: 28; anchors.verticalCenter: parent.verticalCenter; text: String(rung.modelData); color: fw.deep.text; font.family: fw.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold }
                        Text {
                            id: rungText
                            x: 42; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 52; wrapMode: Text.Wrap
                            text: fw.levelWords(rung.modelData)
                            color: rung.reached ? fw.deep.text : fw.deep.muted
                            font.family: fw.t.font; font.pixelSize: Theme.fs(11.5); font.weight: rung.reached ? Font.DemiBold : Font.Normal
                        }
                        Accessible.role: Accessible.StaticText
                        Accessible.name: (rung.reached ? qsTr("Reached: ") : qsTr("Not reached: ")) + rung.modelData + ", " + rungText.text
                    }
                }
                Text {
                    visible: fw.needs !== ""
                    width: parent.width; wrapMode: Text.Wrap
                    text: fw.needs
                    color: fw.deep.muted; font.family: fw.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }

        // This computer's own firmware, its versions and history
        Card {
            id: uefiCard
            width: pair.columns === 2 ? pair.width - pair.colW - pair.spacing : pair.width
            height: pair.columns === 2 ? Math.max(implicitHeight, ladderCol.implicitHeight + 32) : implicitHeight
            padding: 16
            spacing: 10
            Row {
                width: parent.width
                spacing: 8
                Text { text: fw.uefi ? fw.uefi.name : qsTr("This computer’s firmware"); color: fw.c.text; font.family: fw.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text {
                    anchors.baseline: parent.children[0].baseline
                    text: fw.uefi ? fw.uefi.version : ""
                    color: fw.c.muted; font.family: fw.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Text {
                visible: !fw.uefi
                width: parent.width; wrapMode: Text.Wrap
                text: Firmware.check === "" || Firmware.check === "never"
                      ? qsTr("Turn on firmware updates in Updates & Recovery to see whether this computer’s maker publishes its firmware on the LVFS.")
                      : qsTr("fwupd can’t update this computer’s own firmware: its maker doesn’t publish it on the LVFS, or the firmware doesn’t take updates from Linux.")
                color: fw.c.muted; font.family: fw.t.font; font.pixelSize: Theme.fs(12)
            }
            // The versions on a line: past ones grey, now in the accent, one ready dashed
            Item {
                id: line
                visible: fw.points.length > 0
                width: parent.width
                height: 74
                readonly property real step: fw.points.length > 1 ? (width - 60) / (fw.points.length - 1) : 0
                function xAt(i) { return fw.points.length > 1 ? 30 + i * step : width / 2 }
                Rectangle { x: 30; y: 36; width: Math.max(0, line.width - 60); height: 2; color: tone.line; visible: fw.points.length > 1 }
                Repeater {
                    model: fw.points
                    delegate: Item {
                        id: pt
                        required property var modelData
                        required property int index
                        x: line.xAt(index) - 40; width: 80; height: line.height
                        readonly property bool now: modelData.state === "now"
                        readonly property bool ready: modelData.state === "ready"
                        Text { anchors.horizontalCenter: parent.horizontalCenter; y: 0; text: pt.modelData.v; color: pt.now || pt.ready ? tone.acc : fw.c.text; font.family: fw.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter; y: 37 - height / 2
                            width: pt.now ? 16 : 12; height: width; radius: fw.c.square ? 0 : width / 2
                            color: pt.ready ? fw.c.card : pt.now ? tone.fill("info") : tone.fill("none")
                            border.width: pt.ready || fw.mono ? 1.5 : 0; border.color: pt.ready ? tone.acc : fw.c.text
                        }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; y: 52; text: pt.modelData.when; color: fw.c.muted; font.family: fw.t.font; font.pixelSize: Theme.fs(10.5) }
                        Accessible.role: Accessible.StaticText
                        Accessible.name: pt.modelData.v + ", " + pt.modelData.when
                    }
                }
            }
            Text {
                visible: fw.uefi !== null && fw.uefi.update !== null && fw.uefi.update !== undefined
                width: parent.width; wrapMode: Text.Wrap
                text: !fw.uefi || !fw.uefi.update ? "" :
                      (fw.uefi.update.security > 0 ? (fw.uefi.update.security === 1 ? qsTr("%1 fixes a security flaw the maker lists.").arg(fw.uefi.update.version) : qsTr("%1 fixes %2 security flaws the maker lists.").arg(fw.uefi.update.version).arg(tone.count(fw.uefi.update.security)))
                                                   : qsTr("%1 is ready from the maker.").arg(fw.uefi.update.version))
                      + " " + qsTr("It goes in at a restart; Updates & Recovery has the button.")
                color: fw.c.text; font.family: fw.t.font; font.pixelSize: Theme.fs(12)
            }
            Repeater {
                model: fw.uefiHistory.slice(0, 4)
                delegate: Item {
                    id: hr
                    required property var modelData
                    required property int index
                    width: parent ? parent.width : 0
                    height: 30
                    Rectangle { width: parent.width; height: 1; color: fw.c.divider }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 18; height: 18; radius: fw.c.square ? 0 : 9
                        color: tone.fill(hr.modelData.state === "ok" ? "ok" : hr.modelData.state === "ready" ? "info" : "warn")
                        PathIcon { anchors.centerIn: parent; size: 11; lineWidth: 2.6; color: tone.onFill(hr.modelData.state === "fail" ? "warn" : "ok"); path: hr.modelData.state === "fail" ? tone.warnD : tone.checkD }
                    }
                    Text { x: 26; anchors.verticalCenter: parent.verticalCenter; text: fw.dayMonthYear(hr.modelData.when); color: fw.c.text; font.family: fw.t.font; font.pixelSize: Theme.fs(12) }
                    Text { x: Math.min(parent.width * 0.33, 130); anchors.verticalCenter: parent.verticalCenter; text: hr.modelData.from + " → " + hr.modelData.to; color: fw.c.text; font.family: fw.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Text {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width * 0.4; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight
                        readonly property int minutes: hr.modelData.created > 0 && hr.modelData.when > hr.modelData.created ? Math.max(1, Math.round((hr.modelData.when - hr.modelData.created) / 60)) : 0
                        text: hr.modelData.state === "ok" ? (minutes > 0 ? qsTr("went in · %1 min").arg(minutes) : qsTr("went in"))
                              : hr.modelData.state === "ready" ? qsTr("at the next restart")
                              : qsTr("didn’t go in") + (hr.modelData.error ? ": " + hr.modelData.error : "")
                        color: fw.c.muted; font.family: fw.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
        }
    }

    // ---- every part with firmware ----
    Card {
        visible: Firmware.devices.length > 0
        width: parent.width
        padding: 0
        Item {
            width: parent.width; height: 36
            Text { x: 16; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Part"); color: fw.c.muted; font.family: fw.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
            Text { x: parent.width * 0.55; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Firmware"); color: fw.c.muted; font.family: fw.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
            Text { x: parent.width * 0.72; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Updates come from"); color: fw.c.muted; font.family: fw.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
            Rectangle { anchors.bottom: parent.bottom; x: 16; width: parent.width - 32; height: 1; color: fw.c.divider }
        }
        Repeater {
            model: Firmware.devices
            delegate: Item {
                id: dv
                required property var modelData
                required property int index
                width: parent ? parent.width : 0
                height: 36
                readonly property var pill: modelData.source === "lvfs"
                                            ? (modelData.ready ? { kind: "warn", d: tone.downD, text: qsTr("The maker, via LVFS · %1 ready").arg(modelData.ready) }
                                                               : { kind: "info", d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.4 2.5 3.6 5.5 3.6 9s-1.2 6.5-3.6 9", text: qsTr("The maker, via LVFS") })
                                            : modelData.source === "ferrix" ? { kind: "ok", d: tone.checkD, text: qsTr("Comes with Ferrix") }
                                            : { kind: "none", d: "M6 12h12", text: qsTr("No updates published") }
                PathIcon {
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    size: 15; lineWidth: 2; color: fw.c.muted
                    path: dv.modelData.kind === "disk" ? tone.diskD : dv.modelData.kind === "dock" ? "M3 9h18v6H3z M7 12h2 M11 12h2 M15 12h2"
                          : dv.modelData.kind === "fingerprint" ? "M12 5a7 7 0 0 0-7 7v2 M19 12a7 7 0 0 0-7-7 M9 18c.7-1.7 1-3.7 1-6a2 2 0 1 1 4 0c0 2.6-.4 4.7-1 6.5 M16 17.5c.4-1.6.6-3.4.6-5.5" : tone.chipD
                }
                Text { x: 40; anchors.verticalCenter: parent.verticalCenter; width: parent.width * 0.55 - 48; elide: Text.ElideRight; text: dv.modelData.name; color: fw.c.text; font.family: fw.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text { x: parent.width * 0.55; anchors.verticalCenter: parent.verticalCenter; width: parent.width * 0.17 - 8; elide: Text.ElideRight; text: dv.modelData.version; color: fw.c.text; font.family: fw.t.monoFont || "monospace"; font.pixelSize: Theme.fs(11.5) }
                Rectangle {
                    x: parent.width * 0.72; anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(parent.width * 0.28 - 16, dvRow.implicitWidth + 16); height: 22; radius: fw.c.square ? 0 : 11
                    color: tone.soft(dv.pill.kind)
                    border.width: fw.mono ? 1 : 0; border.color: fw.c.text
                    clip: true
                    Row {
                        id: dvRow
                        x: 8; anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.4; color: tone.ink(dv.pill.kind); path: dv.pill.d }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: dv.pill.text; color: tone.ink(dv.pill.kind); font.family: fw.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                    }
                }
                Rectangle { visible: dv.index < Firmware.devices.length - 1; anchors.bottom: parent.bottom; x: 16; width: parent.width - 32; height: 1; color: fw.c.divider }
                Accessible.role: Accessible.StaticText
                Accessible.name: dv.modelData.name + ", " + dv.modelData.version + ", " + dv.pill.text
            }
        }
    }
}
