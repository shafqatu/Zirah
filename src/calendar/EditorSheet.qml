import QtQuick
import Zirah.Ui
import Zirah.Pim
import Zirah.Calendar

// A new or changed event, as on the board "New event": times, repeats and
// reminders in plain words; repeats checked against your holidays; people
// from Contacts as you type (nothing is looked up online); and your day
// around it, so a clash shows before you save.
Sheet {
    id: ed
    cardWidth: 660
    cardHeight: col.implicitHeight + 36
    modal: true
    property var calendars: []
    property ContextMenu menu: null
    // What's being changed (empty uid: a new one)
    property string uid: ""
    property string calendar: ""
    property double recurrenceId: 0
    property var original: ({})
    property bool recurring: false
    // The fields
    property string title: ""
    property string location: ""
    property string notes: ""
    property bool allDay: false
    property int yr: 2026; property int mo: 12; property int dy: 1
    property int days: 1                    // all-day: how many days
    property string from: "10:00"
    property string to: "11:00"
    property string zone: ""                // "" = here
    property string rule: ""
    property string until: ""
    property var alarms: [15]
    property var people: []
    property var skip: []
    // Worked out
    property string ruleWords: ""
    property var clashes: []
    property var dayList: []
    property var found: []
    signal save(var req, bool ask)

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var cal: calendars.find(x => x.id === calendar) || ({})
    readonly property var writable: calendars.filter(x => !x.readOnly && x.source !== "holidays" && x.source !== "birthdays" && x.source !== "webcal")
    function hm(text) { const p = String(text).split(":"); return [Math.max(0, Math.min(23, parseInt(p[0]) || 0)), Math.max(0, Math.min(59, parseInt(p[1]) || 0))] }
    readonly property double startSecs: { const a = hm(from); return allDay ? Cal.dayStart(yr, mo, dy) : Cal.atIn(zone, yr, mo, dy, a[0], a[1]) }
    readonly property double endSecs: {
        if (allDay) { const e = new Date(yr, mo - 1, dy + days); return e.getTime() / 1000 }
        const a = hm(from), b = hm(to)
        let e = Cal.atIn(zone, yr, mo, dy, b[0], b[1])
        if (b[0] * 60 + b[1] <= a[0] * 60 + a[1]) { const n = new Date(yr, mo - 1, dy + 1); e = Cal.atIn(zone, n.getFullYear(), n.getMonth() + 1, n.getDate(), b[0], b[1]) }
        return e
    }
    readonly property string dowCode: ["SU", "MO", "TU", "WE", "TH", "FR", "SA"][new Date(yr, mo - 1, dy).getDay()]
    readonly property var presets: [
        { id: "none", label: qsTr("Doesn’t repeat"), rule: "" },
        { id: "daily", label: qsTr("Every day"), rule: "FREQ=DAILY" },
        { id: "weekdays", label: qsTr("Every weekday"), rule: "FREQ=WEEKLY;BYDAY=MO,TU,WE,TH,FR" },
        { id: "weekly", label: qsTr("Every week on %1").arg(Cal.format(startSecs, "dddd")), rule: "FREQ=WEEKLY;BYDAY=" + dowCode },
        { id: "2weeks", label: qsTr("Every 2 weeks on %1").arg(Cal.format(startSecs, "dddd")), rule: "FREQ=WEEKLY;INTERVAL=2;BYDAY=" + dowCode },
        { id: "monthly", label: qsTr("Every month on the %1").arg(ordinal(dy)), rule: "FREQ=MONTHLY;BYMONTHDAY=" + dy },
        { id: "yearly", label: qsTr("Every year on %1").arg(Cal.format(startSecs, "d MMMM")), rule: "FREQ=YEARLY" }
    ]
    function ordinal(n) { const s = ["th", "st", "nd", "rd"], v = n % 100; return n + (s[(v - 20) % 10] || s[v] || s[0]) }

    // ---- opening ----
    function openNew(startSecs, calendarId, isAllDay) {
        uid = ""; recurrenceId = 0; original = ({}); recurring = false
        calendar = calendarId || (writable.length ? writable[0].id : "local:calendar")
        title = ""; location = ""; notes = ""; zone = ""; rule = ""; until = ""; alarms = [15]; people = []; skip = []
        allDay = !!isAllDay; days = 1
        const p = Cal.parts(startSecs)
        yr = p.y; mo = p.m; dy = p.d
        from = pad(p.hh) + ":" + pad(p.mm)
        const e = Cal.parts(startSecs + 3600)
        to = pad(e.hh) + ":" + pad(e.mm)
        refresh()
        open()
        titleField.input.forceActiveFocus()
    }
    function openEdit(o, det) {
        uid = o.uid; calendar = o.calendar; recurrenceId = o.recurrenceId || 0; original = det; recurring = !!det.recurring
        title = det.summary || ""; location = det.location || ""; notes = det.description || ""
        allDay = !!det.allDay
        zone = det.tz && det.tz !== "UTC" && det.tz !== Cal.localZone && Cal.offsetAt(det.tz, det.start) !== Cal.localOffsetAt(det.start) ? det.tz : ""
        const p = Cal.partsIn(zone, det.start), e = Cal.partsIn(zone, det.end)
        yr = p.y; mo = p.m; dy = p.d
        from = pad(p.hh) + ":" + pad(p.mm); to = pad(e.hh) + ":" + pad(e.mm)
        days = allDay ? Math.max(1, Math.round((det.end - det.start) / 86400)) : 1
        rule = det.repeat ? det.repeat.rule.replace(/;?(UNTIL|COUNT)=[^;]*/g, "") : ""
        until = det.repeat && det.repeat.until ? det.repeat.until : ""
        alarms = (det.alarms || []).slice()
        people = (det.attendees || []).filter(a => !det.myEmail || a.email.toLowerCase() !== det.myEmail.toLowerCase()).map(a => ({ email: a.email, name: a.name || "", status: a.status, card: a.card || "", hasPhoto: !!a.hasPhoto }))
        skip = []
        refresh()
        open()
    }
    function pad(n) { return (n < 10 ? "0" : "") + n }

    // Repeat words, the holiday check and your day, after each change (a moment later)
    function refresh() { refreshTimer.restart() }
    Timer {
        id: refreshTimer
        interval: 250
        onTriggered: {
            if (ed.rule) {
                Pim.ask("ruleWords", { rule: ed.rule + (ed.until ? ";UNTIL=" + ed.until.replace(/-/g, "") : ""), start: ed.startSecs, allDay: ed.allDay }, function (r) { ed.ruleWords = r.words || "" })
                Pim.ask("holidayCheck", { fields: ed.fields(true), from: ed.startSecs }, function (r) { ed.clashes = r.clashes || [] })
            } else { ed.ruleWords = ""; ed.clashes = [] }
            const ds = Cal.dayStart(ed.y, ed.m, ed.d)
            Pim.ask("occurrences", { from: ds, to: ds + 86400 }, function (r) {
                ed.dayList = (r.occurrences || []).filter(o => !o.allDay && !(o.uid === ed.uid && ed.uid))
            })
        }
    }
    onStartSecsChanged: refresh()
    onRuleChanged: refresh()
    onUntilChanged: refresh()

    // The next few times of the repeat (for the strip), worked out here for the usual rules
    readonly property var nextTimes: {
        if (!rule) return []
        const out = []
        const parts = {}
        rule.split(";").forEach(p => { const kv = p.split("="); parts[kv[0]] = kv[1] })
        const step = parseInt(parts.INTERVAL || "1")
        const stop = until ? new Date(until + "T23:59:59").getTime() / 1000 : Infinity
        const days = parts.BYDAY ? parts.BYDAY.split(",").map(x => ["SU", "MO", "TU", "WE", "TH", "FR", "SA"].indexOf(x.slice(-2))) : null
        let cur = new Date(yr, mo - 1, dy)
        const startDay = new Date(yr, mo - 1, dy)
        for (let guard = 0; out.length < 7 && guard < 800; guard++) {
            let ok = false
            const weeks = Math.floor(Math.round((cur - startDay) / 86400000 + ((startDay.getDay() + 6) % 7)) / 7)
            if (parts.FREQ === "DAILY") ok = Math.round((cur - startDay) / 86400000) % step === 0
            else if (parts.FREQ === "WEEKLY") ok = weeks % step === 0 && (days ? days.indexOf(cur.getDay()) >= 0 : cur.getDay() === startDay.getDay())
            else if (parts.FREQ === "MONTHLY") ok = cur.getDate() === dy
            else if (parts.FREQ === "YEARLY") ok = cur.getDate() === dy && cur.getMonth() === mo - 1
            else return []
            if (ok) {
                const s = cur.getTime() / 1000
                if (s > stop) break
                out.push(s)
            }
            cur = new Date(cur.getFullYear(), cur.getMonth(), cur.getDate() + 1)
        }
        return out
    }
    function clashOn(secs) {
        const key = Cal.format(secs, "yyyy-MM-dd")
        return clashes.find(x => x.date === key)
    }
    readonly property var openClash: clashes.find(x => !skip.some(s => Cal.format(s, "yyyy-MM-dd") === x.date)) || null

    function fields(forCheck) {
        const f = { summary: title.trim(), allDay: allDay }
        if (allDay) {
            f.startDate = Cal.format(startSecs, "yyyy-MM-dd")
            f.endDate = Cal.format(endSecs, "yyyy-MM-dd")
        } else {
            f.start = startSecs; f.end = endSecs; f.tz = zone || Cal.localZone
        }
        f.repeat = { rule: rule }
        if (until) f.repeat.until = until
        if (forCheck) return f
        f.location = location.trim()
        f.description = notes
        f.alarms = alarms.slice()
        if (people.length || (original.attendees && original.attendees.length)) f.attendees = people.map(p => ({ email: p.email, name: p.name }))
        if (skip.length) f.skip = skip.map(s => allDay ? s : Cal.atIn(zone, Cal.partsIn("", s).y, Cal.partsIn("", s).m, Cal.partsIn("", s).d, hm(from)[0], hm(from)[1]))
        return f
    }
    function changedFields() {
        const f = fields(false)
        if (!uid) return f
        // Only what changed goes (a series keeps its own first time unless the times changed)
        const o = original
        const out = {}
        if (f.summary !== (o.summary || "")) out.summary = f.summary
        if (f.location !== (o.location || "")) out.location = f.location
        if (f.description !== (o.description || "")) out.description = f.description
        const timesChanged = f.allDay !== !!o.allDay || (f.allDay ? (f.startDate !== o.startDate || f.endDate !== o.endDate) : (f.start !== o.start || f.end !== o.end || (zone && zone !== o.tz)))
        if (timesChanged) { out.allDay = f.allDay; if (f.allDay) { out.startDate = f.startDate; out.endDate = f.endDate } else { out.start = f.start; out.end = f.end; out.tz = f.tz } }
        const oldRule = o.repeat ? o.repeat.rule.replace(/;?(UNTIL|COUNT)=[^;]*/g, "") : ""
        const oldUntil = o.repeat && o.repeat.until ? o.repeat.until : ""
        if (rule !== oldRule || until !== oldUntil) out.repeat = f.repeat
        if (JSON.stringify(f.alarms) !== JSON.stringify(o.alarms || [])) out.alarms = f.alarms
        if (f.attendees && JSON.stringify(f.attendees.map(p => p.email).sort()) !== JSON.stringify((o.attendees || []).filter(a => !o.myEmail || a.email.toLowerCase() !== o.myEmail.toLowerCase()).map(p => p.email).sort())) out.attendees = f.attendees
        if (f.skip) out.skip = f.skip
        return out
    }
    function trySave() {
        if (!title.trim()) { titleField.warn = true; titleField.input.forceActiveFocus(); return }
        const f = changedFields()
        if (uid && Object.keys(f).length === 0) { close(); return }
        const req = { calendar: calendar, uid: uid, recurrenceId: recurrenceId, fields: f, scope: "all", timesChanged: f.start !== undefined || f.startDate !== undefined }
        if (uid && original.calendar && original.calendar !== calendar) req.moveFrom = original.calendar
        save(req, !!uid && recurring && f.repeat === undefined)
    }

    readonly property string footWords: {
        const k = cal.accountKind || ""
        const where = cal.source === "local" ? qsTr("Saved to %1 on this computer.").arg(cal.name || "") : qsTr("Saved to %1 on %2.").arg(cal.name || "").arg(cal.email || "")
        if (!people.length) return where
        if (k === "microsoft") return where + " " + qsTr("Microsoft 365 sends the invitations.")
        if (k === "google") return where + " " + qsTr("Google sends the invitations.")
        if (cal.source === "dav") return where + " " + qsTr("Your calendar server sends the invitations, if it does that; otherwise they aren’t sent from here.")
        return where + " " + qsTr("Invitations aren’t sent from calendars on this computer: pick an account’s calendar to invite people.")
    }
    readonly property string durationWords: {
        if (allDay) return days === 1 ? qsTr("All day.") : qsTr("%1 days.").arg(days)
        const mins = Math.round((endSecs - startSecs) / 60)
        const len = mins < 60 ? qsTr("%1 minutes").arg(mins) : mins === 60 ? qsTr("One hour") : mins % 60 === 0 ? qsTr("%1 hours").arg(mins / 60) : qsTr("%1 h %2 min").arg(Math.floor(mins / 60)).arg(mins % 60)
        const now = Cal.demoNow || Date.now() / 1000
        const dd = Math.round((Cal.dayStart(yr, mo, dy) - Cal.dayStart(Cal.parts(now).y, Cal.parts(now).m, Cal.parts(now).d)) / 86400)
        const h = hm(from)[0]
        const part = h < 12 ? qsTr("morning") : h < 17 ? qsTr("afternoon") : qsTr("evening")
        const when = dd === 0 ? qsTr("this %1").arg(part) : dd === 1 ? qsTr("tomorrow %1").arg(part) : dd > 1 && dd < 7 ? qsTr("%1 %2").arg(Cal.format(startSecs, "dddd")).arg(part)
                   : dd >= 7 && dd < 14 ? qsTr("next %1 %2").arg(Cal.format(startSecs, "dddd")).arg(part) : Cal.format(startSecs, "d MMMM")
        const here = zone ? qsTr(" That’s %1 – %2 here.").arg(Cal.format(startSecs, "HH:mm")).arg(Cal.format(endSecs, "HH:mm")) : ""
        return len + ", " + when + "." + here
    }
    function alarmLabel(mins) {
        return mins === 0 ? qsTr("At the start") : mins % 1440 === 0 ? (mins === 1440 ? qsTr("1 day before") : qsTr("%1 days before").arg(mins / 1440))
             : mins % 60 === 0 ? (mins === 60 ? qsTr("1 hour before") : qsTr("%1 hours before").arg(mins / 60)) : qsTr("%1 min before").arg(mins)
    }

    // ---- a chip button in the editor ----
    component EChip: Rectangle {
        id: chip
        property string label: ""
        property string icon: ""
        property bool on: false
        property bool closable: false
        property color tint: "transparent"
        property bool warn: false
        signal clicked()
        signal closeClicked()
        width: chipRow.implicitWidth + 20; height: 28
        radius: Theme.c.fieldRadius
        readonly property var tn: warn ? Look.tone("warn") : null
        color: warn ? tn.soft : on ? Look.accentSoft : Theme.c.fieldBg
        border.width: 1
        border.color: warn ? tn.line : on ? (Look.mono ? "#000000" : Look.accentFill) : Theme.c.fieldBorder
        Row {
            id: chipRow
            anchors.centerIn: parent
            spacing: 6
            Rectangle { visible: chip.tint !== "transparent"; anchors.verticalCenter: parent.verticalCenter; width: 10; height: 10; radius: Look.square ? 0 : 3; color: chip.tint }
            PathIcon { visible: chip.icon !== ""; anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.2; path: Look.icons[chip.icon] || ""; color: chip.warn ? chip.tn.ink : Theme.c.text }
            Text { anchors.verticalCenter: parent.verticalCenter; text: chip.label; color: chip.warn ? chip.tn.ink : Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: chip.on ? Font.DemiBold : Font.Normal }
            PathIcon {
                id: chipClose
                visible: chip.closable
                anchors.verticalCenter: parent.verticalCenter; size: 10; lineWidth: 2.6; path: Look.icons.close; color: Theme.c.muted
                MouseArea { id: chipCloseMouse; anchors.fill: parent; anchors.margins: -5; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: chip.closeClicked() }
                HoverTip { target: chipClose; hovered: chipCloseMouse.containsMouse; text: qsTr("Remove") }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Remove")
            }
        }
        MouseArea { anchors.fill: parent; z: -1; cursorShape: Qt.PointingHandCursor; onClicked: chip.clicked() }
        Accessible.role: Accessible.Button
        Accessible.name: label
    }
    // A row: an icon and a label on the left, the controls on the right
    component ERow: Item {
        id: erow
        property string icon: ""
        property string label: ""
        default property alias body: bodyCol.data
        width: col.width
        height: bodyCol.implicitHeight
        Row {
            y: 6
            spacing: 6
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: Look.icons[erow.icon] || ""; color: Theme.c.muted }
            Text { anchors.verticalCenter: parent.verticalCenter; text: erow.label; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        }
        Column {
            id: bodyCol
            x: 96; width: parent.width - 96
            spacing: 5
        }
    }

    Column {
        id: col
        width: parent.width
        spacing: 11

        // Title, in the calendar's colour (click the square for another calendar)
        Item {
            width: parent.width; height: 38
            Rectangle {
                id: calSquare
                anchors.verticalCenter: parent.verticalCenter
                width: 16; height: 16; radius: Look.square ? 0 : 4
                color: Look.dot(ed.cal.color || "#64748B")
                MouseArea {
                    id: calSquareMouse
                    anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: ed.pickCalendar(calSquare)
                }
                // Which calendar it goes in (a click: another one)
                HoverTip { target: calSquare; hovered: calSquareMouse.containsMouse; text: ed.cal.name || qsTr("Calendar") }
                Accessible.role: Accessible.ButtonMenu
                Accessible.name: ed.cal.name || qsTr("Calendar")
            }
            Field {
                id: titleField
                anchors.left: calSquare.right; anchors.leftMargin: 10; anchors.right: parent.right
                height: 38
                text: ed.title
                placeholder: qsTr("What’s happening?")
                name: qsTr("Title")
                spellcheck: true; spellField: "calendar/title"; spellPlace: qsTr("Calendar’s event titles"); spellApp: "Calendar"
                input.font.pixelSize: Theme.fs(18)
                input.font.weight: Font.DemiBold
                onEdited: { ed.title = text; warn = false }
                onAccepted: ed.trySave()
            }
        }

        ERow {
            icon: "clock"; label: qsTr("When")
            Row {
                spacing: 6
                EChip { id: dateChip; label: Cal.format(ed.startSecs, "ddd d MMM yyyy"); icon: "calendar"; onClicked: datePop.openFor(dateChip, "start") }
                Field {
                    visible: !ed.allDay
                    width: 62; height: 28; text: ed.from; name: qsTr("Starts at")
                    input.horizontalAlignment: TextInput.AlignHCenter
                    onEdited: if (/^\d{1,2}:\d{2}$/.test(text)) { const len = ed.endSecs - ed.startSecs; ed.from = text; const e = Cal.partsIn(ed.zone, ed.startSecs + len); ed.to = ed.pad(e.hh) + ":" + ed.pad(e.mm) }
                }
                Text { visible: !ed.allDay; anchors.verticalCenter: parent.verticalCenter; text: "–"; color: ed.c.muted; font.pixelSize: Theme.fs(13) }
                Field {
                    visible: !ed.allDay
                    width: 62; height: 28; text: ed.to; name: qsTr("Ends at")
                    input.horizontalAlignment: TextInput.AlignHCenter
                    onEdited: if (/^\d{1,2}:\d{2}$/.test(text)) ed.to = text
                }
                EChip {
                    id: zoneChip
                    visible: !ed.allDay
                    icon: "globe"
                    label: ed.zone ? Cal.cityOf(ed.zone) : Cal.localZoneName
                    on: ed.zone !== ""
                    onClicked: zonePop.openFor(zoneChip)
                }
                EChip { label: qsTr("All day"); on: ed.allDay; icon: ed.allDay ? "check" : ""; onClicked: ed.allDay = !ed.allDay }
            }
            Text { text: ed.durationWords; color: ed.c.muted; font.family: ed.t.font; font.pixelSize: Theme.fs(11.5) }
        }

        ERow {
            icon: "repeat"; label: qsTr("Repeat")
            Row {
                spacing: 6
                EChip {
                    id: repeatChip
                    label: ed.rule ? (ed.ruleWords ? ed.ruleWords.replace(/, until.*$/, "") : (ed.presets.find(p => p.rule === ed.rule) || { label: qsTr("Repeats") }).label) : qsTr("Doesn’t repeat")
                    on: ed.rule !== ""
                    onClicked: ed.pickRepeat(repeatChip)
                }
                EChip {
                    id: untilChip
                    visible: ed.rule !== ""
                    label: ed.until ? qsTr("until %1").arg(Cal.format(new Date(ed.until + "T12:00:00").getTime() / 1000, "d MMM yyyy")) : qsTr("no end")
                    closable: ed.until !== ""
                    onClicked: datePop.openFor(untilChip, "until")
                    onCloseClicked: ed.until = ""
                }
            }
            Row {
                visible: ed.nextTimes.length > 0
                spacing: 5
                Repeater {
                    model: ed.nextTimes
                    delegate: Rectangle {
                        id: sd
                        required property var modelData
                        readonly property var clash: ed.clashOn(modelData)
                        readonly property bool skipped: ed.skip.some(s => Cal.format(s, "yyyy-MM-dd") === Cal.format(modelData, "yyyy-MM-dd"))
                        readonly property bool first: modelData === ed.nextTimes[0]
                        readonly property var tn: Look.tone("warn")
                        width: 56; height: 38; radius: Look.ir
                        color: clash ? tn.soft : first ? Look.accentSoft : Look.card
                        border.width: 1
                        border.color: clash ? tn.line : first ? (Look.mono ? "#000000" : Look.accentFill) : Look.cardBorder
                        opacity: skipped ? 0.5 : 1
                        Column {
                            anchors.centerIn: parent
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: Cal.format(sd.modelData, "MMM").toUpperCase(); color: sd.clash ? sd.tn.ink : ed.c.muted; font.family: ed.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.DemiBold }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: Cal.format(sd.modelData, "d"); color: sd.clash ? sd.tn.ink : ed.c.text; font.family: ed.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold; font.strikeout: sd.skipped }
                        }
                        MouseArea {
                            anchors.fill: parent; cursorShape: sd.clash ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: if (sd.clash) ed.toggleSkip(sd.modelData)
                        }
                    }
                }
            }
            Text {
                visible: ed.openClash !== null
                width: parent.width; wrapMode: Text.Wrap
                textFormat: Text.StyledText
                linkColor: Look.tone("warn").ink
                text: ed.openClash ? qsTr("%1 is %2 in Holidays. <a href=\"skip\">Skip that one?</a>")
                                     .arg(Cal.format(ed.openClash.start, "dddd d MMMM")).arg(ed.openClash.name) : ""
                color: Look.tone("warn").ink; font.family: ed.t.font; font.pixelSize: Theme.fs(11.5)
                onLinkActivated: ed.toggleSkip(ed.openClash.start)
                HoverHandler { cursorShape: parent.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
            }
        }

        ERow {
            icon: "bell"; label: qsTr("Remind me")
            Flow {
                width: parent.width
                spacing: 6
                Repeater {
                    model: ed.alarms
                    delegate: EChip {
                        required property var modelData
                        required property int index
                        icon: "bell"; label: ed.alarmLabel(modelData); closable: true
                        onCloseClicked: { const a = ed.alarms.slice(); a.splice(index, 1); ed.alarms = a }
                    }
                }
                EChip { id: addAlarm; icon: "plus"; label: qsTr("Add"); onClicked: ed.pickAlarm(addAlarm) }
            }
            Text { text: qsTr("As a Zirah notification, even when Calendar is closed."); color: ed.c.muted; font.family: ed.t.font; font.pixelSize: Theme.fs(11.5) }
        }

        ERow {
            icon: "people"; label: qsTr("People")
            Flow {
                width: parent.width
                spacing: 6
                Repeater {
                    model: ed.people
                    delegate: Rectangle {
                        id: pc
                        required property var modelData
                        required property int index
                        width: pcRow.implicitWidth + 18; height: 28
                        radius: Look.square ? 0 : 14
                        color: Theme.c.fieldBg; border.width: 1; border.color: Theme.c.fieldBorder
                        Row {
                            id: pcRow
                            x: 4; anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            Face { name: pc.modelData.name || pc.modelData.email; key: pc.modelData.email; photo: pc.modelData.hasPhoto ? pc.modelData.card : ""; size: 20; status: pc.modelData.status || "" }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: pc.modelData.name || pc.modelData.email; color: ed.c.text; font.family: ed.t.font; font.pixelSize: Theme.fs(12.5) }
                            PathIcon {
                                id: personRemove
                                anchors.verticalCenter: parent.verticalCenter; size: 10; lineWidth: 2.6; path: Look.icons.close; color: ed.c.muted
                                MouseArea { id: personRemoveMouse; anchors.fill: parent; anchors.margins: -5; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { const a = ed.people.slice(); a.splice(pc.index, 1); ed.people = a } }
                                HoverTip { target: personRemove; hovered: personRemoveMouse.containsMouse; text: qsTr("Remove") }
                                Accessible.role: Accessible.Button
                                Accessible.name: qsTr("Remove")
                            }
                        }
                    }
                }
                Field {
                    id: peopleField
                    width: 170; height: 28
                    placeholder: qsTr("Add people")
                    name: qsTr("Add people")
                    onEdited: {
                        const q = text.trim()
                        if (q.length < 1) { ed.found = []; return }
                        Pim.ask("complete", { text: q, limit: 6 }, function (r) { if (peopleField.text.trim() === q) ed.found = r.people || [] })
                    }
                    onAccepted: {
                        const q = text.trim()
                        if (ed.found.length) ed.addPerson(ed.found[0])
                        else if (/^[^@\s]+@[^@\s]+\.[^@\s]+$/.test(q)) ed.addPerson({ email: q, name: "" })
                    }
                }
            }
            // Matches from Contacts and people Mail wrote to
            Rectangle {
                visible: ed.found.length > 0 && peopleField.input.activeFocus
                width: Math.min(parent.width, 360); height: foundCol.implicitHeight + 8
                radius: Look.ir
                color: Look.sheetBg; border.width: 1; border.color: Look.cardBorder
                Column {
                    id: foundCol
                    x: 4; y: 4; width: parent.width - 8
                    Repeater {
                        model: ed.found
                        delegate: Rectangle {
                            required property var modelData
                            width: foundCol.width; height: 36; radius: Look.rowR
                            color: fArea.containsMouse ? Theme.c.hover : "transparent"
                            Face { x: 6; anchors.verticalCenter: parent.verticalCenter; name: modelData.name || modelData.email; key: modelData.email; size: 24 }
                            Column {
                                x: 38; anchors.verticalCenter: parent.verticalCenter
                                Text { text: modelData.name || modelData.email; color: ed.c.text; font.family: ed.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text { text: modelData.email + (modelData.source === "written" ? qsTr(" · you wrote to them") : modelData.book ? " · " + modelData.book : ""); color: ed.c.muted; font.family: ed.t.font; font.pixelSize: Theme.fs(11) }
                            }
                            MouseArea { id: fArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: ed.addPerson(modelData) }
                        }
                    }
                }
            }
            Text {
                visible: ed.people.length > 0 || peopleField.input.activeFocus
                text: qsTr("Found in Contacts as you type. Nothing is looked up online.")
                color: ed.c.muted; font.family: ed.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }

        ERow {
            icon: "pin"; label: qsTr("Where")
            Field {
                width: parent.width; height: 30
                text: ed.location
                placeholder: qsTr("A place, or a call’s link")
                name: qsTr("Where")
                onEdited: ed.location = text
            }
        }
        ERow {
            icon: "note"; label: qsTr("Notes")
            Rectangle {
                width: parent.width; height: 52
                radius: Theme.c.fieldRadius
                color: Theme.c.fieldBg; border.width: notesEdit.activeFocus ? 2 : 1
                border.color: notesEdit.activeFocus ? Theme.c.accent : Theme.c.fieldBorder
                clip: true
                TextEdit {
                    id: notesEdit
                    anchors.fill: parent; anchors.margins: 7
                    text: ed.notes
                    wrapMode: TextEdit.Wrap
                    color: Theme.c.fieldText; font.family: ed.t.font; font.pixelSize: Theme.fs(12.5)
                    selectByMouse: true
                    onTextChanged: if (activeFocus) ed.notes = text
                    SpellCheck { field: "calendar/notes"; place: qsTr("Calendar’s event notes"); app: "Calendar" }
                }
            }
        }

        // Your day around it
        ERow {
            visible: !ed.allDay
            icon: "calendar"; label: qsTr("Your day")
            Rectangle {
                id: dayStrip
                width: parent.width; height: 36
                radius: Look.ir
                color: Look.card; border.width: 1; border.color: Look.cardBorder
                clip: true
                readonly property double dayFrom: Cal.dayStart(ed.y, ed.m, ed.d) + Math.max(0, Math.min(ed.hm(ed.from)[0] - 3, 12)) * 3600
                readonly property double span: 11 * 3600
                function xOf(s) { return (s - dayFrom) / span * width }
                Repeater {
                    model: 11
                    delegate: Item {
                        required property int index
                        readonly property double s: dayStrip.dayFrom + index * 3600
                        x: dayStrip.xOf(s); height: dayStrip.height
                        Rectangle { width: 1; height: parent.height; color: Look.line }
                        Text { x: 3; anchors.bottom: parent.bottom; anchors.bottomMargin: 1; text: Cal.format(parent.s, "HH"); color: ed.c.muted; font.family: ed.t.font; font.pixelSize: Theme.fs(8.5) }
                    }
                }
                Repeater {
                    model: ed.dayList
                    delegate: Rectangle {
                        required property var modelData
                        readonly property var col: Look.ev(modelData.color, false)
                        x: Math.max(0, dayStrip.xOf(modelData.start)); y: 4
                        width: Math.max(8, dayStrip.xOf(modelData.end) - x - 1); height: 18
                        radius: Look.boxR; color: col.bg; border.width: 1; border.color: col.border
                        Text { x: 4; width: parent.width - 6; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: modelData.summary; color: parent.col.ink; font.family: ed.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.DemiBold }
                    }
                }
                Rectangle {
                    readonly property var col: Look.ev(ed.cal.color || "#2563EB", true)
                    x: Math.max(0, dayStrip.xOf(ed.startSecs)); y: 4
                    width: Math.max(8, dayStrip.xOf(ed.endSecs) - x - 1); height: 18
                    radius: Look.boxR; color: col && col.bg ? col.bg : "#2563EB"; border.width: 1; border.color: col && col.border ? col.border : "#1E40AF"
                    opacity: 0.92
                    Text { x: 4; width: parent.width - 6; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: ed.title || qsTr("This"); color: "#FFFFFF"; font.family: ed.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold }
                }
            }
            Text {
                readonly property var clash: ed.dayList.filter(o => o.start < ed.endSecs && o.end > ed.startSecs)
                width: parent.width; wrapMode: Text.Wrap
                text: clash.length ? qsTr("Overlaps %1 (%2).").arg(clash.map(o => o.summary).join(", ")).arg(clash[0].calendarName)
                                   : qsTr("Nothing else on %1 between %2 and %3.").arg(Cal.format(ed.startSecs, "dddd d MMMM")).arg(Cal.format(ed.startSecs, "HH:mm")).arg(Cal.format(ed.endSecs, "HH:mm"))
                color: clash.length ? Look.tone("warn").ink : ed.c.muted; font.family: ed.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }

        Item {
            width: parent.width; height: Math.max(32, footText.implicitHeight)
            Text {
                id: footText
                anchors.left: parent.left; anchors.right: buttons.left; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                wrapMode: Text.Wrap
                text: ed.footWords
                color: ed.c.muted; font.family: ed.t.font; font.pixelSize: Theme.fs(11); lineHeight: 1.15
            }
            Row {
                id: buttons
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                IconBtn { text: qsTr("Cancel"); onClicked: ed.close() }
                IconBtn { primary: true; text: ed.people.length && (ed.cal.accountKind === "microsoft" || ed.cal.accountKind === "google") ? qsTr("Save and send") : qsTr("Save"); onClicked: ed.trySave() }
            }
        }
    }

    function addPerson(p) {
        if (!p || !p.email) return
        if (people.some(x => x.email.toLowerCase() === p.email.toLowerCase())) return
        const a = people.slice()
        a.push({ email: p.email, name: p.name || "", card: p.uid || "", hasPhoto: false })
        people = a
        peopleField.text = ""
        found = []
    }
    function toggleSkip(secs) {
        const key = Cal.format(secs, "yyyy-MM-dd")
        const s = skip.filter(x => Cal.format(x, "yyyy-MM-dd") !== key)
        if (s.length === skip.length) s.push(Cal.dayStart(Cal.parts(secs).y, Cal.parts(secs).m, Cal.parts(secs).d))
        skip = s
    }

    // ---- menus ----
    property string menuFor: ""
    function pickCalendar(item) {
        if (!menu) return
        menuFor = "calendar"
        const p = item.mapToItem(null, 0, item.height + 4)
        menu.openAt(p.x, p.y, writable.map(c => ({ id: "cal:" + c.id, label: c.name + "  ·  " + (c.source === "local" ? qsTr("this computer") : c.email), checked: c.id === calendar })), false)
    }
    function pickRepeat(item) {
        if (!menu) return
        menuFor = "repeat"
        const p = item.mapToItem(null, 0, item.height + 4)
        menu.openAt(p.x, p.y, presets.map(x => ({ id: "rep:" + x.id, label: x.label, checked: x.rule === rule })), false)
    }
    function pickAlarm(item) {
        if (!menu) return
        menuFor = "alarm"
        const p = item.mapToItem(null, 0, item.height + 4)
        menu.openAt(p.x, p.y, [0, 5, 10, 15, 30, 60, 120, 1440, 2880, 10080].filter(x => alarms.indexOf(x) < 0).map(x => ({ id: "al:" + x, label: alarmLabel(x) })), false)
    }
    Connections {
        target: ed.menu
        enabled: ed.visible
        function onChosen(id) {
            if (id.startsWith("cal:")) ed.calendar = id.slice(4)
            else if (id.startsWith("rep:")) { const p = ed.presets.find(x => x.id === id.slice(4)); if (p) { ed.rule = p.rule; if (!p.rule) ed.until = ""; ed.skip = [] } }
            else if (id.startsWith("al:")) { const a = ed.alarms.slice(); a.push(parseInt(id.slice(3))); a.sort((x, y) => x - y); ed.alarms = a }
        }
    }

    // ---- a date, picked from a little month ----
    Rectangle {
        id: datePop
        property string purpose: "start"
        property double month: 0
        visible: false
        parent: ed
        z: 50
        width: 236; height: popCol.implicitHeight + 16
        radius: Look.ir
        color: Look.sheetBg; border.width: 1; border.color: Look.sheetBorder
        function openFor(item, why) {
            purpose = why
            const base = why === "until" && ed.until ? new Date(ed.until + "T12:00:00") : new Date(ed.y, ed.m - 1, ed.d)
            month = new Date(base.getFullYear(), base.getMonth(), 1).getTime() / 1000
            const p = item.mapToItem(ed, 0, item.height + 4)
            x = Math.min(p.x, ed.width - width - 8); y = p.y
            visible = true
        }
        MouseArea { anchors.fill: parent }
        Column {
            id: popCol
            x: 8; y: 8; width: parent.width - 16
            spacing: 4
            Item {
                width: parent.width; height: 22
                Text { anchors.verticalCenter: parent.verticalCenter; x: 4; text: Cal.format(datePop.month, "MMMM yyyy"); color: ed.c.text; font.family: ed.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Row {
                    anchors.right: parent.right
                    IconBtn { icon: "left"; tip: qsTr("Last month"); width: 24; height: 22; onClicked: { const d = new Date(datePop.month * 1000); datePop.month = new Date(d.getFullYear(), d.getMonth() - 1, 1).getTime() / 1000 } }
                    IconBtn { icon: "right"; tip: qsTr("Next month"); width: 24; height: 22; onClicked: { const d = new Date(datePop.month * 1000); datePop.month = new Date(d.getFullYear(), d.getMonth() + 1, 1).getTime() / 1000 } }
                }
            }
            Grid {
                columns: 7
                Repeater {
                    model: {
                        const f = new Date(datePop.month * 1000)
                        const back = (f.getDay() + 6) % 7
                        const out = []
                        for (let i = 0; i < 42; i++) { const d = new Date(f.getFullYear(), f.getMonth(), 1 - back + i); out.push({ y: d.getFullYear(), m: d.getMonth() + 1, d: d.getDate(), inMonth: d.getMonth() === f.getMonth() }) }
                        return out
                    }
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool on: datePop.purpose === "start" ? (modelData.y === ed.y && modelData.m === ed.m && modelData.d === ed.d)
                                                   : ed.until === modelData.y + "-" + ed.pad(modelData.m) + "-" + ed.pad(modelData.d)
                        width: 31; height: 26; radius: Look.boxR
                        color: on ? (Look.mono ? "#000000" : ed.t.accent) : (dArea.containsMouse ? Theme.c.hover : "transparent")
                        Text { anchors.centerIn: parent; text: Say.number(modelData.d); color: parent.on ? (Look.mono ? "#FFFFFF" : ed.t.onAccent) : ed.c.text; opacity: modelData.inMonth ? 1 : 0.45; font.family: ed.t.font; font.pixelSize: Theme.fs(11.5) }
                        MouseArea {
                            id: dArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (datePop.purpose === "start") { ed.yr = modelData.y; ed.mo = modelData.m; ed.dy = modelData.d }
                                else ed.until = modelData.y + "-" + ed.pad(modelData.m) + "-" + ed.pad(modelData.d)
                                datePop.visible = false
                            }
                        }
                    }
                }
            }
        }
    }
    // ---- a time zone, by its city ----
    Rectangle {
        id: zonePop
        visible: false
        parent: ed
        z: 50
        width: 300; height: 300
        radius: Look.ir
        color: Look.sheetBg; border.width: 1; border.color: Look.sheetBorder
        property var list: []
        function openFor(item) {
            const p = item.mapToItem(ed, 0, item.height + 4)
            x = Math.min(p.x, ed.width - width - 8); y = Math.min(p.y, ed.height - height - 8)
            zoneSearch.text = ""
            list = Cal.zones("")
            visible = true
            zoneSearch.input.forceActiveFocus()
        }
        MouseArea { anchors.fill: parent }
        Field {
            id: zoneSearch
            x: 8; y: 8; width: parent.width - 16; height: 28
            placeholder: qsTr("A city")
            onEdited: zonePop.list = Cal.zones(text)
        }
        ListView {
            id: zoneList
            x: 4; y: 42; width: parent.width - 8; height: parent.height - 46
            clip: true
            model: [{ id: "", name: qsTr("Here: %1").arg(Cal.localZoneName), offsetText: "" }].concat(zonePop.list)
            delegate: Rectangle {
                required property var modelData
                width: zoneList.width; height: 28; radius: Look.rowR
                color: zArea.containsMouse ? Theme.c.hover : "transparent"
                Text { x: 8; anchors.verticalCenter: parent.verticalCenter; text: modelData.name; color: ed.c.text; font.family: ed.t.font; font.pixelSize: Theme.fs(12.5) }
                Text { anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; text: modelData.offsetText + (modelData.region ? " · " + modelData.region : ""); color: ed.c.muted; font.family: ed.t.font; font.pixelSize: Theme.fs(11) }
                MouseArea {
                    id: zArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        // The same moment stays: its times are shown on the new zone's clock
                        const s = ed.startSecs, e = ed.endSecs
                        ed.zone = modelData.id === Cal.localZone ? "" : modelData.id
                        const a = Cal.partsIn(ed.zone, s), b = Cal.partsIn(ed.zone, e)
                        ed.y = a.y; ed.m = a.m; ed.d = a.d
                        ed.from = ed.pad(a.hh) + ":" + ed.pad(a.mm); ed.to = ed.pad(b.hh) + ":" + ed.pad(b.mm)
                        zonePop.visible = false
                    }
                }
            }
        }
    }
    onVisibleChanged: if (!visible) { datePop.visible = false; zonePop.visible = false; found = [] }
}
