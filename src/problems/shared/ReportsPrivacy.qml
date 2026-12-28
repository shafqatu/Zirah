import QtQuick
import Zirah.Ui

// Problem reports: what we keep, and why (the board "Privacy page"): fourteen
// short answers. The two on a check of a computer and the public list (28 Dec
// 2026, Zirah 0.9.12) are a DRAFT for a lawyer, in English only, like the same
// points on zirah.org/privacy.html#reports. Shared: zirah-problems --privacy, Control Panel › Privacy and
// Welcome's Privacy step. Who keeps them is filled in from
// /usr/share/zirah/problems/privacy.json (blanks: keeper, contact), and shows as
// a marked blank while empty. Where they're kept (Cloudflare, in the EU) is in
// the sentences themselves, so it's translated with them.
//   ReportsPrivacy { width: 700; blanks: ProblemReports.blanks; columns: 2 }
Grid {
    id: list
    property var blanks: ({})
    readonly property var c: Theme.c
    readonly property bool mono: Theme.t.style === "mono"
    readonly property bool dk: !mono && Theme.t.dark === true
    columns: 2
    columnSpacing: 10; rowSpacing: 10
    function esc(s) { return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }
    function fill(key, blank) {
        const v = (list.blanks || {})[key] || ""
        if (v !== "") return "<b>" + esc(v) + "</b>"
        return "<span style=\"background-color:" + (list.dk ? "#5B4A1F" : "#FDE7B0") + ";color:" + (list.dk ? "#FDE68A" : "#7C4A03") + "\"><b>&nbsp;" + blank + "&nbsp;</b></span>"
    }
    readonly property var sections: [
        { t: qsTr("Who keeps them"), i: "M9 11a3.5 3.5 0 1 0 0-7a3.5 3.5 0 1 0 0 7z M2.5 20c.5-3.5 3.2-5.5 6.5-5.5s6 2 6.5 5.5 M16 4.5a3.5 3.5 0 0 1 0 6.5 M18 14.6c2 .6 3.3 2.4 3.6 5.4", h: "#2563EB",
          s: esc(qsTr("Reports are kept by %1, who makes Zirah. Write to %2 about anything on this page.")).arg(fill("keeper", "[NAME]")).arg(fill("contact", "[CONTACT]")) },
        { t: qsTr("What’s in them"), i: "M6 3h8l4 4v14H6z M14 3v4h4 M9 11h6 M9 14.5h6 M9 18h4", h: "#7C3AED",
          s: esc(qsTr("Every report: the app’s name, id and version, and when and how it stopped (its signal) or the kind of problem. One sent by itself also: when you said yes, and to which version of the words. One you send: your words, where it failed (or, if Linux stopped it for using all the memory, how much it used), the app’s last lines (or a line of the log you report, with up to five of the same program’s lines either side), and Zirah’s version, chip, graphics, memory, language. One sent by itself: the same, without your words and the lines. Always taken out: names and addresses. Never sent by itself: apps from the Store, boxes or Windows.")) },
        { t: qsTr("What for"), i: "M14.5 6.5a4 4 0 0 0 5 5L21 13l-3 3-1.5-1.5a4 4 0 0 0-5-5L4 17v3h3l7.5-7.5", h: "#0F766E",
          s: esc(qsTr("Only to find and fix faults in Zirah. Nothing else.")) },
        { t: qsTr("Why we may"), i: "M4 4.5A1.5 1.5 0 0 1 5.5 3H20v15H5.5A1.5 1.5 0 0 0 4 19.5z M4 19.5A1.5 1.5 0 0 0 5.5 21H20v-3", h: "#D97706",
          s: esc(qsTr("Your yes (GDPR art. 6(1)(a)). The one-hour address code that stops floods rests on our legitimate interest (art. 6(1)(f)).")) },
        { t: qsTr("Who else"), i: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.5 3.5 5.5 3.5 9s-1 6.5-3.5 9 M12 3c-2.5 2.5-3.5 5.5-3.5 9s1 6.5 3.5 9", h: "#DB2777",
          s: esc(qsTr("No one else reads them. Cloudflare, Inc. stores them for us, in the EU. Cloudflare is an American company, certified under the EU-U.S. Data Privacy Framework.")) },
        { t: qsTr("How long"), i: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3.5 2", h: "#0891B2",
          s: esc(qsTr("90 days, long enough to find and fix the fault, then 30 more days in Cloudflare’s backups. We never keep your address: a scrambled code of it lives one hour. Reports waiting on your computer: 30 days, unless sent.")) },
        { t: qsTr("Your rights"), i: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3", h: "#16A34A",
          s: esc(qsTr("See a report, delete it (Control Panel › Privacy › Ask to delete), take back your yes, complain to your data authority. Without its key we can’t tell which report is yours: if the key is lost, write with the number.")) },
        { t: qsTr("Your choice"), i: "M8 13V5.5a1.5 1.5 0 0 1 3 0V11 M11 11V4.5a1.5 1.5 0 0 1 3 0V11 M14 11V6a1.5 1.5 0 0 1 3 0v8c0 4-3 7-6.5 7S5 18 4.5 15l-1.5-4a1.5 1.5 0 0 1 2.8-1L8 13", h: "#64748B",
          s: esc(qsTr("Sending is up to you. Nothing in Zirah depends on it.")) },
        { t: qsTr("No profiles"), i: "M3 3l18 18 M10.5 6.2A9.8 9.8 0 0 1 12 6c5 0 8.5 4 9.5 6-.5 1-1.5 2.4-3 3.7 M6.5 7.6C4.6 8.9 3.2 10.7 2.5 12c1 2 4.5 6 9.5 6 1.8 0 3.3-.5 4.6-1.2", h: "#9333EA",
          s: esc(qsTr("Reports are never put together into a picture of a person.")) },
        { t: qsTr("A check of your computer"), i: "M4 5h16v11H4z M2 19h20 M9 10.5l2 2 4-4", h: "#0284C7",
          s: esc(qsTr("From the install stick, Zirah Doctor can check whether Zirah works on this computer. Its report holds the maker and model, the chips, memory, what worked part by part and Zirah’s version; names and addresses are taken out, and the serial number is never in it. It goes only when you press Send.")) },
        { t: qsTr("The public list of computers"), i: "M9 6h11 M9 12h11 M9 18h11 M4 5h2v2H4z M4 11h2v2H4z M4 17h2v2H4z", h: "#4F46E5",
          s: esc(qsTr("Only with the second tick, a check adds one row to the list on zirah.org: the maker and model, the chips, Zirah’s version, the month and what worked, never who sent it. We look at each row first. It stays until it’s removed with the report’s key (Ask to delete), or when you write with its number, even after the report’s 90 days.")) },
        { t: qsTr("Under 16"), i: "M12 7a2.5 2.5 0 1 0 0-5a2.5 2.5 0 1 0 0 5z M7 22l1-7-3-2 3.5-4h7L19 13l-3 2 1 7", h: "#EA580C",
          s: esc(qsTr("Ask a parent or guardian before turning on reports sent by themselves.")) },
        { t: qsTr("Kept safe"), i: "M12 3l7.5 3v5.5c0 4.5-3 7.9-7.5 9.5c-4.5-1.6-7.5-5-7.5-9.5V6z M8.5 12l2.5 2.5 4.5-4.8", h: "#15803D",
          s: esc(qsTr("HTTPS only. Only the keeper can open the reading page, with a one-time code sent to a mailbox with its own second step. After a breach, the authority hears within 72 hours.")) },
        { t: qsTr("Changes"), i: "M4.5 19.5l4-1 10.5-10.5-3-3L5.5 15.5z", h: "#475569",
          s: esc(qsTr("This page is from %1. Changes are told in the release notes.")).arg(Qt.locale().toString(new Date(2026, 11, 28), "d MMMM yyyy")) }]

    Repeater {
        model: list.sections
        delegate: Rectangle {
            id: sec
            required property var modelData
            required property int index
            width: (list.width - (list.columns - 1) * list.columnSpacing) / list.columns
            height: Math.max(76, body.y + body.implicitHeight + 14)
            radius: list.c.square ? 0 : 10
            color: list.mono ? list.c.bg : Theme.t.cardBg
            border.width: 1; border.color: list.mono ? list.c.text : Theme.t.cardBorder
            Rectangle {
                x: 14; y: 14; width: 32; height: 32
                radius: list.c.square ? 0 : 8
                color: list.mono ? list.c.bg : Qt.rgba(Qt.color(sec.modelData.h).r, Qt.color(sec.modelData.h).g, Qt.color(sec.modelData.h).b, list.dk ? 0.20 : 0.12)
                border.width: list.mono ? 1 : 0; border.color: list.c.text
                PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 2; path: sec.modelData.i; color: list.mono ? list.c.text : list.dk ? Qt.lighter(sec.modelData.h, 1.5) : sec.modelData.h }
            }
            Text {
                id: head
                x: 58; y: 14; width: parent.width - 72
                text: (sec.index + 1) + ". " + sec.modelData.t
                wrapMode: Text.Wrap
                color: list.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
            }
            Text {
                id: body
                x: 58; y: head.y + head.implicitHeight + 4; width: parent.width - 72
                text: sec.modelData.s
                textFormat: Text.StyledText
                wrapMode: Text.Wrap; lineHeight: 1.15
                color: list.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }
}
