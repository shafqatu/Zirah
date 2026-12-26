import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel

// Restore a file (the canvas board "System: printers, updates, backup and
// privacy", the dialog over Backup): slide along every backup, older on the
// left and today on the right, then pick files in that backup. The one
// chosen shows as it was, and files not like today's are marked. Restoring
// never overwrites: an old file comes back beside today's, the backup's date
// in its name. Search finds a file by name in the chosen backup.
//
// Drawn in the theme's pop-up colours, like the other dialogs; it sits in
// the window's frame below the menus, the pickers and the confirmations,
// which it uses.
Item {
    id: dlg
    property var host
    parent: host ? host.picker.parent : null
    anchors.fill: parent
    z: 80
    visible: false

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    // Glass and the night themes draw dialogs dark
    readonly property bool darkPop: Qt.color(t.popSolid).hslLightness < 0.5
    readonly property color selFill: mono ? "transparent" : darkPop ? Qt.rgba(1, 1, 1, 0.18) : Qt.alpha(t.accent, 0.1)
    readonly property color boxOn: mono ? "#000000" : darkPop ? "#FFFFFF" : t.accent
    readonly property color tickInk: darkPop && !mono ? "#0F172A" : "#FFFFFF"
    readonly property color link: mono ? t.text : darkPop ? "#93C5FD" : t.accent
    readonly property color tickColor: mono ? "#000000" : darkPop ? Qt.rgba(1, 1, 1, 0.7) : "#94A3B8"
    readonly property color axisColor: mono ? "#000000" : darkPop ? Qt.rgba(1, 1, 1, 0.3) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.18)
    readonly property color paneFill: darkPop ? Qt.rgba(1, 1, 1, 0.05) : mono ? "#FFFFFF" : classic ? Qt.rgba(0, 0, 0, 0.05) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.03)

    // ---- what's chosen ----
    readonly property var snaps: Backup.snapshots
    property string pickId: ""
    readonly property int pick: { const id = pickId; return snaps.findIndex((s) => s.id === id) }
    readonly property var snap: pick >= 0 ? snaps[pick] : null
    property string folderRel: ""            // the folder shown, relative to home
    property var checked: ({})               // rel → entry
    property var current: null               // the entry shown as it was
    property string pendingSelect: ""        // choose this one once its folder is listed (a search result)
    property string message: ""              // what restoring did
    property bool messageBad: false
    property string shownFolder: ""
    property double openedAt: Date.now()
    readonly property bool searching: Backup.findText !== ""
    readonly property var rows: searching ? Backup.found : Backup.entries
    readonly property var chosen: Object.keys(checked).map((k) => checked[k])

    function open() {
        message = ""
        checked = ({})
        current = null
        folderRel = ""
        pendingSelect = ""
        searchField.text = ""
        openedAt = Date.now()
        Backup.clearFind()
        Backup.clearPreview()
        if (!snaps.length) Backup.loadSnapshots()
        const newest = snaps.length ? snaps[snaps.length - 1].id : ""
        visible = true
        // A new pick lists by itself (onPickIdChanged)
        if (newest === pickId) browseNow()
        else pickId = newest
        card.forceActiveFocus()
    }
    function close() {
        visible = false
        browseSoon.stop()
        findSoon.stop()
        Backup.endBrowsing()
    }
    function browseNow() {
        if (!snap) return
        Backup.browse(snap.id, folderRel)
        if (searching) Backup.find(snap.id, Backup.findText)
    }
    function step(d) {
        if (!snaps.length) return
        const i = Math.max(0, Math.min(snaps.length - 1, (pick < 0 ? snaps.length - 1 : pick) + d))
        pickId = snaps[i].id
    }
    function navigate(rel) {
        current = null
        checked = ({})
        message = ""
        // The folder first: relink waits for its listing
        folderRel = rel
        if (searching) {
            searchField.text = ""
            Backup.clearFind()
        }
        Backup.clearPreview()
        if (snap) Backup.browse(snap.id, rel)
    }
    function choose(e, adding) {
        message = ""
        if (adding) toggle(e)
        else {
            const m = {}
            m[e.rel] = e
            checked = m
        }
        current = e
        if (snap) Backup.showPreview(snap.id, e)
    }
    function toggle(e) {
        message = ""
        const m = Object.assign({}, checked)
        if (m[e.rel] !== undefined) delete m[e.rel]
        else m[e.rel] = e
        checked = m
    }
    function openEntry(e) {
        if (e.dir) navigate(e.rel)
        else if (searching) {
            // A result: show it in its folder, chosen
            pendingSelect = e.rel
            navigate(e.folder)
        }
    }
    // After a listing (another backup, or a found file's folder): keep the
    // chosen file chosen, as it was in this backup
    function relink() {
        if (Backup.listing || Backup.finding || !snap) return
        // Another folder's listing (the one we're leaving)
        if (!searching && Backup.browseRel !== folderRel) return
        const want = pendingSelect !== "" ? pendingSelect : (current ? current.rel : "")
        if (want === "") return
        const all = rows
        const i = all.findIndex((x) => x.rel === want)
        const wasChecked = pendingSelect !== "" || (current !== null && checked[current.rel] !== undefined)
        pendingSelect = ""
        if (i >= 0) {
            const e = all[i]
            current = e
            if (wasChecked) {
                const m = {}
                m[e.rel] = e
                checked = m
            }
            Backup.showPreview(snap.id, e)
            list.positionViewAtIndex(i, ListView.Contain)
        } else {
            current = null
            Backup.clearPreview()
        }
    }
    // Up and Down in the list: the next one is the one chosen
    function move(d) {
        const all = rows
        if (!all.length) return
        const at = current ? all.findIndex((x) => x.rel === current.rel) : -1
        const i = Math.max(0, Math.min(all.length - 1, at < 0 ? (d > 0 ? 0 : all.length - 1) : at + d))
        choose(all[i], false)
        list.positionViewAtIndex(i, ListView.Contain)
    }
    function restoreHere() { if (snap && chosen.length) Backup.restore(snap.id, chosen, "") }
    function restoreToFolder() {
        if (!snap || !chosen.length || !host) return
        const id = snap.id, items = chosen
        host.picker.open(qsTr("Restore to"), Backup.restoreFolders(), "", (folder) => Backup.restore(id, items, folder))
    }
    function runFind() {
        const words = searchField.text.trim()
        current = null
        checked = ({})
        Backup.clearPreview()
        if (words === "") Backup.clearFind()
        else if (snap && words.length >= 2) Backup.find(snap.id, words)
    }

    // ---- words for times ----
    function dayStart(ms) { const d = new Date(ms); d.setHours(0, 0, 0, 0); return d.getTime() }
    function clock(ms) { return new Date(ms).toLocaleTimeString(Qt.locale(), "HH:mm") }
    // "Friday 27 November", "Today, 19:02"
    function describe(ms, withTime) {
        const today0 = dayStart(Date.now())
        if (ms >= today0) return qsTr("Today, %1").arg(clock(ms))
        if (ms >= today0 - 86400000) return qsTr("Yesterday, %1").arg(clock(ms))
        const d = new Date(ms)
        const day = d.toLocaleDateString(Qt.locale(), d.getFullYear() === new Date().getFullYear() ? "dddd d MMMM" : "dddd d MMMM yyyy")
        return withTime ? qsTr("%1, %2").arg(day).arg(clock(ms)) : day
    }
    // "As it was on Friday 27 November", "As it was today at 19:02"
    function asItWas(ms, withTime) {
        const today0 = dayStart(Date.now())
        if (ms >= today0) return qsTr("As it was today at %1").arg(clock(ms))
        if (ms >= today0 - 86400000) return qsTr("As it was yesterday at %1").arg(clock(ms))
        return qsTr("As it was on %1").arg(describe(ms, withTime))
    }
    // "26 Nov 16:40"
    function shortWhen(ms) {
        const d = new Date(ms)
        return d.toLocaleDateString(Qt.locale(), d.getFullYear() === new Date().getFullYear() ? "d MMM" : "d MMM yyyy") + " " + clock(ms)
    }
    // Several backups that day: say the time too
    readonly property bool pickNeedsTime: {
        if (!snap) return false
        const day = dayStart(snap.time)
        const before = pick > 0 && dayStart(snaps[pick - 1].time) === day
        const after = pick < snaps.length - 1 && dayStart(snaps[pick + 1].time) === day
        return before || after
    }

    // ---- the timeline's scale ----
    // Time runs left to right, but not evenly: weekly backups (older than a
    // month) get the first part, daily ones the middle, today's hourly ones
    // the end, so every backup can be picked.
    readonly property var segments: {
        const s = snaps
        if (!s.length) return []
        const today0 = dayStart(openedAt), month0 = today0 - 30 * 86400000
        const first = s[0].time, last = s[s.length - 1].time
        const out = []
        if (first < month0) out.push({ from: first, to: Math.min(last, month0), share: 22, kind: "week" })
        if (last >= month0 && first < today0) out.push({ from: Math.max(first, month0), to: Math.min(last, today0), share: 60, kind: "day" })
        if (last >= today0) out.push({ from: Math.max(first, today0), to: last, share: 18, kind: "hour" })
        let total = 0
        for (const g of out) total += g.share
        let at = 0
        for (const g of out) {
            g.start = at
            g.share = g.share / total
            at += g.share
        }
        return out
    }
    function posOf(time) {
        const segs = segments
        for (let i = 0; i < segs.length; ++i) {
            const g = segs[i]
            if (time <= g.to || i === segs.length - 1) {
                const f = g.to > g.from ? (Math.min(Math.max(time, g.from), g.to) - g.from) / (g.to - g.from) : 1
                return g.start + f * g.share
            }
        }
        return 1
    }
    function kindAt(time) {
        const segs = segments
        for (let i = 0; i < segs.length; ++i)
            if (time <= segs[i].to || i === segs.length - 1) return segs[i].kind
        return "day"
    }
    readonly property var labels: {
        const segs = segments
        const w = slider.width
        if (!segs.length || w <= 0) return []
        const yearAgo = Date.now() - 300 * 86400000
        const fmt = (ms) => new Date(ms).toLocaleDateString(Qt.locale(), ms < yearAgo ? "MMM yyyy" : "d MMM")
        const out = []
        for (const g of segs) {
            if (g.kind === "hour") continue
            out.push({ at: g.start, text: fmt(g.from), edge: "left" })
            if (g.kind === "day") {
                // Each Monday
                const d = new Date(dayStart(g.from))
                d.setDate(d.getDate() + (((8 - d.getDay()) % 7) || 7))
                for (; d.getTime() < g.to; d.setDate(d.getDate() + 7)) out.push({ at: posOf(d.getTime()), text: fmt(d.getTime()), edge: "" })
            }
        }
        const last = snaps[snaps.length - 1].time
        out.push({ at: 1, text: last >= dayStart(openedAt) ? qsTr("Today") : fmt(last), edge: "right" })
        // Labels that would overlap go (the right end stays)
        const kept = []
        for (const l of out) {
            if (kept.length && (l.at - kept[kept.length - 1].at) * w < 64) {
                if (l.edge === "right") kept[kept.length - 1] = l
                continue
            }
            kept.push(l)
        }
        return kept
    }
    function pickAt(x) {
        const w = slider.width
        let best = -1, dist = 1e9
        for (let i = 0; i < snaps.length; ++i) {
            const d = Math.abs(posOf(snaps[i].time) * w - x)
            if (d <= dist) { dist = d; best = i }   // the newer of two at one place
        }
        if (best >= 0 && snaps[best].id !== pickId) pickId = snaps[best].id
    }

    onPickIdChanged: {
        message = ""
        // The chosen file stays chosen (relink finds it in the other backup); the rest are this backup's
        const m = {}
        if (current !== null && checked[current.rel] !== undefined) m[current.rel] = current
        checked = m
        browseSoon.restart()
    }
    // Sliding along lists only where it stops
    Timer { id: browseSoon; interval: 220; onTriggered: dlg.browseNow() }
    Timer { id: findSoon; interval: 700; onTriggered: dlg.runFind() }

    Connections {
        target: Backup
        function onBrowseChanged() { dlg.relink() }
        function onFindChanged() { dlg.relink() }
        function onSnapshotsChanged() {
            if (!dlg.visible) return
            // The one picked was thinned out (or none yet): the newest
            if (dlg.pick < 0 && dlg.snaps.length) dlg.pickId = dlg.snaps[dlg.snaps.length - 1].id
        }
        function onRestored(ok, words, folder) {
            dlg.message = words
            dlg.messageBad = !ok
            dlg.shownFolder = folder
            if (ok) dlg.checked = ({})
        }
    }
    function note(text) { message = text; messageBad = false; shownFolder = "" }

    // ---- pieces ----
    component LinkText: Text {
        id: lt
        signal clicked()
        color: dlg.link
        font.family: dlg.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
        font.underline: dlg.mono || ltMouse.containsMouse
        Accessible.role: Accessible.Link
        Accessible.name: text
        Accessible.onPressAction: lt.clicked()
        MouseArea { id: ltMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lt.clicked() }
    }
    component RoundButton: Rectangle {
        id: rb
        property string path
        property string name
        property bool usable: true
        signal clicked()
        width: 28; height: 28
        radius: dlg.square ? 0 : 14
        color: rbMouse.containsMouse && rb.usable ? dlg.t.hover : "transparent"
        border.width: 1
        border.color: dlg.mono || dlg.classic ? dlg.t.text : dlg.darkPop ? Qt.rgba(1, 1, 1, 0.25) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.14)
        opacity: usable ? 1 : 0.4
        Accessible.role: Accessible.Button
        Accessible.name: name
        Accessible.onPressAction: if (rb.usable) rb.clicked()
        PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.6; path: rb.path; color: dlg.t.text }
        MouseArea { id: rbMouse; anchors.fill: parent; hoverEnabled: true; enabled: rb.usable; onClicked: rb.clicked() }
        HoverTip { target: rb; hovered: rbMouse.containsMouse; text: rb.name }
    }
    // A document's icon with a coloured tag for its kind (as in Files)
    component DocGlyph: Item {
        id: doc
        property string kind: "doc"
        property real size: 22
        readonly property color line: dlg.mono ? "#000000" : "#94A3B8"
        readonly property color tag: dlg.mono ? "#000000" : kind === "pdf" ? "#DC2626" : kind === "image" ? "#0284C7" : "#64748B"
        width: size; height: size
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                scale: Qt.size(doc.size / 24, doc.size / 24)
                fillColor: "#FFFFFF"; strokeColor: doc.line; strokeWidth: 1.3 * doc.size / 24
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: "M6 2.5h8.5l4 4V21.5H6z" }
            }
            ShapePath {
                scale: Qt.size(doc.size / 24, doc.size / 24)
                fillColor: "transparent"; strokeColor: doc.line; strokeWidth: 1.3 * doc.size / 24
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: "M14.5 2.5v4h4" }
            }
        }
        Rectangle { x: 8 * doc.size / 24; y: 14 * doc.size / 24; width: 8.5 * doc.size / 24; height: 4 * doc.size / 24; radius: dlg.square ? 0 : 1; color: doc.tag }
    }
    component FolderGlyph: Item {
        id: fg
        property real size: 22
        width: size; height: size
        FileIcon {
            kind: "folder"
            width: 68; height: 56
            scale: fg.size / 68
            transformOrigin: Item.TopLeft
            y: (fg.size - 56 * fg.size / 68) / 2
        }
    }

    // ---- the dialog ----
    Rectangle { anchors.fill: parent; color: dlg.t.ovBg }
    MouseArea {   // modal: nothing behind it takes clicks or scrolling
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: (w) => w.accepted = true
    }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(924, dlg.width - 48)
        height: Math.min(640, dlg.height - 48)
        focus: true
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Restore a file")
        Keys.onEscapePressed: dlg.close()
        readonly property bool showPane: width >= 760
        readonly property real bodyTop: 127
        readonly property real footTop: height - 62

        // -- the top: title and search
        Text {
            id: heading
            x: 20; y: 17
            text: qsTr("Restore a file")
            color: dlg.t.text
            font.family: dlg.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        DialogField {
            id: searchField
            anchors.right: parent.right; anchors.rightMargin: 20
            y: 13
            width: Math.min(260, card.width - heading.implicitWidth - 60)
            search: true
            placeholder: qsTr("Find a file in this backup")
            name: qsTr("Find a file in this backup")
            onEdited: findSoon.restart()
            onAccepted: { findSoon.stop(); dlg.runFind() }
        }

        // -- the timeline: every backup, older on the left
        RoundButton {
            x: 20; y: 52 + 27
            path: "M15 5l-7 7 7 7"
            name: qsTr("Older")
            usable: dlg.pick > 0
            onClicked: dlg.step(-1)
        }
        RoundButton {
            anchors.right: parent.right; anchors.rightMargin: 20
            y: 52 + 27
            path: "M9 5l7 7-7 7"
            name: qsTr("Newer")
            usable: dlg.pick >= 0 && dlg.pick < dlg.snaps.length - 1
            onClicked: dlg.step(1)
        }
        Item {
            id: slider
            x: 60; y: 52
            width: card.width - 120; height: 66
            activeFocusOnTab: true
            // For screen readers: a slider over the backups
            property int value: Math.max(0, dlg.pick)
            property int minimumValue: 0
            property int maximumValue: Math.max(0, dlg.snaps.length - 1)
            property int stepSize: 1
            Accessible.role: Accessible.Slider
            Accessible.name: qsTr("Backup")
            Accessible.description: dlg.snap ? dlg.describe(dlg.snap.time, true) : ""
            Accessible.onIncreaseAction: dlg.step(1)
            Accessible.onDecreaseAction: dlg.step(-1)
            Keys.onLeftPressed: dlg.step(-1)
            Keys.onRightPressed: dlg.step(1)
            Keys.onPressed: (e) => {
                if (e.key === Qt.Key_Home) { dlg.step(-dlg.snaps.length); e.accepted = true }
                else if (e.key === Qt.Key_End) { dlg.step(dlg.snaps.length); e.accepted = true }
                else if (e.key === Qt.Key_PageUp) { dlg.step(-10); e.accepted = true }
                else if (e.key === Qt.Key_PageDown) { dlg.step(10); e.accepted = true }
            }

            Rectangle { y: 40; width: parent.width; height: 2; color: dlg.axisColor }
            Repeater {
                model: dlg.snaps
                delegate: Rectangle {
                    required property var modelData
                    readonly property string kind: dlg.kindAt(modelData.time)
                    readonly property bool monday: kind === "day" && new Date(modelData.time).getDay() === 1
                    readonly property real tall: kind === "week" || monday ? 20 : kind === "day" ? 14 : 10
                    x: dlg.posOf(modelData.time) * slider.width - width / 2
                    y: 41 - tall / 2
                    width: kind === "hour" ? 1 : 2
                    height: tall
                    radius: dlg.square ? 0 : 1
                    color: dlg.tickColor
                }
            }
            Repeater {
                model: dlg.labels
                delegate: Text {
                    required property var modelData
                    x: modelData.edge === "left" ? modelData.at * slider.width
                     : modelData.edge === "right" ? slider.width - implicitWidth
                     : modelData.at * slider.width - implicitWidth / 2
                    y: 52
                    text: modelData.text
                    color: dlg.t.muted
                    font.family: dlg.t.font; font.pixelSize: Theme.fs(10.5)
                }
            }
            // The chosen backup: a ringed dot, and its day in a bubble above
            Rectangle {
                visible: dlg.snap !== null
                x: dlg.snap ? dlg.posOf(dlg.snap.time) * slider.width - 8 : 0
                y: 33
                width: 16; height: 16
                radius: dlg.square ? 0 : 8
                color: bubble.color
                border.width: 3
                border.color: dlg.t.popSolid
            }
            Rectangle {
                id: bubble
                visible: dlg.snap !== null
                readonly property real centre: dlg.snap ? dlg.posOf(dlg.snap.time) * slider.width : 0
                x: Math.max(0, Math.min(slider.width - width, centre - width / 2))
                y: 0
                width: bubbleText.implicitWidth + 18; height: 22
                radius: dlg.square ? 0 : 11
                color: dlg.mono ? "#000000" : dlg.darkPop ? "#FFFFFF" : dlg.t.accent
                Text {
                    id: bubbleText
                    anchors.centerIn: parent
                    text: dlg.snap ? dlg.describe(dlg.snap.time, dlg.pickNeedsTime) : ""
                    color: dlg.mono ? "#FFFFFF" : dlg.darkPop ? "#0F172A" : dlg.t.onAccent
                    font.family: dlg.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                }
            }
            Rectangle {   // keyboard focus
                visible: slider.activeFocus
                anchors.fill: parent; anchors.margins: -4
                radius: dlg.square ? 0 : 6
                color: "transparent"; border.width: 2; border.color: dlg.t.accent
            }
            MouseArea {
                anchors.fill: parent
                anchors.topMargin: 24
                cursorShape: Qt.PointingHandCursor
                onPressed: (m) => { slider.forceActiveFocus(); dlg.pickAt(m.x) }
                onPositionChanged: (m) => { if (pressed) dlg.pickAt(m.x) }
            }
            Text {
                visible: dlg.snaps.length === 0
                anchors.centerIn: parent
                text: Backup.loadingSnapshots ? qsTr("Looking for backups…") : (Backup.snapshotsError || qsTr("There are no backups yet."))
                color: Backup.snapshotsError ? dlg.c.bad : dlg.t.muted
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
        Rectangle { y: card.bodyTop - 1; width: parent.width; height: 1; color: dlg.t.divider }

        // -- the files in the chosen backup
        Item {
            id: browser
            y: card.bodyTop
            width: card.width - (card.showPane ? pane.width : 0)
            height: card.footTop - card.bodyTop

            // Where we are: Home › Documents › Taxes
            Row {
                id: crumbs
                visible: !dlg.searching
                x: 20; y: 12
                height: 18
                spacing: 6
                Item {
                    width: 16; height: 16
                    anchors.verticalCenter: parent.verticalCenter
                    FxIcon { id: homeIcon; anchors.fill: parent; size: 16; iconId: "home" }
                    FileIcon { visible: !homeIcon.available; kind: "home"; width: 68; height: 56; scale: 16 / 68; transformOrigin: Item.TopLeft; y: 2 }
                }
                Repeater {
                    model: {
                        const parts = dlg.folderRel === "" ? [] : dlg.folderRel.split("/")
                        const out = [{ label: qsTr("Home"), rel: "" }]
                        for (let i = 0; i < parts.length; ++i) out.push({ label: parts[i], rel: parts.slice(0, i + 1).join("/") })
                        return out
                    }
                    delegate: Row {
                        id: crumb
                        required property var modelData
                        required property int index
                        readonly property bool here: modelData.rel === dlg.folderRel
                        height: 18
                        spacing: 6
                        Text { visible: crumb.index > 0; height: 18; verticalAlignment: Text.AlignVCenter; text: "›"; color: dlg.t.muted; font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5) }
                        Text {
                            height: 18
                            verticalAlignment: Text.AlignVCenter
                            text: crumb.modelData.label
                            color: crumb.here ? dlg.t.text : dlg.t.muted
                            font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5); font.weight: crumb.here ? Font.Medium : Font.Normal
                            font.underline: !crumb.here && crumbMouse.containsMouse
                            Accessible.role: crumb.here ? Accessible.StaticText : Accessible.Link
                            Accessible.name: text
                            MouseArea { id: crumbMouse; anchors.fill: parent; enabled: !crumb.here; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                        onClicked: dlg.navigate(crumb.modelData.rel) }
                        }
                    }
                }
            }
            // Or what the search found
            Row {
                visible: dlg.searching
                x: 20; y: 12
                height: 18
                spacing: 12
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: Backup.finding ? qsTr("Looking for “%1” in this backup…").arg(Backup.findText)
                        : Backup.findError !== "" ? Backup.findError
                        : Backup.found.length === 0 ? qsTr("Nothing called “%1” in this backup.").arg(Backup.findText)
                        : Backup.foundMore ? qsTr("The first %1 found. Type more of the name to narrow them down.").arg(Backup.found.length)
                        : Backup.found.length === 1 ? qsTr("1 found in this backup") : qsTr("%1 found in this backup").arg(Backup.found.length)
                    color: Backup.findError !== "" ? dlg.c.bad : dlg.t.muted
                    font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5)
                }
                LinkText {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Clear")
                    onClicked: { searchField.text = ""; dlg.runFind() }
                }
            }

            ListView {
                id: list
                x: 16; y: 40
                width: parent.width - 32
                height: parent.height - y - 10
                clip: true
                model: dlg.rows
                activeFocusOnTab: true
                keyNavigationEnabled: false   // the chosen file is the current one (dlg.move)
                boundsBehavior: Flickable.StopAtBounds
                Accessible.role: Accessible.List
                Accessible.name: dlg.searching ? qsTr("Found files") : qsTr("Files in this backup")
                Keys.onUpPressed: dlg.move(-1)
                Keys.onDownPressed: dlg.move(1)
                Keys.onSpacePressed: if (dlg.current) dlg.toggle(dlg.current)
                Keys.onReturnPressed: if (dlg.current) dlg.openEntry(dlg.current)
                Keys.onEnterPressed: if (dlg.current) dlg.openEntry(dlg.current)
                Keys.onPressed: (e) => {
                    if (e.key === Qt.Key_Backspace && !dlg.searching && dlg.folderRel !== "") {
                        const parts = dlg.folderRel.split("/")
                        dlg.navigate(parts.slice(0, parts.length - 1).join("/"))
                        e.accepted = true
                    }
                }

                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool isCurrent: dlg.current !== null && dlg.current.rel === modelData.rel
                    readonly property bool on: dlg.checked[modelData.rel] !== undefined
                    readonly property bool file: modelData.type === "file"
                    width: list.width
                    height: 38
                    radius: dlg.square ? 0 : 7
                    color: isCurrent ? dlg.selFill : (rowMouse.containsMouse ? dlg.t.hover : "transparent")
                    border.width: isCurrent && (dlg.mono || list.activeFocus) ? 2 : 0
                    border.color: dlg.mono ? "#000000" : dlg.t.accent
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name + (modelData.differs ? ", " + qsTr("not like today’s") : modelData.gone ? ", " + qsTr("not here today") : "")
                    Accessible.selected: isCurrent

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: (m) => { list.forceActiveFocus(); dlg.choose(row.modelData, (m.modifiers & Qt.ControlModifier) !== 0) }
                        onDoubleClicked: dlg.openEntry(row.modelData)
                    }
                    // Its checkbox: several can be restored at once
                    Rectangle {
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 16; height: 16
                        radius: dlg.square ? 0 : 4
                        color: row.on ? dlg.boxOn : "transparent"
                        border.width: row.on ? 0 : 1.5
                        border.color: dlg.t.muted
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: row.modelData.name
                        Accessible.checked: row.on
                        Accessible.onToggleAction: dlg.toggle(row.modelData)
                        PathIcon { anchors.centerIn: parent; visible: row.on; size: 10; lineWidth: 3.6; path: "M5 12.5l4.5 4.5L19 7.5"; color: dlg.tickInk }
                        MouseArea { anchors.fill: parent; anchors.margins: -6; onClicked: dlg.toggle(row.modelData) }
                    }
                    FolderGlyph { visible: row.modelData.dir; x: 36; anchors.verticalCenter: parent.verticalCenter }
                    DocGlyph { visible: !row.modelData.dir; x: 36; anchors.verticalCenter: parent.verticalCenter; kind: row.modelData.kind }
                    Column {
                        x: 68
                        anchors.verticalCenter: parent.verticalCenter
                        width: badge.visible ? badge.x - x - 10 : whenText.x - x - 10
                        Text {
                            width: parent.width
                            elide: Text.ElideMiddle
                            text: row.modelData.name
                            color: dlg.t.text
                            opacity: row.modelData.hidden ? 0.7 : 1
                            font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5); font.weight: row.isCurrent ? Font.DemiBold : Font.Normal
                        }
                        Text {
                            visible: dlg.searching
                            width: parent.width
                            elide: Text.ElideMiddle
                            text: row.modelData.folder === "" ? qsTr("Home") : qsTr("Home › %1").arg(row.modelData.folder.split("/").join(" › "))
                            color: dlg.t.muted
                            font.family: dlg.t.font; font.pixelSize: Theme.fs(10.5)
                        }
                    }
                    Rectangle {
                        id: badge
                        visible: row.modelData.differs === true || (row.modelData.gone === true && !row.modelData.dir)
                        anchors.right: whenText.left; anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: badgeText.implicitWidth + 14; height: 18
                        radius: dlg.square ? 0 : 9
                        color: dlg.mono ? "#FFFFFF" : dlg.darkPop ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.22) : Qt.rgba(245 / 255, 158 / 255, 11 / 255, 0.13)
                        border.width: dlg.mono ? 1 : 0
                        border.color: "#000000"
                        Text {
                            id: badgeText
                            anchors.centerIn: parent
                            text: row.modelData.differs ? qsTr("Not like today’s") : qsTr("Not here today")
                            color: dlg.mono ? "#000000" : dlg.darkPop ? "#FDE68A" : "#B45309"
                            font.family: dlg.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                        }
                    }
                    Text {
                        id: whenText
                        anchors.right: sizeText.left; anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: 126
                        elide: Text.ElideRight
                        text: row.modelData.dir ? qsTr("Folder")
                            : row.modelData.mtime > 0 ? qsTr("Changed %1").arg(dlg.shortWhen(row.modelData.mtime)) : ""
                        color: dlg.t.muted
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Text {
                        id: sizeText
                        anchors.right: parent.right; anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 54
                        horizontalAlignment: Text.AlignRight
                        text: row.file ? Backup.bytes(row.modelData.size) : ""
                        color: dlg.t.muted
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
            ScrollBar { flickable: list; anchors.right: parent.right; anchors.rightMargin: 3; y: list.y; height: list.height }

            Text {
                visible: !dlg.searching && (Backup.listing || Backup.browseError !== "" || (dlg.rows.length === 0 && dlg.snap !== null))
                x: 20; y: 64
                width: parent.width - 40
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: Backup.listing ? qsTr("Opening the folder in that backup…")
                    : Backup.browseError !== "" ? Backup.browseError
                    : qsTr("This folder was empty then.")
                color: Backup.browseError !== "" ? dlg.c.bad : dlg.t.muted
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }

        // -- the chosen file, as it was
        Rectangle {
            id: pane
            visible: card.showPane
            x: card.width - width
            y: card.bodyTop
            width: 248
            height: card.footTop - card.bodyTop
            color: dlg.paneFill
            Rectangle { width: 1; height: parent.height; color: dlg.t.divider }

            readonly property var e: dlg.current
            readonly property var p: Backup.preview
            readonly property bool ready: e !== null && p.rel === e.rel

            Text {
                visible: pane.e === null
                anchors.centerIn: parent
                width: parent.width - 40
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Choose a file to see it as it was.")
                color: dlg.t.muted
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
            }
            Flickable {
                visible: pane.e !== null
                x: 1; y: 0
                width: parent.width - 1; height: parent.height
                contentHeight: paneCol.implicitHeight + 28
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: paneCol
                    x: 18; y: 14
                    width: parent.width - 36
                    spacing: 8

                    // A picture of it: the picture itself, the start of a text, a PDF's first page, or a drawn page
                    Item {
                        id: sheet
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 150; height: pane.e && pane.e.dir ? 110 : 196
                        readonly property string source: pane.ready && pane.p.source ? pane.p.source : ""
                        readonly property bool hasText: pane.ready && pane.p.text !== undefined
                        Rectangle {   // its shadow
                            visible: !(pane.e && pane.e.dir)
                            x: dlg.mono ? 2 : 0; y: dlg.mono ? 2 : 4
                            width: parent.width; height: parent.height
                            color: dlg.mono ? "#000000" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.18)
                            radius: 1
                        }
                        Rectangle {
                            id: page
                            visible: !(pane.e && pane.e.dir)
                            anchors.fill: parent
                            color: "#FFFFFF"
                            border.width: dlg.mono ? 1 : 0
                            border.color: "#000000"
                            clip: true
                            Image {
                                id: picture
                                anchors.fill: parent
                                anchors.margins: 4
                                visible: sheet.source !== "" && status === Image.Ready
                                source: sheet.source
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                sourceSize: Qt.size(300, 392)
                                cache: false
                                Accessible.role: Accessible.Graphic
                                Accessible.name: pane.e ? qsTr("%1 as it was").arg(pane.e.name) : ""
                            }
                            Text {
                                visible: sheet.hasText && !picture.visible
                                anchors.fill: parent
                                anchors.margins: 10
                                text: sheet.hasText ? pane.p.text : ""
                                textFormat: Text.PlainText
                                wrapMode: Text.WrapAnywhere
                                elide: Text.ElideRight
                                color: "#1E293B"
                                font.family: dlg.t.monoFont; font.pixelSize: 8
                            }
                            // The design's page, when there's nothing better to show
                            Column {
                                visible: !picture.visible && !sheet.hasText
                                x: 14; y: 16
                                width: parent.width - 28
                                spacing: 6
                                opacity: pane.ready && pane.p.loading ? 0.45 : 1
                                readonly property color ink: dlg.mono ? "#000000" : "#334155"
                                readonly property color lines: dlg.mono ? "#000000" : "#CBD5E1"
                                Rectangle { width: parent.width * 0.64; height: 8; color: parent.ink }
                                Rectangle { width: parent.width * 0.4; height: 5; color: parent.lines }
                                Rectangle {
                                    width: parent.width; height: 34
                                    color: "transparent"; border.width: 1; border.color: parent.lines
                                    Column {
                                        x: 5; anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - 10
                                        spacing: 6
                                        Repeater { model: [0.8, 0.6, 0.7]; delegate: Rectangle { required property real modelData; width: parent.width * modelData; height: 3; color: "#CBD5E1" } }
                                    }
                                }
                                Repeater { model: [1, 0.92, 0.96, 0.7]; delegate: Rectangle { required property real modelData; width: parent.width * modelData; height: 4; color: dlg.mono ? "#000000" : "#CBD5E1" } }
                            }
                            Rectangle {
                                visible: !picture.visible && !sheet.hasText
                                anchors.right: parent.right; anchors.rightMargin: 14
                                anchors.bottom: parent.bottom; anchors.bottomMargin: 16
                                width: 46; height: 12
                                color: dlg.mono ? "#000000" : "#93C5FD"
                            }
                        }
                        FolderGlyph { visible: pane.e !== null && pane.e.dir === true; anchors.centerIn: parent; size: 96 }
                    }
                    Text {
                        width: parent.width
                        topPadding: 4
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WrapAnywhere
                        maximumLineCount: 3
                        elide: Text.ElideRight
                        text: pane.e ? pane.e.name : ""
                        color: dlg.t.text
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        lineHeight: 1.15
                        text: {
                            const e = pane.e
                            if (!e || !dlg.snap) return ""
                            const facts = e.dir ? qsTr("A folder") : [e.mtime > 0 ? qsTr("Changed %1").arg(dlg.shortWhen(e.mtime)) : "", Backup.bytes(e.size)].filter((x) => x).join(" · ")
                            return dlg.asItWas(dlg.snap.time, dlg.pickNeedsTime) + "\n" + facts
                        }
                        color: dlg.t.muted
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        lineHeight: 1.15
                        text: {
                            const e = pane.e
                            if (!e) return ""
                            if (e.gone) return e.dir ? qsTr("It isn’t in your home folder today.") : qsTr("It isn’t in your home folder today: it comes back under its own name.")
                            if (e.dir) return qsTr("The folder is there today too.")
                            if (e.differs) return qsTr("Today’s copy was changed on %1.").arg(new Date(e.todayMtime).toLocaleDateString(Qt.locale(), "d MMMM"))
                            return qsTr("Today’s copy is the same.")
                        }
                        color: dlg.t.muted
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Text {
                        visible: pane.ready && pane.p.error !== undefined
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: pane.ready && pane.p.error ? pane.p.error : ""
                        color: dlg.c.bad
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    LinkText {
                        visible: pane.e !== null && pane.e.type === "file"
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: qsTr("Open this version…")
                        onClicked: if (dlg.snap) Backup.openVersion(dlg.snap.id, pane.e)
                    }
                }
            }
        }

        // -- the bottom: what restoring does, and the buttons
        Rectangle { y: card.footTop; width: parent.width; height: 1; color: dlg.t.divider }
        Row {
            x: 20
            y: card.footTop + 1 + (61 - height) / 2
            width: card.width - 40 - buttons.width - 16
            spacing: 10
            Text {
                id: noteText
                width: Math.min(implicitWidth, parent.width - (showLink.visible ? showLink.implicitWidth + 10 : 0))
                anchors.verticalCenter: parent.verticalCenter
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                color: dlg.messageBad ? dlg.c.bad : dlg.t.muted
                font.family: dlg.t.font; font.pixelSize: Theme.fs(11.5)
                text: {
                    const r = Backup.restoring
                    if (r.active) return r.total > 1 ? qsTr("Restoring “%1” (%2 of %3)…").arg(r.current).arg(r.done + 1).arg(r.total)
                                                     : qsTr("Restoring “%1”…").arg(r.current)
                    if (dlg.message !== "") return dlg.message
                    const items = dlg.chosen
                    if (items.length === 1 && dlg.snap) {
                        const e = items[0]
                        const back = Backup.restoredName(dlg.snap.id, e)
                        if (back === e.name) return qsTr("“%1” isn’t in your home folder today: it comes back as it was, under its own name.").arg(e.name)
                        return e.type === "file" ? qsTr("Restoring keeps today’s file too: the old one comes back as “%1”.").arg(back)
                                                 : qsTr("Restoring keeps today’s folder too: the old one comes back as “%1”.").arg(back)
                    }
                    const tag = dlg.snap ? Backup.dateTag(dlg.snap.id) : ""
                    return tag ? qsTr("Restoring keeps today’s files too: old ones come back with “(%1)” in their names.").arg(tag)
                               : qsTr("Restoring keeps today’s files too.")
                }
            }
            LinkText {
                id: showLink
                visible: dlg.message !== "" && dlg.shownFolder !== "" && !Backup.restoring.active
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Show")
                onClicked: ControlPanel.openFolder(dlg.shownFolder)
            }
        }
        Row {
            id: buttons
            anchors.right: parent.right; anchors.rightMargin: 20
            y: card.footTop + 1 + (61 - height) / 2
            spacing: 8
            readonly property int count: dlg.chosen.length
            readonly property int folders: dlg.chosen.filter((e) => e.type !== "file").length
            // Not while the other backup's listing is on its way: the choice is still the last one's
            readonly property bool ready: count > 0 && dlg.snap !== null && !Backup.restoring.active && !Backup.listing && !Backup.finding
            DialogButton { text: qsTr("Close"); onClicked: dlg.close() }
            DialogButton { text: qsTr("Restore to a folder…"); enabled: buttons.ready; onClicked: dlg.restoreToFolder() }
            DialogButton {
                primary: true
                enabled: buttons.ready
                text: {
                    const n = buttons.count
                    if (n === 0) return qsTr("Restore")
                    if (buttons.folders === 0) return n === 1 ? qsTr("Restore 1 file") : qsTr("Restore %1 files").arg(n)
                    if (buttons.folders === n) return n === 1 ? qsTr("Restore 1 folder") : qsTr("Restore %1 folders").arg(n)
                    return qsTr("Restore %1 items").arg(n)
                }
                onClicked: dlg.restoreHere()
            }
        }
    }
}
