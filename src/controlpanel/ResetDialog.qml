import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// "Reset this computer" (Updates & Recovery): every account, file and
// setting is erased, and Zirah starts as new, with Welcome. It says plainly
// what goes and what stays, suggests Backup first, and wants the word "erase"
// typed, then an administrator's password; zirah-disk-helper reset wipes the
// encrypted data partition's keys (nothing on it can be read again) and the
// computer restarts into a first start, where the partition is made new.
// Same look as the recovery key's dialog.
Item {
    id: dlg
    property var host
    property bool open: false
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property string word: "erase"
    readonly property bool resetting: DiskKey.done === "reset"
    function show() {
        DiskKey.forget()
        DiskKey.refresh()
        confirmField.text = ""
        open = true
        Qt.callLater(() => confirmField.input.forceActiveFocus())
    }
    function close() { if (DiskKey.busy || resetting) return; DiskKey.forget(); confirmField.text = ""; open = false }
    function go() { if (!DiskKey.busy && !resetting && confirmField.text.trim().toLowerCase() === word) DiskKey.resetComputer() }

    parent: host ? host.picker.parent : null
    anchors.fill: parent
    z: 80
    visible: open
    Rectangle { anchors.fill: parent; color: dlg.t.ovBg }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }   // modal

    component Caps: Text {
        color: dlg.t.muted
        font.family: dlg.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; font.letterSpacing: 0.5
    }
    // One line of what goes or stays: a cross or a tick, and the words
    component Line: Row {
        id: line
        property bool stays: false
        property string text: ""
        width: parent ? parent.width : 0
        spacing: 9
        Rectangle {
            width: 18; height: 18; y: 1
            radius: dlg.c.square ? 0 : 9
            color: dlg.c.mono ? dlg.c.bg : Paint.alpha(line.stays ? dlg.c.ok : dlg.c.bad, 0.15)
            border.width: dlg.c.mono ? 1 : 0; border.color: dlg.c.text
            PathIcon {
                anchors.centerIn: parent
                size: 11; lineWidth: 2.4
                path: line.stays ? "M5 12.5l4.5 4.5L19 7.5" : "M6 6l12 12 M18 6L6 18"
                color: dlg.c.mono ? dlg.c.text : line.stays ? dlg.c.ok : dlg.c.bad
            }
        }
        Text {
            width: parent.width - 27; wrapMode: Text.Wrap
            text: line.text
            color: dlg.t.text
            font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(560, dlg.width - 40)
        height: col.implicitHeight + 44
        focus: true
        Keys.onEscapePressed: dlg.close()
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text
        Column {
            id: col
            x: 24; y: 22
            width: parent.width - 48
            spacing: 14
            Row {
                width: parent.width
                spacing: 14
                Rectangle {
                    width: 44; height: 44
                    radius: dlg.c.square ? 0 : 22
                    color: dlg.c.mono ? dlg.c.bg : Paint.alpha(dlg.c.bad, 0.15)
                    border.width: dlg.c.mono ? 1 : 0; border.color: dlg.c.text
                    PathIcon {
                        anchors.centerIn: parent
                        size: 22; lineWidth: 2
                        path: "M3 12a9 9 0 1 0 3-6.7 M3 4v5h5"
                        color: dlg.c.mono ? dlg.c.text : dlg.c.bad
                    }
                }
                Column {
                    width: parent.width - 58
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        id: title
                        width: parent.width; wrapMode: Text.Wrap
                        text: dlg.resetting ? qsTr("Restarting to start as new…") : qsTr("Reset this computer")
                        color: dlg.t.text
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: dlg.resetting ? qsTr("Everything here is erased. Welcome comes next.")
                                            : qsTr("Zirah starts as new, with Welcome, as on the day it was installed.")
                        color: dlg.t.muted
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
            Column {
                visible: !dlg.resetting
                width: parent.width
                spacing: 7
                Caps { text: qsTr("ERASED FOR GOOD") }
                Line { text: qsTr("Every account on this computer, and everyone’s files: documents, pictures, downloads, mail") }
                Line { text: qsTr("Apps you installed, and every setting: Wi-Fi passwords, printers, the look") }
                Line { text: qsTr("The disk’s PIN or start-up password, and its recovery key: the disk gets new keys") }
                Item { width: 1; height: 2 }
                Caps { text: qsTr("STAYS") }
                Line { stays: true; text: qsTr("Zirah itself, its version and its updates") }
                Line { stays: true; text: qsTr("Backups on other drives, and other systems on this disk, like Windows") }
            }
            // Backup first
            Rectangle {
                visible: !dlg.resetting
                width: parent.width
                height: backupRow.implicitHeight + 20
                radius: dlg.c.square ? 0 : 8
                color: dlg.c.mono ? dlg.c.bg : Paint.alpha(dlg.c.warn, 0.1)
                border.width: 1; border.color: dlg.c.mono ? dlg.c.text : Paint.alpha(dlg.c.warn, 0.45)
                Row {
                    id: backupRow
                    x: 12; y: 10
                    width: parent.width - 24
                    spacing: 10
                    Text {
                        width: parent.width - backupLink.width - 10; wrapMode: Text.Wrap
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Nothing can bring the files back afterwards. Back up what you want to keep to a drive first.")
                        color: dlg.t.text
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Text {
                        id: backupLink
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Open Backup")
                        color: dlg.c.mono ? dlg.c.text : dlg.c.accent
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        font.underline: dlg.c.mono || backupMouse.containsMouse
                        Accessible.role: Accessible.Link
                        Accessible.name: text
                        Accessible.onPressAction: { dlg.close(); if (dlg.host) dlg.host.open("backup") }
                        MouseArea { id: backupMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: { dlg.close(); if (dlg.host) dlg.host.open("backup") } }
                    }
                }
            }
            Column {
                visible: !dlg.resetting
                width: parent.width
                spacing: 6
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("To erase everything, type “%1”. Then the administrator’s password.").arg(dlg.word)
                    color: dlg.t.muted
                    font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
                }
                DialogField {
                    id: confirmField
                    width: parent.width
                    placeholder: dlg.word
                    name: qsTr("Type %1 to confirm").arg(dlg.word)
                    warn: DiskKey.error !== ""
                    onAccepted: dlg.go()
                }
            }
            Text {
                visible: DiskKey.error !== ""
                width: parent.width; wrapMode: Text.Wrap
                text: DiskKey.error
                color: dlg.c.bad
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
            }
            Row {
                visible: !dlg.resetting
                anchors.right: parent.right
                spacing: 8
                DialogButton { text: qsTr("Cancel"); enabled: !DiskKey.busy; onClicked: dlg.close() }
                DialogButton {
                    primary: true
                    danger: true
                    enabled: !DiskKey.busy && confirmField.text.trim().toLowerCase() === dlg.word
                    text: DiskKey.busy ? qsTr("Erasing…") : qsTr("Erase and restart")
                    onClicked: dlg.go()
                }
            }
        }
    }
}
