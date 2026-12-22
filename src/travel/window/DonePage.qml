import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// Home: what came back, what is there twice, what the drive couldn't give
// back, and the copy it keeps.
StepPage {
    id: page
    property var win: null
    readonly property var trip: Travel.trip
    readonly property var report: Travel.live.report || ({})
    readonly property var damaged: report.damaged || []
    readonly property bool whole: !damaged.length && !report.passwordsDamaged && !report.settingsDamaged && !report.versionsMissing
    readonly property var both: report.bothNames || []
    readonly property var problems: report.problems || []
    readonly property bool drive: trip.placeKind === "drive"
    // The trip's other drive, when the one it came from couldn't give everything back
    readonly property string second: Travel.live.second || ""
    readonly property string otherName: whole || !second || !report.from ? "" : report.from === trip.driveUuid ? second : trip.place || ""
    readonly property var otherHere: { if (otherName !== "") for (const f of Travel.found) if (f.mine && f.driveUuid !== report.from) return f; return null }
    leastHeight: 480
    Component.onCompleted: { Travel.readLocks(); if (otherName !== "") Travel.lookForDrives() }
    Timer { interval: 2500; repeat: true; running: page.visible && page.otherName !== ""; onTriggered: Travel.lookForDrives() }
    note: Travel.problem || (trip.keepText ? (drive ? (second ? qsTr("“%1” and “%2” keep their sealed copies until %3. Then Zirah asks if it may empty them.").arg(trip.place || "").arg(second).arg(trip.keepText)
                                                                      : qsTr("“%1” keeps its sealed copy until %2. Then Zirah asks if it may empty it.").arg(trip.place || "").arg(trip.keepText)) : qsTr("The sealed copy stays on “%1”.").arg(trip.place || "")) : "")
    noteBad: Travel.problem !== ""
    buttons: [
        PushButton { height: 32; visible: page.trip.phase === "home"; text: page.drive ? (page.second ? qsTr("Empty the drives’ copies…") : qsTr("Empty the drive’s copy…")) : qsTr("Forget the copy…"); property string command: "emptyCopy"; onClicked: page.win.run(command) },
        PushButton { height: 32; primary: true; text: qsTr("Done"); onClicked: page.win.close() }
    ]
    HeroCard {
        Layout.fillWidth: true; Layout.preferredHeight: Math.max(212, said.implicitHeight + 40)
        hue: TravelLook.house
        Professor { id: prof; x: 28; anchors.bottom: parent.bottom; anchors.bottomMargin: -1; width: 192; height: 192; move: page.whole ? "happy" : "reads" }
        Column {
            id: said
            anchors { left: prof.right; leftMargin: 24; right: art.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 5
            Line { width: parent.width; text: page.whole ? qsTr("Everything is back") : qsTr("Almost all of it is back"); size: 26; font.weight: Font.Bold; color: TravelLook.homeInk }
            Line { width: parent.width; size: 14; lineHeight: 1.25; text: page.report.files === 1 ? (page.report.versionsMissing ? qsTr("The file is where it was, with its date.") : qsTr("The file is where it was, with its date and older versions."))
                : page.report.versionsMissing ? qsTr("%Ln files are where they were, with their dates.", "", page.report.files || 0) : qsTr("%Ln files are where they were, with their dates and older versions.", "", page.report.files || 0) }
        }
        HomeArt { id: art; anchors { right: parent.right; rightMargin: 20; bottom: parent.bottom } width: 282; height: 184 }
    }
    Repeater {
        model: [
            page.damaged.length ? { d: TravelLook.icons.drive, hue: "#B45309", warn: true, title: page.damaged.length === 1 ? qsTr("1 file couldn’t be read from the drive") : qsTr("%Ln files couldn’t be read from the drive", "", page.damaged.length), text: ((Travel.look.backup || {}).ready ? (page.damaged.length === 1 ? qsTr("Your backup may have it:") : qsTr("Your backup may have them. Their names:")) : page.damaged.length === 1 ? qsTr("Its name:") : qsTr("Their names:")) + " " + page.damaged.slice(0, 6).join(", ") + (page.damaged.length > 6 ? "…" : "") } : null,
            page.otherName !== "" ? { d: TravelLook.icons.drive, hue: TravelLook.house, act: "other", title: qsTr("“%1” has the same").arg(page.otherName), text: page.otherHere ? qsTr("What’s missing can come from there.") : qsTr("Plug it in, and what’s missing can come from there.") } : null,
            page.report.passwordsDamaged ? { d: TravelLook.icons.key, hue: "#B45309", warn: true, title: qsTr("The passwords couldn’t be read from the drive"), text: qsTr("They’re still on it, sealed. Don’t empty it, and try another cable or port.") } : null,
            page.report.settingsDamaged ? { d: TravelLook.icons.drive, hue: "#B45309", warn: true, title: qsTr("The accounts’ settings couldn’t be read from the drive"), text: qsTr("Sign in to them again in Control Panel › Accounts. Your mail and files are with them, not here.") } : null,
            page.report.versionsMissing ? { d: TravelLook.icons.drive, hue: "#B45309", warn: true, title: page.report.versionsMissing === 1 ? qsTr("1 older version didn’t come back") : qsTr("%Ln older versions didn’t come back", "", page.report.versionsMissing), text: qsTr("The files themselves are fine. The drive keeps its copy until %1.").arg(Travel.trip.keepText || "") } : null,
            (page.report.both || 0) > 0 ? { d: TravelLook.icons.file, hue: TravelLook.house, title: page.report.both === 1 ? qsTr("1 file is there twice") : qsTr("%Ln files are there twice", "", page.report.both), text: (page.report.both === 1 ? qsTr("You changed it on the trip, so you keep both. The one from home says so in its name:") : qsTr("You changed them on the trip, so you keep both. The ones from home say so in their names:")) + " " + page.both.slice(0, 6).join(", ") + (page.both.length > 6 ? "…" : "") } : null,
            (page.report.passwords || 0) > 0 ? { d: VirusLook.icons.lock, hue: "#15803D", title: page.report.passwords === 1 ? qsTr("1 password is back") : qsTr("%Ln passwords are back", "", page.report.passwords), text: qsTr("The ones you saved on the trip are still there too.") } : null,
            { d: VirusLook.icons.lock, hue: "#7C3AED", title: qsTr("The stricter locks are open again"), text: qsTr("They’re as they were before the trip.") },
            Travel.pinForTrip ? { d: TravelLook.icons.key, hue: TravelLook.house, act: "pin", title: qsTr("The trip’s PIN is still asked at every start"), text: qsTr("Taking it away needs an administrator’s password.") } : null
        ].filter((x) => x !== null)
        PlainCard {
            id: row
            required property var modelData
            Layout.fillWidth: true
            implicitHeight: Math.max(38, words.implicitHeight) + 26
            color: row.modelData.warn ? TravelLook.warnSoft : VirusLook.card
            border.color: row.modelData.warn ? TravelLook.warnLine : VirusLook.cardBorder
            IconBox { id: ib; x: 14; anchors.verticalCenter: parent.verticalCenter; size: 38; path: row.modelData.d; hue: row.modelData.hue }
            PushButton {
                id: off
                visible: row.modelData.act === "pin" || row.modelData.act === "other" && page.otherHere !== null
                anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                height: 30
                text: row.modelData.act === "pin" ? qsTr("Take it away…") : qsTr("Unpack from it…")
                onClicked: {
                    if (row.modelData.act === "pin") { Travel.openPage("travel/pinoff"); return }
                    page.win.pickedDrive = page.otherHere.driveUuid
                    page.win.pickedCopy = page.otherHere.id
                    page.win.wish = "copy"
                }
            }
            TwoLines { id: words; anchors { left: ib.right; leftMargin: 14; right: off.visible ? off.left : parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter } title: row.modelData.title; text: row.modelData.text; titleSize: 14; textSize: 12.5 }
        }
    }
    Item { Layout.fillHeight: true }
}
