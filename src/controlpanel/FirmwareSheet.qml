import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Before a restart for a firmware update (the canvas board "Firmware
// updates", step "Before restart"): one sheet says what will happen and
// checks what matters: the charger, the update's signature, the encrypted
// disk (for this one restart the security chip opens it without its Secure
// Boot check, and Zirah seals it again straight after; at Strict the PIN is
// asked as always, so it's typed here too), and Windows beside Zirah
// (BitLocker may ask for its recovery key). A Zirah update waiting in copy B
// switches at the same restart. Restart and update asks for the
// administrator's password, then the computer restarts.
Item {
    id: dlg
    property var host
    property bool open: false
    property var part: ({})
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    HealthTones { id: tone }

    readonly property var disk: DiskKey.status || ({})
    readonly property var power: Firmware.power
    readonly property var job: Firmware.job
    readonly property bool mine: job.kind !== undefined && job.id === part.id && (job.kind === "restart" || job.kind === "download")
    readonly property bool working: mine && !job.done
    readonly property bool affectsDisk: part.affectsDisk === true
    // The disk: chip (opens by itself), chip+pin (Strict), sb-off (the chip will refuse once), password, none
    readonly property string diskCase: {
        if (!affectsDisk || disk.encrypted !== true) return "none"
        if (disk.chip !== true) return "password"
        if (disk.secureBoot !== true || disk.managed !== true) return "sb-off"
        return disk.hasPin === true ? "chip+pin" : "chip"
    }
    readonly property bool needsPin: diskCase === "chip+pin"
    readonly property bool pinOk: !needsPin || (/^[0-9]{6,32}$/.test(pin1.text) && pin1.text === pin2.text)
    readonly property bool charger: power.charger === true
    // (through a var: Qt 6.8's compiled lookup of a key on "QVariantMap || {}" crashed Control Panel)
    readonly property var updates: UpdatesInfo.status
    readonly property string readyVersion: updates && updates.Ready ? String(updates.Ready) : ""

    function show(p) {
        part = p
        pin1.text = ""; pin2.text = ""
        Firmware.clearJob()
        open = true
        Qt.callLater(() => { if (dlg.needsPin) pin1.input.forceActiveFocus(); else card.forceActiveFocus() })
    }
    function close() { if (working) return; pin1.text = ""; pin2.text = ""; open = false }
    function go() {
        if (working || !pinOk || !charger) return
        Firmware.restartUpdate(part.id, needsPin ? pin1.text : "")
        pin1.text = ""; pin2.text = ""
    }

    parent: host ? host.picker.parent : null
    anchors.fill: parent
    z: 80
    visible: open
    Rectangle { anchors.fill: parent; color: dlg.t.ovBg }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }

    readonly property var checks: {
        const out = []
        if (power.hasBattery)
            out.push(charger ? { kind: "ok", d: tone.checkD, title: qsTr("Charger plugged in"), sub: power.battery >= 0 ? qsTr("Battery at %1%. The update needs the charger the whole time.").arg(power.battery) : qsTr("The update needs the charger the whole time.") }
                             : { kind: "warn", d: tone.plugD, title: qsTr("Plug in the charger"), sub: qsTr("The update needs the charger the whole time, so it waits until the charger is in.") })
        else out.push({ kind: "ok", d: tone.checkD, title: qsTr("On mains power"), sub: qsTr("Keep it plugged in until Zirah is back.") })
        out.push({ kind: "ok", d: tone.checkD, title: qsTr("The update is checked"), sub: qsTr("Signed by its maker, and matched to the LVFS’s list by fwupd.") })
        if (diskCase === "chip")
            out.push({ kind: "info", d: tone.keyD, title: qsTr("Your disk still opens by itself"), sub: qsTr("This update changes what Secure Boot measures, so for this one restart the chip opens the disk without that check; Zirah seals it again straight after.") })
        else if (diskCase === "chip+pin")
            out.push({ kind: "info", d: tone.keyD, title: qsTr("Your disk asks for your PIN, as always"), sub: qsTr("For this one restart the chip opens the disk without its Secure Boot check, still with your PIN; Zirah seals it again straight after. Type the PIN here so it can.") })
        else if (diskCase === "sb-off")
            out.push({ kind: "warn", d: tone.keyD, title: qsTr("Have your recovery key ready"), sub: qsTr("Secure Boot is off, so the disk may ask for its recovery key once after the update.") })
        else if (diskCase === "password")
            out.push({ kind: "ok", d: tone.keyD, title: qsTr("Your start-up password, as always"), sub: qsTr("Nothing about the disk changes.") })
        if (affectsDisk && Firmware.windows)
            out.push({ kind: "warn", d: tone.windowsD, title: qsTr("Windows is beside Zirah"), sub: qsTr("Windows may ask for its BitLocker recovery key once. Have it ready.") })
        return out
    }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(640, dlg.width - 40)
        height: col.implicitHeight + 40
        focus: true
        Keys.onEscapePressed: dlg.close()
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text
        Column {
            id: col
            x: 22; y: 20
            width: parent.width - 44
            spacing: 14
            Row {
                width: parent.width
                spacing: 12
                Rectangle {
                    width: 40; height: 40
                    radius: dlg.c.square ? 0 : 10
                    color: dlg.mono ? dlg.c.bg : Paint.hue("#10B981", dlg.t, dlg.c).soft
                    border.width: dlg.mono ? 1 : 0; border.color: dlg.c.text
                    PathIcon { anchors.centerIn: parent; size: 22; lineWidth: 2; color: dlg.mono ? dlg.c.text : Paint.hue("#10B981", dlg.t, dlg.c).ink; path: tone.restartD }
                }
                Column {
                    width: parent.width - 52
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        id: title
                        width: parent.width; wrapMode: Text.Wrap
                        text: dlg.part.kind === "dbx" ? qsTr("Restart to update Secure Boot’s block list") : qsTr("Restart to update the firmware")
                        color: dlg.t.text; font.family: dlg.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: (dlg.part.name || "") + (dlg.part.update ? " " + (dlg.part.version || "") + " → " + dlg.part.update.version : "")
                              + (dlg.part.update && dlg.part.update.minutes > 0 ? " · " + (dlg.part.update.minutes === 1 ? qsTr("about a minute") : qsTr("about %1 minutes").arg(dlg.part.update.minutes)) : "")
                        color: dlg.t.muted; font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
            Row {
                width: parent.width
                spacing: 18
                // The computer, its screen showing the update's bar, on its charger
                Shape {
                    id: laptop
                    width: 170; height: 120
                    anchors.verticalCenter: parent.verticalCenter
                    preferredRendererType: Shape.CurveRenderer
                    readonly property color lid: dlg.mono ? dlg.c.bg : Paint.isDark(dlg.c) ? "#3F3F46" : "#CBD5E1"
                    readonly property color ln: dlg.mono ? dlg.c.text : Paint.isDark(dlg.c) ? Qt.rgba(1, 1, 1, 0.5) : "#334155"
                    readonly property color base: dlg.mono ? dlg.c.bg : Paint.isDark(dlg.c) ? "#52525B" : "#E2E8F0"
                    readonly property color cable: dlg.mono ? dlg.c.text : Paint.isDark(dlg.c) ? "#A1A1AA" : "#475569"
                    ShapePath { strokeColor: laptop.ln; strokeWidth: 1.4; fillColor: laptop.lid; PathSvg { path: tone.box(20, 8, 118, 76, dlg.c.square ? 0 : 8) } }
                    ShapePath { strokeColor: "transparent"; fillColor: dlg.mono ? dlg.c.text : "#0B1220"; PathSvg { path: tone.box(28, 15, 102, 62, dlg.c.square ? 0 : 4) } }
                    ShapePath { strokeColor: "transparent"; fillColor: Qt.rgba(1, 1, 1, 0.22); PathSvg { path: tone.box(50, 44, 58, 5, 2) } }
                    ShapePath { strokeColor: "transparent"; fillColor: dlg.mono ? dlg.c.bg : "#60A5FA"; PathSvg { path: tone.box(50, 44, 36, 5, 2) } }
                    ShapePath { strokeColor: laptop.ln; strokeWidth: 1.4; fillColor: laptop.base; PathSvg { path: "M8 86 H150 L144 96 H14 Z" } }
                    ShapePath { strokeColor: laptop.cable; strokeWidth: 3; fillColor: "transparent"; capStyle: ShapePath.RoundCap; PathSvg { path: "M150 90 C 162 92, 160 110, 148 112" } }
                    ShapePath { strokeColor: laptop.ln; strokeWidth: 1.2; fillColor: dlg.mono ? dlg.c.text : "#94A3B8"; PathSvg { path: tone.box(134, 106, 16, 10, 2) } }
                    ShapePath { strokeColor: "transparent"; fillColor: dlg.mono ? dlg.c.text : dlg.charger ? "#F59E0B" : "transparent"; PathSvg { path: "M160 98 l-5 9 h4 l-2 8 l7 -11 h-4 l2 -6 z" } }
                }
                Column {
                    width: parent.width - laptop.width - 18
                    spacing: 9
                    Repeater {
                        model: dlg.checks
                        delegate: Row {
                            id: ck
                            required property var modelData
                            width: parent.width
                            spacing: 9
                            Rectangle {
                                width: 20; height: 20
                                radius: dlg.c.square ? 0 : 10
                                color: tone.fill(ck.modelData.kind)
                                border.width: dlg.mono ? 1 : 0; border.color: dlg.c.text
                                PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.4; color: tone.onFill(ck.modelData.kind); path: ck.modelData.d }
                            }
                            Column {
                                width: parent.width - 29
                                spacing: 1
                                Text { width: parent.width; wrapMode: Text.Wrap; text: ck.modelData.title; color: dlg.t.text; font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text { width: parent.width; wrapMode: Text.Wrap; text: ck.modelData.sub; color: dlg.t.muted; font.family: dlg.t.font; font.pixelSize: Theme.fs(11.5) }
                            }
                        }
                    }
                    // Strict: the PIN, twice (it gives this restart's pass its PIN, and seals the disk again after)
                    Column {
                        visible: dlg.needsPin
                        width: parent.width
                        spacing: 6
                        DialogField { id: pin1; width: parent.width; secret: true; name: qsTr("Start-up PIN"); placeholder: qsTr("Your start-up PIN"); onAccepted: pin2.input.forceActiveFocus() }
                        DialogField { id: pin2; width: parent.width; secret: true; name: qsTr("The PIN again"); placeholder: qsTr("The PIN again"); warn: pin2.text !== "" && pin2.text !== pin1.text; onAccepted: dlg.go() }
                    }
                }
            }
            Rectangle {
                width: parent.width
                height: infoText.implicitHeight + 16
                radius: dlg.c.square ? 0 : 8
                color: tone.soft("info")
                border.width: 1; border.color: tone.edge("info")
                PathIcon { x: 10; y: 9; size: 16; lineWidth: 2; color: tone.ink("info"); path: tone.clockD }
                Text {
                    id: infoText
                    x: 34; y: 8
                    width: parent.width - 44; wrapMode: Text.Wrap
                    text: qsTr("The screen may go black and the computer may restart two or three times. Don’t close the lid or turn it off; Zirah starts by itself when it’s done.")
                    color: dlg.t.text; font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            // Under way, or why not
            Text {
                visible: dlg.mine && (dlg.working || !!dlg.job.error)
                width: parent.width; wrapMode: Text.Wrap
                text: dlg.job.error ? dlg.job.error
                      : dlg.job.kind === "download" ? qsTr("Downloading the update… %1%").arg(dlg.job.percent || 0)
                      : dlg.job.status === "asking" ? qsTr("Waiting for the administrator’s password…")
                      : dlg.job.status === "restarting" ? qsTr("Restarting…")
                      : qsTr("Getting the update ready…")
                color: dlg.job.error ? tone.ink("bad") : tone.ink("info")
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Item {
                width: parent.width
                height: 34
                Text {
                    anchors.left: parent.left; anchors.right: buttons.left; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    wrapMode: Text.Wrap
                    text: dlg.readyVersion ? qsTr("Zirah %1 is ready too, and switches on at the same restart.").arg(dlg.readyVersion) : ""
                    color: dlg.t.muted; font.family: dlg.t.font; font.pixelSize: Theme.fs(11.5)
                }
                Row {
                    id: buttons
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    DialogButton { text: qsTr("Later"); enabled: !dlg.working; onClicked: dlg.close() }
                    DialogButton {
                        visible: dlg.mine && dlg.job.code === 5
                        text: qsTr("Restart anyway")
                        onClicked: Firmware.restartNow()
                    }
                    DialogButton {
                        visible: !(dlg.mine && dlg.job.code === 5)
                        primary: true
                        enabled: !dlg.working && dlg.pinOk && dlg.charger
                        text: dlg.working ? qsTr("Working…") : qsTr("Restart and update")
                        onClicked: dlg.go()
                    }
                }
            }
        }
    }
}
