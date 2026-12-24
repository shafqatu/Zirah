import QtQuick
import Zirah.Ui
import Zirah.Doctor

// Updates and repair (board DoctorAround › Repair). Zirah's system is sealed,
// so nothing in it goes missing or gets damaged: "repair" means going back to
// the version that worked (Updates keeps it in the other copy, A or B), a
// backup that's current, which apps crashed, and shortcuts that lead nowhere.
// Going back and removing shortcuts wait for a yes (confirmDialog).
DocPage {
    id: page
    title: qsTr("Updates and repair")
    // (a development build isn't sealed: the card below says so, and this mustn't say otherwise)
    text: RepairCheck.read && !RepairCheck.sealed
          ? qsTr("On an installed Zirah the system is sealed, so files can’t go missing or get damaged, and “repair” means going back to the version that worked.")
          : qsTr("Zirah’s system is sealed, so files can’t go missing or get damaged. Here “repair” means going back to the version that worked.")
    move: "books"
    say: (RepairCheck.updates.ready || "") !== "" ? qsTr("Restart to finish the update.") : ""

    Component.onCompleted: RepairCheck.refreshGlance()

    readonly property real contentWidth: Math.min(page.innerWidth, 1300)
    readonly property bool side: contentWidth >= 820
    readonly property var updates: RepairCheck.updates
    readonly property var copies: updates.copies || []
    readonly property var running: copies.find((c) => c.running) || null
    readonly property var other: copies.find((c) => !c.running) || null
    readonly property bool canGoBack: updates.here === true && (updates.previous || "") !== "" && other !== null
                                      && other.state === "kept" && other.version === updates.previous && updates.wentBack !== updates.previous

    // "today", "yesterday", else the day ("2 Dec"), for the middle of a sentence
    function dayWords(epoch) {
        const d = new Date(epoch * 1000), now = new Date()
        const days = Math.round((new Date(now.getFullYear(), now.getMonth(), now.getDate()) - new Date(d.getFullYear(), d.getMonth(), d.getDate())) / 86400000)
        return days === 0 ? qsTr("today") : days === 1 ? qsTr("yesterday") : Doctor.day(epoch)
    }
    function spanWords(c) {
        if (!c || !c.from) return ""
        const from = Doctor.day(c.from)
        if (c.running || !c.to) return qsTr("Installed %1").arg(from)
        return qsTr("Ran from %1 to %2").arg(from).arg(Doctor.day(c.to))
    }

    // ---- small pieces ----
    component Pill: Rectangle {
        id: pill
        property string tone: "info"
        property string text: ""
        readonly property var tn: DoctorLook.tone(tone)
        width: pillText.implicitWidth + 18; height: 20
        radius: DoctorLook.pillR
        color: DoctorLook.mono ? DoctorLook.paper : tn.soft
        border.width: DoctorLook.mono ? 1 : 0
        border.color: DoctorLook.ink
        Text { id: pillText; anchors.centerIn: parent; text: pill.text; color: DoctorLook.mono ? DoctorLook.ink : pill.tn.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
    }
    // One copy of the system: what it is, when it ran, how it did
    component Copy: Rectangle {
        id: copy
        property var item: null
        property string tag: ""
        property bool current: false
        property string note: ""
        property string noteTone: "ok"
        height: copyCol.height + 28
        radius: DoctorLook.itemR
        color: DoctorLook.mono ? DoctorLook.paper : current ? DoctorLook.hues.updates.wash : DoctorLook.card
        border.width: current ? 2 : 1
        border.color: DoctorLook.mono ? DoctorLook.ink : current ? DoctorLook.hues.updates.fill : DoctorLook.cardBorder
        Accessible.role: Accessible.StaticText
        Accessible.name: copy.tag + ": Zirah " + (copy.item ? copy.item.version : "") + ". " + copy.note
        Column {
            id: copyCol
            x: 14; y: 14
            width: parent.width - 28
            spacing: 5
            Text { width: parent.width; text: copy.tag.toUpperCase(); elide: Text.ElideRight; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6 }
            Row {
                spacing: 10
                Text { text: copy.item ? qsTr("Zirah %1").arg(copy.item.version) : ""; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold }
                Pill { anchors.verticalCenter: parent.verticalCenter; tone: copy.current ? "ok" : "none"; text: copy.current ? qsTr("Running") : qsTr("Kept") }
            }
            Text { visible: text !== ""; width: parent.width; text: page.spanWords(copy.item); wrapMode: Text.Wrap; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            Row {
                width: parent.width
                spacing: 7
                Rectangle { y: 5; width: 8; height: 8; radius: DoctorLook.square ? 0 : 4; color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.tone(copy.noteTone).fill }
                Text { width: parent.width - 15; text: copy.note; wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
        }
    }
    // A line of a card: a mark, a name, its state and what it means, a button or two
    component ItemRow: Item {
        id: line
        property string tone: "ok"
        property string name: ""
        property string status: ""
        property string detail: ""
        default property alias buttons: buttonRow.data
        width: parent ? parent.width : 0
        height: Math.max(lineWords.height, buttonRow.height) + 20
        Accessible.role: Accessible.StaticText
        Accessible.name: name + ": " + status + ". " + detail
        Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
        StatusIcon { y: 11; tone: line.tone; size: 22 }
        Column {
            id: lineWords
            x: 32; y: 10
            width: parent.width - x - (buttonRow.width > 0 ? buttonRow.width + 10 : 0)
            spacing: 2
            Text { width: parent.width; text: line.name; wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold }
            Text {
                width: parent.width
                text: (line.status !== "" ? line.status + " · " : "") + line.detail
                wrapMode: Text.Wrap
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.12
            }
        }
        Column {
            id: buttonRow
            anchors.right: parent.right
            y: 10
            spacing: 6
        }
    }
    component CardHead: Row {
        id: ch
        property string area: "updates"
        property string icon: ""
        property string title: ""
        width: parent ? parent.width : 0
        spacing: 10
        AreaIcon { area: ch.area; icon: ch.icon; size: 32 }
        Text { width: ch.width - 42; anchors.verticalCenter: parent.verticalCenter; text: ch.title; wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
    }

    // ---- the two copies, and going back ----
    DocCard {
        width: page.contentWidth
        spacing: 14
        Text {
            visible: !RepairCheck.read
            width: parent.width
            height: 60
            verticalAlignment: Text.AlignVCenter
            text: qsTr("Asking Updates…")
            color: DoctorLook.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        }
        // A development build has no update service, and no copy to go back to
        Row {
            visible: RepairCheck.read && page.updates.here !== true
            width: parent.width
            spacing: 12
            StatusIcon { tone: "info"; size: 26 }
            Column {
                width: parent.width - 38
                spacing: 3
                Text { width: parent.width; text: qsTr("Updates aren’t on this computer"); wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                Text {
                    width: parent.width
                    text: RepairCheck.sealed ? qsTr("Zirah’s update service isn’t answering, so the two copies of the system can’t be read.")
                                             : qsTr("This is a development build: it isn’t sealed, and there’s no second copy of the system to go back to.")
                    wrapMode: Text.Wrap
                    color: DoctorLook.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.15
                }
            }
        }
        // This computer runs … ⇄ kept, ready to go back to
        Flow {
            id: copiesRow
            visible: RepairCheck.read && page.updates.here === true && page.running !== null
            width: parent.width
            spacing: 12
            readonly property bool wide: width >= 560 && page.other !== null
            readonly property real copyWidth: wide ? (width - 2 * spacing - 28) / 2 : width
            Copy {
                width: copiesRow.copyWidth
                item: page.running
                current: true
                tag: qsTr("This computer runs")
                note: RepairCheck.sealed ? qsTr("The seal checks out: the system is exactly as signed") : qsTr("Not sealed: its system can be changed")
                noteTone: RepairCheck.sealed ? "ok" : "warn"
            }
            Item {
                visible: copiesRow.wide
                width: 28; height: 60
                PathIcon { anchors.centerIn: parent; size: 22; lineWidth: 2; path: DoctorLook.icons.refresh; color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.hues.updates.ink }
            }
            Copy {
                visible: page.other !== null
                width: copiesRow.copyWidth
                item: page.other
                tag: page.other && page.other.state === "ready" ? qsTr("Ready to switch to")
                     : page.other && page.other.state === "kept" ? qsTr("Kept, ready to go back to") : qsTr("The other copy")
                note: !page.other ? ""
                      : page.other.state === "ready" ? qsTr("It goes in at the next restart")
                      : page.other.version === page.updates.wentBack ? qsTr("It didn’t start properly here, so this computer came back")
                      : (page.updates.previousFailed || 0) > 0 && page.other.version === page.updates.previous ? qsTr("It failed to start here before")
                      : page.other.state === "kept" && page.other.from ? qsTr("Worked on this computer")
                      : page.other.state === "kept" ? qsTr("Kept as it was")
                      : page.other.state === "writing" || page.other.state === "waiting" ? qsTr("An update is being written to it")
                      : page.other.state === "failed" ? qsTr("The last update to it didn’t finish") : qsTr("Empty")
                noteTone: page.other && (page.other.version === page.updates.wentBack || page.other.state === "failed") ? "warn" : page.other && page.other.state === "kept" ? "ok" : "none"
            }
        }
        // Going back: one restart
        Row {
            visible: page.canGoBack
            width: parent.width
            spacing: 14
            PushButton {
                id: backButton
                text: qsTr("Go back to %1…").arg(page.updates.previous || "")
                icon: DoctorLook.icons.lock
                primary: true
                enabled: !RepairCheck.goingBack
                onClicked: confirmDialog.ask(
                    qsTr("Go back to Zirah %1?").arg(page.updates.previous),
                    qsTr("The computer asks for an administrator’s password, then restarts at once into Zirah %1. Save your work first. Your files, apps and settings stay, and you can come back to %2 the same way.")
                        .arg(page.updates.previous).arg(page.updates.current),
                    qsTr("Go back and restart"),
                    () => RepairCheck.goBack(),
                    { danger: false })
            }
            Text {
                width: parent.width - backButton.width - 14
                anchors.verticalCenter: parent.verticalCenter
                text: RepairCheck.goingBack ? qsTr("Waiting for the password…")
                                            : qsTr("One restart. Your files, apps and settings stay. You can come back to %1 the same way.").arg(page.updates.current || "")
                wrapMode: Text.Wrap
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
        // Where updates are
        Row {
            visible: RepairCheck.read && page.updates.here === true
            width: parent.width
            spacing: 10
            StatusIcon {
                anchors.verticalCenter: parent.verticalCenter
                size: 20
                tone: (page.updates.ready || "") !== "" ? (page.updates.security ? "warn" : "info") : (page.updates.available || "") !== "" ? "info" : (page.updates.error || "") !== "" ? "warn" : "ok"
            }
            Text {
                width: parent.width - 30 - updatesLink.width - 10
                anchors.verticalCenter: parent.verticalCenter
                text: (page.updates.ready || "") !== "" ? qsTr("Zirah %1 is ready: it goes in at the next restart").arg(page.updates.ready)
                      : (page.updates.available || "") !== "" ? qsTr("Zirah %1 is out").arg(page.updates.available)
                      : (page.updates.error || "") !== "" ? page.updates.error
                      : page.updates.lastCheck > 0 ? qsTr("Up to date · checked %1 at %2").arg(page.dayWords(page.updates.lastCheck))
                                                        .arg(new Date(page.updates.lastCheck * 1000).toLocaleTimeString(Qt.locale(), Locale.ShortFormat))
                      : qsTr("Up to date")
                wrapMode: Text.Wrap
                color: DoctorLook.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Text {
                id: updatesLink
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Open Updates")
                color: DoctorLook.accent
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                font.underline: updMouse.containsMouse || activeFocus
                activeFocusOnTab: true
                Accessible.role: Accessible.Link
                Accessible.name: text
                Accessible.onPressAction: Doctor.openSettings("updates")
                Keys.onReturnPressed: Doctor.openSettings("updates")
                Keys.onSpacePressed: Doctor.openSettings("updates")
                MouseArea { id: updMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Doctor.openSettings("updates") }
            }
        }
    }

    // ---- crashes, backup, small repairs ----
    Flow {
        width: page.contentWidth
        spacing: 14
        readonly property real half: page.side ? (width - spacing) / 2 : width

        DocCard {
            width: parent.half
            spacing: 6
            CardHead {
                area: "heat"; icon: DoctorLook.icons.warn
                title: RepairCheck.crashes.length > 0 ? qsTr("Crashes this week (%1)").arg(RepairCheck.crashes.reduce((n, c) => n + c.times, 0)) : qsTr("Crashes this week")
            }
            Repeater {
                model: RepairCheck.crashes
                delegate: ItemRow {
                    required property var modelData
                    tone: modelData.times > 1 ? "warn" : "info"
                    name: modelData.app
                    status: modelData.times === 1 ? qsTr("Once") : qsTr("%1 times").arg(modelData.times)
                    detail: qsTr("%1, last %2").arg(modelData.words).arg(page.dayWords(modelData.last))
                    PushButton { visible: modelData.canReport === true; text: qsTr("Report it…"); fontSize: 12; onClicked: Doctor.run("do:repair:report:" + modelData.pid) }
                }
            }
            ItemRow {
                visible: RepairCheck.crashesRead && RepairCheck.crashes.length === 0
                tone: "ok"
                name: qsTr("No app crashed")
                detail: qsTr("Nothing closed suddenly in the last seven days")
            }
            ItemRow {
                visible: RepairCheck.read && !RepairCheck.crashesRead
                tone: "none"
                name: qsTr("Not known")
                detail: qsTr("The computer’s list of crashes couldn’t be read.")
            }
            Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
            Row {
                width: parent.width
                spacing: 10
                PushButton { id: consoleButton; text: qsTr("Open Console"); fontSize: 12; onClicked: Doctor.openApp("org.zirah.Console") }
                Text {
                    width: parent.width - consoleButton.width - 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: RepairCheck.reports ? qsTr("A report shows you what it sends before anything goes.")
                                              : qsTr("Reports are off until reports.zirah.org runs.")
                    wrapMode: Text.Wrap
                    color: DoctorLook.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }

        DocCard {
            width: parent.half
            spacing: 6
            CardHead { area: "updates"; icon: DoctorLook.icons.backup; title: qsTr("Backup") }
            ItemRow {
                id: backupRow
                readonly property var b: RepairCheck.backup
                readonly property bool old: b.setUp === true && (!b.last || (Date.now() / 1000 - b.last) > 7 * 86400)
                visible: RepairCheck.read
                tone: b.setUp !== true || old ? "warn" : "ok"
                name: b.setUp !== true ? qsTr("No backup yet") : !b.last ? qsTr("No backup has finished yet") : qsTr("Last backup %1").arg(b.lastText)
                detail: b.setUp !== true ? qsTr("If this disk fails or the computer is lost, your files go with it. Backup keeps encrypted copies on a drive or another computer.")
                        : (b.error || "") !== "" ? b.error
                        : b.enabled === false ? qsTr("Backups are switched off, so nothing new is copied.")
                        : b.kind === "drive" ? qsTr("It backs up by itself while its drive is plugged in.")
                        : qsTr("It backs up by itself while the other computer can be reached.")
                PushButton {
                    visible: RepairCheck.backup.setUp === true
                    text: qsTr("Back up now"); primary: backupRow.old; fontSize: 12
                    onClicked: Doctor.run("do:repair:backup")
                }
                PushButton { text: RepairCheck.backup.setUp === true ? qsTr("Open Backup") : qsTr("Set up Backup"); primary: RepairCheck.backup.setUp !== true; fontSize: 12; onClicked: Doctor.openSettings("backup") }
            }
        }

        DocCard {
            width: page.contentWidth
            spacing: 6
            CardHead { area: "doc"; icon: DoctorLook.icons.link; title: qsTr("Small repairs") }
            ItemRow {
                visible: RepairCheck.shortcuts.length > 0
                tone: "warn"
                name: RepairCheck.shortcuts.length === 1 ? qsTr("A shortcut leads nowhere") : qsTr("%1 shortcuts lead nowhere").arg(RepairCheck.shortcuts.length)
                status: qsTr("Broken")
                detail: RepairCheck.shortcuts.map((s) => s.onDesktop ? qsTr("%1 on the desktop").arg(s.name) : s.name).join(", ") + ": "
                        + (RepairCheck.shortcuts.length === 1 ? qsTr("the app it starts isn’t on this computer any more.") : qsTr("the apps they start aren’t on this computer any more."))
                PushButton {
                    text: RepairCheck.shortcuts.length === 1 ? qsTr("Remove it…") : qsTr("Remove them…")
                    fontSize: 12
                    onClicked: confirmDialog.ask(
                        RepairCheck.shortcuts.length === 1 ? qsTr("Remove this shortcut?") : qsTr("Remove these %1 shortcuts?").arg(RepairCheck.shortcuts.length),
                        qsTr("They’re held in Doctor’s log for 30 days; Undo there puts them back. Nothing else changes."),
                        RepairCheck.shortcuts.length === 1 ? qsTr("Remove it") : qsTr("Remove them"),
                        () => RepairCheck.removeShortcuts(),
                        { danger: false, lines: RepairCheck.shortcuts.slice(0, 6).map((s) => ({ bold: s.name, text: s.program })) })
                }
            }
            ItemRow {
                visible: RepairCheck.read && RepairCheck.shortcuts.length === 0
                tone: "ok"
                name: qsTr("Shortcuts")
                status: qsTr("All lead somewhere")
                detail: qsTr("In the app list and on the desktop")
            }
            ItemRow {
                tone: "info"
                name: qsTr("Settings of removed apps")
                status: qsTr("Can be left behind")
                detail: qsTr("Space lists them, with their sizes, and holds them 30 days if you let them go.")
                PushButton { text: qsTr("Open Space"); fontSize: 12; onClicked: Doctor.go("space") }
            }
            Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
        }
    }
}
