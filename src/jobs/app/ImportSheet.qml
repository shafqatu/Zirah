import QtQuick
import Zirah.Ui
import Zirah.Jobs

// Importing a crontab, as on the board: paste one (or open a file), and every
// line says what it becomes in plain words, or why it can't work here and
// what to do instead. The ticked lines become ordinary jobs.
Item {
    id: sheet
    visible: false
    property string text: ""
    property var rows: []
    property string where: "zirah"
    property string target: ""
    readonly property var t: Theme.t
    readonly property int picked: rows.filter(r => r.checked).length
    function open(withText) {
        text = withText || ""
        rows = Jobs.importText(text)
        visible = true
        Jobs.refreshBoxes()
        paste.forceActiveFocus()
    }
    function close() { visible = false }
    function toggle(i) {
        const r = rows.slice()
        if (!r[i].command) return
        r[i] = Object.assign({}, r[i], { checked: !r[i].checked })
        rows = r
    }
    Connections {
        target: Jobs
        function onFileChosen(purpose, path) { if (purpose === "crontab" && sheet.visible) { sheet.text = Jobs.readFile(path); sheet.rows = Jobs.importText(sheet.text) } }
    }

    Rectangle { anchors.fill: parent; color: Look.mono ? Qt.rgba(1, 1, 1, 0.6) : (Look.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32)); MouseArea { anchors.fill: parent } }
    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(840, parent.width - 60)
        height: Math.min(parent.height - 60, body.height + 36)
        Column {
            id: body
            x: 20; y: 18; width: parent.width - 40
            spacing: 10
            Row {
                width: parent.width; spacing: 12
                Rectangle {
                    width: 40; height: 40; radius: Look.ir
                    readonly property var ic: Look.jobIcon("#EA580C")
                    color: ic.bg; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                    PathIcon { anchors.centerIn: parent; path: Look.icons.imp; size: 20; lineWidth: 2; color: parent.ic.ink }
                }
                Column {
                    width: parent.width - 52 - fileBtn.width - 12
                    anchors.verticalCenter: parent.verticalCenter
                    Text { text: qsTr("Import a crontab"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Paste it below, or open the file. Each job line becomes a job you can change later."); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                }
                IconBtn { id: fileBtn; anchors.verticalCenter: parent.verticalCenter; icon: "folder"; text: qsTr("From a file…"); onClicked: Jobs.chooseFile("crontab", qsTr("A crontab to import")) }
            }
            // The pasted text
            Rectangle {
                width: parent.width; height: 96
                radius: Look.ir; color: Look.code; border.width: 1; border.color: paste.activeFocus ? Look.accentFill : Look.cardBorder
                Flickable {
                    id: pasteFlick
                    anchors.fill: parent; anchors.margins: 8
                    contentHeight: paste.height; clip: true
                    TextEdit {
                        id: paste
                        width: pasteFlick.width
                        text: sheet.text
                        wrapMode: TextEdit.NoWrap
                        color: Theme.c.text; selectionColor: Look.accentFill; selectedTextColor: "#FFFFFF"
                        font.family: sheet.t.monoFont || "monospace"; font.pixelSize: Theme.fs(12)
                        onTextChanged: if (text !== sheet.text) { sheet.text = text; sheet.rows = Jobs.importText(text) }
                    }
                }
                Text { visible: paste.text === ""; x: 9; y: 8; text: "*/10 * * * * ~/bin/check-site.sh"; color: Theme.c.muted; font.family: sheet.t.monoFont || "monospace"; font.pixelSize: Theme.fs(12) }
            }
            // What each line becomes
            Rectangle {
                visible: sheet.rows.length > 0
                width: parent.width
                height: Math.min(rowsCol.height, 330)
                radius: Look.ir; color: "transparent"; border.width: 1; border.color: Look.cardBorder
                clip: true
                Flickable {
                    id: rowsFlick
                    anchors.fill: parent
                    contentHeight: rowsCol.height
                    boundsBehavior: Flickable.StopAtBounds
                    Column {
                        id: rowsCol
                        width: rowsFlick.width
                        Rectangle {
                            width: parent.width; height: 28
                            color: Look.dark ? Qt.rgba(1, 1, 1, 0.04) : Look.rgba("#0F172A", 0.035)
                            Text { x: 40; anchors.verticalCenter: parent.verticalCenter; text: qsTr("THE LINE"); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                            Text { x: 40 + 318 + 28; anchors.verticalCenter: parent.verticalCenter; text: qsTr("BECOMES"); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                        }
                        Repeater {
                            model: sheet.rows
                            delegate: Rectangle {
                                id: line
                                required property var modelData
                                required property int index
                                readonly property var tone: Look.tone(modelData.status === "ok" ? "ok" : modelData.status === "bad" ? "bad" : modelData.status === "warn" ? "warn" : "none")
                                width: rowsCol.width; height: Math.max(46, becomes.height + 14)
                                color: modelData.status === "bad" ? Look.tone("bad").soft : "transparent"
                                Rectangle { width: parent.width; height: 1; color: Look.line }
                                Rectangle {
                                    x: 12; anchors.verticalCenter: parent.verticalCenter
                                    width: 16; height: 16; radius: Look.square ? 0 : 3
                                    visible: !!line.modelData.command
                                    color: line.modelData.checked ? (Look.mono ? Look.ink : Look.accentFill) : "transparent"
                                    border.width: line.modelData.checked ? 0 : 1.5; border.color: Look.mono ? Look.ink : Theme.c.muted
                                    PathIcon { visible: line.modelData.checked; anchors.centerIn: parent; path: Look.icons.check; size: 11; lineWidth: 3.4; color: "#FFFFFF" }
                                    MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: sheet.toggle(line.index) }
                                    Accessible.role: Accessible.CheckBox; Accessible.name: line.modelData.line; Accessible.checked: line.modelData.checked
                                }
                                Text {
                                    x: 40; width: 318; anchors.verticalCenter: parent.verticalCenter
                                    elide: Text.ElideRight; text: line.modelData.line
                                    color: line.modelData.command ? Theme.c.text : Theme.c.muted; font.family: sheet.t.monoFont || "monospace"; font.pixelSize: Theme.fs(11.5)
                                }
                                PathIcon { x: 40 + 318 + 4; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.arrow; size: 16; lineWidth: 2; color: Theme.c.muted }
                                Column {
                                    id: becomes
                                    x: 40 + 318 + 28; anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - x - 14 - (fixBtn.visible ? fixBtn.width + 10 : 0)
                                    spacing: 1
                                    Text { width: parent.width; elide: Text.ElideRight; text: line.modelData.words; color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                    Row {
                                        width: parent.width; spacing: 5
                                        PathIcon {
                                            anchors.verticalCenter: parent.verticalCenter
                                            path: Look.icons[line.modelData.status === "ok" ? "check" : line.modelData.status === "bad" ? "cross" : line.modelData.status === "warn" ? "warn" : "info"]
                                            size: 12; lineWidth: 2.4; color: line.tone.ink
                                        }
                                        Text { width: parent.width - 17; wrapMode: Text.Wrap; text: line.modelData.note; color: line.modelData.status === "info" ? Theme.c.muted : line.tone.ink; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                                    }
                                }
                                IconBtn {
                                    id: fixBtn
                                    visible: (line.modelData.fix || "") !== ""
                                    anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                                    height: 26; fontSize: 12
                                    text: line.modelData.fix || ""
                                    onClicked: win.toast(qsTr("Import it, then choose the script in the job’s Edit."))
                                }
                            }
                        }
                    }
                }
            }
            Item {
                width: parent.width; height: 30
                Row {
                    anchors.verticalCenter: parent.verticalCenter; spacing: 8
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Run them in"); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                    Dropdown {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 190
                        options: [{ label: qsTr("Your account"), value: "zirah:" }].concat((Jobs.boxes || []).filter(b => b.kind === "box").map(b => ({ label: b.label, value: "box:" + b.name })))
                        current: sheet.where + ":" + sheet.target
                        menu: win.menu
                        onPicked: (v) => { sheet.where = v.split(":")[0]; sheet.target = v.split(":")[1] || "" }
                    }
                }
                Row {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; spacing: 8
                    IconBtn { text: qsTr("Cancel"); onClicked: sheet.close() }
                    IconBtn {
                        primary: true; icon: "imp"
                        enabled: sheet.picked > 0
                        text: sheet.picked ? (sheet.picked === 1 ? qsTr("Import 1 job") : qsTr("Import %1 jobs").arg(sheet.picked)) : qsTr("Import")
                        onClicked: { Jobs.importApply(sheet.rows, sheet.where, sheet.target); sheet.close() }
                    }
                }
            }
        }
    }
    Keys.onEscapePressed: close()
}
