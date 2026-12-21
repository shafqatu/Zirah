import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// "You're packed": the pass, and the three things Zirah can't do for you.
// The same page later, on the way, with the way back home.
StepPage {
    id: page
    property var win: null
    readonly property var trip: Travel.trip
    // Urdu's and Arabic's tall letters reach into the line above a word this big
    readonly property real tall: Qt.locale().textDirection === Qt.RightToLeft ? 18 : 0
    readonly property bool just: win.sealedNow
    readonly property bool drive: trip.placeKind === "drive"
    readonly property string second: Travel.live.second || ""
    readonly property bool backupDrive: (Travel.look.backup || {}).kind === "drive"
    readonly property real here: win.plan.alongBytes
    readonly property int mails: { let n = 0; for (const a of win.plan.accounts) if (a.kind === "mail") ++n; return n }
    property bool out: false
    readonly property string still: Travel.live.notCleared || ""          // "versions,diary,search": what couldn't be cleared
    leastHeight: 560
    noteBad: Travel.problem !== "" || page.still !== ""
    note: Travel.problem || (page.still.startsWith("versions") ? qsTr("Older versions of what stayed home may still be here. Delete them in Control Panel › Backup.")
          : page.still.startsWith("diary") ? qsTr("The diary may still name files that stayed home. Clear it in Control Panel › Diary.")
          : page.still !== "" ? qsTr("Search may still know names of what stayed home. Rebuild its index in Control Panel › Search.") : Travel.live.unswept ? qsTr("The empty space couldn’t be written over yet. Zirah tries again at your next sign-in.") : "")
    buttons: [
        PushButton { visible: page.drive && page.just; height: 32; enabled: !page.out; text: page.second ? (page.out ? qsTr("You can unplug them now") : qsTr("Take the drives out")) : page.out ? qsTr("You can unplug it now") : qsTr("Take the drive out"); property string command: "takeOut"; onClicked: page.win.run(command) },
        PushButton { visible: !page.drive; height: 32; text: qsTr("Fetch a file…"); property string command: "fetchFile"; onClicked: page.win.run(command) },
        PushButton { visible: page.just; height: 32; primary: true; icon: TravelLook.icons.power; text: qsTr("Turn off now…"); property string command: "turnOff"; onClicked: page.win.run(command) },
        PushButton { visible: !page.just; height: 32; primary: true; text: qsTr("I’m home…"); property string command: "imHome"; onClicked: page.win.run(command) }
    ]
    Component.onCompleted: if (!just) Travel.lookAround()
    Connections { target: Travel; function onEjected() { page.out = true } }
    StepHead { step: page.just ? 5 : 0; title: page.just ? qsTr("You’re packed") : qsTr("Away since %1").arg(page.trip.leftText || ""); text: page.drive ? qsTr("What stayed home is off this computer, and the drive is sealed.") : qsTr("What stayed home is off this computer, and sealed where it waits.") }
    Item {
        Layout.fillWidth: true; Layout.fillHeight: true
        implicitHeight: 330
        Item {
            id: pass
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width; height: Math.min(410, parent.height - 8)
            readonly property real r: VirusLook.square ? 0 : 16
            Rectangle { x: VirusLook.mono ? 4 : 0; y: VirusLook.mono ? 4 : 8; width: parent.width; height: parent.height; radius: pass.r; color: VirusLook.mono ? VirusLook.ink : Qt.rgba(15 / 255, 23 / 255, 42 / 255, VirusLook.dk ? 0.35 : 0.10) }
            Rectangle {
                anchors.fill: parent
                radius: pass.r
                color: VirusLook.mono ? VirusLook.paper : VirusLook.dk ? "#2A2A2E" : VirusLook.unix ? "#E6E8EE" : "#FFFFFF"
                border.width: 1; border.color: VirusLook.cardBorder
            }
            Item {
                id: main
                width: parent.width - 236; height: parent.height
                TopRound {
                    id: band
                    x: 1; y: 1; width: parent.width - 1; height: 50
                    radius: Math.max(0, pass.r - 1); onlyStart: true
                    color: VirusLook.mono ? VirusLook.ink : VirusLook.dk ? VirusLook.mix(TravelLook.house, "#18181B", 0.15) : TravelLook.homeLine
                    readonly property color on: VirusLook.mono ? VirusLook.paper : "#FFFFFF"
                    PathIcon { id: bag; x: 24; anchors.verticalCenter: parent.verticalCenter; size: 19; lineWidth: 2; path: TravelLook.icons.bag; color: band.on }
                    Line { anchors { left: bag.right; leftMargin: 12; verticalCenter: parent.verticalCenter } text: qsTr("Travel pass"); size: 14; font.weight: Font.Bold; color: band.on }
                    Line { anchors { right: parent.right; rightMargin: 24; verticalCenter: parent.verticalCenter } text: Travel.live.name || page.win.plan.name; size: 14; color: band.on }
                }
                Item {
                    anchors { left: parent.left; right: parent.right; top: band.bottom; bottom: line.top; leftMargin: 28; rightMargin: 28 }
                    Column {
                        id: from
                        spacing: page.tall
                        anchors.verticalCenter: parent.verticalCenter
                        Line { text: page.trip.leftWeekday || ""; size: 12; soft: true }
                        Line { text: qsTr("Home", "where you leave from, big on the pass"); size: 44; font.weight: Font.Bold; color: TravelLook.homeInk }
                    }
                    Canvas {
                        id: way
                        anchors { left: from.right; right: to.left; leftMargin: 22; rightMargin: 22; verticalCenter: parent.verticalCenter }
                        height: 46
                        readonly property color ink: TravelLook.homeInk
                        onInkChanged: requestPaint()
                        onWidthChanged: requestPaint()
                        onPaint: {
                            const x = getContext("2d")
                            x.reset()
                            x.strokeStyle = ink; x.fillStyle = ink; x.lineWidth = 2.4; x.lineCap = "round"
                            x.setLineDash([1, 3.2])
                            x.beginPath(); x.moveTo(6, 36); x.bezierCurveTo(width * 0.27, 6, width * 0.73, 6, width - 6, 36); x.stroke()
                            x.setLineDash([])
                            for (const c of [6, width - 6]) { x.beginPath(); x.arc(c, 36, 5, 0, Math.PI * 2); x.fill() }
                        }
                    }
                    Column {
                        id: to
                        spacing: page.tall
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        Line { text: page.trip.backText ? qsTr("until %1").arg(page.trip.backText) : " "; size: 12; soft: true }
                        Line { text: qsTr("Away", "where you go, big on the pass"); size: 44; font.weight: Font.Bold; color: TravelLook.bagInk }
                    }
                }
                Rectangle { id: line; anchors { left: parent.left; right: parent.right; bottom: cells.top; bottomMargin: 16 } height: 1; color: VirusLook.line }
                Row {
                    id: cells
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 28; rightMargin: 28; bottomMargin: 20 }
                    spacing: 18
                    Repeater {
                        model: [[qsTr("Leaves with you"), Travel.sizeText(page.here), [page.trip.passwordsHere > 0 ? TravelLook.passwords(page.trip.passwordsHere) : "", page.mails > 0 ? TravelLook.mails(page.mails) : ""].filter((s) => s).join(" · ")],
                                [qsTr("Waits at home"), Travel.sizeText(page.trip.bytes || 0), [page.trip.passwordsHome > 0 ? TravelLook.passwords(page.trip.passwordsHome) : "", (page.trip.accounts || []).length ? TravelLook.accounts(page.trip.accounts.length) : ""].filter((s) => s).join(" · ")],
                                [qsTr("Back on"), page.trip.backText || "–", qsTr("Only a reminder, not a lock")]]
                        Column {
                            required property var modelData
                            width: (cells.width - 36) / 3
                            spacing: 2
                            Line { width: parent.width; text: parent.modelData[0]; size: 11.5; soft: true }
                            Line { width: parent.width; text: parent.modelData[1]; size: 20; font.weight: Font.Bold; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                            Line { width: parent.width; text: parent.modelData[2]; size: 12; soft: true }
                        }
                    }
                }
            }
            // Torn off along the dots: where it waits
            Item {
                x: main.width; width: 236; height: parent.height
                Column { y: 6; spacing: 5; Repeater { model: Math.max(0, Math.floor((pass.height - 12) / 11)); Rectangle { width: 2; height: 6; color: VirusLook.mono ? VirusLook.ink : VirusLook.dk ? VirusLook.w(0.25) : VirusLook.n(0.22) } } }
                Column {
                    x: 22; y: 20; width: parent.width - 22 - 44 - 22 - 12
                    spacing: 4
                    Door { size: 58 }
                    Item { width: 1; height: 4 }
                    Line { width: parent.width; text: qsTr("Waits on"); size: 11.5; soft: true }
                    Line { width: parent.width; text: page.trip.place || ""; size: 16; font.weight: Font.Bold; wrapMode: Text.WrapAtWordBoundaryOrAnywhere; maximumLineCount: 3; elide: Text.ElideRight }
                    Line { visible: page.second !== ""; width: parent.width; text: qsTr("and on “%1”").arg(page.second); size: 12 }
                    Line { width: parent.width; text: qsTr("Sealed on %1").arg(page.trip.leftText || ""); size: 12; soft: true }
                }
                Row {
                    x: 22; anchors.bottom: parent.bottom; anchors.bottomMargin: 20
                    spacing: 7
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.8; path: VirusLook.icons.check; color: VirusLook.okInk }
                    Line { width: 118; text: qsTr("All compared"); size: 12; strong: true; color: VirusLook.okInk }
                }
                Column {
                    id: bars
                    anchors { right: parent.right; rightMargin: 22; top: parent.top; topMargin: 20 }
                    readonly property var w: [3, 1, 2, 1, 4, 1, 1, 2, 3, 1, 2, 4, 1, 2, 1, 3, 1, 1, 4, 2, 1, 3, 2, 1, 1, 3, 1, 2]
                    readonly property real k: (pass.height - 40) / 52
                    Repeater { model: bars.w; Rectangle { required property int index; required property int modelData; width: 44; height: modelData * bars.k; color: index % 2 ? "transparent" : VirusLook.mono ? VirusLook.ink : VirusLook.dk ? "#E4E4E7" : "#111827" } }
                }
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 14
        Repeater {
            model: [{ d: page.drive ? TravelLook.icons.drive : TravelLook.icons.key, hue: TravelLook.house,
                      title: !page.drive ? qsTr("Keep the password to yourself") : page.backupDrive || page.second ? qsTr("Leave the drives at home") : qsTr("Leave the drive at home"),
                      text: !page.drive ? qsTr("Whoever has it can open what waits on “%1”, from anywhere.").arg(page.trip.place || "")
                          : page.backupDrive ? qsTr("“%1”, and the one Backup uses. Both have your files.").arg(page.trip.place || "") : (page.second ? qsTr("They have your files. Put them where nobody looks.") : qsTr("It has your files. Put it where nobody looks.")) },
                    { d: TravelLook.icons.power, hue: "#7C3AED", title: qsTr("Turn it off before you go"), text: qsTr("Asleep, the key to the disk is still in its memory.") },
                    { d: TravelLook.icons.pen, hue: TravelLook.leather, title: qsTr("Leave the paper too"), text: qsTr("The trip password, in a drawer. Nobody can find it out for you.") }]
            PlainCard {
                id: todo
                required property var modelData
                Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.fillHeight: true
                implicitHeight: Math.max(38, what.implicitHeight) + 32
                IconBox { id: ib; x: 16; y: 16; size: 38; path: todo.modelData.d; hue: todo.modelData.hue }
                TwoLines { id: what; anchors { left: ib.right; leftMargin: 13; right: parent.right; rightMargin: 14; top: parent.top; topMargin: 16 } title: todo.modelData.title; text: todo.modelData.text; titleSize: 13.5; textSize: 12 }
            }
        }
    }
}
