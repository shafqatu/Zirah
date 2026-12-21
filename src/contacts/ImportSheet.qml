import QtQuick
import Zirah.Ui
import Zirah.Pim
import Zirah.Contacts

// Adding people from a file (board "Import"): what's in it first, who's new,
// who you already have (and only gets what's missing), who has no name and is
// left out; where they go; then Add. Nothing in the file runs and nothing is
// fetched from the web.
Sheet {
    id: sheet
    cardWidth: 860; cardHeight: 600
    property var books: []
    property string path: ""
    property string text: ""
    property string format: "vcf"
    property var preview: ({})
    property string book: "local:contacts"
    property string problem: ""
    property bool busy: false
    signal imported(string words, string book)
    readonly property var t: Theme.t
    readonly property var writable: books.filter(b => !b.readOnly)

    function openFile(file) {
        path = file
        format = file.toLowerCase().endsWith(".csv") ? "csv" : "vcf"
        problem = ""; preview = ({}); busy = true
        text = Pim.readText(file)
        if (!text) { busy = false; problem = qsTr("“%1” couldn’t be read.").arg(Contacts.fileName(file)); show(); return }
        if (!writable.some(b => b.id === book)) book = (writable[0] || {}).id || "local:contacts"
        show()
        Pim.ask("cardsImportPreview", { text: text, format: format }, (r) => {
            sheet.busy = false
            if (r.error) { sheet.problem = r.error; return }
            sheet.preview = r
        })
    }
    function add() {
        if (!text || busy) return
        busy = true
        Pim.ask("cardsImport", { text: text, format: format, book: book }, (r) => {
            sheet.busy = false
            if (r.error) { sheet.problem = r.error; return }
            const words = [r.added ? Look.plural(r.added, qsTr("1 person added"), qsTr("%1 people added")) : "",
                           r.filled ? Look.plural(r.filled, qsTr("1 filled in"), qsTr("%1 filled in")) : ""].filter(x => x).join(" · ")
            sheet.text = ""
            sheet.close()
            sheet.imported((words || qsTr("Nobody new in that file.")) + (r.bookName ? " · " + r.bookName : ""), r.book || sheet.book)
        })
    }
    function bookSub(b) {
        if (b.group === "local") return qsTr("Not synced anywhere; kept in Backup")
        const w = b.groupWords || ""
        return qsTr("Sent to %1").arg(w.split(" · ")[0])
    }
    onClosed: text = ""

    // ---- left: the file and who's in it
    Item {
        id: left
        width: parent.width * 0.6 - 10; height: parent.height
        Row {
            id: fileHead
            spacing: 12
            Rectangle {
                width: 40; height: 48
                radius: Look.square ? 0 : 6
                color: Look.mono ? Look.paper : (Look.dark ? "#2A2A2E" : "#FFFFFF")
                border.width: 1; border.color: Look.cardBorder
                Rectangle { x: 6; y: 8; width: 14; height: 14; radius: Look.square ? 0 : 7; color: Look.mono ? Look.ink : "#EA580C" }
                Text { anchors.bottom: parent.bottom; anchors.bottomMargin: 5; anchors.horizontalCenter: parent.horizontalCenter; text: sheet.format.toUpperCase(); color: Look.mono ? Look.ink : "#EA580C"; font.family: sheet.t.font; font.pixelSize: 9; font.weight: Font.Bold }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text { text: Contacts.fileName(sheet.path); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                Text {
                    width: left.width - 60
                    elide: Text.ElideRight
                    text: {
                        const p = sheet.preview
                        if (!p.count) return sheet.busy ? qsTr("Reading…") : ""
                        const bits = [qsTr("From %1").arg(Contacts.displayPath(sheet.path.substring(0, sheet.path.lastIndexOf("/")))),
                                      Look.plural(p.count, qsTr("1 person"), qsTr("%1 people")), p.version]
                        if (p.pictures) bits.push(qsTr("%1 with pictures").arg(p.pictures))
                        return bits.join(" · ")
                    }
                    color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
        // The split as a bar: new, already here, left out
        Column {
            id: bar
            anchors.top: fileHead.bottom; anchors.topMargin: 14
            width: parent.width
            spacing: 6
            visible: (sheet.preview.count || 0) > 0
            readonly property int total: Math.max(1, sheet.preview.count || 1)
            readonly property var parts: [
                { n: sheet.preview.fresh || 0, c: Look.tone("ok").fill, l: qsTr("new") },
                { n: (sheet.preview.fill || 0) + (sheet.preview.same || 0), c: Look.mono ? "#7F7F7F" : Look.accentFill, l: qsTr("already here: filled in") },
                { n: sheet.preview.noname || 0, c: Look.mono ? Look.paper : (Look.dark ? "#52525B" : "#CBD5E1"), l: qsTr("no name: left out") }]
            Rectangle {
                width: parent.width; height: 8
                radius: Look.square ? 0 : 4
                color: Look.track
                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                clip: true
                Row {
                    anchors.fill: parent
                    Repeater {
                        model: bar.parts
                        delegate: Rectangle { required property var modelData; height: 8; width: bar.width * modelData.n / bar.total; color: modelData.c }
                    }
                }
            }
            Row {
                spacing: 14
                Repeater {
                    model: bar.parts
                    delegate: Row {
                        required property var modelData
                        spacing: 5
                        visible: modelData.n > 0
                        Rectangle { width: 8; height: 8; radius: Look.square ? 0 : 4; color: modelData.c; border.width: Look.mono ? 1 : 0; border.color: Look.ink; anchors.verticalCenter: parent.verticalCenter }
                        Text { text: "<b>" + modelData.n + "</b> " + modelData.l; textFormat: Text.StyledText; color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
        }
        Rectangle {
            anchors.top: bar.bottom; anchors.topMargin: 12
            anchors.bottom: parent.bottom; anchors.bottomMargin: 40
            width: parent.width
            radius: Look.ir
            color: Look.card
            border.width: 1; border.color: Look.cardBorder
            clip: true
            ListView {
                id: items
                anchors.fill: parent; anchors.margins: 4
                model: sheet.preview.items || []
                boundsBehavior: Flickable.StopAtBounds
                delegate: Item {
                    id: it
                    required property var modelData
                    required property int index
                    width: items.width; height: 40
                    opacity: modelData.state === "noname" ? 0.6 : 1
                    Rectangle { visible: it.index > 0; width: parent.width - 16; x: 8; height: 1; color: Look.line }
                    Face { x: 8; anchors.verticalCenter: parent.verticalCenter; size: 26; initials: it.modelData.state === "noname" ? "?" : it.modelData.initials; tint: it.modelData.state === "noname" ? "#94A3B8" : Look.mix("#2563EB", "#DB2777", (it.index % 5) / 5) }
                    Column {
                        x: 44; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 44 - tag.width - 16
                        Text { width: parent.width; elide: Text.ElideRight; text: it.modelData.name; color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: it.modelData.detail || ""; color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                    Rectangle {
                        id: tag
                        readonly property var tn: Look.tone(it.modelData.state === "new" ? "ok" : (it.modelData.state === "fill" ? "info" : "none"))
                        anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                        width: tagText.implicitWidth + 14; height: 18
                        radius: Look.pillR
                        color: tn.soft
                        border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        Text {
                            id: tagText
                            anchors.centerIn: parent
                            text: it.modelData.state === "new" ? qsTr("New") : it.modelData.state === "fill" ? qsTr("Fills in") : it.modelData.state === "same" ? qsTr("Already here") : qsTr("Left out")
                            color: tag.tn.ink; font.family: sheet.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold
                        }
                    }
                }
            }
            ScrollBar { flickable: items; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 2 }
            Text {
                anchors.centerIn: parent
                visible: !sheet.preview.items && (sheet.busy || sheet.problem)
                width: parent.width - 40
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: sheet.problem || qsTr("Reading the file…")
                color: sheet.problem ? Look.tone("bad").ink : Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
        Text {
            anchors.bottom: parent.bottom
            width: parent.width
            wrapMode: Text.Wrap
            visible: (sheet.preview.fill || 0) + (sheet.preview.same || 0) > 0
            text: qsTr("The %1 you already have get only what’s missing (a new number, a picture); nothing is overwritten.").arg((sheet.preview.fill || 0) + (sheet.preview.same || 0))
            color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
        }
    }

    // ---- right: where they go, and what's read
    Column {
        anchors.right: parent.right
        width: parent.width * 0.4 - 10; height: parent.height
        spacing: 8
        Text { text: qsTr("ADD TO"); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.4 }
        Repeater {
            model: sheet.writable
            delegate: Rectangle {
                id: choice
                required property var modelData
                readonly property bool on: modelData.id === sheet.book
                width: parent.width; height: 40
                radius: Look.ir
                color: on ? Look.accentSoft : (cm.containsMouse ? Theme.c.hover : Look.card)
                border.width: on ? 2 : 1; border.color: on ? Look.accent : Look.cardBorder
                Rectangle {
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    width: 14; height: 14; radius: 7
                    color: choice.on ? Look.accentFill : (Look.mono ? Look.paper : Theme.c.fieldBg)
                    border.width: choice.on ? 0 : 1.5; border.color: Look.cardBorder
                    Rectangle { visible: choice.on; anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: Look.mono ? Look.paper : "#FFFFFF" }
                }
                Rectangle { x: 34; anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: Look.square ? 0 : 4; color: Look.mono ? Look.ink : choice.modelData.color }
                Column {
                    x: 50; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 60
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: choice.modelData.group === "local" ? qsTr("On this computer only") : choice.modelData.name + " · " + (choice.modelData.groupWords || "").split(" · ").pop()
                        color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                    Text { width: parent.width; elide: Text.ElideRight; text: sheet.bookSub(choice.modelData); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5) }
                }
                MouseArea { id: cm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sheet.book = choice.modelData.id }
                Accessible.role: Accessible.RadioButton
                Accessible.name: choice.modelData.name
                Accessible.checked: choice.on
            }
        }
        Item { width: 1; height: 4 }
        Rectangle {
            width: parent.width; height: readsCol.implicitHeight + 20
            radius: Look.ir
            color: Look.card; border.width: 1; border.color: Look.cardBorder
            Column {
                id: readsCol
                x: 12; y: 10; width: parent.width - 24; spacing: 4
                Text { text: qsTr("Reads"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
                    text: qsTr("vCard 2.1, 3.0 and 4.0 from phones, Google, iCloud and Outlook; CSV from Google and Outlook, with their columns matched for you. Pictures inside the file come along; nothing is fetched from the web.")
                    color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
        Rectangle {
            width: parent.width; height: expCol.implicitHeight + 20
            radius: Look.ir
            color: Look.card; border.width: 1; border.color: Look.cardBorder
            Column {
                id: expCol
                x: 12; y: 10; width: parent.width - 24; spacing: 4
                Text { text: qsTr("Export"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
                    text: qsTr("The arrow above the list makes one .vcf of everyone or a group: vCard 4.0, or 3.0 for older phones, with or without pictures; or CSV.")
                    color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
    }
    Row {
        anchors.right: parent.right; anchors.bottom: parent.bottom
        spacing: 8
        IconBtn { text: qsTr("Cancel"); onClicked: sheet.close() }
        IconBtn {
            primary: true
            enabled: !sheet.busy && (sheet.preview.fresh || 0) + (sheet.preview.fill || 0) > 0
            text: (sheet.preview.fresh || 0) > 0 ? Look.plural(sheet.preview.fresh, qsTr("Add 1 person"), qsTr("Add %1 people"))
                                                 : ((sheet.preview.fill || 0) > 0 ? qsTr("Fill in %1").arg(sheet.preview.fill) : qsTr("Add"))
            onClicked: sheet.add()
        }
    }
}
