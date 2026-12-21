import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// What unlocks the encrypted disk at start, changed in Security Center (the
// disk tile and the level), the same look as the recovery key's dialog:
//   pin       a new start-up PIN (Strict), with the one now or the recovery key
//   password  a new start-up password (a computer without a security chip)
//   strict    the level Strict: the chip unlocks only with a PIN, chosen here
//   standard  the level Standard: the PIN goes, the chip unlocks by itself
//   road      a PIN for a trip (Travel), without Strict's other parts; roadoff takes it away again
//   chip      the security chip set up again with the recovery key, after it
//             was reset or replaced (it didn't unlock the disk at this start)
// Then an administrator's password (the shell's prompt); zirah-disk-helper
// does it (DiskKey). Nothing typed here is kept once the dialog closes.
// On a disk with Zirah's management key (every disk made since Stage 6c) the
// PIN or password now and the recovery key aren't asked: once Zirah runs the
// chip no longer answers, so they can't be checked, and the administrator's
// password is the gate. Older disks ask for them as before.
Item {
    id: dlg
    property var host
    property bool open: false
    property string mode: "pin"
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool finished: DiskKey.done !== "" && !DiskKey.busy
    readonly property bool hasPin: DiskKey.status.hasPin === true
    readonly property bool managed: DiskKey.managed
    // Setting the chip up while Secure Boot is off seals the weaker lock: anyone who can turn Secure
    // Boot off could start a program of their own that the chip takes for Zirah. Said plainly, and
    // the button says "Set up anyway"
    readonly property bool sbOff: mode === "chip" && DiskKey.status.secureBoot === false
    // The chip refused because Secure Boot's settings changed (not a new chip)
    readonly property bool sbChanged: DiskKey.status.sealWait === "pin" || DiskKey.status.sealWait === "sb-off"
    // What's typed first: the PIN or password now, or the recovery key (not with the management key)
    readonly property bool askCurrent: !managed && (mode === "pin" || mode === "password" || mode === "standard" || mode === "roadoff" || mode === "chip"
                                                    || ((mode === "strict" || mode === "road") && DiskKey.chipFailed))
    readonly property bool currentIsKey: !managed && (mode === "chip" || ((mode === "strict" || mode === "road") && DiskKey.chipFailed))
    // A new PIN or password, typed twice. "setpassword": a disk without the chip that still opens
    // without a password (left so by Zirah 0.9.1 and 0.9.2 on computers with little memory): the
    // first one, nothing to type before it
    readonly property bool askNew: mode === "pin" || mode === "password" || mode === "setpassword" || mode === "strict" || mode === "road" || (mode === "chip" && hasPin)
    readonly property bool newIsPassword: mode === "password" || mode === "setpassword"
    readonly property string problem: {
        if (askCurrent && current.text === "") return currentIsKey ? qsTr("Type your recovery key.") : ""
        if (askNew) {
            if (newIsPassword && first.text.length < 8) return qsTr("The start-up password is 8 or more characters.")
            if (!newIsPassword && !/^[0-9]{6,32}$/.test(first.text)) return qsTr("The PIN is 6 to 32 digits.")
            if (second.text !== first.text) return qsTr("The two don’t match yet.")
        }
        return ""
    }
    readonly property bool ready: problem === "" && (!askCurrent || current.text !== "")

    function show(m) {
        DiskKey.forget()
        DiskKey.refresh()
        mode = m
        clear()
        tried = false
        open = true
        Qt.callLater(() => { if (dlg.askCurrent) current.input.forceActiveFocus(); else if (dlg.askNew) first.input.forceActiveFocus(); else card.forceActiveFocus() })
    }
    function clear() { current.text = ""; first.text = ""; second.text = "" }
    function close() { if (DiskKey.busy) return; DiskKey.forget(); clear(); open = false }
    property bool tried: false
    function go() {
        tried = true
        if (DiskKey.busy || !ready) return
        const now = current.text, fresh = askNew ? first.text : ""
        if (mode === "pin" || mode === "road") DiskKey.setPin(fresh, now)
        else if (mode === "roadoff") DiskKey.setPin("", now)
        else if (mode === "password" || mode === "setpassword") DiskKey.setPassword(fresh, now)
        else if (mode === "chip") DiskKey.renewChip(now, fresh)
        else DiskKey.setLevel(mode, fresh, now)
    }
    // Typed secrets go as soon as they're used
    Connections {
        target: DiskKey
        function onChanged() { if (dlg.finished) dlg.clear() }
    }

    readonly property string titleText: finished ? ({ pin: qsTr("Your PIN is changed"), password: qsTr("Your start-up password is changed"),
                                                      setpassword: qsTr("Your disk is locked now"),
                                                      strict: qsTr("This computer is Strict now"), standard: qsTr("This computer is Standard now"),
                                                      road: qsTr("A PIN is asked until you’re home"), roadoff: qsTr("The PIN is gone"),
                                                      chip: qsTr("The security chip is set up again") })[mode]
                                                 : ({ pin: qsTr("Change your start-up PIN"), password: qsTr("Change your start-up password"),
                                                      setpassword: qsTr("Set a start-up password"),
                                                      strict: qsTr("Strict: a PIN at every start"), standard: qsTr("Standard: no PIN at start"),
                                                      road: qsTr("A PIN before it starts"), roadoff: qsTr("Take the trip’s PIN away"),
                                                      chip: dlg.sbOff ? qsTr("Set up the chip with Secure Boot off?") : qsTr("Set up the security chip again") })[mode]
    readonly property string subText: finished ? ({ pin: qsTr("Use the new one at the next start."),
                                                    password: qsTr("Use the new one at the next start."),
                                                    setpassword: qsTr("Zirah asks for it at the next start, before anything else."),
                                                    strict: qsTr("Your PIN is asked at every start, before Zirah starts."),
                                                    standard: qsTr("The security chip unlocks the disk by itself, for Zirah only."),
                                                    road: qsTr("It’s asked at every start, before Zirah starts."), roadoff: qsTr("The security chip unlocks the disk by itself again."),
                                                    chip: dlg.hasPin ? qsTr("At the next start the chip unlocks the disk again, with your PIN.")
                                                                     : qsTr("At the next start the chip unlocks the disk by itself again.") })[mode]
                                               : ({ pin: qsTr("Asked at every start, before Zirah starts."),
                                                    password: qsTr("This computer has no security chip, so Zirah asks for it at every start."),
                                                    setpassword: qsTr("This computer has no security chip, so Zirah asks for it at every start."),
                                                    strict: qsTr("The security chip unlocks the disk only with your PIN."),
                                                    standard: qsTr("The security chip unlocks the disk by itself, for Zirah only."),
                                                    road: qsTr("For the trip: the disk stays shut without it."), roadoff: qsTr("You’re home: the security chip unlocks the disk by itself again."),
                                                    chip: dlg.sbOff ? qsTr("Secure Boot is off, so the chip won’t unlock this computer by itself until it’s back on.")
                                                        : dlg.sbChanged ? qsTr("It didn’t unlock the disk at this start: Secure Boot’s settings changed.")
                                                                        : qsTr("It didn’t unlock the disk at this start: it was reset or replaced.") })[mode]
    readonly property string bodyText: managed ? ({
        pin: qsTr("The PIN you use now isn’t asked, so this works even if you’ve forgotten it."),
        password: qsTr("The password you use now isn’t asked, so this works even if you’ve forgotten it."),
        setpassword: qsTr("Right now the disk opens without a password, so anyone who has this computer, or takes its disk out, can read your files. Choose 8 or more characters and remember them. If you ever forget it, your recovery key opens the disk."),
        strict: qsTr("Strict asks before apps go online and new devices work, and for a PIN before Zirah starts. Choose 6 to 32 digits and remember them: after too many wrong tries only your recovery key opens the disk."),
        standard: qsTr("The disk then opens by itself on this computer, as long as it’s Zirah that starts. The PIN you use now isn’t asked."),
        road: qsTr("Choose 6 to 32 digits and remember them: after too many wrong tries only your recovery key opens the disk. Keep that key at home too. When you unpack, Zirah offers to take the PIN away."),
        roadoff: qsTr("The disk then opens by itself on this computer, as long as it’s Zirah that starts. The PIN you use now isn’t asked."),
        chip: dlg.sbOff ? qsTr("With Secure Boot off the chip can’t tell Zirah from a start-up program someone else made, so it would give the disk’s key to that too. Turn Secure Boot back on in the firmware settings if you can: then the chip is set up again by itself. Set it up anyway only if you keep Secure Boot off on purpose.")
            : dlg.hasPin ? qsTr("Your recovery key opened the disk. Lock it to this computer’s chip again, with your start-up PIN.")
                         : qsTr("Your recovery key opened the disk. Lock it to this computer’s chip again, and Zirah starts by itself.") })[mode]
        : ({
        pin: qsTr("Type the PIN you use now, then the new one twice: 6 to 32 digits. Forgotten it? Your recovery key works in its place."),
        password: qsTr("Type the password you use now, then the new one twice: 8 or more characters. Forgotten it? Your recovery key works in its place."),
        setpassword: qsTr("Right now the disk opens without a password, so anyone who has this computer, or takes its disk out, can read your files. Choose 8 or more characters and remember them. If you ever forget it, your recovery key opens the disk."),
        strict: DiskKey.chipFailed
                ? qsTr("Strict asks before apps go online and new devices work, and for a PIN before Zirah starts. The chip didn’t unlock the disk at this start, so type your recovery key too.")
                : qsTr("Strict asks before apps go online and new devices work, and for a PIN before Zirah starts. Choose 6 to 32 digits and remember them: after too many wrong tries only your recovery key opens the disk."),
        standard: qsTr("The disk then opens by itself on this computer, as long as it’s Zirah that starts. Type your PIN once more (or your recovery key) to take it away."),
        road: DiskKey.chipFailed
                ? qsTr("The chip didn’t unlock the disk at this start, so type your recovery key too. Then choose a PIN of 6 to 32 digits and remember it.")
                : qsTr("Choose 6 to 32 digits and remember them: after too many wrong tries only your recovery key opens the disk. Keep that key at home too. When you unpack, Zirah offers to take the PIN away."),
        roadoff: qsTr("The disk then opens by itself on this computer, as long as it’s Zirah that starts. Type your PIN once more (or your recovery key) to take it away."),
        chip: dlg.hasPin ? qsTr("Your recovery key opened the disk. Type it again, and your start-up PIN (the same or a new one), so the disk is locked to this computer’s chip again.")
                         : qsTr("Your recovery key opened the disk. Type it again so the disk is locked to this computer’s chip again, and Zirah starts by itself.") })[mode]

    parent: host ? host.picker.parent : null
    anchors.fill: parent
    z: 80
    visible: open
    Rectangle { anchors.fill: parent; color: dlg.t.ovBg }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }   // modal

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(540, dlg.width - 40)
        height: col.implicitHeight + 44
        focus: true
        Keys.onEscapePressed: dlg.close()
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text
        Column {
            id: col
            x: 24; y: 22
            width: parent.width - 48
            spacing: 14
            // A lock (or the chip), and the title beside it
            Row {
                width: parent.width
                spacing: 14
                Rectangle {
                    width: 44; height: 44
                    radius: dlg.c.square ? 0 : 22
                    color: dlg.c.mono ? dlg.c.bg : Paint.alpha(dlg.finished ? dlg.c.ok : dlg.mode === "chip" ? dlg.c.warn : "#3B82F6", 0.16)
                    border.width: dlg.c.mono ? 1 : 0; border.color: dlg.c.text
                    PathIcon {
                        anchors.centerIn: parent
                        size: 22; lineWidth: 2
                        path: dlg.finished ? "M5 12.5l4.5 4.5L19 7.5"
                              : dlg.mode === "chip" ? "M7 7h10v10H7z M10 10h4v4h-4z M9 3v4 M15 3v4 M9 17v4 M15 17v4 M3 9h4 M3 15h4 M17 9h4 M17 15h4"
                              : dlg.mode === "standard" || dlg.mode === "roadoff" ? "M6 11h12v9H6z M8 11V8a4 4 0 0 1 7.5-2"
                              : "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3 M12 15v2"
                        color: dlg.c.mono ? dlg.c.text : dlg.finished ? dlg.c.ok : dlg.mode === "chip" ? dlg.c.warn : "#3B82F6"
                    }
                }
                Column {
                    width: parent.width - 58
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        id: title
                        width: parent.width; wrapMode: Text.Wrap
                        text: dlg.titleText || ""
                        color: dlg.t.text
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: dlg.subText || ""
                        color: dlg.t.muted
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            // ---- before: what happens, and what it needs ----
            Text {
                visible: !dlg.finished
                width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.1
                text: dlg.bodyText || ""
                color: dlg.t.text
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Column {
                visible: !dlg.finished && dlg.askCurrent
                width: parent.width
                spacing: 6
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: dlg.currentIsKey ? qsTr("Your recovery key: 8 groups of 8 letters, with the dashes.")
                          : dlg.mode === "password" ? qsTr("Your start-up password now (or your recovery key).")
                          : qsTr("Your start-up PIN now (or your recovery key).")
                    color: dlg.t.muted
                    font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
                }
                DialogField {
                    id: current
                    width: parent.width
                    secret: !dlg.currentIsKey
                    mono: dlg.currentIsKey
                    placeholder: dlg.currentIsKey ? qsTr("Recovery key") : dlg.mode === "password" ? qsTr("Start-up password now") : qsTr("PIN now")
                    name: placeholder
                    warn: DiskKey.error !== ""
                    onAccepted: if (dlg.askNew) first.input.forceActiveFocus(); else dlg.go()
                }
            }
            Column {
                visible: !dlg.finished && dlg.askNew
                width: parent.width
                spacing: 6
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: dlg.newIsPassword ? qsTr("The new start-up password, twice.")
                          : dlg.mode === "chip" ? qsTr("Your start-up PIN, twice: the same one or a new one.")
                          : qsTr("The new PIN, twice: 6 to 32 digits.")
                    color: dlg.t.muted
                    font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
                }
                Row {
                    width: parent.width
                    spacing: 8
                    DialogField {
                        id: first
                        width: (parent.width - 8) / 2
                        secret: true
                        placeholder: dlg.newIsPassword ? qsTr("New password") : qsTr("New PIN")
                        name: placeholder
                        warn: dlg.tried && dlg.problem !== "" && dlg.problem !== qsTr("The two don’t match yet.")
                        onAccepted: second.input.forceActiveFocus()
                    }
                    DialogField {
                        id: second
                        width: (parent.width - 8) / 2
                        secret: true
                        placeholder: qsTr("Once more")
                        name: dlg.newIsPassword ? qsTr("New password, once more") : qsTr("New PIN, once more")
                        warn: dlg.tried && second.text !== first.text
                        onAccepted: dlg.go()
                    }
                }
            }
            Text {
                visible: !dlg.finished
                width: parent.width; wrapMode: Text.Wrap
                text: dlg.tried && dlg.problem !== "" ? dlg.problem : qsTr("Then the administrator’s password.")
                color: dlg.tried && dlg.problem !== "" ? dlg.c.warn : dlg.t.muted
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
            }
            Text {
                visible: DiskKey.error !== ""
                width: parent.width; wrapMode: Text.Wrap
                text: DiskKey.error
                color: dlg.c.bad
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                DialogButton { visible: !dlg.finished; text: qsTr("Cancel"); enabled: !DiskKey.busy; onClicked: dlg.close() }
                DialogButton {
                    visible: !dlg.finished
                    primary: true
                    enabled: !DiskKey.busy
                    text: DiskKey.busy ? (dlg.mode === "setpassword" ? qsTr("Locking the disk…") : qsTr("Changing it…"))
                          : ({ pin: qsTr("Change PIN"), password: qsTr("Change password"), setpassword: qsTr("Set password"), strict: qsTr("Make it Strict"), road: qsTr("Ask for it"), roadoff: qsTr("Take it away"),
                               standard: qsTr("Make it Standard"), chip: dlg.sbOff ? qsTr("Set up anyway") : qsTr("Set up the chip") })[dlg.mode]
                    onClicked: dlg.go()
                }
                DialogButton { visible: dlg.finished; primary: true; text: qsTr("Done"); onClicked: dlg.close() }
            }
        }
    }
}
