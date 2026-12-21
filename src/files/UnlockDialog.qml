import QtQuick
import Zirah.Ui
import Zirah.Files

// A password-protected drive: its password, then it opens like any other.
// A wrong password says so here and lets you try again.
Item {
    id: dialog
    anchors.fill: parent
    visible: false
    z: 110
    property var drive: ({})
    property bool working: false
    property string error: ""
    signal closed()
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0

    function ask(d) {
        drive = d
        working = false
        error = ""
        field.text = ""
        visible = true
        field.input.forceActiveFocus()
    }
    function close() { if (working) return; visible = false; field.text = ""; closed() }
    function go() {
        if (working || field.text === "") return
        error = ""
        const why = FileOps.unlockDrive(drive.key, field.text)
        if (why) { error = why; return }
        working = true
    }
    Connections {
        target: FileOps
        function onDriveOpened(key, path, message) {
            if (!dialog.visible || key !== dialog.drive.key) return
            dialog.working = false
            if (path) { field.text = ""; dialog.visible = false; dialog.closed() }
            else { dialog.error = message; field.input.selectAll(); field.input.forceActiveFocus() }
        }
    }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: 400
        height: col.implicitHeight + 44
        Keys.onEscapePressed: dialog.close()
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text

        Column {
            id: col
            x: 22; y: 22
            width: parent.width - 44
            spacing: 14
            Row {
                width: parent.width
                spacing: 12
                Rectangle {
                    width: 44; height: 44
                    radius: dialog.square ? 0 : 12
                    color: dialog.mono ? "transparent" : Qt.rgba(Qt.color(dialog.t.accent).r, Qt.color(dialog.t.accent).g, Qt.color(dialog.t.accent).b, dialog.t.dark ? 0.24 : 0.13)
                    border.width: dialog.mono ? 1 : 0; border.color: dialog.t.text
                    PathIcon {
                        anchors.centerIn: parent
                        size: 22; lineWidth: 1.9
                        path: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3 M12 14.5v2.5"
                        color: dialog.mono ? dialog.t.text : dialog.t.accent
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 56
                    spacing: 3
                    Text {
                        id: title
                        width: parent.width
                        elide: Text.ElideRight
                        text: qsTr("Unlock “%1”").arg(dialog.drive.name || "")
                        color: dialog.t.text
                        font.family: dialog.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: dialog.drive.driveText ? qsTr("%1 · protected with a password").arg(dialog.drive.driveText) : qsTr("Protected with a password")
                        color: dialog.t.muted
                        font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }
            Field {
                id: field
                width: parent.width
                height: Math.max(32, Theme.fs(13) + 18)
                name: qsTr("Password")
                placeholder: qsTr("Password")
                warn: dialog.error !== ""
                enabled: !dialog.working
                input.echoMode: TextInput.Password
                onAccepted: dialog.go()
            }
            Text {
                visible: dialog.error !== "" || dialog.working
                width: parent.width
                wrapMode: Text.Wrap
                text: dialog.working ? qsTr("Unlocking…") : dialog.error
                color: dialog.working || dialog.mono ? dialog.t.muted : dialog.t.danger
                font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Item {
                width: parent.width; height: buttons.height
                Row {
                    id: buttons
                    anchors.right: parent.right
                    spacing: 8
                    FButton { text: qsTr("Cancel"); enabled: !dialog.working; onClicked: dialog.close() }
                    FButton { text: qsTr("Unlock"); primary: true; enabled: !dialog.working && field.text !== ""; onClicked: dialog.go() }
                }
            }
        }
    }
}
