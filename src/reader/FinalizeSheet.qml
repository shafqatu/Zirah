import QtQuick
import Zirah.Ui
import Zirah.Reader

// Finalize for sharing (the design's sheet): a separate copy with the
// redactions burned in, comments and drawings made part of the pages,
// hidden details removed, and, if wanted, a summary of comments and a
// password. The open document stays as it is.
Sheet {
    id: sheet
    required property var win
    title: qsTr("Finalize for sharing")
    cardWidth: 440
    property bool redact: true
    property bool flatten: true
    property bool strip: true
    property bool summary: false
    property bool protect: false
    readonly property var doc: win.pane && win.pane.isPdf ? win.pane.doc : null
    readonly property int marks: doc ? doc.redactionCount : 0
    readonly property bool passwordOk: !protect || (pw1.text.length >= 4 && pw1.text === pw2.text)

    function start() {
        redact = true; flatten = true; strip = true; summary = false; protect = false
        pw1.text = ""; pw2.text = ""
        open()
    }
    function go() {
        if (!doc || !passwordOk) return
        const options = { redact: redact, flatten: flatten, strip: strip, summary: summary, password: protect ? pw1.text : "" }
        const d = doc
        close()
        const folder = d.untitled ? PdfApp.lastFolder : PdfApp.folderOf(d.path)
        const name = PdfApp.freeName(folder, qsTr("%1 (shared).pdf").arg(PdfApp.baseName(d.name)))
        win.chooser.openIn("save", folder, { title: qsTr("Save a Shareable Copy"), name: name }, (path) => {
            if (PdfApp.localPath(path) === d.path) { win.toast(qsTr("Choose a new name: the shareable copy can't replace the document you're working on.")); return }
            const r = d.saveShareable(path, options)
            if (!r.ok) { win.toast(r.error); return }
            win.toast(qsTr("Saved a shareable copy as “%1”.").arg(PdfApp.fileName(path)))
        })
    }

    CheckRow {
        text: qsTr("Apply redactions for good")
        note: sheet.marks === 0 ? qsTr("Nothing is marked for redaction")
                                : qsTr("The covered text is removed, not hidden. Pages with redactions become pictures.")
        checked: sheet.redact && sheet.marks > 0
        enabled: sheet.marks > 0
        onToggled: (on) => sheet.redact = on
    }
    CheckRow {
        text: qsTr("Flatten comments and drawings")
        note: qsTr("They become part of the page. Form fields can't be changed after this.")
        checked: sheet.flatten
        onToggled: (on) => sheet.flatten = on
    }
    CheckRow {
        text: qsTr("Remove hidden data")
        note: qsTr("Author and other details, edit history, attached files, scripts")
        checked: sheet.strip
        onToggled: (on) => sheet.strip = on
    }
    CheckRow {
        text: qsTr("Add a summary page of comments")
        note: qsTr("At the end")
        checked: sheet.summary
        onToggled: (on) => sheet.summary = on
    }
    CheckRow {
        text: qsTr("Protect with a password")
        note: qsTr("AES-256. Needed to open the copy.")
        checked: sheet.protect
        onToggled: (on) => { sheet.protect = on; if (on) Qt.callLater(() => pw1.input.forceActiveFocus()) }
    }
    Column {
        visible: sheet.protect
        x: 26
        width: parent.width - 26
        spacing: 6
        Field { id: pw1; width: parent.width; placeholder: qsTr("Password"); input.echoMode: TextInput.Password }
        Field { id: pw2; width: parent.width; placeholder: qsTr("The same again"); input.echoMode: TextInput.Password; onAccepted: sheet.go() }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: pw1.text.length > 0 && pw1.text.length < 4 ? qsTr("Use at least 4 characters.")
                : (pw2.text.length > 0 && pw1.text !== pw2.text ? qsTr("The passwords don't match.") : qsTr("Keep it somewhere safe: without it, the copy can't be opened."))
            color: Theme.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Item { width: 1; height: 4 }
    Item {
        width: parent.width
        height: 32
        Row {
            anchors.right: parent.right
            spacing: 8
            FButton { text: qsTr("Cancel"); onClicked: sheet.close() }
            FButton { text: qsTr("Save a shareable copy"); primary: true; enabled: sheet.passwordOk; onClicked: sheet.go() }
        }
    }
}
