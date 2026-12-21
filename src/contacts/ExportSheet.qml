import QtQuick
import Zirah.Ui
import Zirah.Pim
import Zirah.Contacts

// Export: everyone, the list shown, or one person, as one .vcf (vCard 4.0,
// or 3.0 for older phones; with or without pictures) or a CSV in Google's
// columns, which Outlook and most programs read.
Sheet {
    id: sheet
    cardWidth: 520; cardHeight: 430
    property string what: "all"           // all | book | one
    property string book: ""
    property string bookName: ""
    property var uids: []
    property string personName: ""
    property string format: "4.0"         // 4.0 | 3.0 | csv
    property bool photos: true
    property Item fileDialog: null
    signal exported(string words)
    readonly property var t: Theme.t

    function openFor(listBook, listName, listUids, person, personUid) {
        book = listBook; bookName = listName; uids = listUids || []
        personName = person || ""
        what = personUid ? "one" : (listBook && listBook !== "all" ? "book" : "all")
        onePerson = personUid || ""
        show()
    }
    property string onePerson: ""
    function save() {
        const name = what === "one" ? personName : (what === "book" ? bookName : qsTr("Contacts"))
        const suffix = format === "csv" ? "csv" : "vcf"
        fileDialog.openIn("save", Contacts.lastFolder, (name || qsTr("Contacts")) + "." + suffix, (path) => {
            const req = { version: format === "csv" ? "4.0" : format, photos: photos, format: format === "csv" ? "csv" : "vcf" }
            if (what === "one") req.uids = [onePerson]
            else if (what === "book") {
                if (["favourites", "birthdays", "encrypted", "noemail"].includes(book)) req.uids = uids
                else req.book = book
            }
            Pim.ask("cardsExport", req, (r) => {
                if (r.error) { sheet.exported(r.error); return }
                const problem = Pim.writeText(path, r.text)
                sheet.exported(problem || (r.count === 1 ? qsTr("1 person saved in %1").arg(Contacts.displayPath(path))
                                                         : qsTr("%1 people saved in %2").arg(r.count).arg(Contacts.displayPath(path))))
            })
        }, [suffix], qsTr("Export to"))
        close()
    }

    Column {
        width: parent.width
        spacing: 12
        Text { text: qsTr("Export"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }

        Text { text: qsTr("WHO"); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
        Row {
            width: parent.width
            spacing: 8
            ChoiceBox { width: (parent.width - 16) / 3; label: qsTr("Everyone"); on: sheet.what === "all"; onPicked: sheet.what = "all" }
            ChoiceBox { width: (parent.width - 16) / 3; visible: sheet.book && sheet.book !== "all"; label: sheet.bookName; on: sheet.what === "book"; onPicked: sheet.what = "book" }
            ChoiceBox { width: (parent.width - 16) / 3; visible: sheet.onePerson !== ""; label: sheet.personName; on: sheet.what === "one"; onPicked: sheet.what = "one" }
        }
        Text { text: qsTr("AS"); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
        ChoiceBox { width: parent.width; label: qsTr("vCard 4.0"); sub: qsTr("Today’s phones, iCloud, Google, Nextcloud"); on: sheet.format === "4.0"; onPicked: sheet.format = "4.0" }
        ChoiceBox { width: parent.width; label: qsTr("vCard 3.0"); sub: qsTr("Older phones and programs"); on: sheet.format === "3.0"; onPicked: sheet.format = "3.0" }
        ChoiceBox { width: parent.width; label: qsTr("CSV"); sub: qsTr("A spreadsheet in Google’s columns, which Outlook reads too"); on: sheet.format === "csv"; onPicked: sheet.format = "csv" }
        Item {
            width: parent.width; height: 28
            visible: sheet.format !== "csv"
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("With their pictures"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5) }
            Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; checked: sheet.photos; name: qsTr("With their pictures"); onToggled: (on) => sheet.photos = on }
        }
    }
    Row {
        anchors.right: parent.right; anchors.bottom: parent.bottom
        spacing: 8
        IconBtn { text: qsTr("Cancel"); onClicked: sheet.close() }
        IconBtn { primary: true; icon: "exp"; text: qsTr("Save…"); onClicked: sheet.save() }
    }
}
