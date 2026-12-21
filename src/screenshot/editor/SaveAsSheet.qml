import QtQuick
import Zirah.Ui

// Save a Copy As: a name, a place and a format. Saving over a file that's
// already there needs a second press, with the warning in between.
Item {
    id: sheet
    required property var editor
    anchors.fill: parent
    visible: false
    z: 100
    signal closed()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    property string folder: ""
    property string format: "png"
    property bool replaceArmed: false
    property string problem: ""
    readonly property string path: EditorFiles.join(folder, EditorFiles.cleanName(name.text) + "." + format)

    function start() {
        const source = editor.source
        const suffix = EditorFiles.suffix(source)
        format = suffix === "jpg" || suffix === "jpeg" ? "jpg" : (suffix === "webp" ? "webp" : "png")
        folder = EditorFiles.folderOf(source)
        name.text = EditorFiles.baseName(EditorFiles.editedPathFor(source))
        replaceArmed = false
        problem = ""
        visible = true
        name.input.forceActiveFocus()
        name.input.selectAll()
    }
    function close() { visible = false; closed() }
    function accept() {
        if (!EditorFiles.canWriteIn(folder)) { problem = qsTr("Zirah can't save in this folder."); return }
        if (EditorFiles.exists(path) && !replaceArmed) {
            replaceArmed = true
            problem = qsTr("“%1” is already there. Save again to replace it.").arg(EditorFiles.fileName(path))
            return
        }
        if (editor.saveTo(path, null)) close()
    }
    onPathChanged: { replaceArmed = false; problem = "" }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: 440
        height: col.implicitHeight + 40
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Save a Copy")
        Keys.onEscapePressed: sheet.close()

        Column {
            id: col
            x: 20; y: 20
            width: parent.width - 40
            spacing: 12
            Text {
                text: qsTr("Save a Copy")
                color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
            }
            Grid {
                columns: 2
                columnSpacing: 12
                rowSpacing: 10
                verticalItemAlignment: Grid.AlignVCenter
                Text { text: qsTr("Name"); color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(13) }
                Field {
                    id: name
                    width: col.width - 80
                    name: qsTr("Name")
                    Keys.onReturnPressed: sheet.accept()
                    Keys.onEscapePressed: sheet.close()
                    onAccepted: sheet.accept()
                }
                Text { text: qsTr("Folder"); color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(13) }
                Dropdown {
                    width: col.width - 80
                    menu: sheet.editor.contextMenu
                    current: sheet.folder
                    options: EditorFiles.places(sheet.editor.source).map((p) => ({ value: p.path, label: p.label + "  ·  " + EditorFiles.displayPath(p.path) }))
                    onPicked: (value) => sheet.folder = value
                }
                Text { text: qsTr("Format"); color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(13) }
                Segmented {
                    options: [{ label: "PNG", value: "png" }, { label: "JPEG", value: "jpg" }, { label: "WebP", value: "webp" }]
                    current: sheet.format
                    onPicked: (value) => sheet.format = value
                }
            }
            Text {
                width: parent.width
                visible: sheet.problem !== ""
                wrapMode: Text.Wrap
                text: sheet.problem
                color: sheet.c.warn
                font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Item {
                width: parent.width; height: buttons.height
                Row {
                    id: buttons
                    anchors.right: parent.right
                    spacing: 8
                    FButton { text: qsTr("Cancel"); onClicked: sheet.close() }
                    FButton { text: sheet.replaceArmed ? qsTr("Replace") : qsTr("Save"); primary: true; onClicked: sheet.accept() }
                }
            }
        }
    }
}
