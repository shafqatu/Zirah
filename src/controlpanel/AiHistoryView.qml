import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "AiPaint.js" as AiPaint

// Control Panel › AI Assistant › History (the canvas board AIRecords,
// "History settings"): your own answers, on this computer only. The last 36
// days with the cut-off drawn, how long answers are kept as calendar pictures,
// the lock (each person's own keyring) and what isn't kept, and deleting it
// all. Past answers open in Ask Professor (zirah-ask --history); nothing here
// opens the answers themselves: only their count, size and days.
Column {
    id: view
    property var page                         // AiPage, for the way back
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var ai: AiPaint.ai(t, c)
    readonly property var tone: AiPaint.tones(t, c)
    readonly property var ic: AiPaint.icons
    readonly property int keep: AiHistory.keepDays
    readonly property var days: AiHistory.count >= 0 ? AiHistory.perDay(36) : []
    readonly property int most: Math.max(1, ...days.map((d) => d.count))

    function pastAnswers() {
        const why = ControlPanel.openAppWith("org.zirah.Ask", ["--history"], "zirah-ask")
        if (why && host) host.toast(why)
    }
    // Keeping answers for less deletes the older ones at once: ask first
    function setKeep(n) {
        if (n === keep) return
        const now = Date.now() / 1000
        // Starred chats and chats in a project stay whatever is chosen; "until deleted" (-1) loses nothing
        const lost = n < 0 ? 0 : n === 0 ? AiHistory.index.filter((e) => !e.keep).length : AiHistory.index.filter((e) => !e.keep && e.t < now - n * 86400).length
        if (lost === 0 || !host) { AiHistory.keepDays = n; return }
        host.confirm.ask(n === 0 ? qsTr("Stop keeping answers?") : qsTr("Keep answers for %1?").arg(n === 1 ? qsTr("1 day") : qsTr("%1 days").arg(n)),
                         n === 0 ? qsTr("The answers kept now (%1) are deleted, and new ones go when you close Ask Professor. This can’t be undone.").arg(lost)
                         : lost === 1 ? qsTr("1 answer is older than that, and it’s deleted now. This can’t be undone.")
                         : qsTr("%1 answers are older than that, and they’re deleted now. This can’t be undone.").arg(lost),
                         qsTr("Delete and change"), () => { AiHistory.keepDays = n })
    }

    // ---- the way back, the name, and Past answers --------------------------------------
    NetHead {
        page: view.page
        crumbs: [{ label: qsTr("Professor"), view: "" }]
        title: qsTr("History")
        sub: qsTr("Your own answers, on this computer only.")
        AiButton { text: qsTr("Past answers"); icon: view.ic.history; onClicked: view.pastAnswers() }
    }

    // ---- the last 36 days, with the cut-off ----------------------------------------------
    PageHero {
        width: parent.width
        hue: AiPaint.AI
        padding: 18
        Column {
            width: parent.width
            spacing: 8
            Flow {
                width: parent.width
                spacing: 10
                Text {
                    text: view.keep < 0 ? qsTr("Your chats are kept until you delete them")
                        : view.keep === 0 ? qsTr("Your answers aren’t kept: each goes when you close Ask Professor")
                        : view.keep === 1 ? qsTr("Your answers, kept 1 day, then deleted by themselves")
                        : qsTr("Your answers, kept %1 days, then deleted by themselves").arg(view.keep)
                    color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                }
                Text {
                    height: Theme.fs(15) * 1.3; verticalAlignment: Text.AlignBottom
                    text: [AiHistory.count === 1 ? qsTr("1 answer") : qsTr("%1 answers").arg(AiHistory.count), AiPaint.size(AiHistory.bytes), qsTr("only on this computer")].join(" · ")
                    color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Item {
                id: chart
                width: parent.width; height: 96
                readonly property int n: view.days.length
                readonly property real slot: width / Math.max(1, n)
                // Where the cut falls: days older than this are deleted by themselves
                readonly property int cutAt: view.keep < 0 ? 0 : Math.max(0, n - view.keep)
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("Answers per day for the last %1 days").arg(n)
                Repeater {
                    model: view.days
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        readonly property bool gone: index < chart.cutAt
                        x: index * chart.slot + 2
                        width: chart.slot - 4
                        height: modelData.count > 0 ? 6 + modelData.count / view.most * 62 : (gone ? 6 : 3)
                        anchors.bottom: parent.bottom; anchors.bottomMargin: 2
                        radius: view.c.square ? 0 : 2
                        color: gone ? (view.c.mono ? view.c.bg : view.ai.dk ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(148 / 255, 163 / 255, 184 / 255, 0.35))
                                    : modelData.count > 0 ? view.ai.mid : view.ai.track
                        border.width: gone || view.c.mono ? 1 : 0
                        border.color: view.c.mono ? view.c.text : view.ai.dk ? Qt.rgba(1, 1, 1, 0.3) : "#94A3B8"
                    }
                }
                // The cut
                Item {
                    visible: chart.cutAt > 0 && chart.cutAt < chart.n
                    x: chart.cutAt * chart.slot - 1
                    width: 2; height: parent.height
                    Column {
                        spacing: 3
                        Repeater { model: 13; delegate: Rectangle { width: 2; height: 4; color: view.c.mono ? view.c.text : view.tone.bad.fill } }
                    }
                    Text {
                        // left of the cut when there's room, else right of it (above the bars)
                        x: chart.cutAt * chart.slot >= width + 10 ? -width - 6 : 6; y: 2
                        text: qsTr("Deleted by themselves")
                        color: view.tone.bad.ink; font.family: view.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                    }
                }
            }
            Item {
                width: parent.width; height: 14
                function dayWords(i) {
                    const d = view.days[i]
                    if (!d) return ""
                    return new Date(d.date + "T12:00:00").toLocaleDateString(Qt.locale(), "d MMM")
                }
                Text { text: parent.dayWords(0); color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11) }
                Text {
                    visible: chart.cutAt > 0 && chart.cutAt < chart.n - 3
                    x: Math.min(parent.width - width - 90, Math.max(60, chart.cutAt * chart.slot - 2))
                    text: view.keep === 1 ? qsTr("%1, yesterday").arg(parent.dayWords(chart.cutAt)) : qsTr("%1, %2 days ago").arg(parent.dayWords(chart.cutAt)).arg(view.keep)
                    color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11)
                }
                Text { anchors.right: parent.right; text: qsTr("%1, today").arg(parent.dayWords(view.days.length - 1)); color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11) }
            }
        }
    }

    // ---- how long: four calendars --------------------------------------------------------
    Text { text: qsTr("Keep answers for"); color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
    Row {
        id: keepRow
        width: parent.width
        spacing: 10
        Repeater {
            model: [{ n: 0, label: qsTr("Don’t keep"), sub: qsTr("Gone when you close Ask Professor"), cells: 0, cross: true },
                    { n: 1, label: qsTr("1 day"), sub: qsTr("Until this time tomorrow"), cells: 1 },
                    { n: 7, label: qsTr("7 days"), sub: qsTr("A week"), cells: 7 },
                    { n: 30, label: qsTr("30 days"), sub: qsTr("A month · the default"), cells: 21 },
                    { n: -1, label: qsTr("Until deleted"), sub: qsTr("You delete them yourself"), cells: 21 }]
            delegate: Rectangle {
                id: choice
                required property var modelData
                readonly property bool on: view.keep === modelData.n
                width: (keepRow.width - 40) / 5; height: 132
                radius: view.c.square ? 0 : 10
                color: on ? view.ai.soft : (keepMouse.containsMouse ? Paint.mix(view.c.card, view.ai.mid, 0.04) : view.c.card)
                border.width: on ? 2 : 1
                border.color: on ? view.ai.mid : view.c.cardBorder
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.label + ", " + modelData.sub
                Accessible.checked: on
                Accessible.onPressAction: view.setKeep(modelData.n)
                // A calendar: its top in the assistant's colour when chosen, the days kept filled
                Item {
                    id: cal
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 14
                    width: 60; height: 52
                    readonly property color paper: view.c.mono ? view.c.bg : view.ai.dk ? "#2A2A2E" : "#FFFFFF"
                    readonly property color line: view.c.mono ? view.c.text : view.ai.dk ? Qt.rgba(1, 1, 1, 0.5) : view.ai.classic ? "#5E6373" : "#94A3B8"
                    Rectangle { x: 4; y: 8; width: 52; height: 40; radius: view.c.square ? 0 : 4; color: cal.paper; border.width: 1.5; border.color: cal.line }
                    Rectangle {
                        x: 4; y: 8; width: 52; height: 11; radius: view.c.square ? 0 : 4
                        color: view.c.mono ? view.c.text : choice.on ? view.ai.mid : (view.ai.dk ? Qt.rgba(1, 1, 1, 0.2) : view.ai.classic ? "#8A8F9E" : "#CBD5E1")
                        border.width: 1.5; border.color: cal.line
                    }
                    Rectangle { x: 15; y: 3; width: 2; height: 8; radius: 1; color: cal.line }
                    Rectangle { x: 43; y: 3; width: 2; height: 8; radius: 1; color: cal.line }
                    Repeater {
                        model: 21
                        delegate: Rectangle {
                            required property int index
                            x: 9 + (index % 7) * 6.3; y: 23 + Math.floor(index / 7) * 7
                            width: 4.6; height: 5
                            color: index < choice.modelData.cells ? (view.c.mono ? view.c.text : view.ai.mid)
                                 : (view.c.mono ? view.c.bg : view.ai.dk ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08))
                            border.width: view.c.mono && index >= choice.modelData.cells ? 0.5 : 0; border.color: view.c.text
                        }
                    }
                    Canvas {
                        visible: choice.modelData.cross === true
                        anchors.fill: parent
                        onPaint: {
                            const ctx = getContext("2d"); ctx.reset()
                            ctx.strokeStyle = view.c.mono ? view.c.text : view.tone.bad.fill
                            ctx.lineWidth = 2.6; ctx.lineCap = "round"
                            ctx.beginPath(); ctx.moveTo(14, 25); ctx.lineTo(46, 45); ctx.moveTo(46, 25); ctx.lineTo(14, 45); ctx.stroke()
                        }
                    }
                }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 76
                    spacing: 7
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 16; height: 16; radius: 8
                        color: choice.on ? view.ai.mid : "transparent"
                        border.width: choice.on ? 0 : 1.5
                        border.color: view.c.mono ? view.c.text : view.ai.dk ? Qt.rgba(1, 1, 1, 0.4) : view.ai.classic ? "#5E6373" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.3)
                        Rectangle { visible: choice.on; anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: view.c.mono ? view.c.bg : "#FFFFFF" }
                    }
                    Text { text: choice.modelData.label; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                }
                Text {
                    x: 8; y: 100; width: parent.width - 16
                    horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: choice.modelData.sub
                    color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11)
                }
                MouseArea { id: keepMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: view.setKeep(choice.modelData.n) }
            }
        }
    }

    // ---- the lock, and what isn't kept --------------------------------------------------------
    component NoteCard: Rectangle {
        id: note
        property string d
        property bool hot: false
        property string title
        property string text
        readonly property real wordsHeight: noteWords.implicitHeight
        radius: view.c.square ? 0 : 10
        color: view.c.card
        border.width: 1; border.color: view.c.cardBorder
        Rectangle {
            id: noteIcon
            x: 14; y: 14
            width: 36; height: 36; radius: view.c.square ? 0 : 9
            color: view.c.mono ? view.c.bg : note.hot ? view.ai.soft : view.tone.none.soft
            border.width: view.c.mono || note.hot ? 1 : 0
            border.color: view.c.mono ? view.c.text : view.ai.line
            PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2; path: note.d; color: note.hot ? view.ai.ink : view.c.muted }
        }
        Column {
            id: noteWords
            anchors.left: noteIcon.right; anchors.leftMargin: 14
            anchors.right: parent.right; anchors.rightMargin: 14
            y: 14
            spacing: 3
            Text { width: parent.width; wrapMode: Text.Wrap; text: note.title; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: note.text; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1 }
        }
    }
    Row {
        id: notes
        width: parent.width
        spacing: 12
        readonly property real tall: Math.max(lockNote.wordsHeight, explainNote.wordsHeight) + 28
        NoteCard {
            id: lockNote
            width: (notes.width - 12) / 2; height: notes.tall
            d: view.ic.lock; hot: true
            title: qsTr("Locked with your password")
            text: qsTr("Encrypted with a key from your keyring, which opens when you log in. Other people on this computer can’t read it, administrators included.")
        }
        NoteCard {
            id: explainNote
            width: (notes.width - 12) / 2; height: notes.tall
            d: view.ic.shield
            title: qsTr("Explanations aren’t kept")
            text: qsTr("What Explain this request said goes when the question closes. The AI log still notes that it was asked.")
        }
    }

    // ---- deleting all of it --------------------------------------------------------------------
    Item {
        width: parent.width; height: 44
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - deleteAll.width - 20
            wrapMode: Text.Wrap
            text: qsTr("Delete one answer in Past answers, or all of them here.")
            color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
        }
        AiButton {
            id: deleteAll
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            danger: true
            icon: view.ic.trash
            text: qsTr("Delete all history…")
            enabled: AiHistory.count > 0
            onClicked: view.host.confirm.ask(qsTr("Delete all your history?"),
                                             AiHistory.count === 1 ? qsTr("Your 1 answer is deleted from this computer. This can’t be undone.")
                                                                   : qsTr("All %1 of your answers are deleted from this computer. This can’t be undone.").arg(AiHistory.count),
                                             qsTr("Delete"), () => AiHistory.clear())
        }
    }
}
