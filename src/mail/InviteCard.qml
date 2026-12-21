import QtQuick
import Zirah.Ui
import Zirah.Mail
import "Icons.js" as Icons

// An invitation in Mail (the design's boards "Invitation", "Changed" and
// "Stranger"): the message's calendar part read by Calendar and Contacts'
// service (Mail only hands it over), with when and where, who's coming, your
// day around it and any clash, and Accept, Maybe or Decline. The answer goes
// the way the account expects (Mail.answerInvitation). Updates show what
// moved; a cancellation says it's gone from your calendar. Invitations from
// people you don't know are shown too, but nothing is added by itself and
// their links stay switched off.
Rectangle {
    id: card
    property var inv: ({})
    readonly property var c: Theme.c
    readonly property var t: Theme.t
    readonly property var ev: inv.invitation || ({})
    readonly property string state_: inv.state || ""
    readonly property string method: ev.method || ""
    readonly property bool stranger: !inv.known && !inv.loading && !inv.error
    readonly property bool cancelled: method === "CANCEL"
    readonly property bool reply: method === "REPLY"
    readonly property string myStatus: inv.myStatus || (ev.me ? ev.me.status : "") || ""
    readonly property color hue: c.mono ? "#000000" : (inv.color || c.accent)
    readonly property color warn: c.warn
    visible: !!inv && (inv.loading || inv.error || !!ev.uid)
    implicitHeight: col.implicitHeight + 28
    radius: c.square ? 0 : 12
    color: c.mono ? "#FFFFFF" : Qt.rgba(hue.r, hue.g, hue.b, 0.06)
    border.width: c.mono ? 2 : 1
    border.color: c.mono ? "#000000" : Qt.rgba(hue.r, hue.g, hue.b, 0.3)

    // For the window's commands (Message › Accept Invitation …): the answer row is open
    readonly property bool answerOpen: !!ev.uid && !cancelled && !reply && state_ !== "stale" && method === "REQUEST"
    readonly property bool canKeep: cancelled && !!inv.removed
    signal command(string id)
    function act(id) {
        switch (id) {
        case "acceptInvite": Mail.answerInvitation("ACCEPTED", note.text, false, card.inv.calendar || ""); return true
        case "maybeInvite": Mail.answerInvitation("TENTATIVE", note.text, false, card.inv.calendar || ""); return true
        case "declineInvite": Mail.answerInvitation("DECLINED", note.text, false, card.inv.calendar || ""); return true
        case "declineQuietly": Mail.answerInvitation("DECLINED", "", true, ""); return true
        case "addAnyway": Mail.answerInvitation("ACCEPTED", "", false, card.inv.calendar || ""); return true
        case "keepCancelled": Mail.keepCancelled(); return true
        }
        return false
    }
    function hm(s) { return Qt.formatTime(new Date(s * 1000), "HH:mm") }
    function dayWords(s) { return Qt.formatDate(new Date(s * 1000), "dddd d MMMM") }
    function whenText() {
        if (!ev.start) return ""
        if (ev.allDay) return qsTr("All day, %1").arg(dayWords(ev.start))
        return hm(ev.start) + " – " + hm(ev.end) + (ev.tz && ev.tz !== "UTC" ? " · " + ev.tz.split("/").pop().replace("_", " ") + qsTr(" time") : "")
    }
    function going() {
        const a = ev.attendees || []
        return a.filter(p => p.status === "ACCEPTED").length
    }
    function statusWord(s) { return s === "ACCEPTED" ? qsTr("Yes") : s === "TENTATIVE" ? qsTr("Maybe") : s === "DECLINED" ? qsTr("No") : "" }
    readonly property string answerWay: {
        const who = (ev.organizer && (ev.organizer.name || ev.organizer.email)) || qsTr("the organizer")
        const first = String(who).split(" ")[0]
        const by = inv.answerBy === "microsoft" ? qsTr("through Microsoft 365") : inv.answerBy === "google" ? qsTr("through Google")
                 : inv.answerBy === "server" ? qsTr("through your calendar server") : qsTr("by e-mail, from the account it came to")
        return qsTr("Goes in %1. Your answer goes to %2 %3.").arg(inv.calendarWords || inv.calendarName || qsTr("your calendar")).arg(first).arg(by)
    }

    Column {
        id: col
        x: 14; y: 14
        width: parent.width - 28
        spacing: 10

        Text {
            visible: !!card.inv.loading
            text: qsTr("Reading the invitation…")
            color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12)
        }
        Text {
            visible: !!card.inv.error
            width: parent.width; wrapMode: Text.Wrap
            text: card.inv.error ? qsTr("This message has an invitation, but Calendar couldn’t read it: %1").arg(card.inv.error) : ""
            color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12)
        }

        // From someone you don't know: nothing added, links off
        Rectangle {
            visible: card.stranger && !card.reply
            width: parent.width
            height: strangerCol.implicitHeight + 20
            radius: card.c.square ? 0 : 8
            color: card.c.mono ? "#FFFFFF" : Qt.rgba(card.warn.r, card.warn.g, card.warn.b, 0.1)
            border.width: 1
            border.color: card.c.mono ? "#000000" : Qt.rgba(card.warn.r, card.warn.g, card.warn.b, 0.45)
            Row {
                x: 10; y: 10
                width: parent.width - 20
                spacing: 8
                PathIcon { size: 16; path: Icons.alert; color: card.c.mono ? "#000000" : card.warn }
                Column {
                    id: strangerCol
                    width: parent.width - 24
                    spacing: 3
                    Text { text: qsTr("From someone you don’t know"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("%1 isn’t in your contacts and you’ve never written to it. Nothing was added to your calendar, and its links are switched off.")
                              .arg(String((card.ev.organizer && card.ev.organizer.email) || "").split("@").pop() || qsTr("The sender"))
                        color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
        }

        // The event: a date tile, then what, when, where, who
        Row {
            visible: !!card.ev.uid
            width: parent.width
            spacing: 14
            Rectangle {
                width: 66; height: 74
                radius: card.c.square ? 0 : 10
                color: card.c.mono ? "#000000" : card.hue
                opacity: card.cancelled ? 0.5 : 1
                Column {
                    anchors.centerIn: parent
                    spacing: 0
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: card.ev.start ? Qt.formatDate(new Date(card.ev.start * 1000), "ddd").toUpperCase() : ""; color: "#FFFFFF"; opacity: 0.85; font.family: card.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: card.ev.start ? Qt.formatDate(new Date(card.ev.start * 1000), "d") : ""; color: "#FFFFFF"; font.family: card.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.Bold }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: card.ev.start ? Qt.formatDate(new Date(card.ev.start * 1000), "MMM yyyy").toUpperCase() : ""; color: "#FFFFFF"; opacity: 0.85; font.family: card.t.font; font.pixelSize: Theme.fs(9); font.weight: Font.DemiBold }
                }
            }
            Column {
                width: parent.width - 80
                spacing: 4
                Row {
                    spacing: 8
                    Rectangle {
                        visible: card.state_ === "update" || card.cancelled || card.state_ === "stale" || card.reply
                        width: tagText.implicitWidth + 14; height: 20; radius: card.c.square ? 0 : 10
                        color: card.c.mono ? "#000000" : Qt.rgba(card.hue.r, card.hue.g, card.hue.b, 0.15)
                        Text {
                            id: tagText
                            anchors.centerIn: parent
                            text: card.cancelled ? qsTr("Cancelled") : card.reply ? qsTr("An answer") : card.state_ === "stale" ? qsTr("An older copy") : qsTr("Changed by the organizer")
                            color: card.c.mono ? "#FFFFFF" : card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                        }
                    }
                    Text {
                        visible: card.stranger && !card.reply
                        text: qsTr("Not in your contacts")
                        color: card.c.mono ? "#000000" : card.warn; font.family: card.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: card.ev.summary || qsTr("(no title)")
                    color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                    font.strikeout: card.cancelled
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: card.whenText() + (card.ev.repeatWords ? " · " + card.ev.repeatWords : "")
                    color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    visible: !!(card.ev.location || card.ev.link)
                    // A stranger's links are only words
                    text: (card.ev.location || "") + (card.ev.link && card.ev.location.indexOf(card.ev.link) < 0 ? (card.ev.location ? qsTr(", or ") : "") + card.ev.link : "")
                          + (card.stranger && card.ev.link ? qsTr(" (link switched off)") : "")
                    color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12)
                }
                // Who: the first faces, the organizer, how many said yes
                Row {
                    spacing: 8
                    visible: (card.ev.attendees || []).length > 0
                    Row {
                        spacing: -5
                        Repeater {
                            model: (card.ev.attendees || []).slice(0, 5)
                            delegate: Rectangle {
                                required property var modelData
                                width: 20; height: 20; radius: 10
                                color: card.c.mono ? "#FFFFFF" : ["#2563EB", "#DB2777", "#16A34A", "#D97706", "#7C3AED"][Math.abs(String(modelData.email).length * 7) % 5]
                                border.width: card.c.mono ? 1 : 1.5; border.color: card.c.mono ? "#000000" : "#FFFFFF"
                                Text { anchors.centerIn: parent; text: String(modelData.name || modelData.email || "?").split(/[ @.]/).filter(x => x).slice(0, 2).map(x => x[0]).join("").toUpperCase(); color: card.c.mono ? "#000000" : "#FFFFFF"; font.family: card.t.font; font.pixelSize: Theme.fs(8); font.weight: Font.Bold }
                            }
                        }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("%1 organizes · %2 invited · %3 said yes").arg((card.ev.organizer && (card.ev.organizer.name || card.ev.organizer.email)) || "?")
                              .arg((card.ev.attendees || []).length).arg(card.going())
                        color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
        }

        // Your day around it: what else is on, the invitation in the hue
        Rectangle {
            id: strip
            visible: !!card.ev.uid && !card.ev.allDay && !card.cancelled && !card.reply && card.ev.start > 0
            width: parent.width; height: 46
            radius: card.c.square ? 0 : 8
            color: card.c.mono ? "#FFFFFF" : card.c.segBg
            border.width: card.c.mono ? 1 : 0; border.color: "#000000"
            readonly property double from: card.ev.start ? Math.floor(card.ev.start / 3600) * 3600 - 2 * 3600 : 0
            readonly property double span: 6 * 3600
            function xOf(s) { return Math.max(0, Math.min(width, (s - from) / span * width)) }
            Repeater {
                model: 7
                delegate: Item {
                    required property int index
                    x: index * strip.width / 6; width: 1; height: strip.height
                    Rectangle { width: 1; height: parent.height; color: card.c.divider; visible: parent.index > 0 && parent.index < 6 }
                    Text { x: 3; y: 2; visible: parent.index < 6; text: Qt.formatTime(new Date((strip.from + parent.index * 3600) * 1000), "HH:mm"); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(9) }
                }
            }
            Repeater {
                model: (card.inv.day || []).filter(o => !o.allDay)
                delegate: Rectangle {
                    required property var modelData
                    x: strip.xOf(modelData.start); y: 22
                    width: Math.max(4, strip.xOf(modelData.end) - x - 1); height: 16
                    visible: width > 2
                    radius: card.c.square ? 0 : 4
                    color: card.c.mono ? "#FFFFFF" : Qt.lighter(modelData.color || "#94A3B8", 1.6)
                    border.width: 1; border.color: card.c.mono ? "#000000" : (modelData.color || "#94A3B8")
                    Text { x: 3; width: parent.width - 5; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: modelData.summary; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(9) }
                }
            }
            Rectangle {
                x: strip.xOf(card.ev.start); y: 14
                width: Math.max(6, strip.xOf(card.ev.end) - x); height: 28
                radius: card.c.square ? 0 : 5
                color: card.c.mono ? "#000000" : Qt.rgba(card.hue.r, card.hue.g, card.hue.b, 0.85)
                Text { x: 4; width: parent.width - 6; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: card.ev.summary || ""; color: "#FFFFFF"; font.family: card.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold }
            }
        }
        Text {
            visible: !!card.ev.uid && !card.cancelled && !card.reply && !card.ev.allDay
            width: parent.width; wrapMode: Text.Wrap
            readonly property var clashes: card.inv.clashes || []
            text: clashes.length ? qsTr("Overlaps %1 at %2 (%3)").arg(clashes[0].summary).arg(card.hm(clashes[0].start)).arg(clashes[0].calendarName)
                                   + (clashes.length > 1 ? qsTr(" and %n more", "", clashes.length - 1) : "")
                                 : qsTr("Free then: nothing else on %1 between %2 and %3.").arg(card.dayWords(card.ev.start)).arg(card.hm(card.ev.start)).arg(card.hm(card.ev.end))
            color: clashes.length ? (card.c.mono ? "#000000" : card.warn) : card.c.ok
            font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: clashes.length ? Font.DemiBold : Font.Normal
        }

        // What happened already
        Text {
            visible: card.cancelled || card.reply || card.state_ === "stale" || card.state_ === "answered" || card.state_ === "declinedQuietly" || (card.state_ === "update" && !!card.inv.applied)
            width: parent.width; wrapMode: Text.Wrap
            text: card.cancelled ? (card.inv.removed ? qsTr("It’s gone from %1.").arg(card.inv.calendarName) : card.inv.kept ? qsTr("You kept it in your calendar.") : qsTr("It isn’t in your calendars."))
                : card.reply ? qsTr("%1 answered: %2.").arg((card.ev.attendees || []).length ? (card.ev.attendees[0].name || card.ev.attendees[0].email) : qsTr("Someone"))
                                                        .arg(card.statusWord((card.ev.attendees || []).length ? card.ev.attendees[0].status : "") || qsTr("no answer")) + (card.inv.recorded ? qsTr(" It’s on your copy of the event.") : "")
                : card.state_ === "stale" ? qsTr("Your calendar has a newer copy of this event, so this one changes nothing.")
                : card.state_ === "declinedQuietly" ? qsTr("You declined quietly. Nobody was told.")
                : card.state_ === "update" ? qsTr("Your calendar already shows the new time. Your %1 stays unless you change it.").arg(card.statusWord(card.myStatus) || qsTr("answer"))
                : qsTr("You said %1.").arg(card.statusWord(card.myStatus))
            color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12)
        }

        // The answer
        Flow {
            visible: !!card.ev.uid && !card.cancelled && !card.reply && card.state_ !== "stale" && card.method === "REQUEST"
            width: parent.width
            spacing: 8
            PushButton {
                visible: !card.stranger
                primary: true
                text: card.myStatus === "ACCEPTED" ? qsTr("Still going", "an invitation already accepted: I am still coming to it") : qsTr("Accept")
                implicitHeight: 28; fontSize: 12.5; padding: 14
                enabled: !card.inv.answering
                readonly property string command: "acceptInvite"
                onClicked: card.command(command)
            }
            PushButton {
                visible: !card.stranger
                text: qsTr("Maybe")
                implicitHeight: 28; fontSize: 12.5; padding: 14
                enabled: !card.inv.answering
                readonly property string command: "maybeInvite"
                onClicked: card.command(command)
            }
            PushButton {
                visible: !card.stranger
                text: qsTr("Decline")
                implicitHeight: 28; fontSize: 12.5; padding: 14
                enabled: !card.inv.answering
                readonly property string command: "declineInvite"
                onClicked: card.command(command)
            }
            // A stranger: declining quietly tells them nothing (not even that the address works)
            PushButton {
                visible: card.stranger
                primary: true
                text: qsTr("Decline quietly")
                implicitHeight: 28; fontSize: 12.5; padding: 14
                readonly property string command: "declineQuietly"
                onClicked: card.command(command)
            }
            PushButton {
                visible: card.stranger
                text: qsTr("Add anyway…")
                implicitHeight: 28; fontSize: 12.5; padding: 14
                readonly property string command: "addAnyway"
                onClicked: card.command(command)
            }
            Rectangle {
                visible: !card.stranger
                width: Math.min(260, parent.width); height: 28
                radius: card.c.square ? 0 : 6
                color: card.c.fieldBg; border.width: 1; border.color: card.c.fieldBorder
                TextInput {
                    id: note
                    anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    color: card.c.fieldText; font.family: card.t.font; font.pixelSize: Theme.fs(12)
                    Accessible.name: qsTr("A note with your answer")
                    Text { visible: !note.text && !note.activeFocus; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Add a note to your answer…"); color: card.c.muted; font: note.font }
                }
            }
        }
        PushButton {
            visible: card.cancelled && !!card.inv.removed
            text: qsTr("Keep it anyway")
            implicitHeight: 28; fontSize: 12.5; padding: 14
            readonly property string command: "keepCancelled"
            onClicked: card.command(command)
        }
        Text {
            visible: !!card.ev.uid && card.method === "REQUEST" && !card.stranger && card.state_ !== "stale"
            width: parent.width; wrapMode: Text.Wrap
            text: card.answerWay
            color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text {
            visible: card.stranger && card.method === "REQUEST"
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("Declining quietly sends nothing back, so the sender can’t tell your address works. Google accounts add such invitations by themselves unless Google Calendar’s “Only if the sender is known” setting is on; Zirah links there.")
            color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
}
