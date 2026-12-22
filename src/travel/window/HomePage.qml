import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// "Welcome home": the drive, its password, and everything back in its place.
StepPage {
    id: page
    property var win: null
    readonly property var trip: Travel.trip
    readonly property var live: Travel.live
    readonly property bool working: live.working === true && live.phase === "arriving" || page.begun
    readonly property bool away: trip.phase === "away" || trip.phase === "arriving"
    // This trip's own, or a copy from another computer found on a drive here
    readonly property var other: { if (away) return null; for (const f of Travel.found) if (win.pickedCopy !== "" ? win.pickedCopy === f.id && win.pickedDrive === f.driveUuid : !f.mine) return f; return null }
    readonly property var mine: { for (const f of Travel.found) if (f.mine) return f; return null }      // (the one of two drives that's here)
    readonly property bool here: trip.placeKind !== "drive" && away ? true : away ? Travel.found.some((f) => f.mine) || !!live.second && Travel.drives.some((d) => d.label === live.second) : other !== null
    readonly property string place: away ? (trip.placeKind === "drive" && mine ? mine.label : trip.place || "") : other ? other.label : ""
    readonly property var error: !working && live.error ? live.error : null
    property bool begun: false
    readonly property real part: live.total > 0 ? Math.max(0, Math.min(1, live.done / live.total)) : -1
    leastHeight: 500
    note: page.working ? qsTr("You can close this window: it goes on.") : qsTr("The drive keeps its copy for 30 days, in case. Then Zirah asks if it may empty it.")
    Component.onCompleted: { if (!Travel.drives.length) Travel.openDrives(); Travel.lookForDrives(); if (away) Travel.countMade(); field.input.forceActiveFocus() }
    Timer { interval: 2500; repeat: true; running: page.visible && !page.working; onTriggered: Travel.lookForDrives() }
    Connections {
        target: Travel
        function onLiveChanged() { if (page.live.working === true || page.live.error) page.begun = false }
        function onProblemChanged() { if (Travel.problem !== "") page.begun = false }
    }
    // Unpack can start: the drive is here and the password typed
    readonly property bool canUnpack: here && !working && field.text !== ""
    function go() {
        if (field.text === "" || working || !here) return
        begun = true
        Travel.unpack(away ? ({}) : { kind: "drive", folder: other.folder, driveUuid: other.driveUuid, label: other.label }, field.text)
        field.text = ""
    }
    HeroCard {
        Layout.fillWidth: true; Layout.preferredHeight: Math.max(212, said.implicitHeight + 40)
        hue: TravelLook.house
        Professor { id: prof; x: 28; anchors.bottom: parent.bottom; anchors.bottomMargin: -1; width: 192; height: 192; move: page.error ? "sad" : page.here ? "happy" : "waiting" }
        Column {
            id: said
            anchors { left: prof.right; leftMargin: 24; right: art.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 5
            Line { width: parent.width; text: page.away || !page.other ? qsTr("Welcome home") : qsTr("A trip’s copy"); size: 30; font.weight: Font.Bold; color: TravelLook.homeInk; lineHeight: 0.95 }
            Line {
                width: parent.width; size: 14; lineHeight: 1.25
                text: page.working ? qsTr("Everything is on its way back to its place.")
                    : page.here ? (page.away ? (page.trip.placeKind === "drive" ? qsTr("“%1” is here. Shall we unpack?").arg(page.place) : qsTr("It waits on “%1”. Shall we unpack?").arg(page.place))
                                             : qsTr("“%1” has one, sealed on %2. Shall we unpack it here?").arg(page.place).arg(page.other.sealedText))
                    : page.away ? qsTr("Plug in “%1”, and everything goes back to its place.").arg(page.place) : qsTr("Plug in the drive with the copy of your trip.")
            }
        }
        HomeArt { id: art; anchors { right: parent.right; rightMargin: 26; bottom: parent.bottom } width: 300; height: 196 }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Repeater {
            model: [{ d: VirusLook.icons.folder, hue: TravelLook.house, title: page.away ? TravelLook.folders(page.trip.folders) : qsTr("The folders"), text: page.away ? (page.trip.folders === 1 ? qsTr("%1, where it was", "a folder") : qsTr("%1, where they were")).arg(Travel.sizeText(page.trip.bytes || 0)) : qsTr("where they were") },
                    { d: TravelLook.icons.key, hue: "#15803D", title: page.away ? TravelLook.passwords(page.trip.passwordsHome) : qsTr("The passwords"), text: page.away ? (page.trip.passwordsHere === 0 ? qsTr("where they were") : page.trip.passwordsHere === 1 ? qsTr("and the one you had", "password") : qsTr("and the %n you had", "passwords", page.trip.passwordsHere)) : qsTr("beside the ones here") },
                    { d: VirusLook.icons.people, hue: "#0891B2", none: page.away && !(page.trip.accounts || []).length, title: page.away ? TravelLook.accounts((page.trip.accounts || []).length) : qsTr("The accounts"), text: page.away && (page.trip.accounts || []).length ? page.trip.accounts.join(", ") : qsTr("signed in again") },
                    { d: VirusLook.icons.clock, hue: "#B45309", title: qsTr("Older versions"), text: qsTr("and what search knew") }].filter((r) => !r.none)
            PlainCard {
                id: back
                required property var modelData
                Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.fillHeight: true
                implicitHeight: 34 + 10 + lines.implicitHeight + 28
                IconBox { id: bi; x: 14; y: 14; size: 34; path: back.modelData.d; hue: back.modelData.hue }
                TwoLines { id: lines; anchors { left: parent.left; right: parent.right; margins: 14; top: bi.bottom; topMargin: 10 } title: back.modelData.title; text: back.modelData.text; titleSize: 13.5; textSize: 11.5 }
            }
        }
    }
    PlainCard {
        visible: page.error === null
        Layout.fillWidth: true
        implicitHeight: Math.max(stays.implicitHeight, 46) + 24
        TwoLines { id: stays; anchors { left: parent.left; leftMargin: 18; right: made.left; rightMargin: 16; verticalCenter: parent.verticalCenter } title: page.away ? qsTr("What you made on the trip stays") : qsTr("What’s here stays"); text: qsTr("Two files with the same name? You keep both."); titleSize: 13.5; textSize: 12 }
        Row {
            id: made
            visible: page.away
            anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter }
            spacing: 22
            Repeater {
                model: [[Travel.made.photos || 0, qsTr("new photos")], [Travel.made.documents || 0, qsTr("documents")]].filter((m) => m[0] > 0)
                Column {
                    required property var modelData
                    width: 84
                    Line { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: Number(parent.modelData[0]).toLocaleString(Qt.locale(), "f", 0); size: 20; font.weight: Font.Bold; color: TravelLook.bagInk }
                    Line { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: parent.modelData[1]; size: 11.5; soft: true }
                }
            }
        }
    }
    Rectangle {
        visible: page.error !== null
        Layout.fillWidth: true
        implicitHeight: wrong.implicitHeight + 24
        radius: VirusLook.cardR; color: TravelLook.warnSoft; border.width: 1; border.color: TravelLook.warnLine
        TwoLines { id: wrong; x: 18; y: 12; width: parent.width - 36; title: page.error ? page.error.words : ""; text: page.live.phase === "away" ? qsTr("Nothing was changed. Everything is still on the drive.") : qsTr("Everything is still on the drive too. Try again: it goes on where it was."); titleSize: 13.5; textSize: 12 }
    }
    Item { Layout.fillHeight: true }
    RowLayout {
        visible: !page.working
        Layout.fillWidth: true
        spacing: 14
        Line { text: qsTr("Trip password"); size: 13.5; strong: true; wrapMode: Text.NoWrap }
        Field {
            id: field
            Layout.fillWidth: true; Layout.preferredHeight: 38
            input.font.pixelSize: Theme.fs(15)
            input.echoMode: TextInput.Password
            input.inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
            name: qsTr("Trip password"); enabled: page.here
            onAccepted: page.go()
        }
        PushButton { height: 32; text: qsTr("Not now"); onClicked: page.win.close() }
        PushButton { height: 32; primary: true; enabled: page.here && field.text !== ""; text: page.live.phase === "arriving" ? qsTr("Go on") : qsTr("Unpack", "after a trip: put the computer back as it was before travel mode"); property string command: "unpack"; onClicked: page.win.run(command) }
    }
    Line { visible: !page.working && Travel.problem !== ""; Layout.fillWidth: true; text: Travel.problem; size: 12.5; color: VirusLook.badInk }
    ColumnLayout {
        visible: page.working
        Layout.fillWidth: true
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            Line {
                Layout.fillWidth: true; size: 13.5; strong: true
                text: page.live.step === "checking" ? qsTr("Comparing each file…") : page.live.step === "placing" ? qsTr("Putting them in their places…") : page.live.step === "passwords" || page.live.step === "accounts" || page.live.step === "tidying" ? qsTr("Passwords and accounts…") : qsTr("Reading from “%1”…").arg(page.place)
            }
            Line { visible: !!page.live.secondsLeft; text: page.live.secondsLeft ? Travel.timeText(page.live.secondsLeft) : ""; size: 12.5; soft: true }
        }
        ProgressLine { Layout.fillWidth: true; value: page.part; name: qsTr("Unpacking") }
    }
}
