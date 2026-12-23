import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "AiPaint.js" as AiPaint
import "AiLog.js" as AiLog

// Security Center › AI log (the canvas board AIRecords, "AI log"):
// everything handed to the assistant, by whom, from where, how big, which
// model answered and which suggestion was used; seven days at a glance by
// kind. Your own entries and the computer's events by default; everyone's
// asks for an administrator's password. The words are never here: only in
// each person's own locked history.
Column {
    id: view
    property var page                         // SecurityPage, for the way back
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var ai: AiPaint.ai(t, c)
    readonly property var tone: AiPaint.tones(t, c)
    readonly property var s: Ai.status || ({})

    property bool everyone: false
    property bool asking: false               // waiting for everyone's (the password)
    property var all: []                      // rows, newest first
    property string filter: ""                // "" or a kind
    readonly property var answers: all.filter((r) => r.kind !== "change")
    readonly property var lastWeek: answers.filter((r) => r.t >= Date.now() / 1000 - 7 * 86400)
    readonly property var weekly: AiLog.week(answers)
    readonly property int weekTotal: weekly.reduce((n, d) => n + d.counts.typed + d.counts.text + d.counts.file + d.counts.security + d.counts.office + d.counts.workflows, 0)
    readonly property int peopleCount: { const u = {}; for (const r of lastWeek) u[r.uid] = true; return Object.keys(u).length }
    function count(kind) { return answers.filter((r) => r.kind === kind).length }
    readonly property var shown: filter === "" ? all : all.filter((r) => r.kind === filter)
    readonly property int cap: 300
    readonly property var table: AiLog.withDays(shown.slice(0, cap))
    function fill(kind) {
        if (c.mono) return kind === "typed" ? c.text : kind === "file" ? c.bg : c.text
        return AiPaint.hue(AiPaint.kindHue[kind], t, c).mid
    }

    function load(all) { asking = all; Ai.loadLog(all) }
    Component.onCompleted: load(false)
    Connections {
        target: Ai
        function onLogLoaded(entries, everyone) {
            view.asking = false
            view.everyone = everyone
            view.all = AiLog.rows(entries, view.s.models, (n) => Ai.bytes(n))
        }
        function onErrorChanged() { if (Ai.error !== "") view.asking = false }
    }
    // Who: just me, or everyone (the administrator's password)
    property bool menuAwaiting: false
    Connections {
        target: view.host ? view.host.menu : null
        function onChosen(id) {
            if (!view.menuAwaiting) return
            view.menuAwaiting = false
            if (id === "me" && view.everyone) view.load(false)
            else if (id === "everyone" && !view.everyone) { Ai.clearError(); view.load(true) }
        }
        function onClosed() { view.menuAwaiting = false }
    }

    NetHead {
        page: view.page
        crumbs: [{ label: qsTr("Security Center"), view: "" }]
        title: qsTr("AI log")
        sub: qsTr("What the assistant was given, from where and by whom.")
    }

    Rectangle {
        visible: Ai.error !== ""
        width: parent.width; height: logErr.implicitHeight + 16
        radius: view.c.square ? 0 : 8
        color: view.tone.bad.soft; border.width: 1; border.color: view.tone.bad.line
        Text {
            id: logErr
            x: 14; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 28; wrapMode: Text.Wrap
            text: Ai.error === "Not allowed." ? qsTr("Everyone’s log needs an administrator’s password; it wasn’t given, so this is yours.") : Ai.error
            color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }

    // ---- seven days at a glance, by kind -------------------------------------------------
    PageHero {
        width: parent.width
        hue: AiPaint.AI
        padding: 16
        Item {
            width: parent.width; height: Math.max(128, tally.implicitHeight)
            Column {
                id: tally
                width: Math.min(250, parent.width * 0.34)
                spacing: 4
                Text { text: String(view.weekTotal); color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.Bold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: view.peopleCount > 1 ? qsTr("things handed to it in the last 7 days, by %1 people").arg(view.peopleCount)
                                               : qsTr("things handed to it in the last 7 days")
                    color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
                Item { width: 1; height: 2 }
                Repeater {
                    model: AiLog.kinds
                    delegate: Row {
                        required property string modelData
                        spacing: 6
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 9; height: 9; radius: view.c.square ? 0 : 2; color: view.fill(modelData); border.width: view.c.mono ? 1 : 0; border.color: view.c.text }
                        Text { text: AiLog.kindPlural(modelData); color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(11) }
                        Text { text: String(view.weekly.reduce((n, d) => n + d.counts[modelData], 0)); color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
            // The days, stacked by kind
            Row {
                id: bars
                anchors.left: tally.right; anchors.leftMargin: 20
                anchors.right: parent.right
                height: parent.height
                spacing: 8
                readonly property int most: Math.max(1, ...view.weekly.map((d) => d.counts.typed + d.counts.text + d.counts.file + d.counts.security + d.counts.office + d.counts.workflows))
                Accessible.role: Accessible.Graphic
                Accessible.name: view.weekly.map((d) => d.day + " " + (d.counts.typed + d.counts.text + d.counts.file + d.counts.security + d.counts.office + d.counts.workflows)).join(", ")
                Repeater {
                    model: view.weekly
                    delegate: Item {
                        id: dayBar
                        required property var modelData
                        width: (bars.width - 6 * bars.spacing) / 7; height: bars.height
                        Column {
                            anchors.bottom: dayName.top; anchors.bottomMargin: 6
                            width: parent.width
                            spacing: 1
                            Repeater {
                                model: ["workflows", "office", "security", "file", "text", "typed"]
                                delegate: Rectangle {
                                    required property string modelData
                                    readonly property int n: dayBar.modelData.counts[modelData]
                                    visible: n > 0
                                    width: parent.width; height: n / bars.most * 92
                                    color: view.fill(modelData)
                                    border.width: view.c.mono ? 1 : 0; border.color: view.c.text
                                }
                            }
                        }
                        Text {
                            id: dayName
                            anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                            text: dayBar.modelData.day
                            color: dayBar.modelData.today ? view.c.text : view.c.muted
                            font.family: view.t.font; font.pixelSize: Theme.fs(11); font.weight: dayBar.modelData.today ? Font.Bold : Font.Normal
                        }
                    }
                }
            }
        }
    }

    // ---- filters, and whose ---------------------------------------------------------------
    Item {
        width: parent.width; height: 32
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Repeater {
                model: [""].concat(AiLog.kinds)
                delegate: Rectangle {
                    id: chip
                    required property string modelData
                    readonly property bool on: view.filter === modelData
                    width: chipRow.implicitWidth + 22; height: 30
                    radius: view.c.square ? 0 : 7
                    color: on ? (view.c.mono ? view.c.text : Paint.alpha(view.c.accent, view.ai.dk ? 0.2 : 0.1)) : view.c.card
                    border.width: on ? 2 : 1
                    border.color: on ? (view.c.mono ? view.c.text : view.c.accent) : view.c.cardBorder
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: chipText.text
                    Accessible.checked: on
                    Row {
                        id: chipRow
                        anchors.centerIn: parent
                        spacing: 6
                        Rectangle { visible: chip.modelData !== ""; anchors.verticalCenter: parent.verticalCenter; width: 9; height: 9; radius: view.c.square ? 0 : 2; color: view.fill(chip.modelData || "typed"); border.width: view.c.mono ? 1 : 0; border.color: chip.on ? view.c.bg : view.c.text }
                        Text {
                            id: chipText
                            anchors.verticalCenter: parent.verticalCenter
                            text: (chip.modelData === "" ? qsTr("All") : AiLog.kindPlural(chip.modelData)) + " · " + (chip.modelData === "" ? view.answers.length : view.count(chip.modelData))
                            color: chip.on ? (view.c.mono ? view.c.bg : view.c.accent) : view.c.text
                            font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: chip.on ? Font.DemiBold : Font.Medium
                        }
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: view.filter = chip.modelData }
                }
            }
        }
        // Whose: you, or everyone (asks for an administrator's password)
        Rectangle {
            id: whoButton
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            width: whoRow.implicitWidth + 22; height: 30
            radius: view.c.square ? 0 : 7
            color: whoMouse.containsMouse ? Paint.mix(view.c.card, view.c.text, 0.05) : view.c.card
            border.width: 1; border.color: view.c.cardBorder
            Accessible.role: Accessible.ComboBox
            Accessible.name: qsTr("Whose: %1").arg(whoText.text)
            Row {
                id: whoRow
                anchors.centerIn: parent
                spacing: 7
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 18; height: 18; radius: view.c.square ? 0 : 9
                    color: view.c.mono ? view.c.text : view.everyone ? "#64748B" : AiPaint.people[0]
                    readonly property var me: Ai.sample && view.s.samplePeople ? view.s.samplePeople[0] : (Accounts.me || {})
                    Text { anchors.centerIn: parent; text: view.everyone ? "+" : AiLog.initials(parent.me.fullName || parent.me.name || "?"); color: view.c.mono ? view.c.bg : "#FFFFFF"; font.family: view.t.font; font.pixelSize: Theme.fs(8.5); font.weight: Font.Bold }
                }
                Text { id: whoText; anchors.verticalCenter: parent.verticalCenter; text: view.asking ? qsTr("Asking…") : view.everyone ? qsTr("Everyone") : qsTr("Just me"); color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.2; path: AiPaint.icons.chevron; color: view.c.muted }
            }
            MouseArea {
                id: whoMouse
                anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                enabled: !view.asking
                onClicked: {
                    if (!view.host) return
                    const p = whoButton.mapToItem(view.host.menu, 0, whoButton.height + 4)
                    view.menuAwaiting = true
                    view.host.menu.openAt(p.x, p.y, [{ id: "me", label: qsTr("Just me"), checked: !view.everyone },
                                                     { id: "everyone", label: qsTr("Everyone (an administrator’s password)"), checked: view.everyone }])
                }
            }
        }
    }

    // ---- the table ----------------------------------------------------------------------------
    Card {
        id: tableCard
        width: parent.width
        readonly property real cWhen: 56
        readonly property real cWhere: 118
        readonly property real cKind: 130
        readonly property real cSugg: Math.min(210, width * 0.23)
        readonly property real cWho: 44
        readonly property real cWhat: width - 28 - cWhen - cWhere - cKind - cSugg - cWho
        Item {
            width: parent.width; height: 32
            Row {
                x: 14; anchors.verticalCenter: parent.verticalCenter
                Repeater {
                    model: [[qsTr("When"), tableCard.cWhen], [qsTr("Where"), tableCard.cWhere], [qsTr("What kind"), tableCard.cKind],
                            [qsTr("What, how big, and the answer"), tableCard.cWhat], [qsTr("Suggestions"), tableCard.cSugg], [qsTr("Who"), tableCard.cWho]]
                    delegate: Text { required property var modelData; width: modelData[1]; elide: Text.ElideRight; text: modelData[0]; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                }
            }
        }
        Item {
            visible: view.table.length === 0
            width: parent.width; height: 56
            Rectangle { width: parent.width; height: 1; color: view.c.divider }
            Text {
                x: 14; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 28; wrapMode: Text.Wrap
                text: view.filter !== "" ? qsTr("Nothing of this kind in the log.") : qsTr("Nothing yet. When someone asks the assistant something, it’s noted here: the kind of thing and its size, never the words.")
                color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Repeater {
            model: view.table
            delegate: Item {
                id: lrow
                required property var modelData
                width: tableCard.width; height: modelData.head ? 26 : 36
                readonly property var kh: AiPaint.hue(AiPaint.kindHue[modelData.kind] || AiPaint.kindHue.change, view.t, view.c)
                // A day's heading
                Rectangle {
                    visible: lrow.modelData.head === true
                    anchors.fill: parent
                    color: view.c.mono ? view.c.bg : view.ai.dk ? Qt.rgba(1, 1, 1, 0.04) : view.ai.classic ? view.ai.track : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.03)
                    Text { x: 14; anchors.verticalCenter: parent.verticalCenter; text: lrow.modelData.day || ""; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                }
                Rectangle { width: parent.width; height: 1; color: view.c.divider }
                Row {
                    visible: !lrow.modelData.head
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    Text { width: tableCard.cWhen; anchors.verticalCenter: parent.verticalCenter; text: lrow.modelData.head ? "" : AiLog.when(lrow.modelData.t); color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5) }
                    Item {
                        width: tableCard.cWhere; height: 22; anchors.verticalCenter: parent.verticalCenter
                        Item {
                            id: wIcon
                            width: 20; height: 20; anchors.verticalCenter: parent.verticalCenter
                            FxIcon { id: wpic; anchors.fill: parent; size: 20; iconId: lrow.modelData.icon || "" }
                            Rectangle {
                                visible: !wpic.available
                                anchors.fill: parent; radius: view.c.square ? 0 : 5
                                color: view.c.mono ? view.c.bg : view.tone.none.soft
                                border.width: view.c.mono ? 1 : 0; border.color: view.c.text
                                Text { anchors.centerIn: parent; text: (lrow.modelData.where || "?").charAt(0).toUpperCase(); color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
                            }
                        }
                        Text { anchors.left: wIcon.right; anchors.leftMargin: 7; anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: lrow.modelData.where || ""; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    }
                    Item {
                        width: tableCard.cKind; height: 20; anchors.verticalCenter: parent.verticalCenter
                        Rectangle {
                            width: kText.implicitWidth + 16; height: 20
                            radius: view.c.square ? 0 : 10
                            color: view.c.mono ? view.c.bg : lrow.kh.soft
                            border.width: view.c.mono ? 1 : 0; border.color: view.c.text
                            Text { id: kText; anchors.centerIn: parent; text: lrow.modelData.head ? "" : AiLog.kindLabel(lrow.modelData.kind); color: lrow.kh.ink; font.family: view.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        }
                    }
                    Text {
                        width: tableCard.cWhat - 14; anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideRight; textFormat: Text.StyledText
                        readonly property string esc: (lrow.modelData.what || "").replace(/&/g, "&amp;").replace(/</g, "&lt;")
                        text: esc + (lrow.modelData.answer ? " <font color=\"" + (lrow.modelData.failed ? view.tone.bad.ink : view.c.muted) + "\">· " + lrow.modelData.answer.replace(/&/g, "&amp;").replace(/</g, "&lt;") + "</font>" : "")
                        color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Item { width: 14; height: 1 }
                    Text { width: tableCard.cSugg - 14; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: lrow.modelData.sugg || ""; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12) }
                    Item {
                        width: tableCard.cWho; height: 22; anchors.verticalCenter: parent.verticalCenter
                        Rectangle {
                            width: 22; height: 22; radius: view.c.square ? 0 : 11
                            color: view.c.mono ? view.c.text : lrow.modelData.uid >= 1000 ? AiPaint.people[(lrow.modelData.uid - 1000) % AiPaint.people.length] : "#64748B"
                            Text { anchors.centerIn: parent; text: AiLog.initials(lrow.modelData.who); color: view.c.mono ? view.c.bg : "#FFFFFF"; font.family: view.t.font; font.pixelSize: Theme.fs(9); font.weight: Font.Bold }
                        }
                    }
                }
            }
        }
        Item {
            width: parent.width; height: 38
            Rectangle { width: parent.width; height: 1; color: view.c.divider }
            Row {
                x: 14; anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.2; path: AiPaint.icons.info; color: view.c.muted }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: tableCard.width - 50; elide: Text.ElideRight
                    text: (view.shown.length > view.cap ? qsTr("The latest %1 shown. ").arg(view.cap) : "")
                          + qsTr("Kept 30 days on this computer, readable by administrators. The words themselves stay only in each person’s own locked history.")
                    color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
    }
}
