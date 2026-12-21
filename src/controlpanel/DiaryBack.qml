import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "AiPaint.js" as AiPaint
import "DiaryLook.js" as Look

// Put it back (the board LockerRewind): a row of steel doors, one for each day
// its whole locker can go back to; what goes back and what stays; then the
// putting back itself, and what it found, on a sheet over the page.
Column {
    id: view
    property var owner
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tone: AiPaint.tones(t, c)
    readonly property real scale1: Math.max(1, Theme.textScale)
    readonly property bool wide: width / Theme.textScale > 600
    readonly property string key: owner ? owner.key : ""
    readonly property var d: Diary.ways
    readonly property bool loaded: d.key === key
    readonly property var app: loaded ? d : (Diary.week.apps || []).find((a) => a.key === key) || { key: key, name: "" }
    readonly property string name: app.name || ""
    readonly property var kept: loaded ? (d.ways || []).filter((w) => w.why !== "undo") : []
    readonly property var undone: loaded ? (d.ways || []).find((w) => w.why === "undo") || null : null
    readonly property string today: Diary.week.today || Look.isoOf(new Date())
    readonly property var shared: d.shared || []
    property string picked: ""           // a way's id
    readonly property var way: kept.find((w) => w.id === picked) || null
    readonly property var row: (Diary.week.apps || []).find((a) => a.key === key) || null
    onKeyChanged: load()
    Component.onCompleted: load()
    function load() { if (key !== "") Diary.lookBack(key) }
    onKeptChanged: choose()
    // The one asked for; before the last update when that's why they came; else the newest
    function choose() {
        if (kept.some((w) => w.id === picked)) return
        const asked = owner ? owner.parts[2] || "" : ""
        const w = kept.find((x) => x.id === asked) || kept.slice().reverse().find((x) => x.why === "update") || kept[kept.length - 1]
        picked = w ? w.id : ""
    }
    onPickedChanged: if (picked !== "") Diary.lookSince(key, picked)

    // The doors: the last days (as many as ways are kept for), a day without a
    // way as an empty place, two on a day both shown, and now at the end
    readonly property var doors: {
        const out = [], n = 6
        for (let i = n; i >= 0; --i) {
            const x = new Date(Look.dateOf(today).getTime() - i * 86400000), iso = Look.isoOf(x)
            const here = kept.filter((w) => w.day === iso)
            for (const w of here) out.push({ id: w.id, day: iso, plate: w.version || "", mode: "way", what: w.why === "update" ? (w.before ? qsTr("%1, before %2").arg(Look.clock(clockOf(w.at))).arg(w.before) : qsTr("%1, before its update").arg(Look.clock(clockOf(w.at)))) : i === 0 ? Look.clock(clockOf(w.at)) : qsTr("End of the day") })
            if (here.length === 0 && i > 0) {
                const used = row && (row.days || []).some((r) => r.day === iso && r.minutes > 0)
                out.push({ id: "", day: iso, plate: "", mode: "empty", what: used ? qsTr("None kept") : qsTr("Not used") })
            }
        }
        for (const w of kept) if (Look.daysAgo(w.day) > n) out.unshift({ id: w.id, day: w.day, plate: w.version || "", mode: "way", what: w.why === "update" && w.before ? qsTr("Before %1").arg(w.before) : qsTr("End of the day") })
        // (as many as fit on the page: the empty ones go first)
        while (out.length > 8 && out.some((x) => x.mode === "empty")) out.splice(out.findIndex((x) => x.mode === "empty"), 1)
        while (out.length > 8) out.shift()
        out.push({ id: "", day: today, plate: d.version || "", mode: "now", what: qsTr("As it is now") })
        return out
    }
    function clockOf(secs) { const x = new Date(secs * 1000); return x.getHours() * 3600 + x.getMinutes() * 60 }
    function dayWord(iso) { const n = Look.daysAgo(iso); return n === 0 ? qsTr("today") : n === 1 ? qsTr("yesterday") : n < 7 ? Say.date(Look.dateOf(iso), "dddd") : Say.date(Look.dateOf(iso), "d MMMM") }
    readonly property string wayDay: way ? dayWord(way.day) : ""
    readonly property string wayTime: way ? Say.digits(Look.clock(clockOf(way.at))) : ""
    readonly property string lastDay: Say.date(new Date(Date.now() + 7 * 86400000), "d MMMM")

    readonly property var goes: {
        if (!way) return []
        const out = [], older = way.version && d.version && way.version !== d.version
        if (older) out.push({ a: name + " " + d.version, b: qsTr("back to %1").arg(way.version), d: Look.icons.refresh })
        const flat = key.startsWith("flatpak:"), box = key.startsWith("box:")
        out.push({ a: way.apart > 0 ? (flat ? qsTr("%n of its files and settings", "", way.apart) : box ? qsTr("%n files in its box", "", way.apart) : qsTr("%n of its files and settings", "", way.apart)) : qsTr("Its settings"), b: qsTr("as they were then"), d: Look.icons.gear })
        out.push({ a: qsTr("Its own lists and files"), b: qsTr("what was added in it since goes too"), d: Look.icons.doc })
        if (shared.length > 0) out.push({ a: qsTr("The other apps in the same box"), b: shared.join(", "), d: Look.icons.win })
        return out
    }
    readonly property var since: Diary.since
    readonly property var stays: {
        const docs = (since.documents || []).map((x) => Diary.fileWords(x.path).name)
        const first = (row && Diary.day.key === key ? Diary.day.files || [] : []).map((f) => Diary.fileWords(f.path).name)
        const named = docs.length > 0 ? docs : first
        const stopped = (Diary.day.key === key ? Diary.day.sites || [] : []).find((s) => s.n <= s.stopped && s.why === "you")
        return [
            { a: qsTr("Your documents"), b: named.length === 0 ? qsTr("none of them are touched") : named.length === 1 ? named[0] : named.length === 2 ? qsTr("%1 and %2").arg(named[0]).arg(named[1]) : qsTr("%1, %2 and %n more", "", named.length - 2).arg(named[0]).arg(named[1]), d: Look.icons.folder },
            { a: qsTr("What you allowed and blocked"), b: stopped ? qsTr("%1 stays blocked").arg(stopped.host) : qsTr("as you chose"), d: Look.icons.shield },
            { a: qsTr("The diary"), b: qsTr("with a line saying you did this"), d: Look.icons.book }]
    }
    readonly property string sent: {
        const up = Number(since.up) || 0, sites = (since.sites || []).map((s) => s.host)
        if (!way || up <= 0) return ""
        const size = Diary.sizeWords(up)
        return sites.length === 1 ? qsTr("What it already sent to the internet can’t be taken back. Since %1: %2 to %3.").arg(wayDay).arg(size).arg(sites[0])
                                  : qsTr("What it already sent to the internet can’t be taken back. Since %1: %2 to %n sites.", "", sites.length).arg(wayDay).arg(size)
    }

    component Words: Text {
        textFormat: Text.PlainText
        color: view.c.text
        font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
        wrapMode: Text.Wrap
    }

    DiaryCrumbs {
        owner: view.owner
        deeper: true
        app: view.app
        title: view.name !== "" ? qsTr("Put %1 back").arg(view.name) : qsTr("Put it back")
        sub: view.shared.length > 0 ? qsTr("Its whole box, with every app in it, as it was on the day you pick") : qsTr("Its whole locker, as it was on the day you pick")
        PushButton { text: qsTr("Diary"); icon: Look.icons.book; onClicked: view.owner.open(view.key) }
    }

    // ---- the doors -----------------------------------------------------------------------------
    Card {
        width: parent.width
        visible: view.kept.length > 0
        Row {
            id: doorRow
            x: 16
            width: parent.width - 32
            topPadding: 18; bottomPadding: 14
            spacing: 10
            readonly property real each: (width - (view.doors.length - 1) * spacing) / view.doors.length
            Repeater {
                model: view.doors
                delegate: Column {
                    id: one
                    required property var modelData
                    readonly property bool on: modelData.id !== "" && modelData.id === view.picked
                    width: doorRow.each
                    spacing: 7
                    Item {
                        width: parent.width; height: 158
                        Rectangle {
                            visible: one.on || mouse.containsMouse
                            anchors.fill: door; anchors.margins: -5
                            radius: view.c.square ? 0 : 10
                            color: "transparent"
                            border.width: one.on ? 3 : 1.5
                            border.color: view.c.mono ? view.c.text : one.on ? view.c.accent : Paint.alpha(view.c.accent, 0.4)
                        }
                        DiaryDoor {
                            id: door
                            anchors.fill: parent; anchors.margins: 5
                            mode: one.modelData.mode === "empty" ? "empty" : one.modelData.mode === "now" || one.on ? "open" : "closed"
                            plate: one.modelData.plate
                            app: view.app
                        }
                        activeFocusOnTab: one.modelData.mode === "way"
                        Keys.onReturnPressed: view.picked = one.modelData.id
                        Keys.onSpacePressed: view.picked = one.modelData.id
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: doorDay.text + ", " + doorWhat.text + (one.modelData.plate ? ", " + one.modelData.plate : "")
                        Accessible.checked: one.on
                        Rectangle { visible: parent.activeFocus; anchors.fill: parent; anchors.margins: -4; radius: view.c.square ? 0 : 12; color: "transparent"; border.width: 2; border.color: view.c.accent }
                        MouseArea { id: mouse; anchors.fill: parent; enabled: one.modelData.mode === "way"; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: view.picked = one.modelData.id }
                    }
                    Column {
                        width: parent.width
                        spacing: 1
                        Words { id: doorDay; width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.NoWrap; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 9; text: one.modelData.mode === "now" ? qsTr("Now") : Say.date(Look.dateOf(one.modelData.day), "ddd d"); font.pixelSize: Theme.fs(13); font.weight: one.on ? Font.Bold : Font.Medium }
                        Words { id: doorWhat; width: parent.width; horizontalAlignment: Text.AlignHCenter; maximumLineCount: 3; elide: Text.ElideRight; text: Say.digits(one.modelData.what); color: view.c.muted; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
        }
    }

    // ---- what goes back, what stays --------------------------------------------------------------
    Grid {
        id: parts
        visible: view.way !== null
        width: parent.width
        columns: view.wide ? 2 : 1
        spacing: 12
        readonly property var info: ({ ink: view.c.mono ? view.c.text : view.c.accent, soft: view.c.mono ? view.c.bg : Paint.alpha(view.c.accent, 0.13) })
        DiaryPart { width: view.wide ? (parts.width - 12) / 2 : parts.width; mood: parts.info; rows: view.goes; title: view.way ? qsTr("Goes back to %1, %2").arg(view.wayDay).arg(view.wayTime) : "" }
        DiaryPart { width: view.wide ? (parts.width - 12) / 2 : parts.width; mood: view.tone.ok; rows: view.stays; title: qsTr("Stays as it is now") }
    }
    Rectangle {
        visible: view.sent !== ""
        width: parent.width; height: Math.max(40, sentText.implicitHeight + 18)
        radius: view.c.radius
        color: view.tone.warn.soft; border.width: 1; border.color: view.tone.warn.line
        PathIcon { id: sentIcon; x: 14; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2; path: Look.icons.warn; color: view.tone.warn.ink }
        Words { id: sentText; anchors.left: sentIcon.right; anchors.leftMargin: 10; anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; text: Say.digits(view.sent) }
    }
    Item {
        visible: view.way !== null
        width: parent.width; height: view.wide ? Math.max(34, footText.implicitHeight) : footText.implicitHeight + 44
        Words { id: footText; width: view.wide ? parent.width - footButtons.width - 16 : parent.width; y: view.wide ? (parent.height - height) / 2 : 0; color: view.c.muted; text: view.shared.length > 0 ? qsTr("Every app in the box closes first. You can undo this for 7 days.") : qsTr("%1 closes first. You can undo this for 7 days.").arg(view.name) }
        Row {
            id: footButtons
            anchors.right: parent.right; anchors.bottom: view.wide ? undefined : parent.bottom
            anchors.verticalCenter: view.wide ? parent.verticalCenter : undefined
            spacing: 8
            PushButton { text: qsTr("Cancel"); onClicked: if (view.owner.host) view.owner.host.back() }
            PushButton { primary: true; enabled: !sheet.going; text: view.way ? (Look.daysAgo(view.way.day) < 7 ? qsTr("Put it back to %1").arg(view.wayDay) : qsTr("Put it back to %1").arg(view.wayDay)) : ""; onClicked: Diary.putBack(view.key, view.name, view.picked, view.d.canSkip === true && !!view.way.version && view.way.version !== view.d.version) }
        }
    }

    // ---- nothing to go back to
    Card {
        visible: view.kept.length === 0
        width: parent.width
        Item {
            width: parent.width; height: emptyCol.implicitHeight + 60
            Column {
                id: emptyCol
                anchors.centerIn: parent
                width: parent.width - 60
                spacing: 12
                DiaryDoor { anchors.horizontalCenter: parent.horizontalCenter; width: 84; height: 120; small: true; mode: "empty" }
                Words { width: parent.width; horizontalAlignment: Text.AlignHCenter; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                        text: !view.loaded ? (view.d.failed !== undefined ? qsTr("No days to go back to") : qsTr("Looking…")) : view.d.tooBig === true ? qsTr("Its locker is too big to keep copies of") : qsTr("No days to go back to yet") }
                Words { visible: view.loaded; width: parent.width; horizontalAlignment: Text.AlignHCenter; color: view.c.muted
                        text: view.d.tooBig === true ? qsTr("All the ways back together may take at most 10 GB, and this one alone would need more.") : qsTr("One is kept for each day it’s used, soon after it closes, and one before each update.") }
            }
        }
    }

    // ---- set aside, to be taken back
    Rectangle {
        visible: view.undone !== null
        width: parent.width; height: Math.max(54, undoTexts.implicitHeight + 20)
        radius: view.c.radius; color: view.c.card; border.width: 1; border.color: view.c.cardBorder
        PathIcon { id: undoIcon; x: 16; anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 1.9; path: Look.icons.rewind; color: view.c.mono ? view.c.text : view.c.accent }
        Column {
            id: undoTexts
            anchors.left: undoIcon.right; anchors.leftMargin: 12; anchors.right: undoButton.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
            Words { width: parent.width; font.weight: Font.DemiBold; font.pixelSize: Theme.fs(13); text: view.undone ? qsTr("The locker from %1 is still here").arg(view.dayWord(view.undone.day)) : "" }
            Words { width: parent.width; color: view.c.muted; font.pixelSize: Theme.fs(12); text: view.undone ? qsTr("It was set aside when you put %1 back, and is kept until %2.").arg(view.name).arg(Say.date(new Date(view.undone.at * 1000 + 7 * 86400000), "d MMMM")) : "" }
        }
        PushButton { id: undoButton; anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; enabled: !sheet.going; text: qsTr("Undo"); onClicked: Diary.undo(view.key, view.name) }
    }

    DiarySheet { id: sheet; host: view.owner ? view.owner.host : null; app: view.app; way: view.way; now: view.d.version || "" }
    Connections {
        target: Diary
        function onWaysChanged() { if (Diary.picture === "going" || Diary.picture === "done") shot.start() }
    }
    Timer { id: shot; interval: 600; property bool did: false; onTriggered: if (!did && view.picked !== "") { did = true; Diary.putBack(view.key, view.name, view.picked, true) } }
}
