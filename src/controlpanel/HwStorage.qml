import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Hardware › Storage (the canvas board "Disk health"): this computer's disk
// drawn on a deep card in its health's colour, its life as a ring (or a
// check's progress, or the spare blocks left), the words, and two small
// charts (life used this year and temperature today; for a failing disk the
// spare blocks and the read errors); then the other drives, one word each;
// a quick check the disk runs on itself, and every reading. With `key` set,
// one disk's every reading in words (Hardware › <the disk>), its raw name
// small, for experts, and a report to save.
Column {
    id: st
    property var host
    property var hwPage                 // HardwarePage, for the way back
    property string key: ""             // "": the overview
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    HealthTones { id: tone }

    readonly property var drives: DiskHealth.drives
    readonly property var main: {
        if (key) { for (const d of drives) if (d.key === key) return d }
        for (const d of drives) if (d.system) return d
        return drives.length ? drives[0] : null
    }
    readonly property var others: drives.filter((d) => !main || d.key !== main.key)
    readonly property bool details: key !== ""
    readonly property bool testing: main && main.selftest === "inprogress"
    readonly property string mode: !main ? "none" : testing ? "check" : main.level === "bad" ? "fail" : main.level === "warn" ? "warn" : "ok"
    readonly property color heroHue: ({ ok: "#0F766E", check: "#1D4ED8", warn: "#B45309", fail: "#991B1B", none: "#334155" })[mode]
    readonly property var deep: Paint.deep(heroHue, t, c)
    readonly property var hist: main ? DiskHealth.history(main.key) : ({})
    readonly property var days: hist.days || []

    // Back up now: Zirah Backup starts at once, the most important folders
    // first; with no backup set up yet, Backup asks where first
    function backUpNow() {
        if (Backup.setUp) Backup.backUpNow(true)
        if (host) host.open("backup")
    }
    function clock(sec) { return new Date(sec * 1000).toLocaleTimeString(Qt.locale(), "HH:mm") }
    function num(n) { return Number(n).toLocaleString(Qt.locale(), "f", 0) }
    function tb(bytes) { return bytes >= 1e12 ? (bytes / 1e12).toFixed(1) + " TB" : Math.round(bytes / 1e9) + " GB" }
    function monthWord(iso) { return new Date(iso + "T12:00:00").toLocaleDateString(Qt.locale(), "MMM") }
    function dayWord(iso) { return new Date(iso + "T12:00:00").toLocaleDateString(Qt.locale(), "d MMM") }
    readonly property real ringPct: !main ? 0 : mode === "check" ? Math.max(0, 100 - (main.selftestLeft || 0))
                                    : mode === "fail" && main.spare !== undefined ? main.spare
                                    : main.lifeLeft >= 0 ? main.lifeLeft : (main.level === "ok" ? 100 : 0)
    readonly property string ringSmall: mode === "check" ? qsTr("checked") : mode === "fail" && main && main.spare !== undefined ? qsTr("spare left")
                                       : main && main.lifeLeft >= 0 ? qsTr("life left") : qsTr("healthy")

    // ---- the way back and the page's name ----
    NetHead {
        width: parent.width
        page: st.hwPage
        crumbs: st.details ? [{ label: qsTr("Hardware"), view: "" }, { label: qsTr("Storage"), view: "storage" }] : [{ label: qsTr("Hardware"), view: "" }]
        title: st.details && st.main ? st.main.name : qsTr("Storage")
        sub: st.details ? qsTr("Every reading this disk gives, in words.") : qsTr("This computer’s disks: how healthy, how worn, how warm.")
    }

    Text {
        visible: st.drives.length === 0
        width: parent.width; wrapMode: Text.Wrap
        text: DiskHealth.checked > 0 ? qsTr("No disk gives health readings here.") : qsTr("Zirah hasn’t looked at the disks yet: it does within a minute of starting, then every 10 minutes.")
        color: st.c.muted; font.family: st.t.font; font.pixelSize: Theme.fs(13)
    }

    // ---- the disk, on its deep card ----
    Rectangle {
        id: hero
        visible: st.main !== null
        width: parent.width
        height: Math.max(heroRow.height, 120) + 32
        radius: st.c.square ? 0 : 12
        clip: true
        border.width: st.mono ? 1 : 0; border.color: st.c.text
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: st.deep.a }
            GradientStop { position: 1; color: st.deep.b }
        }
        Rectangle { x: parent.width - 200; y: -110; width: 260; height: 260; radius: 130; color: "transparent"; border.width: 26; border.color: st.deep.soft }
        Row {
            id: heroRow
            x: 18; y: 16
            width: parent.width - 36
            spacing: 18
            // The SSD (or hard disk), drawn; a crack when it's failing
            Shape {
                id: ssd
                width: 120; height: 72
                anchors.verticalCenter: parent.verticalCenter
                preferredRendererType: Shape.CurveRenderer
                readonly property bool hdd: st.main && st.main.rotating
                ShapePath { strokeColor: st.mono ? st.c.bg : Qt.rgba(1, 1, 1, 0.4); strokeWidth: 1.2; fillColor: st.mono ? st.c.text : "#111827"; PathSvg { path: tone.box(2, 14, 116, 44, st.c.square ? 0 : 4) } }
                ShapePath { strokeColor: "transparent"; fillColor: st.mono ? st.c.text : Paint.mix(st.heroHue, "#0F172A", 0.3); PathSvg { path: "M2 30 h6 v12 h-6 z" } }
                ShapePath { strokeColor: "transparent"; fillColor: st.mono ? st.c.bg : "#334155"; PathSvg { path: ssd.hdd ? "M18 20a16 16 0 1 0 32 0a16 16 0 1 0 -32 0 M18 52a0 0 0 0 0 0 0" : tone.box(16, 22, 26, 28, 1) + tone.box(46, 22, 26, 28, 1) } }
                ShapePath { strokeColor: "transparent"; fillColor: st.mono ? st.c.bg : "#475569"; PathSvg { path: tone.box(78, 26, 16, 20, 1) } }
                ShapePath { strokeColor: st.mono ? st.c.bg : "#EAB308"; strokeWidth: 2; fillColor: "transparent"; PathSvg { path: "M104 18v36 M108 18v36 M112 18v36" } }
                ShapePath { strokeColor: st.mode === "fail" ? (st.mono ? st.c.bg : "#F87171") : "transparent"; strokeWidth: 2.4; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: "M64 16 L72 30 L64 40 L74 56" } }
            }
            Column {
                width: parent.width - ssd.width - ring.width - 36
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: st.main ? (st.mode === "check" ? qsTr("QUICK CHECK · UNDER WAY") : (st.main.name + " · " + qsTr("CHECKED %1").arg(st.clock(DiskHealth.checked))).toUpperCase()) : ""
                    color: st.deep.muted; font.family: st.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: !st.main ? "" : st.mode === "check" ? qsTr("Checking the disk… %1%").arg(Math.round(st.ringPct)) : st.main.title
                    color: st.deep.text; font.family: st.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading; Accessible.name: text
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: !st.main ? "" : st.mode === "check" ? qsTr("The disk tests itself with a short read of every part. You can keep working.") : st.main.text
                    color: st.deep.muted; font.family: st.t.font; font.pixelSize: Theme.fs(12)
                }
                Flow {
                    width: parent.width
                    spacing: 6
                    topPadding: 4
                    Repeater {
                        model: {
                            const m = st.main
                            if (!m) return []
                            if (st.mode === "check") return [{ text: qsTr("Quick check · about 2 minutes"), d: tone.clockD }, { text: qsTr("You can keep working"), d: tone.checkD }]
                            const out = []
                            if (st.mode === "fail") {
                                if (m.spare !== undefined) out.push({ text: qsTr("Spare blocks %1%").arg(m.spare), d: tone.warnD })
                                if (m.mediaWeek > 0) out.push({ text: m.mediaWeek === 1 ? qsTr("1 read error this week") : qsTr("%1 read errors this week").arg(m.mediaWeek), d: tone.warnD })
                                if ((m.warnings || []).indexOf("readonly") < 0) out.push({ text: qsTr("Still readable"), d: tone.checkD })
                                return out
                            }
                            if (m.temp) out.push({ text: m.temp + " °C", d: tone.thermoD })
                            if (m.written > 0) out.push({ text: qsTr("%1 written").arg(st.tb(m.written)), d: tone.downD })
                            if (m.hours >= 0) out.push({ text: qsTr("On for %1 hours").arg(st.num(m.hours)), d: tone.clockD })
                            if (m.level === "ok") out.push({ text: qsTr("No warnings"), d: tone.checkD })
                            return out
                        }
                        delegate: Rectangle {
                            id: dc
                            required property var modelData
                            width: dcRow.implicitWidth + 16; height: 22
                            radius: st.c.square ? 0 : 11
                            color: st.deep.chip
                            border.width: 1; border.color: st.deep.chipBorder
                            Row {
                                id: dcRow
                                anchors.centerIn: parent
                                spacing: 5
                                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.2; color: st.deep.text; path: dc.modelData.d }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: dc.modelData.text; color: st.deep.text; font.family: st.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                            }
                        }
                    }
                }
            }
            // The ring: life left, the check's progress, or the spare blocks left
            Column {
                id: ring
                width: 104
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Item {
                    width: 96; height: 96
                    anchors.horizontalCenter: parent.horizontalCenter
                    Accessible.role: Accessible.ProgressBar
                    Accessible.name: Math.round(st.ringPct) + "% " + st.ringSmall
                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: st.deep.track; strokeWidth: 9; fillColor: "transparent"
                            PathAngleArc { centerX: 48; centerY: 48; radiusX: 42; radiusY: 42; startAngle: 0; sweepAngle: 360 }
                        }
                        ShapePath {
                            strokeColor: st.mode === "fail" && !st.mono ? "#FCA5A5" : st.deep.text
                            strokeWidth: 9; fillColor: "transparent"
                            capStyle: st.c.square ? ShapePath.FlatCap : ShapePath.RoundCap
                            PathAngleArc { centerX: 48; centerY: 48; radiusX: 42; radiusY: 42; startAngle: -90; sweepAngle: 3.6 * Math.max(0.5, st.ringPct) }
                        }
                    }
                    Column {
                        anchors.centerIn: parent
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: Math.round(st.ringPct) + "%"; color: st.deep.text; font.family: st.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.Bold }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: st.ringSmall; color: st.deep.muted; font.family: st.t.font; font.pixelSize: Theme.fs(10) }
                    }
                }
                Rectangle {
                    visible: st.mode !== "ok" && st.mode !== "none"
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: heroBtn.implicitWidth + 24; height: 28
                    radius: st.t.pRadius
                    color: st.mode === "check" ? "transparent" : (st.mono ? st.c.bg : "#FFFFFF")
                    border.width: st.mode === "check" || st.mono ? 1 : 0; border.color: st.mode === "check" ? st.deep.chipBorder : st.c.text
                    Text { id: heroBtn; anchors.centerIn: parent; text: st.mode === "check" ? qsTr("Stop") : qsTr("Back up now"); color: st.mode === "check" ? st.deep.text : (st.mono ? st.c.text : st.heroHue); font.family: st.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Accessible.role: Accessible.Button; Accessible.name: heroBtn.text
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: st.mode === "check" ? DiskHealth.stopSelftest(st.main.key) : st.backUpNow()
                    }
                }
            }
        }
    }

    // ---- two small charts ----
    Row {
        visible: st.main !== null && st.main.reported === true
        width: parent.width
        spacing: 12
        readonly property bool failing: st.mode === "fail"
        readonly property real half: (width - spacing) / 2
        HealthChart {
            width: parent.half
            readonly property var series: st.days.slice(-30).filter((d) => d.spare !== undefined)
            readonly property var lifeSeries: st.days.filter((d) => d.used !== undefined)
            visible: true
            title: parent.failing ? qsTr("Spare blocks left, last 30 days") : st.main && st.main.kind === "nvme" ? qsTr("Life used, last 12 months") : qsTr("Bad blocks, last 12 months")
            now: parent.failing ? (st.main.spare !== undefined ? st.main.spare + "%" : "") : st.main && st.main.used !== undefined ? st.main.used + "%" : st.main && st.main.bad !== undefined ? String(st.main.bad) : ""
            values: parent.failing ? series.map((d) => d.spare) : st.main && st.main.kind === "nvme" ? lifeSeries.map((d) => d.used) : st.days.map((d) => d.bad || 0)
            max: parent.failing ? 100 : st.main && st.main.kind === "nvme" ? Math.max(10, Math.ceil(((st.main.used || 0) + 1) / 10) * 10) : Math.max(10, (st.main && st.main.bad || 0) * 2)
            limit: parent.failing ? (st.main.spareFloor || -1) : -1
            limitLabel: parent.failing ? qsTr("maker’s floor %1%").arg(st.main.spareFloor) : ""
            ink: parent.failing ? tone.ink("bad") : tone.acc
            from: parent.failing ? (series.length ? st.dayWord(series[0].d) : "") : (st.days.length ? st.monthWord(st.days[0].d) : "")
            to: qsTr("today")
            label: now
        }
        HealthChart {
            width: parent.half
            readonly property var temps: (st.hist.temps || [])
            readonly property var mediaDays: st.days.slice(-30)
            title: parent.failing ? qsTr("Data it couldn’t read back, per day") : qsTr("Temperature, last 24 hours")
            now: parent.failing ? (st.main.mediaWeek > 0 ? qsTr("%1 this week").arg(st.main.mediaWeek) : "") : st.main && st.main.temp ? st.main.temp + " °C" : ""
            values: parent.failing ? mediaDays.map((d, i) => i === 0 ? 0 : Math.max(0, (d.media || 0) - (mediaDays[i - 1].media || 0))) : temps.map((x) => x[1])
            max: parent.failing ? Math.max(5, ...values) + 2 : 90
            limit: parent.failing ? -1 : (st.main && st.main.warnTemp ? st.main.warnTemp : -1)
            limitLabel: st.main && st.main.warnTemp ? qsTr("warns at %1 °C").arg(st.main.warnTemp) : ""
            ink: parent.failing ? tone.ink("bad") : (st.mono ? st.c.text : Paint.isDark(st.c) ? "#22D3EE" : "#0891B2")
            from: parent.failing ? (mediaDays.length ? st.dayWord(mediaDays[0].d) : "") : (temps.length ? st.clock(temps[0][0]) : "")
            to: qsTr("now")
            label: now
        }
    }

    // ---- every reading (Hardware › the disk) ----
    Card {
        visible: st.details && st.main !== null
        width: parent.width
        padding: 0
        Item {
            width: parent.width; height: 40
            Text { x: 16; anchors.verticalCenter: parent.verticalCenter; text: qsTr("What the disk reports"); color: st.c.text; font.family: st.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: st.c.divider }
        }
        Repeater {
            model: {
                const m = st.main
                if (!m) return []
                const w = m.warnings || []
                const rows = []
                if (m.spare !== undefined) rows.push([qsTr("Spare blocks left"), "avail_spare · spare_thresh", m.spare + "% · " + qsTr("floor %1%").arg(m.spareFloor), m.spare < m.spareFloor ? "bad" : "ok"])
                if (m.kind === "nvme") rows.push([qsTr("Warnings from the disk"), "SmartCriticalWarning", w.length ? w.filter((x) => x !== "readonly").join(", ") || qsTr("none") : qsTr("none"), w.filter((x) => x !== "readonly").length ? "bad" : "ok"])
                if (m.failing !== undefined || m.kind === "sata" || m.kind === "usb") rows.push([qsTr("The disk’s own verdict"), "SmartFailing", m.failing ? qsTr("Failing") : qsTr("Not failing"), m.failing ? "bad" : "ok"])
                if (m.media !== undefined) rows.push([qsTr("Data it couldn’t read back"), "media_errors", st.num(m.media), m.mediaWeek > 0 ? "bad" : "ok"])
                if (m.bad !== undefined) rows.push([qsTr("Bad blocks"), "SmartNumBadSectors", st.num(m.bad) + (m.badWeek > 0 ? " · " + qsTr("%1 this week").arg(m.badWeek) : ""), m.badWeek > 0 ? "warn" : m.bad > 0 ? "none" : "ok"])
                if (m.kind === "nvme") rows.push([qsTr("Gone read-only"), "SmartCriticalWarning: readonly", w.indexOf("readonly") >= 0 ? qsTr("Yes") : qsTr("No"), w.indexOf("readonly") >= 0 ? "bad" : "ok"])
                if (m.used !== undefined) rows.push([qsTr("Life used"), "percent_used", m.used + "%", m.used >= 90 ? "warn" : "none"])
                if (m.temp) rows.push([qsTr("Temperature"), "SmartTemperature" + (m.warnTemp ? " · wctemp " + m.warnTemp + " °C" : ""), m.temp + " °C", m.warnTemp && m.temp >= m.warnTemp ? "warn" : "ok"])
                if (m.hours >= 0) rows.push([qsTr("Powered on"), m.kind === "nvme" ? "SmartPowerOnHours" : "SmartPowerOnSeconds", qsTr("%1 hours").arg(st.num(m.hours)), "none"])
                if (m.written > 0) rows.push([qsTr("Written in all"), m.kind === "nvme" ? "total_data_written" : "Total_LBAs_Written", st.tb(m.written), "none"])
                if (m.unsafeShutdowns >= 0) rows.push([qsTr("Unsafe shutdowns"), "unsafe_shutdowns", st.num(m.unsafeShutdowns), "none"])
                if (m.selftest) rows.push([qsTr("Its last self-test"), "SmartSelftestStatus", m.selftest, m.selftest === "success" || m.selftest === "inprogress" ? "ok" : m.selftest === "aborted" || m.selftest === "interrupted" ? "none" : "warn"])
                return rows
            }
            delegate: Item {
                id: rd
                required property var modelData
                required property int index
                width: parent ? parent.width : 0
                height: 44
                Rectangle { x: 16; anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: st.c.square ? 0 : 4; color: tone.fill(rd.modelData[3]); border.width: st.mono && rd.modelData[3] === "none" ? 1 : 0; border.color: st.c.text }
                Column {
                    x: 34; anchors.verticalCenter: parent.verticalCenter
                    Text { text: rd.modelData[0]; color: st.c.text; font.family: st.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
                    Text { text: rd.modelData[1]; color: st.c.muted; font.family: st.t.monoFont || "monospace"; font.pixelSize: Theme.fs(10) }
                }
                Text { anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter; text: rd.modelData[2]; color: rd.modelData[3] === "bad" ? tone.ink("bad") : st.c.text; font.family: st.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Rectangle { anchors.bottom: parent.bottom; x: 16; width: parent.width - 32; height: 1; color: st.c.divider }
            }
        }
    }

    // ---- the other drives ----
    Card {
        visible: !st.details && st.others.length > 0
        width: parent.width
        Repeater {
            model: st.others
            delegate: Item {
                id: od
                required property var modelData
                required property int index
                width: parent ? parent.width : 0
                height: 54
                Rectangle { visible: od.index > 0; width: parent.width; height: 1; color: st.c.divider }
                Rectangle {
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    width: 30; height: 30; radius: st.c.square ? 0 : 7
                    color: st.mono ? st.c.bg : Paint.hue(od.modelData.removable ? "#0284C7" : "#475569", st.t, st.c).soft
                    border.width: st.mono ? 1 : 0; border.color: st.c.text
                    PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 2; color: st.mono ? st.c.text : Paint.hue(od.modelData.removable ? "#0284C7" : "#475569", st.t, st.c).ink; path: od.modelData.removable ? tone.usbD : tone.diskD }
                }
                Column {
                    x: 56; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - odPill.width - 30
                    Text { width: parent.width; elide: Text.ElideRight; text: od.modelData.name; color: st.c.text; font.family: st.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: od.modelData.text; color: st.c.muted; font.family: st.t.font; font.pixelSize: Theme.fs(11) }
                }
                Rectangle {
                    id: odPill
                    anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                    width: odPillText.implicitWidth + 26; height: 22; radius: st.c.square ? 0 : 11
                    color: tone.soft(od.modelData.tone)
                    border.width: st.mono ? 1 : 0; border.color: st.c.text
                    Rectangle { x: 9; anchors.verticalCenter: parent.verticalCenter; width: 6; height: 6; radius: 3; color: tone.fill(od.modelData.tone) }
                    Text { id: odPillText; x: 19; anchors.verticalCenter: parent.verticalCenter; text: od.modelData.pill; color: tone.ink(od.modelData.tone); font.family: st.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: st.hwPage.go("storage/" + od.modelData.key) }
                Accessible.role: Accessible.Button
                Accessible.name: od.modelData.name + ", " + od.modelData.pill
            }
        }
    }

    // ---- checks and readings ----
    Flow {
        visible: st.main !== null
        width: parent.width
        spacing: 10
        PushButton {
            visible: st.mode === "fail"
            text: qsTr("Run a full check · reads every block")
            enabled: !st.testing
            onClicked: DiskHealth.selftest(st.main.key, "extended")
        }
        PushButton {
            visible: st.mode !== "fail"
            text: qsTr("Run a quick check")
            enabled: !st.testing && st.main && st.main.reported === true
            onClicked: DiskHealth.selftest(st.main.key, "short")
        }
        PushButton {
            visible: !st.details
            text: qsTr("Every reading…")
            onClicked: st.hwPage.go("storage/" + st.main.key)
        }
        PushButton {
            visible: st.details || st.mode === "fail"
            text: qsTr("Save a report…")
            onClicked: {
                const where = ControlPanel.saveText(qsTr("Disk health report.txt"), DiskHealth.reportText(st.main.key))
                if (st.host) st.host.toast(where ? qsTr("Saved to %1.").arg(where.replace(/^\/home\/[^/]+/, "~")) : qsTr("Couldn’t save the report."))
            }
        }
        Text {
            height: 30; verticalAlignment: Text.AlignVCenter
            text: DiskHealth.testError !== "" ? DiskHealth.testError
                  : st.mode === "fail" ? qsTr("A full check reads every block: back up first.")
                  : st.testing ? qsTr("Each check’s result stays in the list: passed, or what failed.")
                  : qsTr("Zirah looks every 10 minutes and warns before a disk is likely to fail.")
            color: DiskHealth.testError !== "" ? tone.ink("bad") : st.c.muted; font.family: st.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
}
