import QtQuick
import Zirah.Ui
import Zirah.App

// Past answers (board AIRecords "Past answers"): search, the list by day, and
// one answer opened: what it was handed, the question, the answer, when it
// deletes itself, Copy and Delete. Suggestions don't come back from history,
// so an old answer can't be used to act.
Item {
    id: view
    property var host: null

    // ---- the entries (opened; they're sealed on the disk) ----
    property string query: ""
    property var byId: ({})
    property string current: ""
    readonly property var entry: current !== "" ? (byId[current] || null) : null
    readonly property bool keyReady: AiHistory.count === 0 || AiHistory.keyReady

    ListModel { id: rows }
    function dayOf(t) {
        const d = new Date(t * 1000), today = new Date()
        const y = new Date(); y.setDate(today.getDate() - 1)
        if (d.toDateString() === today.toDateString()) return qsTr("Today")
        if (d.toDateString() === y.toDateString()) return qsTr("Yesterday")
        return qsTr("Earlier")
    }
    function timeOf(t) {
        const d = new Date(t * 1000), today = new Date(), y = new Date()
        y.setDate(today.getDate() - 1)
        if (d.toDateString() === today.toDateString() || d.toDateString() === y.toDateString()) return Qt.formatTime(d, "hh:mm")
        return Qt.formatDate(d, "d MMM")
    }
    function load() {
        const list = AiHistory.search(query.trim())
        const map = {}
        rows.clear()
        for (const e of list) {
            map[e.id] = e
            rows.append({ entryId: e.id, question: e.question || "", day: dayOf(e.t), sub: timeOf(e.t) + " · " + (e.kind === "file" ? qsTr("a file") : (e.source || qsTr("Ask Professor"))),
                          source: e.source || "" })
        }
        byId = map
        if (current === "" || !map[current]) current = list.length ? list[0].id : ""
    }
    Timer { id: reloadSoon; interval: 180; onTriggered: view.load() }
    onQueryChanged: reloadSoon.restart()
    Connections { target: AiHistory; function onChanged() { reloadSoon.restart() } }
    Component.onCompleted: load()

    // Where a question came from, as that app's icon (the assistant's otherwise)
    readonly property var sourceApps: ({ "Notes": "org.zirah.Notes", "Mail": "org.zirah.Mail", "Files": "org.zirah.Files", "Terminal": "org.zirah.Terminal",
                                         "Calculator": "org.zirah.Calculator", "Zirah Reader": "org.zirah.Reader", "Zirah PDF": "org.zirah.Reader", "Whiteboard": "org.zirah.Whiteboard" })

    function deletesWords(at) {
        if (!at) return ""
        return qsTr("deletes itself on %1").arg(Qt.formatDate(new Date(at * 1000), "d MMM"))
    }

    // ---- the page ----
    Item {
        anchors.fill: parent
        anchors.margins: 18

        // Header
        Row {
            id: header
            width: parent.width
            spacing: 12
            Item {
                width: 42; height: 42
                Rectangle { anchors.fill: parent; radius: Look.square ? 0 : 11; color: Look.aiSoft; border.width: 1; border.color: Look.aiLine }
                FxIcon { id: hfx; anchors.centerIn: parent; size: 30; iconId: "ai" }
                Sparkle { anchors.centerIn: parent; visible: !hfx.available; size: 22; color: Look.aiInk }
            }
            Column {
                width: parent.width - 54 - settingsButton.width - 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text { text: qsTr("Past answers"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    readonly property string howLong: AiHistory.keepDays === 1 ? qsTr("a day") : AiHistory.keepDays === 7 ? qsTr("a week") : qsTr("%1 days").arg(AiHistory.keepDays)
                    text: AiHistory.keepDays === 0 ? qsTr("Answers aren’t kept now.")
                        : AiHistory.count === 1 ? qsTr("1 answer. It deletes itself after %1.").arg(howLong)
                        : qsTr("%1 answers, newest first. Each deletes itself after %2.").arg(AiHistory.count).arg(howLong)
                    color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
            IconButton {
                id: settingsButton
                anchors.verticalCenter: parent.verticalCenter
                icon: Look.icons.gear; label: qsTr("History settings")
                tip: qsTr("Control Panel › Professor")
                onClicked: Ask.openPage("ai")
            }
        }

        // Nothing to show
        Column {
            visible: AiHistory.count === 0 || !view.keyReady
            anchors.top: header.bottom; anchors.topMargin: 60
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width - 40, 400)
            spacing: 10
            Item {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 88; height: 88
                Rectangle { anchors.fill: parent; radius: Look.square ? 0 : 44; color: Look.aiSoft; border.width: 1; border.color: Look.aiLine }
                PathIcon { anchors.centerIn: parent; size: 40; lineWidth: 1.6; color: Look.aiInk; path: !view.keyReady ? Look.icons.lock : Look.icons.history }
            }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: !view.keyReady ? qsTr("Your keyring is locked") : AiHistory.keepDays === 0 ? qsTr("Answers aren’t kept") : qsTr("No past answers yet")
                color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: !view.keyReady ? qsTr("Past answers are sealed with a key in your keyring, which isn’t open, so they can’t be read now.")
                    : AiHistory.keepDays === 0 ? qsTr("You chose not to keep answers. History settings can keep them for a day, a week or 30 days.")
                    : qsTr("Answers you get are kept here, sealed with a key in your keyring, so only you can read them. Each deletes itself after %1.")
                          .arg(AiHistory.keepDays === 1 ? qsTr("a day") : AiHistory.keepDays === 7 ? qsTr("a week") : qsTr("%1 days").arg(AiHistory.keepDays))
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.12
            }
        }

        // The list and the open answer
        Row {
            visible: AiHistory.count > 0 && view.keyReady
            anchors.top: header.bottom; anchors.topMargin: 16
            anchors.bottom: parent.bottom
            width: parent.width
            spacing: 12

            // ---- the list, by day ----
            Rectangle {
                id: listCard
                width: Math.round(Math.min(300, parent.width * 0.44))
                height: parent.height
                radius: Look.r
                color: Look.card
                border.width: 1
                border.color: Look.cardBorder
                Field {
                    id: search
                    x: 10; y: 10
                    width: parent.width - 20
                    height: 32
                    placeholder: qsTr("Search your answers")
                    name: qsTr("Search your answers")
                    input.leftPadding: 22
                    onEdited: view.query = text
                    PathIcon { x: 9; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; color: Look.muted; path: Look.icons.search }
                }
                Text {
                    visible: rows.count === 0
                    anchors.top: search.bottom; anchors.topMargin: 20
                    x: 14; width: parent.width - 28
                    wrapMode: Text.Wrap
                    text: qsTr("No answers with “%1”.").arg(view.query)
                    color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                ListView {
                    id: list
                    anchors.top: search.bottom; anchors.topMargin: 6
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                    x: 6; width: parent.width - 12
                    clip: true
                    model: rows
                    boundsBehavior: Flickable.StopAtBounds
                    section.property: "day"
                    section.delegate: Text {
                        required property string section
                        width: list.width
                        leftPadding: 8; topPadding: 10; bottomPadding: 4
                        text: section
                        color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                    }
                    delegate: Item {
                        id: row
                        required property string entryId
                        required property string question
                        required property string sub
                        required property string source
                        width: list.width; height: 46
                        readonly property bool on: view.current === entryId
                        Rectangle {
                            anchors.fill: parent
                            radius: Look.rowR
                            color: row.on ? (Look.mono ? Look.ink : Qt.alpha(Look.accent, Look.dark ? 0.22 : 0.12)) : (rowMouse.containsMouse ? Look.hover : "transparent")
                        }
                        Item {
                            x: 8; anchors.verticalCenter: parent.verticalCenter
                            width: 24; height: 24
                            readonly property string app: view.sourceApps[row.source] || ""
                            AppIcon { anchors.fill: parent; size: 24; radius: Look.square ? 0 : 6; visible: parent.app !== ""; appId: parent.app }
                            Rectangle {
                                anchors.fill: parent; visible: parent.app === ""
                                radius: Look.square ? 0 : 6; color: Look.aiSoft
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                Sparkle { anchors.centerIn: parent; size: 14; color: Look.aiInk }
                            }
                        }
                        Column {
                            x: 40; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 48
                            Text { width: parent.width; elide: Text.ElideRight; text: row.question; color: row.on && Look.mono ? Look.paper : Look.ink
                                   font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; elide: Text.ElideRight; text: row.sub; color: row.on && Look.mono ? Look.paper : Look.muted
                                   font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                        }
                        MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: view.current = row.entryId }
                    }
                }
                ScrollBar { flickable: list; anchors.right: list.right; anchors.top: list.top; anchors.bottom: list.bottom }
            }

            // ---- one answer ----
            Rectangle {
                width: parent.width - listCard.width - 12
                height: parent.height
                radius: Look.r
                color: Look.card
                border.width: 1
                border.color: Look.cardBorder
                Flickable {
                    id: detail
                    anchors.fill: parent
                    anchors.margins: 1
                    anchors.bottomMargin: footer.height + 1
                    contentHeight: dcol.implicitHeight + 32
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    Column {
                        id: dcol
                        visible: view.entry !== null
                        x: 16; y: 16
                        width: detail.width - 32
                        spacing: 12
                        readonly property var e: view.entry || ({})
                        Row {
                            width: parent.width
                            spacing: 8
                            Column {
                                width: parent.width - copyButton.width - deleteButton.width - 16
                                spacing: 3
                                Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; text: dcol.e.question || ""
                                       color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                                Text {
                                    width: parent.width; wrapMode: Text.Wrap
                                    text: [view.dayOf(dcol.e.t || 0) === qsTr("Earlier") ? Qt.formatDate(new Date((dcol.e.t || 0) * 1000), "d MMM") + " " + Qt.formatTime(new Date((dcol.e.t || 0) * 1000), "hh:mm")
                                                                                       : view.dayOf(dcol.e.t || 0) + " " + Qt.formatTime(new Date((dcol.e.t || 0) * 1000), "hh:mm"),
                                           qsTr("from %1").arg(dcol.e.source || qsTr("Ask Professor")), dcol.e.modelName || "", view.deletesWords(dcol.e.deletesAt)]
                                          .filter(x => x !== "").join(" · ")
                                    color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                }
                            }
                            PushButton {
                                id: copyButton
                                text: qsTr("Copy"); fontSize: 12.5
                                onClicked: { Clipboard.copy(dcol.e.answer || ""); view.host.toast(qsTr("The answer is on the clipboard.")) }
                            }
                            PushButton {
                                id: deleteButton
                                text: qsTr("Delete"); fontSize: 12.5
                                onClicked: view.host.confirm.ask(qsTr("Delete this answer?"), qsTr("It goes for good, from this computer. Nothing else is kept of it."),
                                                                 qsTr("Delete"), () => { AiHistory.remove(view.current); view.current = "" })
                            }
                        }
                        // What it was handed, and the words themselves
                        Flow {
                            visible: (dcol.e.handed || []).length > 0
                            width: parent.width
                            spacing: 6
                            Text { height: 24; verticalAlignment: Text.AlignVCenter; text: qsTr("Handed to it:"); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                            Repeater { model: dcol.e.handed || []; delegate: HandedChip { required property var modelData; item: modelData; removable: false } }
                        }
                        Repeater {
                            model: (dcol.e.handed || []).filter(h => (h.text || "") !== "").slice(0, 2)
                            delegate: Rectangle {
                                required property var modelData
                                width: dcol.width
                                height: quoteText.implicitHeight + 24
                                color: Look.quote
                                radius: Look.square ? 0 : 6
                                Rectangle { width: 4; height: parent.height; color: Look.aiMid; radius: Look.square ? 0 : 2 }
                                Text {
                                    id: quoteText
                                    x: 16; y: 12
                                    width: parent.width - 28
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 8
                                    elide: Text.ElideRight
                                    text: modelData.text
                                    color: Look.ink; font.family: modelData.kind === "file" ? Theme.t.monoFont : Theme.t.font
                                    font.pixelSize: Theme.fs(modelData.kind === "file" ? 11.5 : 12.5)
                                    lineHeight: 1.15
                                }
                            }
                        }
                        Turn {
                            width: parent.width
                            question: dcol.e.question || ""
                            answer: dcol.e.answer || ""
                        }
                    }
                }
                ScrollBar { flickable: detail; anchors.right: detail.right; anchors.top: detail.top; anchors.bottom: detail.bottom }
                // Suggestions don't come back
                Item {
                    id: footer
                    visible: view.entry !== null
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: footText.implicitHeight + 22
                    Rectangle { x: 16; width: parent.width - 32; height: 1; color: Look.line }
                    PathIcon { x: 16; y: 12; size: 13; lineWidth: 2; color: Look.muted; path: Look.icons.click }
                    Text {
                        id: footText
                        x: 36; y: 11
                        width: parent.width - 52
                        wrapMode: Text.Wrap
                        text: view.entry && view.entry.used ? qsTr("You used: %1. Suggestions aren’t offered again from history.").arg(view.entry.used)
                                                           : qsTr("Suggestions aren’t offered again from history, so an old answer can’t be used to act.")
                        color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
        }
    }
}
