import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "AiPaint.js" as AiPaint
import "DiaryLook.js" as Look

// One app's diary (the board LockerDiary, "One app"): the last seven days as
// a row to pick from, the picked day as five ribbons over its hours, and the
// same day in words. Apps of a Linux box go online together, so what the box
// reached is shown with each, and says so.
Column {
    id: view
    property var owner
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tone: AiPaint.tones(t, c)
    readonly property bool wide: width / Theme.textScale > 560
    readonly property string key: owner ? owner.key : ""
    readonly property string date: owner && /^\d{4}-\d\d-\d\d$/.test(owner.parts[1] || "") ? owner.parts[1] : today
    readonly property string today: Diary.week.today || Look.isoOf(new Date())
    readonly property var row: (Diary.week.apps || []).find((a) => a.key === key) || null
    readonly property var d: Diary.day
    readonly property var app: d.key === key ? d : row || { key: key, name: "" }
    readonly property bool loaded: d.key === key && d.day === date
    property bool everyLine: false
    onKeyChanged: ask()
    onDateChanged: { everyLine = false; ask() }
    function ask() { if (key !== "") Diary.look(key, date === today ? "" : date) }
    function pick(day) { if (owner.host) owner.host.open("security/diary/" + key + (day === today ? "" : "/" + day)) }
    readonly property string sinceWords: app.since ? Say.date(Look.dateOf(app.since), Look.daysAgo(app.since) > 300 ? "d MMMM yyyy" : "d MMMM") : ""
    readonly property int ago: Look.daysAgo(date)
    readonly property string dayTitle: ago === 0 ? qsTr("Today") : ago === 1 ? qsTr("Yesterday") : ago < 7 && ago > 0 ? Say.date(Look.dateOf(date), "dddd") : Say.date(Look.dateOf(date), "dddd d MMMM")

    component Words: Text {
        textFormat: Text.PlainText       // names of files and sites, which anyone may have made up
        color: view.c.text
        font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
        wrapMode: Text.Wrap
    }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: view.c.divider }

    DiaryCrumbs {
        owner: view.owner
        deeper: true
        app: view.app
        title: view.app.name || ""
        sub: view.app.kind === "windows" ? (view.sinceWords !== "" ? qsTr("Windows app, in a locker of its own since %1").arg(view.sinceWords) : qsTr("Windows app, in a locker of its own"))
           : view.app.kind === "flatpak" ? (view.sinceWords !== "" ? qsTr("From Zirah Store, in a locker of its own since %1").arg(view.sinceWords) : qsTr("From Zirah Store, in a locker of its own"))
           : view.app.kind === "box" && view.key.split(":").length < 3 ? qsTr("What was done in the box itself. Each app in it has a diary of its own.")
           : view.app.kind === "box" ? (view.sinceWords !== "" ? qsTr("In a %1 since %2").arg(Look.boxName(view.app.system)).arg(view.sinceWords) : qsTr("In a %1").arg(Look.boxName(view.app.system))) : ""
        PushButton { visible: view.app.here !== false; text: qsTr("What it may use…"); onClicked: view.owner.mayUse(view.key) }
        PushButton { primary: true; visible: view.app.here !== false; text: qsTr("Put it back…"); onClicked: view.owner.open(view.key, "back") }
    }

    // ---- the week ------------------------------------------------------------------------
    Row {
        id: week
        width: parent.width
        spacing: 8
        readonly property var days: view.row ? view.row.days : (Diary.week.days || []).map((x) => ({ day: x, minutes: 0 }))
        Repeater {
            model: week.days
            delegate: Rectangle {
                id: cell
                required property var modelData
                readonly property bool on: modelData.day === view.date
                readonly property int m: modelData.minutes || 0
                width: (week.width - 6 * week.spacing) / 7
                height: Math.max(76, used.y + used.implicitHeight + 8)   // (Urdu's lines are taller)
                radius: view.c.radius
                color: on ? (view.c.mono ? view.c.bg : Paint.alpha(view.c.accent, Paint.isDark(view.c) ? 0.22 : 0.1)) : cellMouse.containsMouse ? Paint.mix(view.c.card, view.c.accent, 0.06) : view.c.card
                border.width: on ? (view.c.mono ? 2.5 : 1.5) : 1
                border.color: on ? (view.c.mono ? view.c.text : view.c.accent) : view.c.cardBorder
                activeFocusOnTab: true
                Keys.onReturnPressed: view.pick(modelData.day)
                Keys.onSpacePressed: view.pick(modelData.day)
                Accessible.role: Accessible.RadioButton
                Accessible.name: name.text + ", " + used.text
                Accessible.checked: on
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 8 + 26 - height
                    width: 12
                    height: cell.m > 0 ? Math.max(4, Math.min(26, cell.m * 0.2)) : 2
                    radius: view.c.square ? 0 : 3
                    color: view.c.mono ? (cell.m > 0 ? view.c.text : view.c.bg) : cell.on ? view.c.accent : Paint.alpha(view.c.accent, cell.m > 0 ? 0.4 : 0.2)
                    border.width: view.c.mono ? 1 : 0; border.color: view.c.text
                }
                Words { id: name; anchors.horizontalCenter: parent.horizontalCenter; y: 38; text: Say.date(Look.dateOf(cell.modelData.day), "ddd d"); font.weight: cell.on ? Font.Bold : Font.Medium; wrapMode: Text.NoWrap }
                Words { id: used; width: parent.width - 4; x: 2; y: name.y + name.height + 1; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.NoWrap; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 8
                        text: cell.m > 0 ? Say.digits(Look.minutes(cell.m)) : qsTr("not used"); color: view.c.muted; font.pixelSize: Theme.fs(11) }
                MouseArea { id: cellMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: view.pick(cell.modelData.day) }
                Rectangle { visible: cell.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: cell.radius + 3; color: "transparent"; border.width: 2; border.color: view.c.accent }
            }
        }
    }

    // ---- the day as ribbons ------------------------------------------------------------------
    readonly property var lanes: {
        const x = loaded ? d : {}
        const kind = (k) => Look.kind(k, t, c)
        const sum = (a) => (a || []).reduce((n, s) => n + s[1] - s[0], 0)
        const sites = x.sites || [], own = sites.filter((s) => s.n > s.stopped), no = sites.filter((s) => s.stopped > 0)
        const mic = sum(x.mic), cam = sum(x.camera), files = (x.files || []).length + (x.moreFiles || 0)
        const dots = []
        for (const s of sites) for (const at of s.at || []) dots.push({ from: at, stopped: s.n <= s.stopped })
        const marks = []
        for (const f of x.files || []) { marks.push({ from: f.first }); if (f.last - f.first > 600) marks.push({ from: f.last }) }
        const asked = (x.passwords || []).length
        return [
            { label: qsTr("Open", "a diary row: the times the app was open"), k: kind("open"), marks: (x.open || []).map((s) => ({ from: s[0], to: s[1] })), sum: x.minutes > 0 ? Look.minutes(x.minutes) : qsTr("not opened") },
            { label: qsTr("Your files"), k: kind("file"), marks: marks.slice(0, 400), sum: files > 0 ? Look.files(files) : qsTr("none") },
            { label: qsTr("The internet"), k: kind("net"), marks: dots.slice(0, 400),
              sum: own.length === 0 && no.length === 0 ? qsTr("none") : no.length === 0 ? Look.sites(own.length) : own.length === 0 ? qsTr("%1 stopped").arg(no.length) : qsTr("%1, %2 stopped").arg(Look.sites(own.length)).arg(no.length) },
            { label: qsTr("Camera, microphone"), k: kind("mic"), marks: (x.mic || []).concat(x.camera || []).map((s) => ({ from: s[0], to: s[1] })), sum: mic + cam > 0 ? Look.spent(mic + cam) : qsTr("not used") },
            { label: qsTr("Your password"), k: kind("key"), marks: (x.passwords || []).map((p) => ({ from: p.at })), sum: asked === 0 ? qsTr("not asked") : asked === 1 ? qsTr("asked once") : qsTr("asked %n times", "", asked) }]
    }
    // 8:00 to 20:00, and further when it did something earlier or later
    readonly property var range: {
        let a = 8, b = 20
        for (const l of lanes) for (const m of l.marks) { a = Math.min(a, Math.floor(m.from / 7200) * 2); b = Math.max(b, Math.ceil((m.to || m.from) / 7200) * 2) }
        return { from: a * 3600, to: Math.max(a + 2, b) * 3600 }
    }
    function place(s) { return Math.max(0, Math.min(1, (s - range.from) / (range.to - range.from))) }
    readonly property var notUsed: {
        if (!loaded) return []
        const out = []
        if ((d.camera || []).length === 0) out.push(qsTr("the camera"))
        if ((d.mic || []).length === 0) out.push(qsTr("the microphone"))
        const dirs = [["Documents", qsTr("Documents")], ["Pictures", qsTr("Pictures")], ["Downloads", qsTr("Downloads")]]
        for (const x of dirs) if (!(d.files || []).some((f) => f.path.indexOf("/" + x[0] + "/") > 0)) out.push(x[1])
        return out
    }

    Card {
        width: parent.width
        Item {
            width: parent.width; height: Math.max(dayName.implicitHeight, notText.implicitHeight) + 22
            Words { id: dayName; x: 16; y: 12; text: view.dayTitle; font.pixelSize: Theme.fs(14); font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
            Words {
                id: notText
                visible: view.loaded && view.d.minutes > 0 && view.notUsed.length > 0 && view.notUsed.length < 5
                anchors.left: dayName.right; anchors.leftMargin: 18
                anchors.right: parent.right; anchors.rightMargin: 16
                anchors.baseline: lineCount < 2 ? dayName.baseline : undefined
                y: lineCount < 2 ? 0 : 12
                horizontalAlignment: Text.AlignRight
                text: view.ago === 0 ? qsTr("Not today: %1").arg(view.notUsed.join(", ")) : qsTr("Not that day: %1").arg(view.notUsed.join(", "))
                color: view.c.muted; font.pixelSize: Theme.fs(12)
            }
        }
        Repeater {
            model: view.lanes
            delegate: Item {
                id: lane
                required property var modelData
                required property int index
                width: parent.width; height: Math.max(26, laneName.implicitHeight + 8)
                Accessible.role: Accessible.StaticText
                Accessible.name: modelData.label + ": " + modelData.sum
                PathIcon { id: laneIcon; x: 16; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: lane.modelData.k.d; color: lane.modelData.k.ink }
                Words { id: laneName; anchors.left: laneIcon.right; anchors.leftMargin: 8; width: ribbon.x - x - 6; anchors.verticalCenter: parent.verticalCenter; text: lane.modelData.label; font.pixelSize: Theme.fs(12) }
                Item {
                    id: ribbon
                    x: 16 + Math.round((view.wide ? 158 : 116) * Math.max(1, Theme.textScale * 0.94))
                    width: lane.width - x - 16 - Math.round((view.wide ? 108 : 78) * Math.max(1, Theme.textScale * 0.94)) - 10
                    height: parent.height
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.c.divider }
                    // The hours, lightly; and now
                    Repeater {
                        model: lane.modelData.marks
                        delegate: Rectangle {
                            required property var modelData
                            readonly property real from: view.place(modelData.from) * ribbon.width
                            readonly property bool spanned: modelData.to !== undefined
                            width: spanned ? Math.max(12, view.place(modelData.to) * ribbon.width - from) : 12
                            height: 12
                            x: Math.max(0, Math.min(ribbon.width - width, spanned ? from : from - 6)); y: (ribbon.height - 12) / 2
                            radius: view.c.square ? 0 : 6
                            color: modelData.stopped ? (view.c.mono ? view.c.bg : view.tone.warn.soft) : lane.modelData.k.fill
                            border.width: modelData.stopped ? 2 : 0
                            border.color: view.tone.warn.ink
                        }
                    }
                    Rectangle {
                        visible: view.ago === 0 && x > 0 && x < ribbon.width
                        readonly property real s: { view.d; const n = new Date(); return n.getHours() * 3600 + n.getMinutes() * 60 }
                        x: view.place(s) * ribbon.width
                        width: 1; height: parent.height
                        color: view.c.mono ? view.c.text : Paint.alpha(view.c.text, 0.45)
                    }
                }
                Words { anchors.left: ribbon.right; anchors.leftMargin: 10; width: lane.width - x - 12; anchors.verticalCenter: parent.verticalCenter; maximumLineCount: 2; elide: Text.ElideRight; text: Say.digits(lane.modelData.sum); color: view.c.muted; font.pixelSize: Theme.fs(12) }
            }
        }
        Item {
            width: parent.width; height: hourRow.height + 12
            Item {
                id: hourRow
                x: 16 + Math.round((view.wide ? 158 : 116) * Math.max(1, Theme.textScale * 0.94))
                y: 4
                width: parent.width - x - 16 - Math.round((view.wide ? 108 : 78) * Math.max(1, Theme.textScale * 0.94)) - 10
                height: Theme.fs(11) * 1.5
                Repeater {
                    model: { const out = []; const step = view.range.to - view.range.from > 16 * 3600 || !view.wide ? 14400 : 7200; for (let s = view.range.from; s <= view.range.to; s += step) out.push(s); return out }
                    delegate: Words { required property real modelData; x: Math.max(-4, Math.min(hourRow.width - width + 6, view.place(modelData) * hourRow.width - width / 2)); wrapMode: Text.NoWrap; text: Say.digits(Look.clock(modelData)); color: view.c.muted; font.pixelSize: Theme.fs(11) }
                }
            }
        }
    }

    // ---- the day in words ------------------------------------------------------------------------
    readonly property var words: {
        if (!loaded) return []
        const out = [], day = (iso) => { const n = Look.daysAgo(iso); return n === 0 ? qsTr("today") : n === 1 ? qsTr("yesterday") : n < 7 ? Say.date(Look.dateOf(iso), "dddd") : Say.date(Look.dateOf(iso), "d MMMM") }
        for (const f of d.files || []) {
            const w = Diary.fileWords(f.path)
            out.push({ at: f.last, k: "file", text: f.changed ? qsTr("Changed %1").arg(w.name) : qsTr("Opened %1").arg(w.name), sub: w.where, link: f.changed ? f.path : "" })
        }
        for (const s of d.sites || []) {
            const at = (s.at || [0])[0] || 0
            const box = s.box ? qsTr("all of its box’s apps together") : ""
            if (s.n > s.stopped) out.push({ at: at, k: "net", text: qsTr("Reached %1").arg(s.host), sub: [Diary.sizeWords(s.bytes), box].filter((x) => x !== "").join(", ") })
            else out.push({ at: at, k: "net", text: qsTr("Tried to reach %1").arg(s.host), tag: qsTr("Stopped"), tone: "warn",
                            sub: (s.why || "").startsWith("list:") ? qsTr("It’s on Zirah’s list of sites to keep away from") : s.why === "you" ? qsTr("You blocked it")
                                 : s.why === "lend" ? (Lend.active ? qsTr("Only the sites %1 ticked for %2", "a lending to a child: the owner; the child").arg(Lend.ownerFirst).arg(Lend.name) : qsTr("Only the sites ticked while it was lent"))
                                 : s.why === "noanswer" || s.why === "quiet" ? qsTr("You hadn’t said it may") : qsTr("The app firewall stopped it") })
        }
        for (const m of d.mic || []) out.push({ at: m[0], k: "mic", text: qsTr("Used the microphone for %1").arg(Look.spent(Math.max(1, m[1] - m[0]))), sub: qsTr("The top bar’s light was on") })
        for (const m of d.camera || []) out.push({ at: m[0], k: "camera", text: qsTr("Used the camera for %1").arg(Look.spent(Math.max(1, m[1] - m[0]))), sub: qsTr("The top bar’s light was on") })
        for (const p of d.passwords || []) out.push({ at: p.at, k: "key", text: qsTr("Asked for your password"), sub: p.words || "", tag: p.said ? qsTr("You gave it") : qsTr("You said no"), tone: p.said ? "none" : "ok" })
        for (const x of d.crashes || []) out.push({ at: x.at !== undefined ? x.at : x, k: "open", text: qsTr("Closed by itself"), sub: "", tag: qsTr("It stopped"), tone: "warn" })
        for (const u of d.updates || []) out.push({ at: u.at, k: "update", text: u.from && u.to ? qsTr("Updated from %1 to %2").arg(u.from).arg(u.to) : qsTr("Updated"), sub: "" })
        for (const u of d.putBack || []) out.push({ at: u.at, k: "back", text: u.undo ? qsTr("You undid putting it back") : u.to ? qsTr("You put it back to %1").arg(day(u.to)) : qsTr("You put it back"), sub: "" })
        out.sort((a, b) => b.at - a.at)
        return out
    }
    readonly property int few: 12
    Card {
        width: parent.width
        Repeater {
            model: view.everyLine ? view.words : view.words.slice(0, view.few)
            delegate: Item {
                id: line
                required property var modelData
                required property int index
                readonly property var k: modelData.k === "update" ? { d: Look.icons.up, ink: view.tone.none.ink, soft: view.tone.none.soft } : modelData.k === "back" ? { d: Look.icons.rewind, ink: view.tone.none.ink, soft: view.tone.none.soft } : Look.kind(modelData.k, view.t, view.c)
                readonly property var mood: view.tone[modelData.tone || "none"]
                width: parent.width; height: Math.max(44, lineTexts.implicitHeight + 14)
                Line { visible: line.index > 0 }
                Words { id: time; x: 16; width: Theme.fs(38); anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight; wrapMode: Text.NoWrap; text: Say.digits(Look.clock(line.modelData.at)); color: view.c.muted; font.pixelSize: Theme.fs(12) }
                Rectangle {
                    id: lineIcon
                    anchors.left: time.right; anchors.leftMargin: 12; anchors.verticalCenter: parent.verticalCenter
                    width: 24; height: 24; radius: view.c.square ? 0 : 6
                    color: line.k.soft; border.width: view.c.mono ? 1 : 0; border.color: view.c.text
                    PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.1; path: line.k.d; color: line.k.ink }
                }
                Column {
                    id: lineTexts
                    anchors.left: lineIcon.right; anchors.leftMargin: 12
                    anchors.right: tag.left; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Words { width: parent.width; text: Say.digits(line.modelData.text); font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Words { visible: text !== ""; width: parent.width; text: line.modelData.sub; color: view.c.muted; font.pixelSize: Theme.fs(12) }
                }
                Item {
                    id: tag
                    anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                    width: (line.modelData.tag || "") !== "" ? tagPill.width : line.modelData.link ? link.implicitWidth : 0; height: 22
                    Rectangle {
                        id: tagPill
                        visible: (line.modelData.tag || "") !== ""
                        width: tagText.implicitWidth + 16; height: 22; radius: view.c.square ? 0 : 11
                        color: line.mood.soft; border.width: view.c.mono ? 1 : 0; border.color: view.c.text
                        Words { id: tagText; anchors.centerIn: parent; wrapMode: Text.NoWrap; text: line.modelData.tag || ""; color: line.mood.ink; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    }
                    Words {
                        id: link
                        visible: !!line.modelData.link
                        anchors.verticalCenter: parent.verticalCenter
                        wrapMode: Text.NoWrap
                        text: qsTr("See the one before")
                        color: view.c.mono ? view.c.text : view.c.square && !Paint.isDark(view.c) ? Paint.mix(view.c.accent, "#0F172A", 0.4) : view.c.accent
                        font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        font.underline: view.c.mono || linkMouse.containsMouse || activeFocus
                        activeFocusOnTab: visible
                        Keys.onReturnPressed: Diary.openOlder(line.modelData.link)
                        Accessible.role: Accessible.Button; Accessible.name: text
                        MouseArea { id: linkMouse; anchors.fill: parent; anchors.margins: -5; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Diary.openOlder(line.modelData.link) }
                    }
                }
            }
        }
        Item {
            visible: view.words.length === 0
            width: parent.width; height: 64
            Words {
                anchors.centerIn: parent; width: parent.width - 48; horizontalAlignment: Text.AlignHCenter; color: view.c.muted
                text: Diary.silent ? qsTr("The diary doesn’t answer right now.") : !view.loaded ? qsTr("Looking…") : view.d.minutes > 0 ? qsTr("It opened none of your files and reached no sites.") : qsTr("It wasn’t used that day.")
            }
        }
        Item {
            visible: view.words.length > view.few || (view.loaded && view.d.moreFiles > 0)
            width: parent.width; height: Math.max(36, moreText.implicitHeight + 14)
            Line {}
            Words {
                id: moreText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.width - 32)
                text: view.words.length > view.few ? (view.everyLine ? qsTr("Show fewer") : qsTr("Show all %n", "", view.words.length)) : qsTr("And %n more files, which aren’t named", "", view.d.moreFiles || 0)
                color: view.words.length > view.few ? (view.c.mono ? view.c.text : view.c.accent) : view.c.muted
                font.weight: view.words.length > view.few ? Font.DemiBold : Font.Normal
                MouseArea { enabled: view.words.length > view.few; anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: view.everyLine = !view.everyLine }
            }
        }
    }
    Words { width: parent.width; color: view.c.muted; font.pixelSize: Theme.fs(12); text: qsTr("Kept on this computer, for your account only.") }
}
