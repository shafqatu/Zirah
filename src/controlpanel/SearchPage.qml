import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint
import "Items.js" as Items

// Control Panel › Search (canvas board SearchSettings): what each person's
// search knows, live, with a little search box to try it; the six things
// the box finds, each with a switch; the keys that open it; how long recent
// things are kept. Five more views, picked at the top:
//   What's searched   the home folder as a map (bigger blocks hold more files,
//                     the colour says how deeply each is read), and the kinds
//                     of file with a switch each (places and words in pictures
//                     start off)
//   Left out          the folders the person left out, in their place in the
//                     tree; what search never reads whatever they choose
//   Drives & boxes    this computer's disk, plugged-in drives (names only, in
//                     memory), locked drives, network folders, Lockers' boxes
//   Speed & battery   today's work hour by hour, and when search waits
//   How it works      the pieces and who can use the index
// Everything comes from the person's own search service (SearchCenter,
// zirah-search); nothing here goes online. For pictures: --page
// search/<view> opens a view at once (searched, leftout, drives, speed, how).
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#2563EB"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var deep: Paint.deep("#1E3A8A", t, c)
    readonly property bool mono: c.mono
    readonly property var st: SearchCenter.status || ({})
    readonly property var s: SearchCenter.settings || ({})
    readonly property var finds: s.find || ({})
    readonly property var kinds: s.kinds || ({})
    readonly property var groups: st.groups || ({})
    readonly property bool paused: st.state === "paused" && (st.pausedUntil || 0) > Date.now() / 1000
    function n(x) { return Number(x || 0).toLocaleString(Qt.locale(), "f", 0) }
    function set(key, value) { SearchCenter.set(key, value) }
    function ago(secs) {
        if (!secs) return ""
        const m = Math.max(0, Math.round((Date.now() / 1000 - secs) / 60))
        if (m < 1) return qsTr("just now")
        if (m < 60) return m === 1 ? qsTr("a minute ago") : qsTr("%1 minutes ago").arg(m)
        const h = Math.round(m / 60)
        if (h < 24) return h === 1 ? qsTr("an hour ago") : qsTr("%1 hours ago").arg(h)
        return Qt.formatDate(new Date(secs * 1000), "d MMM")
    }
    function bytes(b) {
        if (b < 1048576) return qsTr("%1 KB").arg(Math.max(1, Math.round(b / 1024)))
        if (b < 1073741824) return qsTr("%1 MB").arg(Math.round(b / 1048576))
        return qsTr("%1 GB").arg((b / 1073741824).toFixed(1))
    }
    readonly property color good: mono ? c.text : (t.dark ? "#4ADE80" : "#15803D")
    readonly property color goodBg: mono ? c.bg : Qt.alpha("#16A34A", t.dark ? 0.18 : 0.12)
    readonly property color amber: mono ? c.text : (t.dark ? "#FBBF24" : "#B45309")
    readonly property color amberBg: mono ? c.bg : Qt.alpha("#D97706", t.dark ? 0.2 : 0.13)
    readonly property color blue: mono ? c.text : (t.dark ? "#93C5FD" : "#1D4ED8")
    readonly property color blueBg: mono ? c.bg : Qt.alpha("#2563EB", t.dark ? 0.22 : 0.12)
    readonly property color redInk: mono ? c.text : (t.dark ? "#FCA5A5" : "#B91C1C")

    // ---- where we are --------------------------------------------------------------
    property string view: "overview"
    readonly property var views: [{ value: "overview", label: qsTr("Search") }, { value: "searched", label: qsTr("What’s searched") },
                                  { value: "leftout", label: qsTr("Left out") }, { value: "drives", label: qsTr("Drives & boxes") },
                                  { value: "speed", label: qsTr("Speed & battery") }, { value: "how", label: qsTr("How it works") }]
    onHostChanged: if (host && host.subPage) view = host.subPage === "meaning" || views.some(v => v.value === host.subPage) ? host.subPage : "overview"
    Connections {
        target: ControlPanel
        function onPageRequested(p) {
            if (p === "search") page.view = "overview"
            else if (p.startsWith("search/")) page.view = p.slice(7)
        }
    }
    // Asked again every so often only while this page is open
    Component.onCompleted: { SearchCenter.watching = true; SearchCenter.refresh() }
    Component.onDestruction: SearchCenter.watching = false

    // The page's own buttons in its header
    // By meaning is a page of its own, with the way back in the header
    readonly property var headerItem: view === "meaning" ? meaningView.headerItem : undefined
    property Component headerTools: view === "meaning" ? meaningView.headerTools : view === "leftout" ? addTool : (view === "overview" || view === "speed" ? pauseTool : null)
    Component {
        id: pauseTool
        PushButton {
            text: page.paused ? qsTr("Resume now") : qsTr("Pause for an hour")
            enabled: SearchCenter.available && page.st.on !== false
            onClicked: SearchCenter.pause(page.paused ? 0 : 60)
        }
    }
    Component {
        id: addTool
        PushButton { text: qsTr("+ Add a folder…"); onClicked: page.addFolder() }
    }
    function addFolder() {
        page.host.picker.open(qsTr("Leave out of search"), SearchCenter.folderChoices(), "", (v) => SearchCenter.leaveOut(v))
    }

    // ---- pieces ----------------------------------------------------------------------------
    component Glyph: Shape {
        property string d
        property color ink
        property real px: 18
        property real line: 2
        width: px; height: px
        preferredRendererType: Shape.CurveRenderer
        ShapePath { scale: Qt.size(px / 24, px / 24); strokeColor: ink; strokeWidth: line; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: d } }
    }
    // A small square with a line drawing, in a colour
    component IconBox: Rectangle {
        property string d
        property color hueC: page.hueColor
        property real px: 30
        readonly property var h: Paint.hue(hueC, page.t, page.c)
        width: px; height: px
        radius: page.c.square ? 0 : 7
        color: page.mono ? page.c.bg : h.soft
        border.width: page.mono ? 1 : 0; border.color: page.c.text
        Glyph { anchors.centerIn: parent; px: parent.px * 0.56; d: parent.d; ink: page.mono ? page.c.text : parent.h.ink }
    }
    // A badge: Searched, Names only, Your list, Always …
    component Pill: Rectangle {
        property string text
        property string tone: "good"        // good, blue, amber, grey, red
        property string d: ""
        readonly property color ink: tone === "good" ? page.good : tone === "blue" ? page.blue : tone === "amber" ? page.amber : tone === "red" ? page.redInk : page.c.muted
        width: pillRow.implicitWidth + 16; height: 20
        radius: page.c.square ? 0 : 10
        color: tone === "good" ? page.goodBg : tone === "blue" ? page.blueBg : tone === "amber" ? page.amberBg : (page.mono ? page.c.bg : Qt.alpha(page.c.text, 0.07))
        border.width: page.mono ? 1 : 0; border.color: page.c.text
        Row {
            id: pillRow
            anchors.centerIn: parent
            spacing: 4
            Glyph { visible: parent.parent.d !== ""; px: 11; line: 2.4; anchors.verticalCenter: parent.verticalCenter; d: parent.parent.d; ink: parent.parent.ink }
            Text { text: parent.parent.text; color: parent.parent.ink; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
        }
    }
    component CardTitle: Item {
        property alias text: label.text
        property alias note: noteText.text
        width: parent ? parent.width : 0
        height: 40
        Text {
            id: label
            x: 16; anchors.verticalCenter: parent.verticalCenter
            color: page.c.text
            font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        Text {
            id: noteText
            anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
        }
    }
    component Divider: Rectangle { width: parent ? parent.width : 0; height: 1; color: page.c.divider }
    // A row with words on the left and something on the right (a switch, a choice)
    component Row2: Item {
        id: r2
        property string title
        property string sub: ""
        property string d: ""
        property color hueC: page.hueColor
        default property alias trailing: rightBox.data
        width: parent ? parent.width : 0
        height: Math.max(52, words.implicitHeight + 20)
        IconBox { id: ib; visible: r2.d !== ""; x: 14; anchors.verticalCenter: parent.verticalCenter; d: r2.d; hueC: r2.hueC }
        Column {
            id: words
            x: r2.d !== "" ? 56 : 16
            width: parent.width - x - rightBox.width - 28
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: r2.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { visible: r2.sub !== ""; width: parent.width; wrapMode: Text.Wrap; text: r2.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Item {
            id: rightBox
            anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            width: childrenRect.width; height: childrenRect.height
        }
    }

    // A box on How it works' drawing
    component Node: Rectangle {
        property string title
        property string sub
        property string d
        property color hueC: page.hueColor
        property bool hot: false
        property bool danger: false
        readonly property var h: Paint.hue(danger ? "#DC2626" : hueC, page.t, page.c)
        width: 172; height: 66
        radius: page.c.square ? 0 : 8
        color: page.mono ? page.c.bg : (hot || danger ? h.wash : page.c.card)
        border.width: 1; border.color: page.mono ? page.c.text : (hot || danger ? h.border : page.c.cardBorder)
        IconBox { x: 9; y: 9; px: 24; d: parent.d; hueC: parent.danger ? "#DC2626" : parent.hueC }
        Column {
            x: 40; y: 8; width: parent.width - 46
            Text { width: parent.width; elide: Text.ElideRight; text: parent.parent.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; text: parent.parent.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
        }
    }

    // ---- the service isn't there, or said no -------------------------------------------------------
    Text {
        visible: SearchCenter.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: SearchCenter.error
        color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
    }

    Segmented {
        visible: page.view !== "meaning"
        options: page.views
        current: page.view
        onPicked: (v) => page.view = v
        fontSize: 12
    }
    Text {
        width: parent.width; wrapMode: Text.Wrap
        visible: page.view !== "overview" && page.view !== "meaning"
        text: ({ searched: qsTr("What search reads, folder by folder and kind by kind."),
                 leftout: qsTr("Folders and kinds of files search never reads."),
                 drives: qsTr("Other drives, network folders and Lockers’ boxes."),
                 speed: qsTr("When search works, and how much it takes."),
                 how: qsTr("How the index is made, and who can use it.") })[page.view] || ""
        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
    }

    // =========================================================================================
    // By meaning: your own words, and what's in pictures (SearchMeaning.qml)
    // =========================================================================================
    SearchMeaning {
        id: meaningView
        visible: page.view === "meaning"
        width: parent.width
        host: page.host
        onBack: page.view = "overview"
        onLeaveOut: page.addFolder()
    }

    // =========================================================================================
    // Search: what it knows, what it finds, the keys, recent things
    // =========================================================================================
    Column {
        visible: page.view === "overview"
        width: parent.width
        spacing: 14

        // What search knows, live, and a little box to try it
        Rectangle {
            width: parent.width
            height: Math.max(knows.implicitHeight, tryBox.height) + 36
            radius: page.c.square ? 0 : 12
            border.width: page.mono ? 1 : 0; border.color: page.c.text
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: page.deep.a }
                GradientStop { position: 1; color: page.deep.b }
            }
            Column {
                id: knows
                x: 20; y: 18
                width: parent.width - tryBox.width - 60
                spacing: 6
                Text { text: qsTr("SEARCH KNOWS"); color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                Row {
                    spacing: 10
                    Text {
                        text: page.st.on === false ? qsTr("Off") : qsTr("%1 files").arg(page.n(page.st.files))
                        color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(30); font.weight: Font.Bold
                    }
                    Text {
                        anchors.baseline: parent.children[0].baseline
                        text: qsTr("and %1 apps, %2 settings").arg(page.n(SearchCenter.appCount)).arg(page.n(Items.items.length + 6))
                        color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(13)
                    }
                }
                Row {
                    spacing: 7
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 8; height: 8; radius: 4
                        color: page.mono ? page.deep.text : (page.st.state === "ready" ? "#4ADE80" : page.st.state === "paused" || page.st.state === "off" ? "#94A3B8" : "#FBBF24")
                    }
                    Text {
                        width: knows.width - 20; wrapMode: Text.Wrap
                        text: {
                            const st = page.st
                            if (!SearchCenter.available) return qsTr("Search’s service is starting")
                            const tail = (st.lastChange ? " · " + qsTr("last change %1").arg(page.ago(st.lastChange)) : "") + " · " + qsTr("index %1").arg(page.bytes(st.indexBytes || 0))
                            if (st.state === "off") return qsTr("Search for files is off: the box finds apps and settings only")
                            if (st.state === "paused") return (st.reason || qsTr("Paused")) + tail
                            if (st.state === "first") return qsTr("First look: %1 files so far, %2 to read").arg(page.n(st.files)).arg(page.n(st.waiting)) + tail
                            if (st.state === "looking" || st.state === "reading") return qsTr("Reading new files · %1 to go").arg(page.n(st.waiting)) + tail
                            return qsTr("Up to date") + tail
                        }
                        color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                Item { width: 1; height: 4 }
                Flow {
                    width: parent.width
                    spacing: 8
                    Repeater {
                        model: [{ d: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3", text: qsTr("On this computer only") },
                                { d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.5 3.5 5.5 3.5 9s-1 6.5-3.5 9 M12 3c-2.5 2.5-3.5 5.5-3.5 9s1 6.5 3.5 9", text: qsTr("Never goes online") },
                                { d: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z", text: SearchCenter.disk.encrypted ? qsTr("Inside your encrypted disk") : qsTr("In your own home folder") }]
                        delegate: Rectangle {
                            required property var modelData
                            width: chipRow.implicitWidth + 18; height: 24
                            radius: page.c.square ? 0 : 12
                            color: page.mono ? "transparent" : Qt.alpha("#22C55E", 0.16)
                            border.width: 1; border.color: page.mono ? page.deep.text : Qt.alpha("#4ADE80", 0.35)
                            Row {
                                id: chipRow
                                anchors.centerIn: parent
                                spacing: 5
                                Glyph { px: 12; line: 2.2; anchors.verticalCenter: parent.verticalCenter; d: modelData.d; ink: page.mono ? page.deep.text : "#86EFAC" }
                                Text { text: modelData.text; color: page.mono ? page.deep.text : "#BBF7D0"; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                            }
                        }
                    }
                }
            }
            // Try it: the same index the box asks
            Rectangle {
                id: tryBox
                anchors.right: parent.right; anchors.rightMargin: 18
                y: 18
                width: Math.min(320, parent.width * 0.4); height: tryCol.implicitHeight + 16
                radius: page.c.square ? 0 : 9
                color: page.mono ? page.c.bg : Qt.alpha("#000000", 0.22)
                border.width: 1; border.color: page.mono ? page.deep.text : Qt.alpha("#FFFFFF", 0.14)
                Column {
                    id: tryCol
                    x: 8; y: 8; width: parent.width - 16
                    spacing: 2
                    Rectangle {
                        width: parent.width; height: 30
                        radius: page.c.square ? 0 : 6
                        color: page.mono ? page.c.bg : Qt.alpha("#000000", 0.25)
                        border.width: 1; border.color: page.mono ? page.c.text : Qt.alpha("#FFFFFF", 0.2)
                        Glyph { x: 9; anchors.verticalCenter: parent.verticalCenter; px: 14; d: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20"; ink: page.mono ? page.c.text : "#CBD5E1" }
                        TextInput {
                            id: tryInput
                            x: 30; width: parent.width - 38; height: parent.height
                            verticalAlignment: TextInput.AlignVCenter
                            clip: true
                            color: page.mono ? page.c.text : "#FFFFFF"
                            selectByMouse: true
                            font.family: page.t.font; font.pixelSize: Theme.fs(13)
                            onTextChanged: SearchCenter.trySearch(text)
                            Accessible.name: qsTr("Try search")
                            Text {
                                visible: tryInput.text === ""
                                width: parent.width; elide: Text.ElideRight   // (a hint that doesn't fit is cut short inside its box)
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Try it: a word from a file")
                                color: page.mono ? page.c.muted : Qt.alpha("#FFFFFF", 0.55); font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                            }
                        }
                    }
                    Repeater {
                        model: {
                            const r = SearchCenter.sample || {}
                            const out = []
                            for (const f of (r.files || [])) out.push({ name: f.name, label: out.length === 0 ? qsTr("Top hit") : qsTr("File") })
                            for (const f of (r.inside || [])) out.push({ name: f.name, label: out.length === 0 ? qsTr("Top hit") : qsTr("Inside") })
                            if (r.sum && !r.sum.refused) out.unshift({ name: r.sum.result, label: qsTr("Sum") })
                            return out.slice(0, 3)
                        }
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            width: tryCol.width; height: 28
                            radius: page.c.square ? 0 : 5
                            color: index === 0 ? (page.mono ? "transparent" : Qt.alpha("#FFFFFF", 0.1)) : "transparent"
                            border.width: page.mono && index === 0 ? 1 : 0; border.color: page.deep.text
                            Text { x: 8; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 70; elide: Text.ElideRight; text: modelData.name; color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                            Text { anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                    }
                    Text {
                        visible: tryInput.text !== "" && !(SearchCenter.sample.files || []).length && !(SearchCenter.sample.inside || []).length && !SearchCenter.sample.sum
                        width: parent.width; wrapMode: Text.Wrap
                        topPadding: 6; leftPadding: 6
                        text: qsTr("Nothing in your files yet")
                        color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
        }

        // By meaning: your own words, off until it's turned on
        Card {
            visible: SearchCenter.available && page.st.on !== false
            width: parent.width
            Row2 {
                title: qsTr("Find it in your own words")
                sub: !Meaning.on ? qsTr("“The hotel booking from March”, “a dog on the beach”: search by meaning, on this computer. Off until you turn it on.")
                   : meaningView.look === "knows" ? (Meaning.pictures ? qsTr("On, for words and pictures: %1 files read").arg(page.n(Meaning.status.read)) : qsTr("On, for words: %1 files read").arg(page.n(Meaning.status.read)))
                   : meaningView.look === "fetching" ? qsTr("On. The part it needs is being fetched.") : qsTr("On. %1 of %2 files read").arg(page.n(Meaning.status.read)).arg(page.n(Meaning.status.files))
                d: "M4 5h16v11H11l-4 4v-4H4z M8 9h8 M8 12h5"
                hueC: "#7C3AED"
                PushButton { text: Meaning.on ? qsTr("See what it knows") : qsTr("Look at it"); onClicked: page.view = "meaning" }
            }
        }

        // What the box finds: six cards with a switch each, and how a find looks
        Text { text: qsTr("What search finds"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
        Grid {
            id: findGrid
            width: parent.width
            columns: width > 640 ? 3 : 2
            spacing: 10
            Repeater {
                model: [{ key: "apps", title: qsTr("Apps"), hue: "#4F46E5", d: "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h6v6h-6z", hit: "Fi", rest: "les" },
                        { key: "settings", title: qsTr("Settings"), hue: "#7C3AED", d: "M12 8a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M12 2v3 M12 19v3 M4.2 4.2l2.1 2.1 M17.7 17.7l2.1 2.1 M2 12h3 M19 12h3 M4.2 19.8l2.1-2.1 M17.7 6.3l2.1-2.1", hit: "Night", rest: " light" },
                        { key: "names", title: qsTr("File names"), hue: "#0284C7", d: "M14 3H6v18h12V7z M14 3v4h4", hit: "Budget", rest: " 2027.xlsx" },
                        { key: "inside", title: qsTr("Inside files"), hue: "#D97706", d: "M14 3H6v18h12V7z M14 3v4h4 M9 12h6 M9 16h6", pre: "…the ", hit: "deposit", rest: " is paid back…" },
                        { key: "sums", title: qsTr("Sums"), hue: "#059669", d: "M5 9h14 M5 15h14", pre: "18% of 2,450 = ", hit: "441", rest: "" },
                        { key: "recent", title: qsTr("Recent things"), hue: "#64748B", d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3 2", pre: qsTr("Opened "), hit: qsTr("today"), rest: "" }]
                delegate: Rectangle {
                    id: findCard
                    required property var modelData
                    readonly property bool on: page.finds[modelData.key] !== false
                    width: (findGrid.width - (findGrid.columns - 1) * 10) / findGrid.columns
                    height: 92
                    radius: page.c.radius
                    color: page.c.card
                    border.width: 1; border.color: page.c.cardBorder
                    opacity: on ? 1 : 0.75
                    IconBox { x: 12; y: 12; d: findCard.modelData.d; hueC: findCard.modelData.hue }
                    Text { x: 52; y: 18; text: findCard.modelData.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    FSwitch {
                        anchors.right: parent.right; anchors.rightMargin: 12; y: 15
                        checked: findCard.on
                        enabled: SearchCenter.available
                        onToggled: (on) => page.set("find." + findCard.modelData.key, on)
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: findCard.modelData.title
                        Accessible.checked: checked
                    }
                    Rectangle {
                        x: 12; y: 52; width: parent.width - 24; height: 28
                        radius: page.c.square ? 0 : 5
                        color: page.mono ? page.c.bg : Qt.alpha(page.c.text, 0.05)
                        border.width: page.mono ? 1 : 0; border.color: page.c.text
                        Text {
                            x: 8; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 16; elide: Text.ElideRight
                            textFormat: Text.RichText
                            text: (findCard.modelData.pre || "") + (page.mono ? "<b><u>" : "<span style=\"background-color:" + (page.t.dark ? "#78350F" : "#FDE68A") + "\"><b>")
                                  + findCard.modelData.hit + (page.mono ? "</u></b>" : "</b></span>") + findCard.modelData.rest
                            color: findCard.on ? page.c.text : page.c.muted
                            font.family: page.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }
        }

        Row {
            width: parent.width
            spacing: 10
            // The keys that open it
            Card {
                width: (parent.width - 10) * 0.55
                CardTitle { text: qsTr("Open it") }
                Repeater {
                    model: [{ keys: ["Super"], then: qsTr("then type"), what: qsTr("The app grid, searching as you type") },
                            { keys: ["Super", "Space"], then: "", what: qsTr("Straight into search") },
                            { keys: ["Super", "S"], then: "", what: qsTr("The same, as on Windows") }]
                    delegate: Item {
                        required property var modelData
                        width: parent.width; height: 38
                        Row {
                            x: 16; anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            Repeater {
                                model: modelData.keys
                                delegate: Row {
                                    required property string modelData
                                    required property int index
                                    spacing: 6
                                    Text { visible: index > 0; anchors.verticalCenter: parent.verticalCenter; text: "+"; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                                    Rectangle {
                                        width: Math.max(26, keyLabel.implicitWidth + 16); height: 24
                                        radius: page.c.square ? 0 : 5
                                        color: page.mono ? page.c.bg : page.c.card
                                        border.width: 1; border.color: page.mono ? page.c.text : page.c.cardBorder
                                        Rectangle { visible: !page.mono; anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 1 } height: 2; radius: parent.radius; color: Qt.rgba(0, 0, 0, 0.12) }
                                        Text { id: keyLabel; anchors.centerIn: parent; text: modelData; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                                    }
                                }
                            }
                            Text { visible: modelData.then !== ""; anchors.verticalCenter: parent.verticalCenter; text: modelData.then; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        }
                        Text {
                            anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                            text: modelData.what; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                Item { width: 1; height: 8 }
                Text {
                    x: 16; width: parent.width - 32; wrapMode: Text.Wrap
                    text: qsTr("All windows side by side moved to Super+W. Keys can be changed in Keyboard & Mouse › Shortcuts.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                }
                Item { width: 1; height: 12 }
            }
            // How long recent things stay
            Card {
                width: (parent.width - 10) * 0.45
                CardTitle { text: qsTr("Keep recent things") }
                Item { width: 1; height: 6 }
                Segmented {
                    x: 16
                    options: [{ value: 7, label: qsTr("7 days") }, { value: 30, label: qsTr("30 days") }, { value: 90, label: qsTr("3 months") }, { value: 0, label: qsTr("Don’t keep") }]
                    current: page.s.recentDays === undefined ? 30 : page.s.recentDays
                    enabled: SearchCenter.available
                    onPicked: (v) => page.set("recentDays", v)
                }
                Item { width: 1; height: 10 }
                Item {
                    width: parent.width; height: Math.max(clearBtn.height, recentWords.implicitHeight)
                    Text {
                        id: recentWords
                        x: 16; width: parent.width - clearBtn.width - 44; wrapMode: Text.Wrap
                        text: qsTr("Files, apps and settings you opened. Private windows never show.")
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    PushButton { id: clearBtn; anchors.right: parent.right; anchors.rightMargin: 16; text: qsTr("Clear recent"); fontSize: 12; enabled: SearchCenter.available; onClicked: { SearchCenter.clearRecent(); page.host.toast(qsTr("Recent things cleared.")) } }
                }
                Item { width: 1; height: 14 }
            }
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("Mail’s messages are never in the index: the box offers “Search Mail for …”, and Mail searches them itself. Ask Professor shows in the box only while the assistant is on, and sees only a file you hand it.")
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    // =========================================================================================
    // What's searched: the home folder as a map, and the kinds of file
    // =========================================================================================
    Column {
        visible: page.view === "searched"
        width: parent.width
        spacing: 12

        Card {
            id: mapCard
            width: parent.width
            readonly property var folders: (page.st.folders || []).filter(f => f.name !== "(home)" && !f.name.startsWith("."))
            readonly property var namesOnly: (page.s.namesOnly || [])
            function depthOf(f) {
                const shortName = "~/" + f.name
                if (mapCard.namesOnly.indexOf(shortName) >= 0) return "names"
                if (["text", "pdf", "office", "code", "ebook"].indexOf(f.group) >= 0) return page.finds.inside === false ? "names" : "inside"
                if (["photo", "music"].indexOf(f.group) >= 0) return "details"
                return "names"
            }
            function fill(depth) {
                if (page.mono) return depth === "inside" ? page.c.text : depth === "details" ? Qt.alpha(page.c.text, 0.55) : Qt.alpha(page.c.text, 0.2)
                return depth === "inside" ? (page.t.dark ? "#2563EB" : "#3B82F6") : depth === "details" ? (page.t.dark ? "#3B5B8C" : "#93B4E8") : (page.t.dark ? "#334155" : "#CBD5E1")
            }
            function ink(depth) { return page.mono ? (depth === "names" ? page.c.text : page.c.bg) : (depth === "names" && !page.t.dark ? "#0F172A" : "#FFFFFF") }
            CardTitle {
                text: qsTr("Your home folder · %1 files").arg(page.n(page.st.files))
            }
            // The legend
            Flow {
                x: 16; width: parent.width - 32
                spacing: 14
                Repeater {
                    model: [["inside", qsTr("Names and what’s inside")], ["details", qsTr("Names and details")], ["names", qsTr("Names only")], ["out", qsTr("Left out")]]
                    delegate: Row {
                        required property var modelData
                        spacing: 6
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 11; height: 11; radius: page.c.square ? 0 : 2
                            color: modelData[0] === "out" ? "transparent" : mapCard.fill(modelData[0])
                            border.width: modelData[0] === "out" ? 1 : 0; border.color: page.c.muted
                        }
                        Text { text: modelData[1]; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
            Item { width: 1; height: 10 }
            // Two rows of blocks, each as wide as its share of the files
            Item {
                id: map
                x: 16; width: parent.width - 32; height: 236
                readonly property var rowA: mapCard.folders.slice(0, Math.min(4, mapCard.folders.length))
                readonly property var rowB: mapCard.folders.slice(rowA.length, rowA.length + 4)
                readonly property var out: [{ name: qsTr("Hidden folders"), sub: ".cache, .config, .ssh…" }, { name: qsTr("Mail, Passwords"), sub: qsTr("their apps search") }, { name: qsTr("Trash"), sub: "" }]
                function widths(list, total, reserve) {
                    const sum = list.reduce((a, f) => a + Math.sqrt(Math.max(1, f.files)), 0) || 1
                    const room = total - reserve - Math.max(0, list.length - 1) * 6
                    return list.map(f => Math.max(70, room * Math.sqrt(Math.max(1, f.files)) / sum))
                }
                Text {
                    visible: mapCard.folders.length === 0
                    anchors.centerIn: parent
                    text: SearchCenter.available ? qsTr("Search is still taking its first look") : qsTr("Search’s service isn’t running")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Row {
                    id: mapRowA
                    spacing: 6
                    readonly property var w: map.widths(map.rowA, map.width, 0)
                    Repeater {
                        model: map.rowA
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            readonly property string depth: mapCard.depthOf(modelData)
                            width: mapRowA.w[index] || 70; height: 128
                            radius: page.c.square ? 0 : 4
                            color: mapCard.fill(depth)
                            Column {
                                x: 10; anchors.bottom: parent.bottom; anchors.bottomMargin: 9
                                width: parent.width - 16
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.name; color: mapCard.ink(parent.parent.depth); font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text {
                                    width: parent.width; elide: Text.ElideRight
                                    text: page.n(modelData.files) + (parent.parent.depth === "names" ? " · " + qsTr("names only") : modelData.group === "photo" ? " · " + qsTr("dates, camera") : modelData.group === "music" ? " · " + qsTr("titles, artists") : "")
                                    color: mapCard.ink(parent.parent.depth); opacity: 0.85; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                                }
                            }
                            Accessible.role: Accessible.StaticText
                            Accessible.name: modelData.name + ", " + modelData.files
                        }
                    }
                }
                Row {
                    id: mapRowB
                    y: 136
                    spacing: 6
                    readonly property real outW: Math.min(map.width * 0.42, 3 * 96 + 12)
                    readonly property var w: map.widths(map.rowB, map.width, map.rowB.length ? outW + 6 : 0)
                    Repeater {
                        model: map.rowB
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            readonly property string depth: mapCard.depthOf(modelData)
                            width: mapRowB.w[index] || 70; height: 100
                            radius: page.c.square ? 0 : 4
                            color: mapCard.fill(depth)
                            Column {
                                x: 10; anchors.bottom: parent.bottom; anchors.bottomMargin: 8
                                width: parent.width - 16
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.name; color: mapCard.ink(parent.parent.depth); font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                Text { width: parent.width; elide: Text.ElideRight; text: page.n(modelData.files); color: mapCard.ink(parent.parent.depth); opacity: 0.85; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                        }
                    }
                    Repeater {
                        model: mapCard.folders.length ? map.out : []
                        delegate: Item {
                            id: outBox
                            required property var modelData
                            width: (mapRowB.outW - 12) / 3; height: 100
                            Shape {
                                anchors.fill: parent
                                ShapePath {
                                    strokeColor: page.c.muted; strokeWidth: 1; fillColor: "transparent"; strokeStyle: ShapePath.DashLine; dashPattern: [3, 3]
                                    startX: 0.5; startY: 0.5
                                    PathLine { x: outBox.width - 0.5; y: 0.5 } PathLine { x: outBox.width - 0.5; y: outBox.height - 0.5 }
                                    PathLine { x: 0.5; y: outBox.height - 0.5 } PathLine { x: 0.5; y: 0.5 }
                                }
                            }
                            Column {
                                x: 9; anchors.bottom: parent.bottom; anchors.bottomMargin: 8
                                width: parent.width - 14
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.name; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                                Text { visible: modelData.sub !== ""; width: parent.width; elide: Text.ElideRight; text: modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                            }
                        }
                    }
                }
            }
            Item { width: 1; height: 14 }
        }

        Row {
            width: parent.width
            spacing: 10
            // Words inside files, by kind
            Card {
                id: insideCard
                width: (parent.width - 10) / 2
                readonly property int most: Math.max(1, ...["text", "pdf", "office", "code", "ebook"].map(g => (page.groups[g] || {}).files || 0))
                CardTitle { text: qsTr("Inside files") }
                Repeater {
                    model: [{ g: "text", title: qsTr("Text and Markdown"), sub: "" },
                            { g: "pdf", title: qsTr("PDF"), sub: qsTr("Scans made searchable in Zirah Reader too") },
                            { g: "office", title: qsTr("Office documents"), sub: qsTr("Word, Excel, PowerPoint, LibreOffice") },
                            { g: "code", title: qsTr("Code"), sub: "" },
                            { g: "ebook", title: qsTr("E-books"), sub: qsTr("EPUB") }]
                    delegate: Column {
                        required property var modelData
                        width: insideCard.width
                        Divider {}
                        Row2 {
                            title: modelData.title; sub: modelData.sub
                            Row {
                                spacing: 10
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 70; height: 5; radius: 2.5
                                    color: page.mono ? page.c.bg : Qt.alpha(page.c.text, 0.1)
                                    border.width: page.mono ? 1 : 0; border.color: page.c.text
                                    Rectangle { width: parent.width * Math.min(1, ((page.groups[modelData.g] || {}).files || 0) / insideCard.most); height: parent.height; radius: 2.5; color: page.mono ? page.c.text : page.hueColor }
                                }
                                Text { width: 44; horizontalAlignment: Text.AlignRight; anchors.verticalCenter: parent.verticalCenter; text: page.n((page.groups[modelData.g] || {}).files); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                                FSwitch {
                                    anchors.verticalCenter: parent.verticalCenter
                                    checked: page.kinds[modelData.g] !== false && page.finds.inside !== false
                                    onToggled: (on) => page.set("kinds." + modelData.g, on)
                                    Accessible.role: Accessible.CheckBox; Accessible.name: modelData.title; Accessible.checked: checked
                                }
                            }
                        }
                    }
                }
            }
            // Pictures, music and video: details, places, words in pictures
            Card {
                id: mediaCard
                width: (parent.width - 10) / 2
                CardTitle { text: qsTr("Pictures, music and video") }
                Repeater {
                    model: [{ k: "photo", g: "photo", title: qsTr("Dates, camera and size"), sub: "" },
                            { k: "places", g: "", title: qsTr("Where photos were taken"), sub: qsTr("Off: places stay out of search") },
                            { k: "ocr", g: "", title: qsTr("Words in pictures"), sub: qsTr("Reads screenshots and scans here; uses more power") },
                            { k: "music", g: "music", title: qsTr("Titles, artists and albums"), sub: qsTr("From the files’ own tags") }]
                    delegate: Column {
                        required property var modelData
                        width: mediaCard.width
                        Divider {}
                        Row2 {
                            title: modelData.title
                            sub: modelData.k === "places" && page.kinds.places === true ? qsTr("On: places are kept in your index only") : modelData.sub
                            Row {
                                spacing: 10
                                Text { visible: modelData.g !== ""; anchors.verticalCenter: parent.verticalCenter; text: page.n((page.groups[modelData.g] || {}).files); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                                FSwitch {
                                    anchors.verticalCenter: parent.verticalCenter
                                    checked: modelData.k === "places" || modelData.k === "ocr" ? page.kinds[modelData.k] === true : page.kinds[modelData.k] !== false
                                    onToggled: (on) => page.set("kinds." + modelData.k, on)
                                    Accessible.role: Accessible.CheckBox; Accessible.name: modelData.title; Accessible.checked: checked
                                }
                            }
                        }
                    }
                }
                Divider {}
                Text {
                    x: 16; width: parent.width - 32; wrapMode: Text.Wrap
                    topPadding: 10; bottomPadding: 12
                    text: qsTr("Videos are found by name, size and date.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
    }

    // =========================================================================================
    // Left out: the tree, your list, what's always left out
    // =========================================================================================
    Column {
        visible: page.view === "leftout"
        width: parent.width
        spacing: 12
        readonly property var mine: page.s.leftOut || []

        Row {
            width: parent.width
            spacing: 10
            Card {
                id: treeCard
                width: (parent.width - 10) * 0.44
                CardTitle { text: qsTr("Your home folder") }
                Repeater {
                    model: SearchCenter.tree
                    delegate: Item {
                        required property var modelData
                        width: treeCard.width; height: 30
                        readonly property bool struck: modelData.state === "yours" || modelData.state === "always"
                        Text {
                            visible: modelData.depth > 0
                            x: 16 + (modelData.depth - 1) * 20; anchors.verticalCenter: parent.verticalCenter
                            text: "├"; color: page.c.muted; font.family: page.t.monoFont; font.pixelSize: Theme.fs(13)
                        }
                        Glyph {
                            x: 16 + modelData.depth * 20 + (modelData.depth > 0 ? 2 : 0); anchors.verticalCenter: parent.verticalCenter
                            px: 15
                            d: modelData.pattern ? "M8 6l-5 6 5 6 M16 6l5 6-5 6" : "M3 6h6l2 2h10v11H3z"
                            ink: parent.struck ? page.c.muted : (page.mono ? page.c.text : page.hue.ink)
                        }
                        Text {
                            x: 16 + modelData.depth * 20 + 24; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - 96; elide: Text.ElideRight
                            text: modelData.name
                            font.strikeout: parent.struck
                            color: parent.struck ? page.c.muted : page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        Pill {
                            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                            text: ({ searched: qsTr("Searched"), names: qsTr("Names only"), yours: qsTr("Your list"), always: qsTr("Always") })[modelData.state] || ""
                            tone: ({ searched: "good", names: "blue", yours: "amber", always: "grey" })[modelData.state] || "grey"
                        }
                    }
                }
                Item { width: 1; height: 10 }
            }
            Column {
                width: (parent.width - 10) * 0.56
                spacing: 10
                Card {
                    id: listCard
                    width: parent.width
                    readonly property var mine: page.s.leftOut || []
                    CardTitle { text: qsTr("Your list"); note: listCard.mine.length === 1 ? qsTr("1 folder") : qsTr("%1 folders").arg(listCard.mine.length) }
                    Repeater {
                        model: listCard.mine
                        delegate: Column {
                            required property string modelData
                            width: listCard.width
                            readonly property bool pattern: modelData.indexOf("/**/") >= 0
                            Divider {}
                            Item {
                                width: parent.width; height: 36
                                Glyph { x: 16; anchors.verticalCenter: parent.verticalCenter; px: 15; d: parent.parent.pattern ? "M8 6l-5 6 5 6 M16 6l5 6-5 6" : "M3 6h6l2 2h10v11H3z"; ink: page.c.muted }
                                Text {
                                    x: 40; anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - x - noteText2.implicitWidth - 64; elide: Text.ElideMiddle
                                    text: modelData; color: page.c.text; font.family: page.t.monoFont; font.pixelSize: Theme.fs(12)
                                }
                                Text {
                                    id: noteText2
                                    anchors.right: removeX.left; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                                    text: parent.parent.pattern ? qsTr("every one inside %1").arg(modelData.split("/**/")[0].split("/").pop()) : ""
                                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                                }
                                Rectangle {
                                    id: removeX
                                    anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                                    width: 22; height: 22; radius: page.c.square ? 0 : 11
                                    color: xMouse.containsMouse ? page.c.hover : "transparent"
                                    Glyph { anchors.centerIn: parent; px: 12; line: 2.4; d: "M6 6l12 12 M18 6L6 18"; ink: page.c.muted }
                                    MouseArea {
                                        id: xMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                        onClicked: SearchCenter.takeBack(modelData)
                                        Accessible.role: Accessible.Button; Accessible.name: qsTr("Search %1 again").arg(modelData)
                                    }
                                    HoverTip { target: removeX; hovered: xMouse.containsMouse; text: qsTr("Remove") }
                                }
                            }
                        }
                    }
                    // Drop a folder here
                    Item {
                        width: parent.width; height: 58
                        Rectangle {
                            id: dropZone
                            x: 14; y: 8; width: parent.width - 28; height: 42
                            radius: page.c.square ? 0 : 8
                            color: drop.containsDrag ? page.hue.soft : "transparent"
                            Shape {
                                anchors.fill: parent
                                ShapePath {
                                    strokeColor: drop.containsDrag ? page.hueColor : page.c.muted; strokeWidth: 1; fillColor: "transparent"; strokeStyle: ShapePath.DashLine; dashPattern: [4, 3]
                                    startX: 0.5; startY: 0.5
                                    PathLine { x: dropZone.width - 0.5; y: 0.5 } PathLine { x: dropZone.width - 0.5; y: dropZone.height - 0.5 }
                                    PathLine { x: 0.5; y: dropZone.height - 0.5 } PathLine { x: 0.5; y: 0.5 }
                                }
                            }
                            Text {
                                anchors.centerIn: parent
                                width: parent.width - 24; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                                text: qsTr("+  Drop a folder here, or Add a folder… above")
                                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                            }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.addFolder() }
                            DropArea {
                                id: drop
                                anchors.fill: parent
                                onDropped: (ev) => {
                                    for (const u of (ev.urls || [])) {
                                        const p = decodeURIComponent(String(u).replace(/^file:\/\//, ""))
                                        if (p) SearchCenter.leaveOut(p)
                                    }
                                }
                            }
                        }
                    }
                }
                Card {
                    id: alwaysCard
                    width: parent.width
                    CardTitle { text: qsTr("Always left out") }
                    Repeater {
                        model: [[qsTr("Hidden folders"), ".cache, .config, .ssh, .gnupg…"], [qsTr("Zirah Passwords and the keyring"), qsTr("never readable by search")],
                                [qsTr("Mail’s messages"), qsTr("Mail searches them itself")], [qsTr("Firefox’s profile"), qsTr("bookmarks and history stay in Firefox")],
                                [qsTr("The Trash"), ""], [qsTr("Lockers’ boxes and machines"), qsTr("other systems")]]
                        delegate: Column {
                            required property var modelData
                            width: alwaysCard.width
                            Divider {}
                            Item {
                                width: parent.width; height: 34
                                Glyph { x: 16; anchors.verticalCenter: parent.verticalCenter; px: 14; d: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3"; ink: page.c.muted }
                                Text { x: 40; anchors.verticalCenter: parent.verticalCenter; width: parent.width * 0.56 - 40; elide: Text.ElideRight; text: modelData[0]; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
                                Text { x: parent.width * 0.56 + 4; anchors.verticalCenter: parent.verticalCenter; width: parent.width * 0.44 - 18; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: modelData[1]; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                        }
                    }
                    Item { width: 1; height: 6 }
                }
            }
        }
        Row {
            spacing: 8
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Kinds left out"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Item { width: 4; height: 1 }
            Repeater {
                model: [".iso", ".img", ".qcow2", ".vmdk", ".vdi"]
                delegate: Rectangle {
                    required property string modelData
                    anchors.verticalCenter: parent.verticalCenter
                    width: kindText.implicitWidth + 16; height: 24
                    radius: page.c.square ? 0 : 6
                    color: page.mono ? page.c.bg : page.c.card
                    border.width: 1; border.color: page.mono ? page.c.text : page.c.cardBorder
                    Text { id: kindText; anchors.centerIn: parent; text: modelData; color: page.c.text; font.family: page.t.monoFont; font.pixelSize: Theme.fs(11.5) }
                }
            }
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Disk images: names only, never opened."); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
    }

    // =========================================================================================
    // Drives, shares and boxes
    // =========================================================================================
    Grid {
        id: driveGrid
        visible: page.view === "drives"
        width: parent.width
        columns: width > 700 ? 3 : 2
        spacing: 10
        readonly property real cardW: (width - (columns - 1) * spacing) / columns
        readonly property var cards: {
            const out = []
            const d = SearchCenter.disk
            out.push({ art: "disk", title: qsTr("This computer’s disk"), sub: (d.encrypted ? qsTr("Encrypted") : qsTr("Not encrypted")) + " · " + qsTr("%1 GB").arg(Math.round(d.sizeGB || 0)),
                       body: d.encrypted ? qsTr("Searched. The index lives inside it, so it’s locked whenever the disk is.") : qsTr("Searched. The index lives in your home folder, readable by you alone."),
                       pill: qsTr("Searched"), tone: "good", pd: "M5 12l5 5 9-10" })
            for (const v of (page.st.drives || []))
                out.push({ art: "stick", title: qsTr("Drive “%1”").arg(v.label), sub: (v.fs || "").toUpperCase() + " · " + qsTr("plugged in"),
                           body: qsTr("Names only while it’s in, kept in memory (%1 names). Nothing is written to it; it’s forgotten when you take it out.").arg(page.n(v.names)),
                           pill: qsTr("Names, while plugged in"), tone: "blue", pd: "M12 3v10 M8 9h8 M9 13h6v4H9z" })
            for (const x of (page.st.notSearched || [])) {
                if (x.kind === "locked")
                    out.push({ art: "locked", title: qsTr("Drive “%1”").arg(x.label || ""), sub: qsTr("Encrypted · locked"),
                               body: qsTr("Searched only while unlocked: names, in memory. Locking it drops them straight away."),
                               pill: qsTr("Locked: not searched"), tone: "amber", pd: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3" })
                else if (x.kind === "network")
                    out.push({ art: "share", title: x.title, sub: qsTr("Network folder"),
                               body: qsTr("Never searched: it’s slow, and holds other people’s files. Search it in Files while it’s open."),
                               pill: qsTr("Not searched"), tone: "grey", pd: "M6 6l12 12 M18 6L6 18" })
            }
            if ((page.st.drives || []).length === 0)
                out.push({ art: "stick", title: qsTr("Drives you plug in"), sub: qsTr("None plugged in now"),
                           body: qsTr("Names only while one is in, kept in memory. Nothing is written to it; it’s forgotten when you take it out."),
                           pill: qsTr("Names, while plugged in"), tone: "blue", pd: "M12 3v10 M8 9h8 M9 13h6v4H9z" })
            const boxes = SearchCenter.boxes || []
            if (boxes.length === 0)
                out.push({ art: "box", title: qsTr("Linux boxes"), sub: qsTr("Lockers"),
                           body: qsTr("A box’s apps show in search. It sees only your visible folders, which are searched already; its own files aren’t."),
                           pill: qsTr("Its apps only"), tone: "good", pd: "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h6v6h-6z" })
            for (const b of boxes)
                out.push({ art: "box", title: b.name, sub: qsTr("Lockers · Linux box"), hue: b.hue,
                           body: qsTr("Its %1 apps show in search. It sees only your visible folders, which are searched already; its own files aren’t.").arg(b.apps),
                           pill: qsTr("Its apps only"), tone: "good", pd: "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h6v6h-6z" })
            out.push({ art: "vm", title: qsTr("Virtual machines and containers"), sub: qsTr("Lockers"),
                       body: qsTr("Never searched: they’re other systems, with files of their own."),
                       pill: qsTr("Not searched"), tone: "grey", pd: "M6 6l12 12 M18 6L6 18" })
            return out
        }
        Repeater {
            model: driveGrid.cards
            delegate: Rectangle {
                id: dc
                required property var modelData
                width: driveGrid.cardW; height: 230
                radius: page.c.radius
                color: page.c.card
                border.width: 1; border.color: page.c.cardBorder
                // The drawing
                Rectangle {
                    x: 12; y: 12; width: parent.width - 24; height: 74
                    radius: page.c.square ? 0 : 8
                    color: page.mono ? page.c.bg : Qt.alpha(page.c.text, 0.05)
                    border.width: page.mono ? 1 : 0; border.color: page.c.text
                    Shape {
                        id: art
                        anchors.centerIn: parent
                        width: 120; height: 56
                        preferredRendererType: Shape.CurveRenderer
                        readonly property color lineC: page.mono ? page.c.text : page.c.muted
                        readonly property color fillC: page.mono ? page.c.text : (dc.modelData.hue || "#2563EB")
                        readonly property color lockC: page.mono ? page.c.text : (dc.modelData.art === "disk" ? "#16A34A" : "#F59E0B")
                        // disk: a drive with two squares and a lock
                        ShapePath { strokeColor: dc.modelData.art === "disk" ? art.lineC : "transparent"; strokeWidth: 2; fillColor: "transparent"
                                    PathSvg { path: "M14 12h86v32H14z M100 22h5v12h-5" } }
                        ShapePath { strokeColor: "transparent"; fillColor: dc.modelData.art === "disk" ? art.lineC : "transparent"
                                    PathSvg { path: "M20 18h14v20H20z M38 18h14v20H38z" } }
                        ShapePath { strokeColor: dc.modelData.art === "disk" || dc.modelData.art === "locked" ? art.lockC : "transparent"; strokeWidth: 2.4
                                    fillColor: dc.modelData.art === "disk" || dc.modelData.art === "locked" ? Qt.alpha(art.lockC, 0.35) : "transparent"
                                    PathSvg { path: dc.modelData.art === "disk" ? "M64 26h16v14H64z M67 26v-5a5 5 0 0 1 10 0v5" : "M86 26h18v18H86z M89 26v-6a6 6 0 0 1 12 0v6" } }
                        // a USB stick
                        ShapePath { strokeColor: dc.modelData.art === "stick" ? art.lineC : "transparent"; strokeWidth: 2
                                    fillColor: dc.modelData.art === "stick" ? art.fillC : "transparent"
                                    PathSvg { path: "M20 16h62v24H20z" } }
                        ShapePath { strokeColor: dc.modelData.art === "stick" ? art.lineC : "transparent"; strokeWidth: 2; fillColor: "transparent"
                                    PathSvg { path: "M82 21h18v14H82z" } }
                        // a locked drive
                        ShapePath { strokeColor: dc.modelData.art === "locked" ? art.lineC : "transparent"; strokeWidth: 2; fillColor: "transparent"
                                    PathSvg { path: "M10 10h76v36H10z M18 36h44" } }
                        // a network share: a screen and a folder
                        ShapePath { strokeColor: dc.modelData.art === "share" ? art.lineC : "transparent"; strokeWidth: 2; fillColor: "transparent"
                                    PathSvg { path: "M8 8h44v30H8z M22 46h16 M30 38v8 M56 24h10 M70 24h6" } }
                        ShapePath { strokeColor: "transparent"; fillColor: dc.modelData.art === "share" ? art.fillC : "transparent"
                                    PathSvg { path: "M80 14h12l4 4h18v26H80z" } }
                        // a box (Lockers)
                        ShapePath { strokeColor: dc.modelData.art === "box" ? art.lineC : "transparent"; strokeWidth: 2; fillColor: "transparent"; joinStyle: ShapePath.RoundJoin
                                    PathSvg { path: "M60 4l26 12v26L60 54 34 42V16z M34 16l26 12 26-12 M60 28v26" } }
                        ShapePath { strokeColor: "transparent"; fillColor: dc.modelData.art === "box" ? art.fillC : "transparent"
                                    PathSvg { path: "M52 30l6 3v7l-6-3z" } }
                        // a machine's window
                        ShapePath { strokeColor: dc.modelData.art === "vm" ? art.lineC : "transparent"; strokeWidth: 2; fillColor: "transparent"
                                    PathSvg { path: "M26 6h68v44H26z M26 14h68 M32 10h.01 M37 10h.01 M32 20h56v24H32z" } }
                    }
                }
                Column {
                    x: 14; y: 98; width: parent.width - 28
                    spacing: 2
                    Text { width: parent.width; elide: Text.ElideRight; text: dc.modelData.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: dc.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    Item { width: 1; height: 6 }
                    Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 4; elide: Text.ElideRight; text: dc.modelData.body; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Pill { x: 14; anchors.bottom: parent.bottom; anchors.bottomMargin: 12; text: dc.modelData.pill; tone: dc.modelData.tone; d: dc.modelData.pd }
            }
        }
    }
    Rectangle {
        visible: page.view === "drives"
        width: parent.width; height: sealedText.implicitHeight + 24
        radius: page.c.radius
        color: page.c.card
        border.width: 1; border.color: page.c.cardBorder
        IconBox { x: 12; anchors.verticalCenter: parent.verticalCenter; d: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z"; hueC: "#16A34A" }
        Text {
            id: sealedText
            x: 54; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 70; wrapMode: Text.Wrap
            textFormat: Text.StyledText
            text: qsTr("<b>The sealed system isn’t indexed.</b> Apps come from the lists the system, Zirah Store and your boxes already keep; settings from Control Panel’s own list. Nothing in /usr needs a crawler.")
            color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    // =========================================================================================
    // Speed and battery: today's work, hour by hour, and when search waits
    // =========================================================================================
    Column {
        visible: page.view === "speed"
        width: parent.width
        spacing: 12

        Card {
            id: chartCard
            width: parent.width
            readonly property var work: page.st.work || []
            readonly property real most: Math.max(1000, ...work.map(w => w.cpuMs || 0))
            readonly property int firstHour: page.st.firstLook ? new Date(page.st.firstLook * 1000).getHours() : -1
            readonly property bool firstToday: page.st.firstLook ? new Date(page.st.firstLook * 1000).toDateString() === new Date().toDateString() : false
            Item {
                width: parent.width; height: 48
                Text { x: 16; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Search’s work today"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Row {
                    anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Text { anchors.baseline: memText.baseline; text: Number(page.st.cpuPercent || 0).toLocaleString(Qt.locale(), "f", (page.st.cpuPercent || 0) < 10 ? 1 : 0) + "%"; color: page.mono ? page.c.text : page.hueColor; font.family: page.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold }
                    Text { id: memText; text: qsTr("of the processor · %1 MB memory at most").arg(Math.round(page.st.memoryMB || 0)); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
            Item {
                id: chart
                x: 16; width: parent.width - 32; height: 150
                readonly property real colW: width / 24
                readonly property int nowHour: new Date().getHours()
                Repeater {
                    model: 24
                    delegate: Item {
                        required property int index
                        readonly property var w: chartCard.work[index] || ({})
                        x: index * chart.colW; width: chart.colW; height: chart.height - 22
                        // The first look, marked
                        Rectangle {
                            visible: chartCard.firstToday && index === chartCard.firstHour
                            anchors.fill: parent
                            color: page.mono ? "transparent" : Qt.alpha(page.c.text, 0.05)
                            border.width: page.mono ? 1 : 0; border.color: page.c.text
                        }
                        Rectangle {
                            anchors.bottom: parent.bottom
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: parent.width - 6
                            height: Math.max(index <= chart.nowHour ? 2 : 0, (parent.height - 22) * (parent.w.cpuMs || 0) / chartCard.most)
                            radius: page.c.square ? 0 : 2
                            color: index > chart.nowHour ? "transparent" : (page.mono ? page.c.text : page.hueColor)
                            opacity: (parent.w.cpuMs || 0) > 0 ? 1 : 0.35
                        }
                    }
                }
                Text {
                    visible: chartCard.firstToday && chartCard.firstHour >= 0
                    x: Math.min(chart.width - width, Math.max(0, (chartCard.firstHour + 0.5) * chart.colW - width / 2)); y: 0
                    text: qsTr("First look")
                    color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                }
                Rectangle { y: chart.height - 22; width: parent.width; height: 1; color: page.c.divider }
                Repeater {
                    model: [0, 6, 12, 18]
                    delegate: Text {
                        required property int modelData
                        x: modelData * chart.colW + 2; y: chart.height - 18
                        text: (modelData < 10 ? "0" : "") + modelData
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                    }
                }
            }
            Row {
                x: 16; spacing: 6
                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 10; height: 10; radius: page.c.square ? 0 : 2; color: page.mono ? page.c.text : page.hueColor }
                Text { text: qsTr("Processor time search took, each hour"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
            }
            Item { width: 1; height: 14 }
        }

        Card {
            width: parent.width
            Row2 {
                title: qsTr("On battery"); sub: qsTr("Search waits when the battery runs low")
                d: "M3 8h16v8H3z M21 11v2 M7 11h5"; hueC: "#16A34A"
                Segmented {
                    options: [{ value: "keep", label: qsTr("Keep going") }, { value: "below50", label: qsTr("Pause below 50%") }, { value: "always", label: qsTr("Always pause") }]
                    current: page.s.battery || "below50"
                    enabled: SearchCenter.available
                    onPicked: (v) => page.set("battery", v)
                }
            }
            Divider {}
            Row2 {
                title: qsTr("Only when the computer isn’t busy"); sub: qsTr("It steps aside at once when you need the processor or the disk")
                d: "M4 16a8 8 0 0 1 16 0 M12 16l4-5"; hueC: "#4F46E5"
                FSwitch { checked: page.s.notBusy !== false; onToggled: (on) => page.set("notBusy", on); Accessible.role: Accessible.CheckBox; Accessible.name: qsTr("Only when the computer isn’t busy"); Accessible.checked: checked }
            }
            Divider {}
            Row2 {
                title: qsTr("Pause during full-screen apps and calls"); sub: qsTr("Games, films, presenting, and while the microphone or camera is on")
                d: "M4 5h16v14H4z M9 9v6l5-3z"; hueC: "#DB2777"
                FSwitch { checked: page.s.pauseFullscreen !== false; onToggled: (on) => page.set("pauseFullscreen", on); Accessible.role: Accessible.CheckBox; Accessible.name: qsTr("Pause during full-screen apps and calls"); Accessible.checked: checked }
            }
        }
        Item {
            width: parent.width; height: Math.max(speedBtns.height, speedWords.implicitHeight)
            Text {
                id: speedWords
                width: parent.width - speedBtns.width - 20; wrapMode: Text.Wrap
                anchors.verticalCenter: parent.verticalCenter
                text: page.paused ? (page.st.reason || qsTr("Paused")) : qsTr("Its service runs as you, at the lowest priority for the processor and the disk.")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }
            Row {
                id: speedBtns
                anchors.right: parent.right
                spacing: 8
                PushButton {
                    text: qsTr("Rebuild the index…")
                    enabled: SearchCenter.available
                    onClicked: page.host.confirm.ask(qsTr("Rebuild the search index?"),
                                                     qsTr("Search forgets what it knows and takes a fresh look at your files. Your files and settings stay as they are; finding things inside files takes a while again."),
                                                     qsTr("Rebuild"), () => SearchCenter.rebuild(), { danger: false })
                }
            }
        }
    }

    // =========================================================================================
    // How it works: the pieces, and who can use the index
    // =========================================================================================
    Column {
        visible: page.view === "how"
        width: parent.width
        spacing: 12
        Card {
            id: howCard
            width: parent.width
            height: 340
            readonly property real innerW: width - 32
            Item { width: 1; height: 18 }
            Item {
                id: dia
                x: 16; width: howCard.innerW; height: 300
                readonly property real nw: 172
                readonly property real col: (width - nw) / 3
                // The lines first, under the boxes
                Shape {
                    id: lines
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    readonly property color lc: page.mono ? page.c.text : page.c.muted
                    readonly property color rc: page.mono ? page.c.text : "#EF4444"
                    // folders → service → index → box
                    ShapePath { strokeColor: lines.lc; strokeWidth: 1.5; fillColor: "transparent"
                                startX: dia.nw; startY: 32; PathLine { x: dia.col; y: 32 } }
                    ShapePath { strokeColor: lines.lc; strokeWidth: 1.5; fillColor: "transparent"
                                startX: dia.col + dia.nw; startY: 32; PathLine { x: 2 * dia.col; y: 32 } }
                    ShapePath { strokeColor: lines.lc; strokeWidth: 1.5; fillColor: "transparent"
                                startX: 2 * dia.col + dia.nw; startY: 32; PathCubic { x: 3 * dia.col; y: 122; control1X: 2 * dia.col + 190; control1Y: 32; control2X: 3 * dia.col - 40; control2Y: 122 } }
                    // service ↓ sealed readers
                    ShapePath { strokeColor: lines.lc; strokeWidth: 1.5; fillColor: "transparent"
                                startX: dia.col + dia.nw / 2; startY: 66; PathLine { x: dia.col + dia.nw / 2; y: 150 } }
                    // drives (dashed) → service
                    ShapePath { strokeColor: lines.lc; strokeWidth: 1.5; fillColor: "transparent"; strokeStyle: ShapePath.DashLine; dashPattern: [4, 3]
                                startX: dia.nw; startY: 140; PathCubic { x: dia.col + 10; y: 64; control1X: dia.col - 20; control1Y: 140; control2X: dia.col; control2Y: 90 } }
                    // lists → box
                    ShapePath { strokeColor: lines.lc; strokeWidth: 1.5; fillColor: "transparent"
                                startX: 2 * dia.col + dia.nw; startY: 182; PathCubic { x: 3 * dia.col; y: 140; control1X: 2 * dia.col + 190; control1Y: 182; control2X: 3 * dia.col - 40; control2Y: 140 } }
                    // box ↓ Ask Professor (dashed: your pick only)
                    ShapePath { strokeColor: lines.lc; strokeWidth: 1.5; fillColor: "transparent"; strokeStyle: ShapePath.DashLine; dashPattern: [4, 3]
                                startX: 3 * dia.col + dia.nw / 2; startY: 162; PathLine { x: 3 * dia.col + dia.nw / 2; y: 226 } }
                    // the internet: never (red, dashed, crossed)
                    ShapePath { strokeColor: lines.rc; strokeWidth: 1.5; fillColor: "transparent"; strokeStyle: ShapePath.DashLine; dashPattern: [4, 3]
                                startX: dia.nw; startY: 262; PathCubic { x: dia.col + 30; y: 64; control1X: dia.col - 10; control1Y: 262; control2X: dia.col + 20; control2Y: 150 } }
                    // index ✕ Ask Professor (never)
                    ShapePath { strokeColor: lines.rc; strokeWidth: 1.5; fillColor: "transparent"; strokeStyle: ShapePath.DashLine; dashPattern: [4, 3]
                                startX: 2 * dia.col + dia.nw; startY: 50; PathCubic { x: 3 * dia.col; y: 250; control1X: 3 * dia.col - 30; control1Y: 60; control2X: 2 * dia.col + 200; control2Y: 250 } }
                    ShapePath { strokeColor: lines.rc; strokeWidth: 2.2; fillColor: "transparent"
                                startX: dia.col - 6; startY: 196; PathLine { x: dia.col + 4; y: 206 } PathMove { x: dia.col + 4; y: 196 } PathLine { x: dia.col - 6; y: 206 } }
                    ShapePath { strokeColor: lines.rc; strokeWidth: 2.2; fillColor: "transparent"
                                startX: 3 * dia.col - 40; startY: 176; PathLine { x: 3 * dia.col - 30; y: 186 } PathMove { x: 3 * dia.col - 30; y: 176 } PathLine { x: 3 * dia.col - 40; y: 186 } }
                }
                Text { visible: dia.col - dia.nw > 64; x: dia.nw + 6; y: 14; text: qsTr("changes"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                Text { visible: dia.col - dia.nw > 64; x: dia.col + dia.nw + 6; y: 14; text: qsTr("words"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                Text { x: dia.col + dia.nw / 2 + 8; y: 100; text: qsTr("one file, then its words"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                Text { x: 3 * dia.col - 34; y: 70; text: qsTr("asks"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                Text { x: dia.col - 34; y: 210; text: qsTr("no network"); color: page.redInk; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                Text { x: 3 * dia.col - 20; y: 196; text: qsTr("never"); color: page.redInk; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                Text { x: 3 * dia.col + dia.nw / 2 + 8; y: 186; text: qsTr("your pick only"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }

                Node { x: 0; y: 0; title: qsTr("Your folders"); sub: qsTr("As you change them"); d: "M3 6h6l2 2h10v11H3z" }
                Node { x: dia.col; y: 0; hot: true; title: qsTr("Search service"); sub: qsTr("Runs as you, lowest priority, no network"); d: "M12 3v4 M12 17v4 M3 12h4 M17 12h4 M6 6l2.5 2.5 M15.5 15.5L18 18 M6 18l2.5-2.5 M15.5 8.5L18 6"; hueC: "#2563EB" }
                Node { x: 2 * dia.col; y: 0; hot: true; title: qsTr("The index"); sub: qsTr("SQLite, in your home, on the encrypted disk"); d: "M4 6h16 M4 12h16 M4 18h16"; hueC: "#059669" }
                Node { x: 0; y: 108; title: qsTr("Drives you plug in"); sub: qsTr("Names only, in memory"); d: "M12 3v10 M8 9h8 M9 13h6v4H9z" }
                Node { x: dia.col; y: 150; title: qsTr("Sealed readers"); sub: qsTr("Text, PDF, office files, photo details; one file at a time"); d: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z"; hueC: "#4F46E5" }
                Node { x: 2 * dia.col; y: 150; title: qsTr("App and settings lists"); sub: qsTr("The system’s, the store’s and boxes’; Control Panel’s"); d: "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h6v6h-6z"; hueC: "#7C3AED" }
                Node { x: 3 * dia.col; y: 96; hot: true; title: qsTr("The search box"); sub: qsTr("Super+Space"); d: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20"; hueC: "#2563EB" }
                Node { x: 3 * dia.col; y: 226; title: qsTr("Ask Professor"); sub: qsTr("Only a file you hand it"); d: "M12 3l1.8 5.2L19 10l-5.2 1.8L12 17l-1.8-5.2L5 10l5.2-1.8z"; hueC: "#9333EA" }
                Node { x: 0; y: 228; danger: true; title: qsTr("The internet"); sub: qsTr("Never reached"); d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18" }
            }
        }
        Row {
            width: parent.width
            spacing: 10
            Repeater {
                model: [{ d: "M8 6l-5 6 5 6 M16 6l5 6-5 6", hue: "#2563EB", title: qsTr("Why Zirah’s own"),
                          body: qsTr("Tracker (GNOME’s) brings GStreamer and 28 libraries; Baloo (KDE’s) 13 KDE ones. Zirah uses SQLite, already in the system for Audio.") },
                        { d: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z", hue: "#16A34A", title: qsTr("Never online"),
                          body: qsTr("Its service has no network at all (systemd: AF_UNIX only), and reads files only through sealed readers.") },
                        { d: "M9 11a4 4 0 1 0 0-8a4 4 0 1 0 0 8z M2 21c0-3.9 3.1-7 7-7s7 3.1 7 7 M17 4a3 3 0 0 1 0 6 M19 14c1.8.7 3 2.5 3 4.6", hue: "#7C3AED", title: qsTr("One index per person"),
                          body: qsTr("Each account has its own, in its own home. Nobody else’s files ever show, and the AI never reads it.") }]
                delegate: Rectangle {
                    required property var modelData
                    width: (parent.width - 20) / 3; height: Math.max(110, howBody.implicitHeight + 44)
                    radius: page.c.radius
                    color: page.c.card
                    border.width: 1; border.color: page.c.cardBorder
                    IconBox { x: 12; y: 12; d: modelData.d; hueC: modelData.hue }
                    Text { x: 52; y: 14; width: parent.width - 64; text: modelData.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { id: howBody; x: 52; y: 34; width: parent.width - 64; wrapMode: Text.Wrap; text: modelData.body; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
        }
    }
}
