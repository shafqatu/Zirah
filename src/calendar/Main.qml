import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Pim
import Zirah.Calendar

// Zirah Calendar, as on the design's boards: the sidebar (the little month,
// every calendar by account) and the page (week, month, day or agenda),
// floating as panels on the theme's backdrop like USB Maker. Everything
// comes from Zirah's calendars and contacts service (Pim), which keeps the
// accounts in step and fires the reminders, so this window may be closed.
Window {
    id: win
    width: 1280; height: 820
    // (a small screen at 150 %, 1440 × 900: 960 × 566 between the top bar and the
    // bottom; under 1110 the sidebar floats over the page, so a week across two
    // years, "28 Dec 2026 – 3 Jan 2027", stays whole beside the views)
    minimumWidth: 860; minimumHeight: 540
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Calendar")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius

    // ---- where we are ----
    property string view: ["day", "week", "month", "agenda"].indexOf(Cal.settings.view) >= 0 ? Cal.settings.view : "week"
    property double now: Cal.demoNow || Math.floor(Date.now() / 1000)
    Timer { interval: 30000; repeat: true; running: !Cal.demoNow; onTriggered: win.now = Math.floor(Date.now() / 1000) }
    function midnight(s) { const d = new Date(s * 1000); return new Date(d.getFullYear(), d.getMonth(), d.getDate()).getTime() / 1000 }
    function addDays(s, n) { const d = new Date(s * 1000); return new Date(d.getFullYear(), d.getMonth(), d.getDate() + n).getTime() / 1000 }
    function monday(s) { const d = new Date(s * 1000); return new Date(d.getFullYear(), d.getMonth(), d.getDate() - (d.getDay() + 6) % 7).getTime() / 1000 }
    readonly property double todaySecs: midnight(now)
    property double anchor: midnight(Cal.demoNow || Date.now() / 1000)
    readonly property var range: {
        if (view === "day") return [anchor, addDays(anchor, 1)]
        if (view === "week") return [monday(anchor), addDays(monday(anchor), 7)]
        if (view === "month") {
            const d = new Date(anchor * 1000)
            const first = new Date(d.getFullYear(), d.getMonth(), 1).getTime() / 1000
            const s = monday(first)
            return [s, addDays(s, 42)]
        }
        return [Math.min(monday(todaySecs), monday(anchor)), addDays(anchor, 16)]
    }
    readonly property string rangeTitle: {
        const a = range[0], b = addDays(range[1], -1)
        if (view === "day") return Cal.format(anchor, "dddd d MMMM yyyy")
        if (view === "month") return Cal.format(anchor, "MMMM yyyy")
        if (view === "agenda") return anchor === todaySecs ? qsTr("From today") : qsTr("From %1").arg(Cal.format(anchor, "d MMMM"))
        const sameMonth = Cal.format(a, "MM yyyy") === Cal.format(b, "MM yyyy")
        return sameMonth ? Cal.format(a, "d") + " – " + Cal.format(b, "d MMMM yyyy")
             : Cal.format(a, "yyyy") === Cal.format(b, "yyyy") ? Cal.format(a, "d MMM") + " – " + Cal.format(b, "d MMM yyyy")
             : Cal.format(a, "d MMM yyyy") + " – " + Cal.format(b, "d MMM yyyy")
    }
    readonly property string sub: {
        if (view === "month") return qsTr("Weeks %1 – %2").arg(Cal.isoWeek(range[0] + 43200)).arg(Cal.isoWeek(range[1] - 43200))
        if (view === "agenda") return Cal.format(anchor, "dddd d MMMM") + qsTr(" onwards")
        return qsTr("Week %1").arg(Cal.isoWeek(anchor + 43200))
    }

    // Under 1110 wide the sidebar isn't beside the page: the Sidebar button in the
    // window's row floats it over the page (Control Panel's way); a pick, Esc or
    // a click outside puts it away
    readonly property bool narrow: width < 1110
    property bool sideOpen: false
    onNarrowChanged: sideOpen = false

    property var calendars: []
    // A sheet over the window: the commands wait for it (CommandList below)
    readonly property bool sheetOpen: editor.visible || scopeSheet.visible || importer.visible || nameSheet.visible || confirm.visible
    property var accounts: []
    property var occ: []
    property int stamp: 0
    property string selectedKey: ""
    property bool connected: Pim.connected

    function setView(v) { view = v; Cal.setSetting("view", v) }
    function step(n) {
        if (view === "day") anchor = addDays(anchor, n)
        else if (view === "week") anchor = addDays(anchor, 7 * n)
        else if (view === "agenda") anchor = Math.max(todaySecs, addDays(anchor, 7 * n))
        else { const d = new Date(anchor * 1000); anchor = new Date(d.getFullYear(), d.getMonth() + n, 1).getTime() / 1000 }
    }
    function goToday() { anchor = todaySecs }

    // ---- what the service says ----
    function reload() {
        const r = range
        Pim.ask("occurrences", { from: r[0], to: r[1] }, function (a) { if (a.occurrences) { win.occ = a.occurrences; win.stamp++ } })
    }
    function reloadCalendars() {
        Pim.ask("calendars", {}, function (a) { if (a.calendars) win.calendars = a.calendars })
        Pim.ask("accounts", {}, function (a) { if (a.accounts) win.accounts = a.accounts })
    }
    onRangeChanged: reload()
    Component.onCompleted: { reload(); reloadCalendars() }
    Timer { id: soon; interval: 120; onTriggered: { win.reload(); win.reloadCalendars() } }
    Connections {
        target: Pim
        function onChanged(what) {
            if (what === "events" || what === "connected" || what === "calendars" || what === "contacts") win.reload()
            if (what === "calendars" || what === "accounts" || what === "connected") soon.restart()
        }
    }

    // ---- the actions ----
    function showView(v) { if (["day", "week", "month", "agenda"].indexOf(v) >= 0) setView(v) }
    function showDate(text) {
        const p = String(text).split("-").map(x => parseInt(x))
        if (p.length === 3 && p[0] > 1900) anchor = new Date(p[0], p[1] - 1, p[2]).getTime() / 1000
    }
    function newEvent(arg) {
        // Asked from outside (Contacts' Invite, the shell) while an event is being written: keep that one
        if (editor.visible) { toast(qsTr("Finish or cancel the change first")); return }
        let start
        if (anchor === todaySecs) { const d = new Date(now * 1000); start = new Date(d.getFullYear(), d.getMonth(), d.getDate(), d.getHours() + 1).getTime() / 1000 }
        else start = anchor + 10 * 3600
        editor.openNew(start, "")
        // From Contacts' Invite: that person on the list already
        if (arg && String(arg).indexOf("@") > 0) editor.people = [{ email: String(arg), name: "" }]
    }
    function newAt(start, allDay) { editor.openNew(start, "", allDay) }
    function showEvent(key) {
        const p = String(key).split("|")
        if (p.length < 2) return
        Pim.ask("event", { calendar: p[0], uid: p[1], recurrenceId: parseFloat(p[2] || "0") }, function (r) {
            if (!r.event) { win.toast(r.error || qsTr("This event isn’t there any more.")); return }
            const d = r.event
            anchor = midnight(d.start)
            if (view === "agenda") setView("week")
            const o = { key: p[0] + "|" + p[1] + "|" + (p[2] || "0"), uid: p[1], calendar: p[0], recurrenceId: parseFloat(p[2] || "0"), start: d.start, end: d.end,
                        allDay: d.allDay, summary: d.summary, color: d.color, calendarName: d.calendarName, kind: "event", link: d.link, location: d.location,
                        readOnly: d.readOnly, recurring: d.recurring }
            openCard(o, Qt.rect(contentPanel.x + contentPanel.width / 2 - 200, contentPanel.y + 120, 10, 10))
        })
    }
    function importFile(path) { if (path) importer.openFile(path) }
    function bringForward() {
        if (!visible) visible = true
        if (visibility === Window.Minimized) showNormal()
        raise(); requestActivate()
    }
    function openCard(o, r) { selectedKey = o.key; card.show(o, r) }
    // r: where the event is in the window (mapToItem(null, ...), as the views give it),
    // made the card's own. (They differ in a window turned round for Urdu, Pashto
    // or Arabic: src/language)
    function openCardFrom(o, r) { openCard(o, card.mapFromItem(null, r.x, r.y, r.width, r.height)) }
    function join(link) { if (link) Cal.openLink(link) }

    function saveFromEditor(req, askScope) {
        const go = (scope) => {
            const r = Object.assign({}, req)
            r.scope = scope
            const target = r.moveFrom ? r.moveFrom : r.calendar
            const to = r.calendar
            r.calendar = target
            Pim.ask("saveEvent", r, function (a) {
                if (a.error) { win.toast(a.error); return }
                if (req.moveFrom) Pim.ask("moveEvent", { calendar: req.moveFrom, uid: req.uid, to: to }, function (m) { if (m.error) win.toast(m.error) })
                editor.close()
                const cal = calendars.find(c => c.id === to) || {}
                win.toast(req.uid ? qsTr("Saved.") : qsTr("Added to %1.").arg(cal.name || qsTr("your calendar")))
            })
        }
        if (!askScope) { go("all"); return }
        const o = editor.original
        const words = o.repeat && o.repeat.words ? o.repeat.words : qsTr("Repeats")
        const newTime = req.fields.start ? Cal.format(req.fields.start, "HH:mm") : Cal.format(o.start, "HH:mm")
        const what = req.timesChanged ? qsTr("You moved %1 on %2 from %3 to %4.").arg(o.summary).arg(Cal.format(o.start, "dddd d MMMM")).arg(Cal.format(o.start, "HH:mm")).arg(newTime)
                                      : qsTr("You changed %1 on %2.").arg(o.summary).arg(Cal.format(o.start, "dddd d MMMM"))
        scopeSheet.ask("change", what, {
            before: words + qsTr(" at %1").arg(Cal.format(o.repeat ? o.repeat.seriesStart || o.start : o.start, "HH:mm")),
            after: qsTr("Until %1 at %2, then %3 at %4").arg(Cal.format(addDays(midnight(o.start), -1), "ddd d MMM")).arg(Cal.format(o.start, "HH:mm")).arg(words.charAt(0).toLowerCase() + words.slice(1)).arg(newTime),
            rule: o.repeat ? o.repeat.rule : "",
            scope: "one",
            note: o.attendees && o.attendees.length ? (o.organizer && o.myEmail && o.organizer.email && o.organizer.email.toLowerCase() === o.myEmail.toLowerCase()
                                                        ? qsTr("You made %1, so the %2 people invited get the change from %3.").arg(o.summary).arg(o.attendees.length).arg(o.accountKind === "microsoft" ? "Microsoft 365" : o.accountKind === "google" ? "Google" : qsTr("your account"))
                                                        : qsTr("Someone else made %1: your change stays in your calendar, and the organizer’s next update may put it back.").arg(o.summary)) : ""
        }, go)
    }
    function removeEvent(o, d) {
        const go = (scope) => Pim.ask("deleteEvent", { calendar: o.calendar, uid: o.uid, recurrenceId: o.recurrenceId || 0, scope: scope }, function (a) {
            if (a.error) { win.toast(a.error); return }
            card.hide()
            win.toast(scope === "one" ? qsTr("That time of “%1” was deleted.").arg(o.summary) : qsTr("“%1” was deleted.").arg(o.summary))
        })
        if (d.recurring) {
            scopeSheet.ask("delete", qsTr("%1 on %2, %3.").arg(o.summary).arg(Cal.format(o.start, "dddd d MMMM")).arg(Cal.format(o.start, "HH:mm")),
                           { scope: "one", note: d.accountKind && d.accountKind !== "local" ? qsTr("It goes from %1 too.").arg(String(d.accountWords).split(" · ").pop()) : "" }, go)
            return
        }
        confirm.ask(qsTr("Delete “%1”?").arg(o.summary),
                    (d.accountKind && d.accountKind !== "local" ? qsTr("It goes from %1 too, and from your other devices.").arg(String(d.accountWords).split(" · ").pop()) : qsTr("It’s only on this computer.")),
                    qsTr("Delete"), () => go("all"), { cancel: qsTr("Cancel") })
    }

    // ---- the sidebar's calendar menu, second zones, export ----
    property var menuCal: null
    property string menuKind: ""
    function calendarMenu(c, x, y) {
        menuCal = c; menuKind = "cal"
        const list = [{ id: "only", label: qsTr("Show only this one") }, { id: "all", label: qsTr("Show all calendars") }, { separator: true }]
        if (!c.readOnly || c.source === "local") list.push({ id: "colours", swatches: ["#2563EB", "#7C3AED", "#DB2777", "#DC2626", "#D97706", "#16A34A", "#0891B2", "#64748B"].map(h => ({ key: h, color: h, label: h, on: h.toLowerCase() === String(c.color).toLowerCase() })) })
        if (c.source === "holidays") list.push({ id: "country", label: qsTr("Country…") })
        if (c.source !== "holidays" && c.source !== "birthdays") list.push({ id: "export", label: qsTr("Export calendar…") })
        list.push({ id: "newcal", label: qsTr("New calendar on this computer…") })
        if (c.source === "local") list.push({ id: "rename", label: qsTr("Rename…") }, { id: "delete", label: qsTr("Delete calendar…"), danger: true })
        if (c.source === "dav" || c.source === "graph" || c.source === "webcal") list.push({ separator: true }, { id: "accounts", label: qsTr("Accounts…") })
        menu.openAt(x, y, list, false)
    }
    // The second time zones on offer: the zone menu's and View › Time Zones' ("" = only this one)
    function zoneChoices() {
        const favs = ["America/New_York", "America/Los_Angeles", "Europe/Berlin", "Asia/Kolkata", "Asia/Tokyo", "Australia/Sydney", "UTC"]
        const cur = Cal.settings.secondZone || ""
        if (cur && favs.indexOf(cur) < 0) favs.unshift(cur)
        const list = [{ zone: "", label: qsTr("Only %1").arg(Cal.localZoneName), checked: !cur }]
        for (const z of favs) if (z !== Cal.localZone) list.push({ zone: z, label: qsTr("Also %1").arg(Cal.cityOf(z)), checked: cur === z })
        return list
    }
    function zoneMenu() {
        menuKind = "zone"
        const choices = zoneChoices()
        const list = []
        choices.forEach((z, i) => {
            list.push({ id: "zone:" + z.zone, label: z.label, checked: z.checked })
            if (i === 0) list.push({ separator: true })
        })
        const p = toolbar.mapToItem(menu, toolbar.width - 420, toolbar.height)
        menu.openAt(p.x, p.y, list, false)
    }
    Connections {
        target: menu
        enabled: !editor.visible
        function onChosen(id) {
            const c = win.menuCal
            if (win.menuKind === "zone" && id.startsWith("zone:")) { Cal.setSetting("secondZone", id.slice(5)); return }
            if (win.menuKind === "country" && id.startsWith("cc:")) { Pim.ask("setHolidays", { country: id.slice(3) }); return }
            win.calendarAct(id, c)
        }
    }
    // A calendar's command (its right-click menu, or the Calendar menu with the calendar picked there)
    function calendarAct(id, c) {
        if (id === "newcal") { nameSheet.ask(qsTr("New calendar on this computer"), "", (name) => Pim.ask("newCalendar", { name: name }, (r) => win.toast(r.error || qsTr("“%1” is ready.").arg(name)))); return }
        if (id === "all") { for (const x of win.calendars) if (!x.enabled) Pim.ask("setCalendar", { calendar: x.id, enabled: true }); return }
        if (!c) return
        if (id === "only") for (const x of win.calendars) Pim.ask("setCalendar", { calendar: x.id, enabled: x.id === c.id })
        else if (id.startsWith("colours:")) Pim.ask("setCalendar", { calendar: c.id, color: id.slice(8) })
        else if (id === "export") Cal.chooseFile("export:" + c.id, qsTr("Export %1").arg(c.name), true, c.name + ".ics")
        else if (id === "rename") nameSheet.ask(qsTr("Rename “%1”").arg(c.name), c.name, (name) => Pim.ask("setCalendar", { calendar: c.id, name: name }))
        else if (id === "delete") confirm.ask(qsTr("Delete “%1”?").arg(c.name), qsTr("Its %1 go with it. It’s only on this computer, so nothing else changes.").arg(Look.plural(c.count, qsTr("1 event"), qsTr("%1 events"))),
                                              qsTr("Delete"), () => Pim.ask("deleteCalendar", { calendar: c.id }, (r) => { if (r.error) win.toast(r.error) }), { cancel: qsTr("Cancel") })
        else if (id === "accounts") Cal.openAccounts()
        else if (id === "country") {
            Pim.ask("countries", {}, function (r) {
                win.menuKind = "country"
                const p = sidePanel.mapToItem(menu, 40, sidePanel.height - 340)
                menu.openAt(p.x, p.y, (r.countries || []).map(x => ({ id: "cc:" + x.code, label: x.name, checked: c.url === x.code || c.description === x.name })), false)
            })
        }
    }
    Connections {
        target: Cal
        function onFileChosen(purpose, path) {
            if (purpose === "import") win.importFile(path)
            else if (purpose.startsWith("export:")) {
                const id = purpose.slice(7)
                Pim.ask("export", { calendars: [id] }, function (r) {
                    if (r.error) { win.toast(r.error); return }
                    const problem = Pim.writeText(path, r.text)
                    win.toast(problem || qsTr("%1 saved: %2.").arg(path.split("/").pop()).arg(Look.plural(r.count, qsTr("1 event"), qsTr("%1 events"))))
                })
            }
        }
    }

    // ---- search ----
    property var results: []
    property string searchFor: ""
    function search(text) {
        searchFor = text.trim()
        if (searchFor.length < 2) { results = []; return }
        const q = searchFor
        Pim.ask("search", { text: q }, function (r) { if (win.searchFor === q) win.results = r.results || [] })
    }

    // Messages at the bottom
    property string message: ""
    function toast(text) { if (!text) return; message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }

    // A button's tip: its command's name and keys (HoverTip asks, only while it shows)
    function tipOf(id) { return commands.tipOf(id) }
    // ---- commands: one list (src/ui/CommandList.qml) for the menu button, F10,
    // the top bar's card and the check; every key and button runs run(id) ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Calendar")
        helpAbout: "app:org.zirah.Calendar"
        spelling: true     // Edit › Next Misspelt Word, Check Spelling Here (SpellCheck.qml)
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go"),
                { id: "calendar", title: qsTr("Calendar"), icon: Look.icons.calendar }, { id: "event", title: qsTr("Event"), icon: Look.icons.clock },
                commands.stdMenu("tools")]
        entries: () => {
            const cals = win.calendars
            const open = card.visible && !!card.o
            const changeable = open && card.isEvent && !card.o.readOnly && !card.loading && !card.d.error
            const noEvent = qsTr("Open an event first")
            const fixed = qsTr("This event can’t be changed here")
            // one entry per calendar, in a submenu ("…": it asks something first)
            const each = (prefix, list, ask) => list.map(x => ({ id: prefix + cals.indexOf(x), label: ask ? qsTr("%1…").arg(x.name) : x.name }))
            const exportable = cals.filter(c => c.source !== "holidays" && c.source !== "birthdays")
            const colourable = cals.filter(c => !c.readOnly || c.source === "local")
            const local = cals.filter(c => c.source === "local")
            const holidays = cals.find(c => c.source === "holidays")
            const dayOrWeek = win.view === "day" || win.view === "week"
            const earlier = { day: qsTr("Previous Day"), month: qsTr("Previous Month") }[win.view] || qsTr("Previous Week")
            const later = { day: qsTr("Next Day"), month: qsTr("Next Month") }[win.view] || qsTr("Next Week")
            const zones = win.zoneChoices().map((z, i) => ({ id: "zone:" + i, label: z.label, checked: z.checked }))
            const list = [
                { id: "newEvent", menu: "file", label: qsTr("New Event…"), shortcut: "Ctrl+N", words: qsTr("add meeting appointment") },
                { id: "newCalendar", menu: "file", label: qsTr("New Calendar on This Computer…"), words: qsTr("add") },
                { separator: true, menu: "file" },
                { id: "import", menu: "file", label: qsTr("Import…"), shortcut: "Ctrl+I", words: qsTr("ics add events from a file") },
                { id: "export", menu: "file", label: qsTr("Export Calendar"), submenu: each("export:", exportable, true),
                  enabled: exportable.length > 0, reason: qsTr("Make or sync a calendar first"), words: qsTr("ics save") },

                { id: "editEvent", menu: "edit", label: qsTr("Edit Event…"), enabled: changeable, reason: open ? fixed : noEvent, words: qsTr("change") },
                { id: "deleteEvent", menu: "edit", label: qsTr("Delete Event…"), enabled: changeable, reason: open ? fixed : noEvent, words: qsTr("remove") },
                { separator: true, menu: "edit" },
                commands.std("find", { label: qsTr("Search Events") }),

                { id: "day", menu: "view", label: qsTr("Day"), shortcut: "Ctrl+1", checked: win.view === "day" },
                { id: "week", menu: "view", label: qsTr("Week"), shortcut: "Ctrl+2", checked: win.view === "week" },
                { id: "month", menu: "view", label: qsTr("Month"), shortcut: "Ctrl+3", checked: win.view === "month" },
                { id: "agenda", menu: "view", label: qsTr("Agenda"), shortcut: "Ctrl+4", checked: win.view === "agenda", words: qsTr("list") },
                { separator: true, menu: "view" },
                { id: "zones", menu: "view", label: qsTr("Time Zones"), submenu: zones, enabled: dayOrWeek, reason: qsTr("Switch to Day or Week"),
                  words: qsTr("second zone another time zone") },
                { separator: true, menu: "view" },
                { id: "showAll", menu: "view", label: qsTr("Show All Calendars"), enabled: cals.some(c => !c.enabled), reason: qsTr("All calendars are shown") },
                { id: "showOnly", menu: "view", label: qsTr("Show Only"), submenu: each("only:", cals, false), enabled: cals.length > 0,
                  reason: qsTr("No calendars yet"), words: qsTr("hide others") },

                { id: "sidebar", menu: "view", label: qsTr("Sidebar"), checked: !win.narrow || win.sideOpen, enabled: win.narrow,
                  reason: qsTr("Shown beside the page") },
                { separator: true, menu: "view" },
                { id: "today", menu: "go", label: qsTr("Today"), shortcut: "Ctrl+T", words: qsTr("now") },
                { id: "back", menu: "go", label: earlier, shortcut: "Ctrl+Left", words: qsTr("back earlier") },
                { id: "forward", menu: "go", label: later, shortcut: "Ctrl+Right", words: qsTr("forward later") },

                { id: "colour", menu: "calendar", label: qsTr("Colour"), submenu: each("colour:", colourable, true), enabled: colourable.length > 0,
                  reason: qsTr("These calendars’ colours come from their accounts"), words: qsTr("color") },
                { id: "country", menu: "calendar", label: qsTr("Holidays Country…"), enabled: !!holidays, reason: qsTr("No holidays calendar") },
                { separator: true, menu: "calendar" },
                { id: "rename", menu: "calendar", label: qsTr("Rename"), submenu: each("rename:", local, true), enabled: local.length > 0,
                  reason: qsTr("Only calendars on this computer") },
                { id: "deleteCalendar", menu: "calendar", label: qsTr("Delete Calendar"), submenu: each("deleteCal:", local, true), enabled: local.length > 0,
                  reason: qsTr("Only calendars on this computer"), words: qsTr("remove") },

                { id: "joinCall", menu: "event", label: qsTr("Join Call"), enabled: open && !!card.o.link,
                  reason: open ? qsTr("This event has no call link") : noEvent, words: qsTr("video meeting teams zoom") },
                { id: "openInContacts", menu: "event", label: qsTr("Open in Contacts"), enabled: open && card.o.kind === "birthday",
                  reason: open ? qsTr("Only for birthdays") : noEvent },

                { id: "accounts", menu: "tools", label: qsTr("Accounts…"), words: qsTr("google microsoft sync caldav") }
            ]
            // Under a sheet (the event editor, an import, a question) the menus and keys wait
            // for it: Ctrl+N would start a new event over the one being written
            return win.sheetOpen ? list.map(e => e.separator ? e : Object.assign({}, e, { enabled: false, reason: qsTr("Close the open sheet first") })) : list
        }
        onTriggered: (id) => win.run(id)
    }
    function run(id) {
        const o = card.o, d = card.d
        switch (id) {
        case "newEvent": newEvent(""); break
        case "newCalendar": calendarAct("newcal", null); break
        case "import": Cal.chooseFile("import", qsTr("Add events from a file")); break
        case "editEvent": card.hide(); editor.openEdit(o, d); break
        case "deleteEvent": removeEvent(o, d); break
        case "find": toolbar.focusSearch(); break
        case "day": case "week": case "month": case "agenda": setView(id); break
        case "zones": zoneMenu(); break
        case "showAll": calendarAct("all", null); break
        case "today": goToday(); break
        case "back": step(-1); break
        case "forward": step(1); break
        case "country": { const c = calendars.find(x => x.source === "holidays"); if (c) { menuCal = c; menuKind = "cal"; calendarAct("country", c) } } break
        case "joinCall": join(o.link); card.hide(); break
        case "openInContacts": Cal.openContact(o.person); card.hide(); break
        case "accounts": Cal.openAccounts(); break
        case "sidebar": sideOpen = narrow && !sideOpen; break
        default: {
            const [kind, n] = id.split(":")
            const c = calendars[Number(n)]
            if (kind === "zone") { const z = zoneChoices()[Number(n)]; if (z) Cal.setSetting("secondZone", z.zone); break }
            if (!c) break
            if (kind === "export") calendarAct("export", c)
            else if (kind === "only") calendarAct("only", c)
            else if (kind === "rename") calendarAct("rename", c)
            else if (kind === "deleteCal") calendarAct("delete", c)
            else if (kind === "colour") {
                // its own menu, where the swatches are, beside the calendars
                const p = sidePanel.mapToItem(menu, 60, sidePanel.height / 2)
                calendarMenu(c, p.x, p.y)
            }
        }
        }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+N"; onActivated: commands.run("newEvent") }
    Shortcut { sequence: "Ctrl+I"; onActivated: commands.run("import") }
    Shortcut { sequence: "Ctrl+F"; onActivated: commands.run("find") }
    Shortcut { sequence: "Ctrl+T"; onActivated: commands.run("today") }
    Shortcut { sequences: ["Ctrl+Left", "PgUp"]; onActivated: commands.run("back") }
    Shortcut { sequences: ["Ctrl+Right", "PgDown"]; onActivated: commands.run("forward") }
    Shortcut { sequence: "Ctrl+1"; onActivated: commands.run("day") }
    Shortcut { sequence: "Ctrl+2"; onActivated: commands.run("week") }
    Shortcut { sequence: "Ctrl+3"; onActivated: commands.run("month") }
    Shortcut { sequence: "Ctrl+4"; onActivated: commands.run("agenda") }

    Item {
        id: frame
        anchors.fill: parent
        focus: true
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
            commands: commands
            leading: [
                SideButton {
                    visible: win.narrow
                    ink: titleBar.ink
                    checked: win.sideOpen
                    commands: commands
                    onClicked: win.run("sidebar")
                }
            ]
        }

        Panel {
            id: sidePanel
            kind: "side"
            visible: !win.narrow || win.sideOpen
            z: win.narrow ? 61 : 0
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 240
            height: frame.height - y - frame.gap
            Sidebar {
                anchors.fill: parent
                calendars: win.calendars
                accounts: win.accounts
                anchorSecs: win.anchor
                todaySecs: win.todaySecs
                bandFrom: win.view === "month" || win.view === "agenda" ? 0 : win.range[0]
                bandTo: win.view === "month" || win.view === "agenda" ? 0 : win.range[1]
                stamp: win.stamp
                onNewEvent: { win.sideOpen = false; win.run("newEvent") }
                onPickedDay: (s) => { win.sideOpen = false; win.anchor = s; if (win.view === "month" || win.view === "agenda") win.setView("day") }
                onPickedWeek: (s) => { win.sideOpen = false; win.anchor = s; win.setView("week") }
                onCalendarMenu: (c, x, y) => { const p = menu.mapFromItem(null, x, y); win.calendarMenu(c, p.x, p.y) }
            }
        }

        SideShade { panel: sidePanel; shown: win.narrow && win.sideOpen; onDismissed: win.sideOpen = false }

        Panel {
            id: contentPanel
            anchors.left: win.narrow ? parent.left : sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height

            Toolbar {
                id: toolbar
                width: parent.width
                title: win.rangeTitle
                sub: win.sub
                view: win.view
                zone: Cal.settings.secondZone || ""
                commands: commands
                onStep: (n) => win.run(n < 0 ? "back" : "forward")
                onToday: win.run("today")
                onPickView: (v) => win.run(v)
                onZoneClicked: win.run("zones")
                onSearched: (t) => win.search(t)
            }
            Item {
                id: page
                anchors.top: toolbar.bottom; anchors.bottom: parent.bottom
                width: parent.width
                clip: true
                Loader {
                    anchors.fill: parent
                    sourceComponent: win.view === "month" ? monthView : win.view === "agenda" ? agendaView : weekView
                }
                Component {
                    id: weekView
                    WeekView {
                        days: win.view === "day" ? 1 : 7
                        from: win.range[0]
                        occ: win.occ
                        now: win.now
                        zone: Cal.settings.secondZone || ""
                        selectedKey: win.selectedKey
                        onOpenEvent: (o, r) => win.openCardFrom(o, r)
                        onNewAt: (s) => win.newAt(s, false)
                        onPickDay: (s) => { win.anchor = s; win.setView("day") }
                    }
                }
                Component {
                    id: monthView
                    MonthView {
                        anchorSecs: win.anchor
                        occ: win.occ
                        now: win.now
                        selectedKey: win.selectedKey
                        onOpenEvent: (o, r) => win.openCardFrom(o, r)
                        onPickDay: (s) => { win.anchor = s; win.setView("day") }
                        onNewOn: (s) => win.newAt(s + 10 * 3600, false)
                    }
                }
                Component {
                    id: agendaView
                    AgendaView {
                        from: win.anchor
                        occ: win.occ
                        now: win.now
                        selectedKey: win.selectedKey
                        onOpenEvent: (o, r) => win.openCardFrom(o, r)
                        onJoin: (l) => win.join(l)
                    }
                }
                // Not connected to the service yet
                Rectangle {
                    visible: !win.connected
                    anchors.horizontalCenter: parent.horizontalCenter; anchors.top: parent.top; anchors.topMargin: 12
                    width: waitText.implicitWidth + 28; height: 30; radius: Look.pillR
                    color: Look.tone("warn").soft; border.width: 1; border.color: Look.tone("warn").line
                    Text { id: waitText; anchors.centerIn: parent; text: qsTr("Waiting for Zirah’s calendar service…"); color: Look.tone("warn").ink; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
            // Search results, under the search field
            Rectangle {
                visible: win.searchFor.length >= 2
                anchors.right: parent.right; anchors.rightMargin: 14
                y: toolbar.height - 6
                z: 30
                width: 360; height: Math.min(380, resCol.implicitHeight + 12)
                radius: Look.ir
                color: Look.sheetBg; border.width: 1; border.color: Look.sheetBorder
                clip: true
                Column {
                    id: resCol
                    x: 6; y: 6; width: parent.width - 12
                    Text {
                        visible: win.results.length === 0
                        padding: 8
                        text: qsTr("No events with “%1”.").arg(win.searchFor)
                        color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Repeater {
                        model: win.results.slice(0, 10)
                        delegate: Rectangle {
                            required property var modelData
                            width: resCol.width; height: 40; radius: Look.rowR
                            color: rArea.containsMouse ? Theme.c.hover : "transparent"
                            Rectangle { x: 8; anchors.verticalCenter: parent.verticalCenter; width: 10; height: 10; radius: Look.square ? 0 : 3; color: Look.dot(modelData.color) }
                            Column {
                                x: 28; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 36
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.summary; color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text { width: parent.width; elide: Text.ElideRight; text: Cal.format(modelData.start, modelData.allDay ? "ddd d MMM yyyy" : "ddd d MMM yyyy, HH:mm") + (modelData.recurring ? qsTr(" · repeats") : "") + (modelData.location ? " · " + modelData.location : ""); color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11) }
                            }
                            MouseArea {
                                id: rArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: { win.searchFor = ""; win.results = []; win.showEvent(modelData.calendar + "|" + modelData.uid + "|0") }
                            }
                        }
                    }
                }
            }
        }

        EventCard {
            id: card
            z: 40
            onClosed: win.selectedKey = ""
            commands: commands
            onCommand: (id) => win.run(id)
        }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 60
            anchors.horizontalCenter: contentPanel.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 30
            width: Math.min(messageText.implicitWidth + 32, contentPanel.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, contentPanel.width - 72)
                wrapMode: Text.Wrap
                text: win.message
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            MouseArea { anchors.fill: parent; onClicked: win.message = "" }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: win.message
        }

        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }

        EditorSheet { id: editor; anchors.fill: parent; z: 70; menu: menu; calendars: win.calendars; onSave: (req, ask) => win.saveFromEditor(req, ask) }
        ScopeSheet { id: scopeSheet; anchors.fill: parent; z: 75 }
        ImportSheet { id: importer; anchors.fill: parent; z: 72; calendars: win.calendars; onDone: (w) => win.toast(w) }
        // A name for a calendar on this computer
        Sheet {
            id: nameSheet
            anchors.fill: parent; z: 76
            cardWidth: 420
            cardHeight: nameCol.implicitHeight + 36
            property string heading: ""
            property var onName: null
            function ask(h, current, f) { heading = h; nameField.text = current; onName = f; open(); nameField.input.forceActiveFocus() }
            function accept() { const n = nameField.text.trim(); if (!n) return; const f = onName; close(); if (f) f(n) }
            Column {
                id: nameCol
                width: parent.width
                spacing: 12
                Text { text: nameSheet.heading; color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                Field { id: nameField; width: parent.width; height: 32; placeholder: qsTr("Name"); onAccepted: nameSheet.accept() }
                Row {
                    anchors.right: parent.right; spacing: 8
                    IconBtn { text: qsTr("Cancel"); onClicked: nameSheet.close() }
                    IconBtn { primary: true; text: qsTr("Save"); onClicked: nameSheet.accept() }
                }
            }
        }
        ContextMenu { id: menu; z: 90 }
        ConfirmDialog { id: confirm; z: 80 }
    }

    // ---- pictures of each state (zirah-calendar --demo WHAT) ----
    function find(text) { return occ.find(o => o.summary === text) || null }
    function demo(what) {
        const [kind, a] = String(what).split(":")
        if (kind === "week" || kind === "month" || kind === "day" || kind === "agenda") { setView(kind); if (a) showDate(a); return }
        if (kind === "zones") { Cal.setSetting("secondZone", a || "America/New_York"); setView("week"); return }
        if (kind === "event" || kind === "editor" || kind === "repeating") setView("week")
        demoTimer.what = kind
        demoTimer.arg = a || ""
        demoTimer.start()
    }
    Timer {
        id: demoTimer
        property string what: ""
        property string arg: ""
        interval: 500
        onTriggered: {
            if (what === "event") {
                const o = win.find(arg || "Zirah review with Sam") || win.occ.find(x => x.kind === "event")
                if (o) win.openCard(o, Qt.rect(contentPanel.x + contentPanel.width * 0.62, contentPanel.y + 260, 120, 40))
            } else if (what === "editor") {
                const fri = win.addDays(win.monday(win.todaySecs), 11)
                editor.openNew(fri + 10 * 3600, "m1alex:work")
                editor.title = "Zirah review with Sam"
                editor.location = "Room 2 · meet.example.com/fx-review"
                editor.rule = "FREQ=WEEKLY;INTERVAL=2;BYDAY=FR"
                editor.until = Cal.format(win.addDays(fri, 70), "yyyy-MM-dd")
                editor.alarms = [15, 1440]
                editor.people = [{ email: "sam@northwind.example", name: "Sam Lee" }, { email: "priya@northwind.example", name: "Priya Shah" }]
            } else if (what === "repeating") {
                const o = win.find("Standup")
                if (!o) return
                Pim.ask("event", { calendar: o.calendar, uid: o.uid, recurrenceId: o.recurrenceId }, function (r) {
                    editor.openEdit(o, r.event)
                    editor.from = "09:15"; editor.to = "09:30"
                    editor.trySave()
                })
            } else if (what === "import") {
                const mon = win.monday(win.todaySecs)
                const ev = (uid, title, start, days) => "BEGIN:VEVENT\r\nUID:" + uid + "@oakfield.example\r\nDTSTAMP:20261120T090000Z\r\nDTSTART;VALUE=DATE:" + Cal.format(start, "yyyyMMdd")
                    + "\r\nDTEND;VALUE=DATE:" + Cal.format(win.addDays(start, days || 1), "yyyyMMdd") + "\r\nSUMMARY:" + title + "\r\nEND:VEVENT\r\n"
                const y = new Date(win.todaySecs * 1000).getFullYear() + 1
                const text = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Oakfield Primary//Term dates//EN\r\nX-WR-CALNAME:Oakfield term dates\r\nX-ORIGINAL-URL:https://oakfield.example/term-dates.ics\r\n"
                    + ev("t1", "Staff training day: no school", new Date(y, 0, 4).getTime() / 1000)
                    + ev("t2", "Spring term starts", new Date(y, 0, 5).getTime() / 1000)
                    + ev("t3", "Half term", new Date(y, 1, 15).getTime() / 1000, 5)
                    + ev("t4", "Parents’ evening", new Date(y, 2, 3).getTime() / 1000)
                    + ev("t5", "Easter holidays", new Date(y, 2, 29).getTime() / 1000, 12)
                    + ev("t6", "Summer term starts", new Date(y, 3, 12).getTime() / 1000)
                    + ev("t7", "Christmas Day", new Date(y - 1, 11, 25).getTime() / 1000)
                    + ev("t8", "Half term", new Date(y, 4, 31).getTime() / 1000, 5)
                    + ev("t9", "Sports day", new Date(y, 5, 25).getTime() / 1000)
                    + "END:VCALENDAR\r\n"
                importer.target = "n1alex:family"
                importer.path = "/home/alex/Downloads/oakfield-term-dates.ics"
                importer.openText(text, "/home/alex/Downloads/oakfield-term-dates.ics")
            }
        }
    }
}
