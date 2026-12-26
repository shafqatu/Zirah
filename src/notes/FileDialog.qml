import QtQuick
import Zirah.Ui
import Zirah.Notes

// Open and Save As, drawn by Notes itself in the theme (no GTK dialog):
// places on the left, the folder's contents, and a name field for saving.
Item {
    id: dialog
    anchors.fill: parent
    visible: false
    z: 105
    property string mode: "open"          // "open", "save", "folder" (a folder to read as a book) or "picture"
    property var onDone: null             // function(path)
    property string problem: ""
    signal closed()
    readonly property var t: Theme.t
    readonly property bool saving: mode === "save"
    readonly property bool folders: mode === "folder"
    readonly property bool pictures: mode === "picture"

    DirModel { id: dir }

    function openIn(newMode, folder, name, done) {
        mode = newMode
        onDone = done
        problem = ""
        dir.path = folder
        list.currentIndex = -1
        nameField.text = name || ""
        visible = true
        if (saving) Qt.callLater(() => {
            nameField.forceActiveFocus()
            const dot = nameField.text.lastIndexOf(".")
            nameField.select(0, dot > 0 ? dot : nameField.text.length)
        })
        else Qt.callLater(() => list.forceActiveFocus())
    }
    function close() { if (visible) { visible = false; onDone = null; closed() } }
    function finish(path) {
        const f = onDone
        NotesApp.lastFolder = dir.path
        close()
        if (f) f(path)
    }
    function activate(row) {
        if (row < 0) return
        if (dir.isDirAt(row)) { dir.path = dir.pathAt(row); list.currentIndex = -1; return }
        if (folders) return
        if (saving) { nameField.text = dir.nameAt(row); accept(); return }
        finish(dir.pathAt(row))
    }
    function accept() {
        if (folders) {
            finish(list.currentIndex >= 0 && dir.isDirAt(list.currentIndex) ? dir.pathAt(list.currentIndex) : dir.path)
            return
        }
        if (!saving) { activate(list.currentIndex); return }
        const name = nameField.text.trim()
        // A folder typed or picked: go into it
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

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: dialog.close() }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(640, dialog.width - 32)
        height: Math.min(440, dialog.height - 32)
        Accessible.role: Accessible.Dialog
        Accessible.name: header.text
        Keys.onEscapePressed: dialog.close()
        MouseArea { anchors.fill: parent }   // clicks inside stay inside

        Text {
            id: header
            x: 18; y: 14
            text: dialog.saving ? qsTr("Save As") : dialog.folders ? qsTr("Open a Folder as a Book")
                : dialog.pictures ? qsTr("Choose a Picture") : qsTr("Open")
            color: dialog.t.text; font.family: dialog.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        }

        // Places
        Column {
            id: places
            x: 10; y: 46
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
                    MouseArea { id: pm; anchors.fill: parent; hoverEnabled: true; onClicked: { dir.path = place.modelData.path; list.currentIndex = -1 } }
                }
            }
        }

        // Where we are
        Item {
            id: crumbs
            anchors.left: places.right; anchors.leftMargin: 12
            anchors.right: parent.right; anchors.rightMargin: 14
            y: 44; height: 30
            Rectangle {
                id: upButton
                width: 28; height: 28
                radius: dialog.t.appRadius > 0 ? 5 : 0
                color: um.containsMouse && dir.canGoUp ? dialog.t.hover : "transparent"
                opacity: dir.canGoUp ? 1 : 0.4
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Up")
                PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.2; path: "M6 15l6-6l6 6"; color: dialog.t.text }
                MouseArea { id: um; anchors.fill: parent; hoverEnabled: true; enabled: dir.canGoUp; onClicked: dir.up() }
                HoverTip { target: upButton; hovered: um.containsMouse; text: qsTr("Up one folder") + " (Backspace)" }
            }
            Text {
                anchors.left: upButton.right; anchors.leftMargin: 8; anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideMiddle
                text: NotesApp.displayPath(dir.path)
                color: dialog.t.muted; font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
            }
        }

        // The folder's contents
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
                onCurrentIndexChanged: if (dialog.saving && currentIndex >= 0 && !dir.isDirAt(currentIndex)) nameField.text = dir.nameAt(currentIndex)
                Keys.onReturnPressed: dialog.activate(currentIndex)
                Keys.onEscapePressed: dialog.close()
                Keys.onEnterPressed: dialog.activate(currentIndex)
                Keys.onPressed: (e) => {
                    if (e.key === Qt.Key_Backspace) { dir.up(); e.accepted = true }
                    else if (e.key === Qt.Key_H && (e.modifiers & Qt.ControlModifier)) { dir.showHidden = !dir.showHidden; e.accepted = true }
                }
                delegate: Rectangle {
                    id: row
                    required property int index
                    required property string name
                    required property bool isDir
                    required property bool isText
                    required property string sub
                    readonly property bool current: ListView.isCurrentItem
                    readonly property bool dim: !isDir && (dialog.pictures ? !/\.(png|jpe?g|gif|webp|svg)$/i.test(name)
                                                           : ((!isText && !dialog.saving) || dialog.folders))
                    width: list.width; height: 30
                    radius: dialog.t.appRadius > 0 ? 5 : 0
                    color: current ? dialog.t.cSelBg : (rm.containsMouse ? dialog.t.cHover : "transparent")
                    Accessible.role: Accessible.ListItem
                    Accessible.name: name
                    PathIcon {
                        x: 8; anchors.verticalCenter: parent.verticalCenter
                        size: 16; lineWidth: 1.8
                        path: row.isDir ? "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"
                                        : "M7 3h7l5 5v13H7z M14 3v5h5"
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
                        onClicked: { list.currentIndex = row.index; list.forceActiveFocus() }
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
                text: dir.error || qsTr("This folder is empty.")
                color: dialog.t.cMuted; font.family: dialog.t.font; font.pixelSize: Theme.fs(13)
            }
        }

        // Name (Save As) and the buttons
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
                id: nameBox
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
                text: dialog.problem
                color: dialog.t.danger; font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
            }
            Row {
                id: buttons
                anchors.right: parent.right; anchors.bottom: parent.bottom
                spacing: 8
                FButton {
                    id: cancelButton
                    text: qsTr("Cancel"); onClicked: dialog.close()
                    HoverHandler { id: cancelButtonHover }
                    HoverTip { target: cancelButton; hovered: cancelButtonHover.hovered; text: qsTr("Cancel") + " (Esc)" }
                }
                FButton {
                    text: dialog.saving ? qsTr("Save") : dialog.folders ? qsTr("Open Folder") : dialog.pictures ? qsTr("Insert") : qsTr("Open")
                    primary: true
                    enabled: dialog.saving ? nameField.text.trim() !== "" : (dialog.folders || list.currentIndex >= 0)
                    onClicked: dialog.accept()
                }
            }
        }
    }

    ConfirmDialog { id: replace; onClosed: nameField.forceActiveFocus() }
}
