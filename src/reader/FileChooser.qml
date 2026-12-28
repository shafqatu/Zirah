import QtQuick
import Zirah.Ui
import Zirah.Reader
import "Icons.js" as Icons

// Open, Save As and “choose files”, drawn by Zirah Reader itself in the theme:
// places on the left, the folder's contents, and a name field for saving.
// Several files can be chosen with Ctrl and Shift.
Item {
    id: dialog
    anchors.fill: parent
    visible: false
    z: 106
    property string mode: "open"           // open, save, pick
    property string title: ""
    property string action: ""
    property bool multiple: false
    property var onDone: null               // function(paths) or function(path) for save
    property string problem: ""
    property var chosen: []                 // rows
    property int anchorRow: -1
    signal closed()
    readonly property var t: Theme.t
    readonly property bool saving: mode === "save"

    FileModel { id: dir }

    // options: { title, action, filter, multiple, name }
    function openIn(newMode, folder, options, done) {
        const o = options || {}
        mode = newMode
        title = o.title || (newMode === "save" ? qsTr("Save As") : qsTr("Open"))
        action = o.action || (newMode === "save" ? qsTr("Save") : qsTr("Open"))
        multiple = o.multiple !== undefined ? o.multiple : newMode !== "save"
        dir.filter = newMode === "save" ? "save" : (o.filter || "documents")
        onDone = done
        problem = ""
        dir.path = folder
        chosen = []
        anchorRow = -1
        list.currentIndex = -1
        nameField.text = o.name || ""
        visible = true
        if (saving) Qt.callLater(() => {
            nameField.forceActiveFocus()
            const dot = nameField.text.lastIndexOf(".")
            nameField.select(0, dot > 0 ? dot : nameField.text.length)
        })
        else Qt.callLater(() => list.forceActiveFocus())
    }
    function close() { if (visible) { visible = false; onDone = null; closed() } }
    function finish(result) {
        const f = onDone
        PdfApp.lastFolder = dir.path
        close()
        if (f) f(result)
    }
    function choose(row, modifiers) {
        if (row < 0) return
        list.currentIndex = row
        if (multiple && (modifiers & Qt.ControlModifier)) {
            const c = chosen.slice()
            const at = c.indexOf(row)
            if (at >= 0) c.splice(at, 1); else c.push(row)
            chosen = c
            anchorRow = row
        } else if (multiple && (modifiers & Qt.ShiftModifier) && anchorRow >= 0) {
            const c = []
            for (let i = Math.min(anchorRow, row); i <= Math.max(anchorRow, row); ++i) if (!dir.isDirAt(i)) c.push(i)
            chosen = c
        } else {
            chosen = [row]
            anchorRow = row
        }
        if (saving && !dir.isDirAt(row)) nameField.text = dir.nameAt(row)
    }
    function activate(row) {
        if (row < 0) return
        if (dir.isDirAt(row)) { dir.path = dir.pathAt(row); list.currentIndex = -1; chosen = []; return }
        if (saving) { nameField.text = dir.nameAt(row); accept(); return }
        if (!dir.openableAt(row)) return
        finish([dir.pathAt(row)])
    }
    function accept() {
        // A folder as the answer (the library's Add a folder…): the one chosen, or the one shown
        if (dir.filter === "folders") { finish([chosen.length === 1 && dir.isDirAt(chosen[0]) ? dir.pathAt(chosen[0]) : dir.path]); return }
        if (!saving) {
            const files = chosen.filter((r) => !dir.isDirAt(r) && dir.openableAt(r)).sort((a, b) => a - b).map((r) => dir.pathAt(r))
            if (files.length === 0 && chosen.length === 1 && dir.isDirAt(chosen[0])) { activate(chosen[0]); return }
            if (files.length > 0) finish(files)
            return
        }
        const name = nameField.text.trim()
        const row = dir.indexOfName(name)
        if (row >= 0 && dir.isDirAt(row)) { activate(row); nameField.text = ""; return }
        problem = dir.checkName(name)
        if (problem) return
        if (dir.exists(name)) {
            replace.ask(qsTr("Replace “%1”?").arg(name), qsTr("A file with that name is already in “%1”. Saving replaces what's in it.").arg(dir.title),
                        qsTr("Replace"), () => finish(dir.join(name)))
            return
        }
        finish(dir.join(name))
    }

    Rectangle { anchors.fill: parent; color: dialog.t.ovBg }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: dialog.close() }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(680, dialog.width - 32)
        height: Math.min(470, dialog.height - 32)
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        Keys.onEscapePressed: dialog.close()
        MouseArea { anchors.fill: parent }

        Text {
            id: header
            x: 18; y: 14
            text: dialog.title
            color: dialog.t.text; font.family: dialog.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        }
        Segmented {
            visible: dialog.mode === "open"
            anchors.right: parent.right; anchors.rightMargin: 14
            y: 10
            itemHeight: 22
            options: [{ label: qsTr("Books, PDF, Markdown, pictures"), value: "documents" }, { label: qsTr("All files"), value: "all" }]
            current: dir.filter
            onPicked: (v) => { dir.filter = v; dialog.chosen = [] }
        }

        Column {
            id: places
            x: 10; y: 48
            width: 140
            spacing: 2
            Repeater {
                model: dir.places
                delegate: Rectangle {
                    id: place
                    required property var modelData
                    readonly property bool here: dir.path === modelData.path
                    width: places.width; height: 28
                    radius: dialog.t.appRadius > 0 ? 5 : 0
                    color: here ? dialog.t.cSelBg : (pm.containsMouse ? dialog.t.hover : "transparent")
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.name
                    Text {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 16; elide: Text.ElideRight
                        text: place.modelData.name
                        color: place.here ? dialog.t.cSelText : dialog.t.text
                        font.family: dialog.t.font; font.pixelSize: Theme.fs(13)
                    }
                    MouseArea { id: pm; anchors.fill: parent; hoverEnabled: true; onClicked: { dir.path = place.modelData.path; dialog.chosen = [] } }
                }
            }
        }

        Item {
            id: crumbs
            anchors.left: places.right; anchors.leftMargin: 12
            anchors.right: parent.right; anchors.rightMargin: 14
            y: 46; height: 30
            Rectangle {
                id: upButton
                width: 28; height: 28
                radius: dialog.t.appRadius > 0 ? 5 : 0
                color: um.containsMouse && dir.canGoUp ? dialog.t.hover : "transparent"
                opacity: dir.canGoUp ? 1 : 0.4
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Up")
                PathIcon { anchors.centerIn: parent; size: 16; lineWidth: Icons.stroke(size); path: Icons.up; color: dialog.t.text }
                MouseArea { id: um; anchors.fill: parent; hoverEnabled: true; enabled: dir.canGoUp; onClicked: { dir.up(); dialog.chosen = [] } }
                HoverTip { target: upButton; hovered: um.containsMouse; text: qsTr("Up") + " (Backspace)" }
            }
            Text {
                anchors.left: upButton.right; anchors.leftMargin: 8; anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideMiddle
                text: PdfApp.displayPath(dir.path)
                color: dialog.t.muted; font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
            }
        }

        Rectangle {
            id: listBox
            anchors.left: crumbs.left; anchors.right: crumbs.right
            anchors.top: crumbs.bottom; anchors.topMargin: 6
            anchors.bottom: footer.top; anchors.bottomMargin: 10
            color: dialog.t.cBg
            radius: dialog.t.appRadius > 0 ? 6 : 0
            border.width: 1; border.color: dialog.t.divider
            clip: true

            ListView {
                id: list
                anchors.fill: parent; anchors.margins: 4
                model: dir
                currentIndex: -1
                boundsBehavior: Flickable.StopAtBounds
                keyNavigationEnabled: true
                Accessible.role: Accessible.List
                Accessible.name: dir.title
                Keys.onReturnPressed: dialog.chosen.length > 1 ? dialog.accept() : dialog.activate(currentIndex)
                Keys.onEnterPressed: dialog.chosen.length > 1 ? dialog.accept() : dialog.activate(currentIndex)
                Keys.onEscapePressed: dialog.close()
                Keys.onUpPressed: if (currentIndex > 0) dialog.choose(currentIndex - 1, 0)
                Keys.onDownPressed: if (currentIndex < count - 1) dialog.choose(currentIndex + 1, 0)
                Keys.onPressed: (e) => {
                    if (e.key === Qt.Key_Backspace) { dir.up(); dialog.chosen = []; e.accepted = true }
                    else if (e.key === Qt.Key_H && (e.modifiers & Qt.ControlModifier)) { dir.showHidden = !dir.showHidden; e.accepted = true }
                }
                delegate: Rectangle {
                    id: row
                    required property int index
                    required property string name
                    required property bool isDir
                    required property bool openable
                    required property string sub
                    required property string kind
                    readonly property bool current: dialog.chosen.indexOf(index) >= 0
                    readonly property bool dim: !isDir && !openable && !dialog.saving
                    width: list.width; height: 30
                    radius: dialog.t.appRadius > 0 ? 5 : 0
                    color: current ? dialog.t.cSelBg : (rm.containsMouse ? dialog.t.cHover : "transparent")
                    Accessible.role: Accessible.ListItem
                    Accessible.name: name
                    Accessible.selected: current
                    PathIcon {
                        x: 8; anchors.verticalCenter: parent.verticalCenter
                        size: 16; lineWidth: Icons.stroke(size)
                        path: row.isDir ? Icons.folder : (row.kind === "markdown" ? Icons.markdown : (row.kind === "image" ? Icons.picture : row.kind === "book" ? Icons.book : Icons.doc))
                        color: row.current ? dialog.t.cSelText : (row.isDir ? dialog.t.folderC1 : dialog.t.cMuted)
                        opacity: row.dim ? 0.5 : 1
                    }
                    Text {
                        x: 32; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 130; elide: Text.ElideMiddle
                        text: row.name
                        color: row.current ? dialog.t.cSelText : dialog.t.cText
                        opacity: row.dim ? 0.5 : 1
                        font.family: dialog.t.font; font.pixelSize: Theme.fs(13)
                    }
                    Text {
                        anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                        text: row.sub
                        color: row.current ? dialog.t.cSelText : dialog.t.cMuted
                        opacity: row.dim ? 0.5 : 0.85
                        font.family: dialog.t.font; font.pixelSize: Theme.fs(11)
                    }
                    MouseArea {
                        id: rm
                        anchors.fill: parent; hoverEnabled: true
                        onClicked: (e) => { dialog.choose(row.index, e.modifiers); list.forceActiveFocus() }
                        onDoubleClicked: dialog.activate(row.index)
                    }
                }
            }
            ScrollBar { flickable: list; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 2 }
            Text {
                anchors.centerIn: parent
                visible: dir.count === 0
                width: parent.width - 40
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: dir.error || qsTr("Nothing here Zirah Reader can open.")
                color: dialog.t.cMuted; font.family: dialog.t.font; font.pixelSize: Theme.fs(13)
            }
        }

        Item {
            id: footer
            anchors.left: places.left; anchors.right: crumbs.right
            anchors.bottom: parent.bottom; anchors.bottomMargin: 14
            height: dialog.saving ? 74 : 32

            Text {
                visible: dialog.saving
                y: 7
                text: qsTr("Name")
                color: dialog.t.text; font.family: dialog.t.font; font.pixelSize: Theme.fs(13)
            }
            Rectangle {
                visible: dialog.saving
                x: 60; width: parent.width - 60; height: 30
                radius: dialog.t.appRadius > 0 ? 5 : 0
                color: dialog.t.fieldBg
                border.width: 1; border.color: nameField.activeFocus ? dialog.t.accent : dialog.t.fieldBorder
                TextInput {
                    id: nameField
                    x: 8; width: parent.width - 16; height: parent.height
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    color: dialog.t.fieldText; selectionColor: dialog.t.accent; selectedTextColor: dialog.t.onAccent
                    font.family: dialog.t.font; font.pixelSize: Theme.fs(13)
                    Accessible.name: qsTr("File name")
                    onTextChanged: dialog.problem = ""
                    Keys.onReturnPressed: dialog.accept()
                    Keys.onEnterPressed: dialog.accept()
                    Keys.onEscapePressed: dialog.close()
                    Keys.onDownPressed: list.forceActiveFocus()
                }
            }
            Text {
                anchors.left: parent.left
                anchors.right: buttons.left; anchors.rightMargin: 12
                anchors.verticalCenter: buttons.verticalCenter
                elide: Text.ElideRight
                text: dialog.problem !== "" ? dialog.problem
                    : (dialog.multiple && !dialog.saving ? (dialog.chosen.length > 1 ? qsTr("%1 files chosen").arg(dialog.chosen.length) : qsTr("Ctrl or Shift + click to choose several")) : "")
                color: dialog.problem !== "" ? dialog.t.danger : dialog.t.muted
                font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
            }
            Row {
                id: buttons
                anchors.right: parent.right; anchors.bottom: parent.bottom
                spacing: 8
                FButton { text: qsTr("Cancel"); onClicked: dialog.close() }
                FButton {
                    text: dialog.action
                    primary: true
                    enabled: dialog.saving ? nameField.text.trim() !== "" : dialog.chosen.length > 0
                    onClicked: dialog.accept()
                }
            }
        }
    }

    ConfirmDialog { id: replace; onClosed: nameField.forceActiveFocus() }
}
