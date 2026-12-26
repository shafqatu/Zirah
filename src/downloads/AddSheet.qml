import QtQuick
import Zirah.Ui
import Zirah.Downloads

// Add downloads: paste or drop links, one per line. Each is checked first
// (its size, whether it can come in pieces, a checksum next to it); then
// where they go and when they start.
Sheet {
    id: sheet
    title: qsTr("Add downloads")
    sheetWidth: 720
    property ContextMenu menu: null
    property string folder: ""
    property bool now: true
    readonly property var c: Theme.c
    readonly property var rows: Downloads.checked
    readonly property int ready: rows.filter(r => r.state === "ok").length
    property var toneColor: function (t) { return Theme.c.text }

    function setLinks(text) {
        links.text = text
        Downloads.check(text)
    }
    function reset() {
        links.text = ""
        Downloads.clearChecked()
        folder = Downloads.settings.folderPath
        now = true
    }
    function add() {
        if (ready === 0) return
        const n = Downloads.addChecked(folder, now || !Downloads.settings.schedule)
        if (n > 0) dismissed()
    }

    Text {
        width: parent.width
        wrapMode: Text.WordWrap
        text: qsTr("Paste or drop links, one per line. Each one is checked before it starts.")
        color: sheet.c.muted
        font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5)
    }
    Text { text: qsTr("Links"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
    Rectangle {
        width: parent.width
        height: Math.max(84, Math.min(170, links.contentHeight + 18))
        radius: sheet.c.fieldRadius
        color: sheet.c.fieldBg
        border.width: 1
        border.color: links.activeFocus ? sheet.c.accent : sheet.c.fieldBorder
        Flickable {
            id: linksFlick
            anchors.fill: parent; anchors.margins: 8
            contentHeight: links.contentHeight
            clip: true
            TextEdit {
                id: links
                width: linksFlick.width
                wrapMode: TextEdit.WrapAnywhere
                color: sheet.c.fieldText
                selectByMouse: true
                font.family: sheet.t.monoFont; font.pixelSize: Theme.fs(12)
                Accessible.role: Accessible.EditableText
                Accessible.name: qsTr("Links")
                onTextChanged: checkTimer.restart()
                Keys.onPressed: (ev) => { if ((ev.modifiers & Qt.ControlModifier) && ev.key === Qt.Key_Return) { sheet.add(); ev.accepted = true } }
            }
        }
        Text {
            visible: links.text === ""
            x: 9; y: 8
            text: "https://downloads.example.com/file.iso"
            color: sheet.c.muted
            font.family: sheet.t.monoFont; font.pixelSize: Theme.fs(12)
        }
        DropArea {
            anchors.fill: parent
            onDropped: (drop) => {
                const text = drop.hasUrls ? drop.urls.map(u => u.toString()).join("\n") : drop.text
                links.text = (links.text.trim() ? links.text.trim() + "\n" : "") + text
            }
        }
    }
    Timer { id: checkTimer; interval: 700; onTriggered: Downloads.check(links.text) }

    // What each link turned out to be
    Rectangle {
        visible: sheet.rows.length > 0
        width: parent.width
        height: table.implicitHeight
        radius: sheet.c.itemRadius
        color: "transparent"
        border.width: 1
        border.color: sheet.c.divider
        Column {
            id: table
            width: parent.width
            Row {
                x: 12; height: 28; spacing: 10
                Repeater {
                    model: [[qsTr("File"), 0.32], [qsTr("Size"), 0.14], [qsTr("How it comes"), 0.26], [qsTr("Checksum"), 0.24]]
                    Text {
                        required property var modelData
                        width: (table.width - 54) * modelData[1]
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData[0]
                        color: sheet.c.muted
                        font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
            }
            Repeater {
                model: sheet.rows
                delegate: Column {
                    id: line
                    required property var modelData
                    required property int index
                    readonly property var r: modelData
                    property bool editing: false
                    width: table.width
                    Rectangle { width: parent.width; height: 1; color: sheet.c.divider }
                    Row {
                        x: 12; height: 32; spacing: 10
                        Text {
                            width: (table.width - 54) * 0.32
                            anchors.verticalCenter: parent.verticalCenter
                            elide: Text.ElideMiddle
                            text: line.r.state === "checking" ? line.r.url : (line.r.name || line.r.url)
                            color: sheet.c.text
                            font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                        }
                        Text {
                            width: (table.width - 54) * 0.14
                            anchors.verticalCenter: parent.verticalCenter
                            text: line.r.state === "ok" ? line.r.sizeText : ""
                            color: sheet.c.muted
                            font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                        }
                        Row {
                            width: (table.width - 54) * 0.26
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            readonly property string how: line.r.state === "checking" ? "checking" : (line.r.state !== "ok" ? "bad" : (line.r.ranges ? "pieces" : (line.r.small ? "small" : "one")))
                            Glyph {
                                visible: parent.how !== "checking"
                                anchors.verticalCenter: parent.verticalCenter
                                size: 14; lineWidth: 2.2
                                name: parent.how === "pieces" ? "lines" : (parent.how === "bad" || parent.how === "one" ? "warn" : "one")
                                color: howText.color
                            }
                            Text {
                                id: howText
                                width: parent.width - 20
                                elide: Text.ElideRight
                                anchors.verticalCenter: parent.verticalCenter
                                text: parent.how === "checking" ? qsTr("Checking…")
                                    : parent.how === "bad" ? (line.r.error || qsTr("Didn’t answer"))
                                    : parent.how === "pieces" ? qsTr("%1 pieces at once").arg(line.r.connections)
                                    : parent.how === "small" ? qsTr("One piece: small file")
                                    : qsTr("One piece: can’t resume")
                                color: parent.how === "pieces" ? sheet.toneColor("accent") : (parent.how === "bad" ? sheet.toneColor("bad") : (parent.how === "one" ? sheet.toneColor("warn") : sheet.c.muted))
                                font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                            }
                        }
                        Text {
                            visible: !line.editing
                            width: (table.width - 54) * 0.24
                            anchors.verticalCenter: parent.verticalCenter
                            elide: Text.ElideRight
                            text: line.r.checksumFound ? qsTr("Found next to it") : (line.r.checksum ? qsTr("You gave one") : (line.r.state === "ok" ? qsTr("Add a checksum…") : ""))
                            color: line.r.checksumFound || line.r.checksum ? sheet.toneColor("ok") : sheet.toneColor("accent")
                            font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                            font.underline: !line.r.checksumFound && !line.r.checksum
                            Accessible.role: Accessible.Button
                            Accessible.name: text
                            MouseArea {
                                anchors.fill: parent
                                enabled: line.r.state === "ok" && !line.r.checksumFound
                                cursorShape: Qt.PointingHandCursor
                                onClicked: line.editing = true
                            }
                        }
                    }
                    Row {
                        visible: line.editing
                        x: 12; spacing: 6
                        bottomPadding: 8
                        Field {
                            id: sumField
                            width: table.width - 110
                            mono: true
                            placeholder: qsTr("SHA-256 or SHA-512 for %1").arg(line.r.name || "")
                            name: qsTr("Checksum")
                            onAccepted: okButton.clicked()
                        }
                        PushButton { id: okButton; text: qsTr("OK"); onClicked: { Downloads.setLinkChecksum(line.index, sumField.text); line.editing = false } }
                    }
                }
            }
        }
    }

    Row {
        width: parent.width
        spacing: 16
        Column {
            spacing: 6
            width: (parent.width - 16) / 2
            Text { text: qsTr("Save to"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Dropdown {
                width: parent.width
                menu: sheet.menu
                options: Downloads.folderChoices().map(f => ({ value: f.path, label: f.label }))
                current: sheet.folder
                onPicked: (v) => sheet.folder = v
            }
        }
        Column {
            spacing: 6
            width: (parent.width - 16) / 2
            visible: Downloads.settings.schedule
            Text { text: qsTr("Start"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Segmented {
                options: [{ value: true, label: qsTr("Now") }, { value: false, label: qsTr("In set hours") }]
                current: sheet.now
                onPicked: (v) => sheet.now = v
            }
        }
    }
    Text {
        visible: sheet.rows.some(r => r.state === "ok" && !r.ranges && !r.small)
        width: parent.width
        wrapMode: Text.WordWrap
        text: qsTr("Some of these come from a site that sends files only in one piece. They download fine, but if one is stopped (by a restart, say) it starts over.")
        color: sheet.c.muted
        font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
    }
    Item {
        width: parent.width; height: 34
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: Downloads.checking ? qsTr("Checking links…") : (sheet.rows.length ? (sheet.ready === 1 ? qsTr("1 file ready") : qsTr("%1 files ready").arg(sheet.ready)) : "")
            color: sheet.c.muted
            font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton {
                id: cancelButton
                text: qsTr("Cancel"); onClicked: sheet.dismissed()
                HoverHandler { id: cancelButtonHover }
                HoverTip { target: cancelButton; hovered: cancelButtonHover.hovered; text: qsTr("Cancel") + " (Esc)" }
            }
            PushButton {
                id: downloadButton
                text: sheet.ready === 1 ? qsTr("Download 1 file") : qsTr("Download %1 files").arg(sheet.ready)
                primary: true
                enabled: sheet.ready > 0
                onClicked: sheet.add()
                HoverHandler { id: downloadHover }
                HoverTip { target: downloadButton; hovered: downloadHover.hovered && sheet.ready > 0; command: "addChecked" }
            }
        }
    }
    function focusLinks() { links.forceActiveFocus() }
    // Edit › Paste Links (Ctrl+V outside a field): what's copied goes in as the links
    function pasteLinks() { focusLinks(); links.paste() }
}
