import QtQuick
import Zirah.Ui
import Zirah.Passwords

// New password, new note, and editing either. A new password starts with a
// strong one Passwords made (in the keyring, on this computer); the
// verification code takes the setup key or the otpauth:// link a website
// shows. Saving never asks for the login password; editing an existing one
// does (the keyring's prompt, unless Passwords is open).
Sheet {
    id: sheet
    required property var host
    property string mode: "new"            // new, note, edit, editnote
    property string itemId: ""
    property string itemTitle: ""
    property var original: ({})            // what was there, to save only what changed
    property var loadedSecrets: ({})
    property bool loading: false
    property bool wantStrong: false        // "Make a strong password": make one as soon as it's open
    property string made: ""               // the last password Passwords made
    readonly property bool isNote: mode === "note" || mode === "editnote"
    readonly property bool editing: mode === "edit" || mode === "editnote"
    readonly property string typedHost: !editing && !isNote ? Passwords.hostFrom(siteField.value) : ""
    readonly property var rating: Passwords.rate(passwordField.value)
    readonly property bool passwordChanged: editing && passwordField.value !== (loadedSecrets.password || "")

    title: editing ? qsTr("Edit “%1”").arg(itemTitle) : (isNote ? qsTr("New note") : qsTr("New password"))
    intro: loading ? qsTr("Opening it…") : qsTr("Saved on this computer only, in your login keyring.")
    action: qsTr("Save")
    foot: isNote ? qsTr("Encrypted with your login password.")
          : editing ? (passwordChanged && (original.sites || []).length ? qsTr("After saving, change it on the website too.") : "")
          : typedHost !== "" ? qsTr("Firefox fills it on %1.").arg(typedHost)
          : qsTr("Type a website (example.com) for Firefox to fill it there.")
    actionEnabled: !loading && (isNote ? titleField.value.trim() !== "" && notesField.value !== ""
                                       : (editing ? titleField.value.trim() !== "" : siteField.value.trim() !== "")
                                         && (passwordField.value !== "" || codeField.value.trim() !== "" || userField.value.trim() !== ""))

    function reset() {
        for (const f of [siteField, titleField, sitesField, userField, passwordField, codeField, notesField]) { f.setValue(""); f.problem = "" }
        original = ({})
        loadedSecrets = ({})
        made = ""
        wantStrong = false
    }
    function openNew(note) {
        reset()
        mode = note ? "note" : "new"
        itemId = ""
        loading = false
        show()
        if (!note) Passwords.generate()
        if (Passwords.start.fill && !note) {
            siteField.setValue("fieldnote.example")
            userField.setValue("alex@example.com")
            notesField.setValue(qsTr("Order number is on the receipt"))
        }
        Qt.callLater(() => (note ? titleField : siteField).focusField())
    }
    function openEdit(detail, strong) {
        reset()
        mode = detail.kind === "note" ? "editnote" : "edit"
        itemId = detail.id
        itemTitle = detail.title
        original = { title: detail.title, username: detail.username || "", sites: detail.sites || [], reused: !!detail.reused, weak: !!detail.weak }
        titleField.setValue(detail.title)
        sitesField.setValue((detail.sites || []).join(", "))
        userField.setValue(detail.username || "")
        wantStrong = !!strong
        loading = true
        show()
        // The password, notes and code link: the keyring asks for the login
        // password first unless Passwords is open.
        Passwords.loadSecrets(detail.id)
    }
    function sitesOf(text) {
        return text.split(/[\s,]+/).map(s => Passwords.hostFrom(s) || "").filter(s => s !== "")
    }
    function save() {
        problem = ""
        codeField.problem = Passwords.checkSetupKey(codeField.value)
        if (codeField.problem) return
        let fields = {}, secrets = {}
        if (mode === "note") {
            fields = { kind: "note", title: titleField.value.trim() }
            secrets = { notes: notesField.value }
        } else if (mode === "new") {
            const typed = siteField.value.trim()
            const host = Passwords.hostFrom(typed)
            fields = { kind: passwordField.value === "" && codeField.value.trim() !== "" ? "code" : "login",
                       title: host ? host.replace(/^www\./, "") : typed, sites: host ? [host] : [], username: userField.value.trim() }
            secrets = { password: passwordField.value, notes: notesField.value, otpauth: codeField.value.trim() }
        } else {
            fields = { title: titleField.value.trim() }
            if (mode === "edit") {
                const sites = sitesOf(sitesField.value)
                if (sitesField.value.trim() !== "" && sites.length === 0) { sitesField.problem = qsTr("Type websites like example.com, separated by commas."); return }
                sitesField.problem = ""
                fields.sites = sites
                fields.username = userField.value.trim()
                if (passwordField.value !== (loadedSecrets.password || "")) secrets.password = passwordField.value
                if (codeField.value.trim() !== (loadedSecrets.otpauth || "")) secrets.otpauth = codeField.value.trim()
            }
            if (notesField.value !== (loadedSecrets.notes || "")) secrets.notes = notesField.value
        }
        busy = true
        Passwords.save(editing ? itemId : "", fields, secrets)
    }
    onAccepted: save()
    onClosed: {
        // Nothing typed stays in the fields once the sheet is gone.
        reset()
        loading = false
    }

    Connections {
        target: Passwords
        enabled: sheet.visible
        function onGenerated(password) {
            passwordField.setValue(password)
            sheet.made = password
        }
        function onSecretsLoaded(id, secrets) {
            if (id !== sheet.itemId) return
            if (secrets.failed) { sheet.close(); return }
            sheet.loadedSecrets = secrets
            passwordField.setValue(secrets.password || "")
            notesField.setValue(secrets.notes || "")
            codeField.setValue(secrets.otpauth || "")
            sheet.loading = false
            if (sheet.wantStrong) {
                sheet.wantStrong = false
                Passwords.generate()
                Qt.callLater(() => passwordField.focusField(true))
            } else {
                Qt.callLater(() => titleField.focusField())
            }
        }
        function onFinished(op, ok, message, result) {
            if (op !== "save") return
            sheet.busy = false
            if (!ok) { sheet.problem = message; return }
            const moved = sheet.passwordChanged && (sheet.original.sites || []).length
            const site = (sheet.original.sites || [])[0] || ""
            sheet.close()
            sheet.host.toast(moved ? qsTr("Saved. Now change it on %1 too, or signing in there won’t work.").arg(site) : message)
        }
    }

    // Edit: the item can go to Recently deleted from here.
    leading: PushButton {
        visible: sheet.editing
        implicitHeight: 32; padding: 14
        danger: true
        text: qsTr("Delete")
        enabled: !sheet.busy && !sheet.loading
        onClicked: { const id = sheet.itemId; sheet.close(); Passwords.remove(id) }
    }

    // ---- what it's for
    SheetBlock {
        SheetField {
            id: siteField
            visible: !sheet.editing && !sheet.isNote
            label: qsTr("Website or name")
            placeholder: "example.com"
            onAccepted: userField.focusField()
        }
        SheetField {
            id: titleField
            visible: sheet.editing || sheet.isNote
            label: qsTr("Title")
            placeholder: sheet.isNote ? qsTr("Bike lock combination") : "example.com"
            onAccepted: sheet.accept()
        }
        SheetField {
            id: sitesField
            visible: sheet.mode === "edit"
            label: qsTr("Websites")
            placeholder: "example.com, shop.example.com"
            onAccepted: sheet.accept()
        }
        SheetField {
            id: userField
            visible: !sheet.isNote
            label: qsTr("User name")
            placeholder: "alex@example.com"
            onAccepted: passwordField.focusField()
        }
    }

    // ---- the password
    SheetBlock {
        visible: !sheet.isNote
        head: qsTr("Password")
        text: sheet.made !== "" && passwordField.value === sheet.made
              ? qsTr("A strong password made by Passwords. Make another, or type your own.")
              : passwordField.value === "" ? qsTr("None yet. Passwords can make a strong one.")
              : sheet.editing && !sheet.passwordChanged && sheet.original.reused
                ? qsTr("Also used on other websites. Make another, then change it on the website too.")
              : sheet.rating.weak ? qsTr("Easy to guess. Let Passwords make one instead: you won’t have to remember it.")
              : qsTr("Your own password. Make another, or keep it.")
        SheetField {
            id: passwordField
            label: qsTr("Password")
            mono: true
            chip: passwordField.value === "" ? "" : (sheet.made !== "" && passwordField.value === sheet.made ? qsTr("Strong") : sheet.rating.label)
            chipKind: sheet.rating.weak && passwordField.value !== sheet.made ? "warn" : "ok"
            onAccepted: sheet.accept()
            PushButton {
                implicitHeight: 30; padding: 10; fontSize: 12
                text: qsTr("Make another")
                onClicked: Passwords.generate()
            }
        }
    }

    // ---- a verification code
    SheetBlock {
        visible: !sheet.isNote
        head: qsTr("Verification code (optional)")
        SheetField {
            id: codeField
            label: qsTr("Setup key or otpauth:// link")
            placeholder: qsTr("Paste the key the website shows")
            mono: value !== ""
            onEdited: problem = ""
            onAccepted: sheet.accept()
        }
    }

    // ---- notes
    SheetBlock {
        SheetField {
            id: notesField
            label: qsTr("Notes")
            multiline: true
            spellcheck: true
            minLines: sheet.isNote ? 5 : 1
            placeholder: sheet.isNote ? qsTr("Anything you want kept private") : qsTr("Recovery codes, security questions…")
        }
    }
}
