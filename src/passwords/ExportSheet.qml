import QtQuick
import Zirah.Ui
import Zirah.Passwords

// Export for a new install: one file with everything in the keyring, locked
// with a passphrase the person chooses (Argon2id + AES-256-GCM, by the
// keyring). There is no unencrypted export.
Sheet {
    id: sheet
    required property var host
    required property var files
    readonly property var n: Passwords.counts
    readonly property var rating: Passwords.ratePassphrase(pass1.value)
    readonly property bool longEnough: pass1.value.length >= 8
    readonly property bool same: pass1.value === pass2.value

    function plural(count, one, many) { return count === 1 ? one : many.arg(count) }
    function summary() {
        const parts = []
        parts.push(plural(n.logins || 0, qsTr("1 password"), qsTr("%1 passwords")))
        if (n.passkeys) parts.push(plural(n.passkeys, qsTr("1 passkey"), qsTr("%1 passkeys")))
        if (n.codes) parts.push(plural(n.codes, qsTr("1 verification code"), qsTr("%1 verification codes")))
        if (n.notes) parts.push(plural(n.notes, qsTr("1 note"), qsTr("%1 notes")))
        if (Passwords.appSecrets > 0) parts.push(plural(Passwords.appSecrets, qsTr("1 password other apps saved (Mail…)"), qsTr("%1 passwords other apps saved (Mail…)")))
        const list = parts.length > 1 ? qsTr("%1 and %2").arg(parts.slice(0, -1).join(", ")).arg(parts[parts.length - 1]) : parts[0]
        return list + "." + ((n.deleted || 0) > 0 ? " " + qsTr("Recently deleted ones stay behind.") : "")
    }
    function open() {
        pass1.setValue(""); pass2.setValue(""); written.checked = false
        Passwords.countAppSecrets()
        show()
        if (Passwords.start.fill) {
            pass1.setValue("correct-meadow-lantern-orbit")
            pass2.setValue("correct-meadow-lantern-orbit")
            written.checked = true
        }
        Qt.callLater(() => pass1.focusField())
    }
    function choose() {
        files.openIn("save", Passwords.exportFolder(), Passwords.exportName(), (path) => {
            sheet.busy = true
            Passwords.exportTo(path, pass1.value)
        })
    }

    title: qsTr("Export passwords for a new install")
    intro: qsTr("Makes one file with all your passwords, passkeys, codes, notes and app passwords, locked with a passphrase you choose. On the new install, open Passwords › Import… and type the passphrase.")
    foot: qsTr("There is no unencrypted export: your passwords only leave this computer inside this locked file.")
    action: qsTr("Export locked file…")
    actionEnabled: longEnough && same && !rating.weak && written.checked
    onAccepted: choose()
    onClosed: { pass1.setValue(""); pass2.setValue(""); written.checked = false }

    Connections {
        target: Passwords
        enabled: sheet.visible
        function onFinished(op, ok, message, result) {
            if (op !== "export") return
            sheet.busy = false
            if (!ok) { if (message) sheet.problem = message; return }
            sheet.close()
            sheet.host.toast(message)
        }
    }

    SheetBlock {
        head: qsTr("What goes in it")
        text: sheet.summary()
        // Passkeys travel in this file only, still locked
        Row {
            visible: (sheet.n.passkeys || 0) > 0
            width: parent.width
            spacing: 8
            Rectangle {
                width: 22; height: 22
                radius: sheet.c.square ? 0 : 6
                color: sheet.c.mono ? "#FFFFFF" : (sheet.t.dark ? Qt.rgba(79 / 255, 70 / 255, 229 / 255, 0.32) : "#E0E7FF")
                border.width: sheet.c.mono ? 1 : 0; border.color: "#000000"
                PathIcon {
                    anchors.centerIn: parent
                    size: 13; lineWidth: 2.2
                    path: "M8 14a4 4 0 1 1 3.5-6h9.5v3h-2v3h-3v-3h-4.5A4 4 0 0 1 8 14z M6.5 10h.01"
                    color: sheet.c.mono ? "#000000" : (sheet.t.dark ? "#C7D2FE" : "#3730A3")
                }
            }
            Text {
                width: parent.width - 30
                anchors.verticalCenter: parent.verticalCenter
                wrapMode: Text.Wrap
                text: qsTr("Passkeys go in still locked: only this file’s passphrase opens them, on the new install.")
                color: sheet.t.text
                font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
        }
    }
    SheetBlock {
        head: qsTr("Passphrase")
        SheetField {
            id: pass1
            label: qsTr("Passphrase")
            secret: true
            placeholder: qsTr("A few unrelated words work well")
            onAccepted: pass2.focusField()
        }
        SheetField {
            id: pass2
            label: qsTr("The same passphrase again")
            secret: true
            problem: pass2.value !== "" && !sheet.same && pass2.value.length >= pass1.value.length ? qsTr("The two passphrases aren’t the same.") : ""
            onAccepted: sheet.accept()
        }
        // How hard it is to guess, worked out here
        Row {
            visible: pass1.value !== ""
            width: parent.width
            spacing: 8
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - meterText.implicitWidth - 8; height: 6
                radius: sheet.c.square ? 0 : 3
                color: sheet.t.style === "glass" && sheet.t.dark ? Qt.rgba(1, 1, 1, 0.2) : sheet.c.segBg
                border.width: sheet.c.mono ? 1 : 0; border.color: Theme.t.cText
                Rectangle {
                    width: parent.width * sheet.rating.fraction; height: parent.height
                    radius: parent.radius
                    color: sheet.c.mono ? Theme.t.cText : (sheet.rating.weak ? sheet.c.warn : sheet.c.ok)
                }
            }
            Text {
                id: meterText
                text: !sheet.longEnough ? qsTr("Too short: use 8 characters or more")
                      : sheet.rating.weak ? qsTr("Weak: easy to guess")
                      : sheet.rating.words === 1 ? qsTr("%1: about one word’s worth").arg(sheet.rating.label)
                      : qsTr("%1: about %2 words’ worth").arg(sheet.rating.label).arg(sheet.rating.words)
                color: sheet.t.text
                font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        CheckBox {
            id: written
            width: parent.width
            text: qsTr("I have written the passphrase down. Without it nobody can open the file, not even Zirah.")
        }
    }
}
