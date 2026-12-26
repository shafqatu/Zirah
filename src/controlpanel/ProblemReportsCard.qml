import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// Control Panel › Privacy › Problem reports (the board "Control Panel",
// src/problems): how they go (ask each time, by themselves, don't ask), since
// when "by themselves" is on and to which words, every report sent from this
// computer and what became of it, and what still waits. Only while this Zirah
// has a report server (ProblemReports.available).
Card {
    id: card
    property var host
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono === true || t.style === "mono"
    readonly property bool dk: !mono && t.dark === true
    padding: 16
    spacing: 12

    component Link: Text {
        id: lk
        signal clicked()
        color: card.mono ? card.c.text : card.t.accent
        font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        font.underline: card.mono || lkMouse.containsMouse
        Accessible.role: Accessible.Link
        Accessible.name: text
        Accessible.onPressAction: lk.clicked()
        MouseArea { id: lkMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lk.clicked() }
    }
    function tone(name) {
        // [fill, ink]
        if (mono) return [c.bg, c.text]
        return ({ ok: dk ? ["#14532D", "#86EFAC"] : ["#DCFCE7", "#15803D"],
                  info: dk ? ["#1E3A8A", "#BFDBFE"] : ["#DBEAFE", "#1D4ED8"],
                  wait: dk ? ["#78350F", "#FDE68A"] : ["#FEF3C7", "#B45309"],
                  bad: dk ? ["#7F1D1D", "#FECACA"] : ["#FEE2E2", "#B91C1C"] })[name] || (dk ? ["#334155", "#CBD5E1"] : ["#F1F5F9", "#475569"])
    }
    function pick(mode) {
        if (mode === "itself") { sent.turningOn = true; sent.open = true; return }
        ProblemReports.mode = mode
    }

    // ---- How they go
    Item {
        width: parent.width
        height: Math.max(head.implicitHeight, ways.height)
        Rectangle {
            id: box
            width: 36; height: 36; radius: card.c.square ? 0 : 8
            anchors.verticalCenter: parent.verticalCenter
            color: card.mono ? card.c.bg : Qt.alpha(card.t.accent, card.dk ? 0.2 : 0.1)
            border.width: card.mono ? 1 : 0; border.color: card.c.text
            PathIcon { anchors.centerIn: parent; size: 19; lineWidth: 2; path: "M6 3h8l4 4v14H6z M14 3v4h4 M9 11h6 M9 14.5h6 M9 18h4"; color: card.mono ? card.c.text : card.t.accent }
        }
        Column {
            id: head
            x: 48; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - ways.width - 12
            spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Problem reports"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("When an app stops by mistake, or you report something."); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12.5) }
        }
        Segmented {
            id: ways
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            itemHeight: 30; fontSize: 13
            options: [{ label: qsTr("Ask me each time"), value: "ask" }, { label: qsTr("By themselves", "problem reports: sent without asking"), value: "itself" }, { label: qsTr("Don’t ask"), value: "never" }]
            current: ProblemReports.mode
            onPicked: (v) => card.pick(v)
            Accessible.name: qsTr("Problem reports")
        }
    }

    // ---- Since when, and to which words
    Rectangle {
        visible: ProblemReports.mode === "itself"
        width: parent.width
        height: Math.max(40, ticket.implicitHeight + 18)
        radius: card.c.square ? 0 : 8
        color: card.mono ? card.c.bg : card.dk ? Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0.10) : "#ECFDF3"
        border.width: 1
        border.color: card.mono ? card.c.text : card.dk ? Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0.35) : "#A7E3BF"
        PathIcon { id: shield; x: 12; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2; path: "M12 3l7.5 3v5.5c0 4.5-3 7.9-7.5 9.5c-4.5-1.6-7.5-5-7.5-9.5V6z M8.5 12l2.5 2.5 4.5-4.8"; color: card.mono ? card.c.text : card.dk ? "#86EFAC" : "#15803D" }
        Text {
            id: ticket
            x: 38; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - whatsSent.width - 24
            wrapMode: Text.Wrap
            text: qsTr("By themselves since %1. The words you agreed to: version %2.").arg(ProblemReports.since).arg(ProblemReports.words)
            color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Link { id: whatsSent; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: qsTr("What’s sent"); onClicked: { sent.turningOn = false; sent.open = true } }
    }

    // ---- Sent from this computer
    Text { text: qsTr("Sent from this computer"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
    Text {
        visible: ProblemReports.reports.length === 0
        width: parent.width; wrapMode: Text.Wrap
        // The count above the card says how many were ever sent; once those are
        // deleted (asked for, or after 90 days) the list is empty but not "yet"
        text: ProblemReports.sentEver > 0 ? qsTr("None waiting or kept on this computer. A report leaves this list once it’s deleted.")
                                          : qsTr("No problem reports from this computer yet.")
        color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
    }
    Text {
        visible: ProblemReports.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: ProblemReports.error
        color: card.c.bad; font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
    }
    Rectangle {
        visible: ProblemReports.reports.length > 0
        width: parent.width
        height: rows.implicitHeight
        radius: card.c.square ? 0 : 8
        color: "transparent"
        border.width: 1; border.color: card.mono ? card.c.text : card.c.divider
        Column {
            id: rows
            width: parent.width
            Repeater {
                model: ProblemReports.reports
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool canDelete: modelData.state === "waiting" || modelData.state === "refused"
                                                      || (modelData.state === "sent" && modelData.status !== "fixed" && modelData.status !== "gone")
                    width: rows.width
                    height: Math.max(52, words.implicitHeight + 20)
                    Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: card.mono ? card.c.text : card.c.divider }
                    readonly property bool desktop: modelData.appId === "org.zirah.Desktop"   // no app icon: a line computer, as the report window draws it
                    AppIcon { visible: !row.desktop; x: 14; anchors.verticalCenter: parent.verticalCenter; appId: row.modelData.appId; icon: "application-x-executable"; size: 28 }
                    Rectangle {
                        visible: row.desktop
                        x: 14; anchors.verticalCenter: parent.verticalCenter
                        width: 28; height: 28; radius: card.c.square ? 0 : 7
                        color: card.mono ? card.c.bg : Qt.alpha(card.t.accent, card.dk ? 0.2 : 0.1)
                        border.width: card.mono ? 1 : 0; border.color: card.c.text
                        PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2; path: "M3 4h18v12H3z M8 20h8 M12 16v4"; color: card.mono ? card.c.text : card.t.accent }
                    }
                    Column {
                        id: words
                        x: 54; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - pill.width - buttons.width - 40
                        Text { width: parent.width; elide: Text.ElideRight; text: row.modelData.title; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: row.modelData.line; color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12) }
                    }
                    Rectangle {
                        id: pill
                        anchors.right: buttons.left; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                        width: pillText.implicitWidth + 16; height: 22; radius: card.c.square ? 0 : 11
                        color: card.tone(row.modelData.tone)[0]
                        border.width: card.mono ? 1 : 0; border.color: card.c.text
                        Text { id: pillText; anchors.centerIn: parent; text: row.modelData.pill; color: card.tone(row.modelData.tone)[1]; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    }
                    Row {
                        id: buttons
                        anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        PushButton { text: qsTr("See it"); onClicked: ProblemReports.see(row.modelData.id) }
                        PushButton {
                            visible: row.canDelete
                            enabled: !ProblemReports.busy
                            text: row.modelData.state === "sent" ? qsTr("Ask to delete") : qsTr("Don’t send")
                            onClicked: {
                                const id = row.modelData.id
                                if (row.modelData.state !== "sent" || !card.host || !card.host.confirm) { ProblemReports.askDelete(id); return }
                                card.host.confirm.ask(qsTr("Ask to delete report %1?").arg(row.modelData.number),
                                                      qsTr("Zirah’s report server deletes it at once, and it goes from this list. It’s gone from Cloudflare’s backups 30 days later. This can’t be undone."),
                                                      qsTr("Ask to delete"), () => ProblemReports.askDelete(id))
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- Where they are kept
    Item {
        width: parent.width
        height: Math.max(keptText.implicitHeight, who.height) + 4
        PathIcon { id: lock; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2; path: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3"; color: card.c.muted }
        Text {
            id: keptText
            x: 24; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - who.width - 12
            wrapMode: Text.Wrap
            text: qsTr("Kept on %1 for 90 days, then deleted.").arg(ProblemReports.host)
            color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Link { id: who; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Who keeps them, and why"); onClicked: ProblemReports.openPage("privacy") }
    }

    // ---- What's sent by itself (the board "By themselves"): to read before turning it on
    NetSheet {
        id: sent
        host: card.host
        cardWidth: 600
        property bool turningOn: false
        Accessible.name: qsTr("What’s sent by itself")
        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("What’s sent by itself"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.Bold }
        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Only when Zirah, or one of Zirah’s own apps, stops by mistake."); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(13) }
        ReportsSent {
            width: parent.width
            since: sent.turningOn ? "" : ProblemReports.since
            words: ProblemReports.words
            onTurnOff: { ProblemReports.mode = "ask"; sent.close() }
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            PushButton { text: sent.turningOn ? qsTr("Cancel") : qsTr("Done"); primary: !sent.turningOn; onClicked: sent.close() }
            PushButton { visible: sent.turningOn; text: qsTr("Send them by themselves"); primary: true; onClicked: { ProblemReports.mode = "itself"; sent.close() } }
        }
    }
}
