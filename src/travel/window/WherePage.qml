import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// "Where should it wait?": the place, and the trip's password.
StepPage {
    id: page
    property var win: null
    readonly property var plan: win.plan
    readonly property var clouds: Travel.look.clouds || []
    readonly property bool cloudStays: plan.homeAccounts.indexOf("clouds") >= 0
    readonly property int strength: Travel.strength(plan.password)
    readonly property bool noBackup: !(Travel.look.backup || {}).ready
    readonly property var others: Travel.drives.filter((d) => d.uuid !== page.plan.drive)
    leastHeight: 560
    note: Travel.problem || qsTr("Forget it, and nobody can open what’s at home. That includes Zirah.")
    noteBad: Travel.problem !== ""
    buttons: [
        PushButton { height: 32; text: qsTr("Back"); property string command: "back"; onClicked: page.win.run(command) },
        PushButton { height: 32; primary: true; icon: VirusLook.icons.lock; enabled: page.plan.placed && page.strength >= 2; text: qsTr("Seal and take it off"); property string command: "seal"; onClicked: page.win.run(command) }
    ]
    Component.onCompleted: {
        if (!plan.password) plan.password = Travel.newPassword()
        if (!Travel.drives.length) Travel.openDrives()
        Travel.lookForDrives()
        choose()
    }
    Connections { target: Travel; function onDrivesChanged() { page.choose() } }
    // Plugged in while the page is up: there at once
    Timer { interval: 2500; repeat: true; running: page.visible; onTriggered: Travel.lookForDrives() }
    function choose() {
        if (plan.driveNow === null && Travel.drives.length) {
            const best = Travel.drives.filter((d) => !d.backup && d.free > plan.homeBytes)
            plan.drive = (best.length ? best : Travel.drives)[0].uuid
        }
        if (!plan.cloud && clouds.length) plan.cloud = clouds[0].id
        if (!plan.ssh && Travel.look.ssh) plan.ssh = Travel.look.ssh
    }
    StepHead { step: 3; title: qsTr("Where should it wait?"); text: qsTr("It’s sealed before it leaves, wherever it goes.") }
    RowLayout {
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 14
        WhereCard {
            Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 1
            kind: "drive"; on: page.plan.kind === "drive"
            title: qsTr("A drive that stays at home")
            text: page.plan.driveNow ? qsTr("%1 · %2 free").arg(page.plan.driveNow.label).arg(Travel.sizeText(page.plan.driveNow.free)) : qsTr("Plug in a USB drive")
            good: [qsTr("Nobody can reach it while you’re away"), qsTr("That includes you, if someone insists")]
            cost: [qsTr("If you need a file, you wait")]
            onPicked: page.plan.kind = "drive"
            Dropdown {
                visible: Travel.drives.length > 1
                width: parent.width
                fontSize: 12.5
                menu: page.win.menu
                options: Travel.drives.map((d) => ({ value: d.uuid, label: qsTr("%1 · %2 free").arg(d.label).arg(Travel.sizeText(d.free)) }))
                current: page.plan.drive
                onPicked: (v) => { page.plan.drive = v; page.plan.kind = "drive"; if (page.plan.second === v) page.plan.second = "" }
            }
        }
        WhereCard {
            Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 1
            kind: "ssh"; on: page.plan.kind === "ssh"
            title: qsTr("Another computer of yours")
            text: qsTr("Over SSH, as for Backup")
            good: [qsTr("You can fetch one file on the way")]
            cost: [qsTr("Anyone with the trip password can too"), qsTr("It has to stay switched on")]
            onPicked: { page.plan.kind = "ssh"; host.input.forceActiveFocus() }
            Field { id: host; visible: page.plan.kind === "ssh"; width: parent.width; text: page.plan.ssh; placeholder: qsTr("name@computer"); name: qsTr("The other computer, as name@computer"); onEdited: page.plan.ssh = text.trim() }
        }
        WhereCard {
            Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 1
            kind: "cloud"; on: page.plan.kind === "cloud"; can: page.clouds.length > 0 && !page.cloudStays
            title: qsTr("Your cloud drive")
            text: page.cloudStays ? qsTr("It stays home itself") : !page.clouds.length ? qsTr("Add one in Control Panel › Accounts") : page.plan.cloudNow ? qsTr("%1, sealed before it goes up").arg(page.plan.cloudNow.label) : qsTr("Sealed before it goes up")
            good: [qsTr("You can fetch it from anywhere")]
            cost: [qsTr("Anyone with the trip password can too"), qsTr("%1 to send first").arg(Travel.sizeText(page.plan.homeBytes))]
            onPicked: if (can) page.plan.kind = "cloud"
            Dropdown {
                visible: page.clouds.length > 1 && !page.cloudStays
                width: parent.width
                fontSize: 12.5
                menu: page.win.menu
                options: page.clouds.map((d) => ({ value: d.id, label: d.label }))
                current: page.plan.cloud
                onPicked: (v) => { page.plan.cloud = v; page.plan.kind = "cloud" }
            }
        }
    }
    // Without a backup there'd be one copy only: said before anything is sealed
    Rectangle {
        readonly property bool same: page.plan.driveNow !== null && page.plan.driveNow.backup === true
        visible: page.plan.kind === "drive" && page.plan.driveNow !== null && (page.noBackup || same)
        Layout.fillWidth: true
        implicitHeight: Math.max(said.implicitHeight, 30) + 22
        radius: VirusLook.cardR; color: TravelLook.warnSoft; border.width: 1; border.color: TravelLook.warnLine
        PathIcon { x: 16; anchors.verticalCenter: parent.verticalCenter; size: 20; lineWidth: 2; path: TravelLook.icons.drive; color: VirusLook.warnInk }
        Line {
            id: said
            anchors { left: parent.left; leftMargin: 50; right: two.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
            size: 12.5
            text: parent.same ? qsTr("Backup uses this drive too. If it breaks, both copies go with it: another drive is better.")
                              : qsTr("You have no backup. If this drive breaks, what’s on it is gone. A second drive can have the same.")
        }
        Dropdown {
            id: two
            anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
            width: 250; fontSize: 12.5
            menu: page.win.menu
            enabled: page.others.length > 0
            options: [{ value: "", label: page.others.length ? qsTr("No second drive") : qsTr("Plug in a second drive") }].concat(page.others.map((d) => ({ value: d.uuid, label: qsTr("%1 too").arg(d.label) })))
            current: page.plan.second
            onPicked: (v) => page.plan.second = v
        }
    }
    PlainCard {
        Layout.fillWidth: true
        implicitHeight: Math.max(told.implicitHeight, typed.implicitHeight) + 28
        TwoLines { id: told; x: 18; anchors.verticalCenter: parent.verticalCenter; width: 250; title: qsTr("A password for this trip"); text: qsTr("A new one. It isn’t kept on this computer, so write it down."); textSize: 12 }
        Column {
            id: typed
            anchors { left: told.right; leftMargin: 20; right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter }
            spacing: 8
            Field {
                id: field
                width: parent.width; height: 36; mono: true
                input.font.pixelSize: Theme.fs(14)
                input.rightPadding: 66
                input.echoMode: eye.on ? TextInput.Normal : TextInput.Password
                input.inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                name: qsTr("A password for this trip")
                text: page.plan.password
                onEdited: page.plan.password = text
                Row {
                    anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    spacing: 4
                    Repeater {
                        model: 2
                        Rectangle {
                            id: fieldButton
                            required property int index
                            width: 26; height: 26; radius: VirusLook.square ? 0 : 6
                            color: press.containsMouse ? Theme.c.hover : "transparent"
                            PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 2; path: parent.index === 0 ? TravelLook.icons.again : eye.on ? TravelLook.icons.eye : VirusLook.icons.hidden; color: Theme.c.muted }
                            Accessible.role: Accessible.Button
                            Accessible.name: index === 0 ? qsTr("Other words") : eye.on ? qsTr("Hide it") : qsTr("Show it")
                            MouseArea { id: press; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { if (parent.index === 0) { page.plan.password = Travel.newPassword(); field.text = page.plan.password } else eye.on = !eye.on } }
                            HoverTip { target: fieldButton; hovered: press.containsMouse; text: fieldButton.Accessible.name }
                        }
                    }
                }
                QtObject { id: eye; property bool on: true }
            }
            Row {
                width: parent.width
                spacing: 5
                Repeater {
                    model: 4
                    Rectangle {
                        required property int index
                        anchors.verticalCenter: parent.verticalCenter
                        width: (typed.width - word.width - 4 * 5 - 8) / 4; height: 5; radius: VirusLook.square ? 0 : 3
                        color: index < page.strength ? (page.strength >= 3 ? TravelLook.okFill : VirusLook.warnInk) : VirusLook.track
                        border.width: VirusLook.mono ? 1 : 0; border.color: VirusLook.ink
                    }
                }
                Line {
                    id: word
                    leftPadding: 8
                    text: page.strength >= 4 ? qsTr("Strong") : page.strength === 3 ? qsTr("Good") : page.strength === 2 ? qsTr("Fair") : qsTr("Too easy to guess")
                    size: 11.5; strong: true; wrapMode: Text.NoWrap
                    color: page.strength >= 3 ? VirusLook.okInk : VirusLook.warnInk
                }
            }
        }
    }
}
