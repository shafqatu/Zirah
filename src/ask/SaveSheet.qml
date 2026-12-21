import QtQuick
import Zirah.Ui

// Save… an answer, a side sheet's writing or a whole chat: its name, which
// folder (Documents, the Desktop, Downloads) and Markdown or plain text.
Item {
    id: sheet
    anchors.fill: parent
    visible: false
    z: 125
    property var host: null
    property string text: ""
    property string format: "md"
    property string folder: ""
    readonly property var folders: visible ? Ask.saveFolders() : []

    function open(title, words, fmt) {
        text = words
        format = fmt || "md"
        name.text = Ask.fileName(title)
        if (folder === "" || !folders.some(f => f.path === folder)) folder = folders.length ? folders[0].path : ""
        visible = true
        name.input.forceActiveFocus()
        name.input.selectAll()
    }
    function close() { visible = false }
    function save() {
        // Plain text: the Markdown marks taken out
        const words = format === "txt" ? text.replace(/^#{1,6}\s+/gm, "").replace(/\*\*([^*]+)\*\*/g, "$1").replace(/`([^`]+)`/g, "$1") : text
        const path = Ask.writeText(folder, name.text.trim().replace(/\.(md|txt|markdown)$/i, "") + "." + format, words)
        if (path === "") { host.toast(qsTr("It couldn’t be saved there.")); return }
        close()
        host.toastWith(qsTr("Saved as %1.").arg(path.replace(/^.*\//, "")), qsTr("Show in Files"), () => Ask.showInFiles(path))
    }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, Look.dark ? 0.45 : 0.25) }
    MouseArea { anchors.fill: parent; onClicked: sheet.close(); onWheel: (w) => w.accepted = true }
    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 460)
        height: col.implicitHeight + 40
        radius: Look.popR
        color: Look.pop
        border.width: 1; border.color: Look.popBorder
        Keys.onEscapePressed: sheet.close()
        MouseArea { anchors.fill: parent }
        Column {
            id: col
            x: 20; y: 20
            width: parent.width - 40
            spacing: 12
            Text { text: qsTr("Save"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
            Field { id: name; objectName: "saveName"; width: parent.width; name: qsTr("File name"); placeholder: qsTr("File name"); onAccepted: sheet.save() }
            Text { text: qsTr("Folder"); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            Segmented {
                objectName: "saveFolder"
                options: sheet.folders.map(f => ({ label: f.label, value: f.path }))
                current: sheet.folder
                onPicked: (v) => sheet.folder = v
            }
            Text { text: qsTr("As"); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            Segmented {
                objectName: "saveFormat"
                options: [{ label: qsTr("Markdown (.md)"), value: "md" }, { label: qsTr("Plain text (.txt)"), value: "txt" }]
                current: sheet.format
                onPicked: (v) => sheet.format = v
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                topPadding: 4
                PushButton { text: qsTr("Cancel"); onClicked: sheet.close() }
                PushButton { objectName: "saveNow"; primary: true; text: qsTr("Save"); enabled: name.text.trim() !== "" && sheet.folder !== ""; onClicked: sheet.save() }
            }
        }
    }
}
