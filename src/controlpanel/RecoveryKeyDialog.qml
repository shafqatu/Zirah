import QtQuick
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint

// A new recovery key for the encrypted disk (Security Center's disk tile,
// Updates & Recovery's "Recovery key…"): what it does first (the old key
// stops working; the old one can't be shown again), the start-up PIN or
// password when the chip can't unlock by itself, then an administrator's
// password (the shell's prompt), then the new key, once, in systemd's eight
// groups of eight letters. It's forgotten here when the dialog closes.
// Sits over the window like Backup's dialogs (the frame's layer under the
// menus and confirmations).
Item {
    id: dlg
    property var host
    property bool open: false
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property string needs: DiskKey.needs
    readonly property bool made: DiskKey.newKey !== ""
    readonly property var groups: made ? DiskKey.newKey.split("-") : []
    property bool hadKey: false          // a key was there before this one
    function show() {
        DiskKey.forget()
        DiskKey.refresh()
        hadKey = DiskKey.status.hasRecoveryKey === true
        secret.text = ""
        open = true
        Qt.callLater(() => { if (dlg.needs !== "") secret.input.forceActiveFocus(); else card.forceActiveFocus() })
    }
    function close() { if (DiskKey.busy) return; DiskKey.forget(); secret.text = ""; open = false }
    function go() { if (!DiskKey.busy && (needs === "" || secret.text !== "")) DiskKey.makeRecoveryKey(secret.text) }

    parent: host ? host.picker.parent : null
    anchors.fill: parent
    z: 80
    visible: open
    Rectangle { anchors.fill: parent; color: dlg.t.ovBg }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }   // modal

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(540, dlg.width - 40)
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
            // A key on a disk, and the title beside it
            Row {
                width: parent.width
                spacing: 14
                Rectangle {
                    width: 44; height: 44
                    radius: dlg.c.square ? 0 : 22
                    color: dlg.c.mono ? dlg.c.bg : Paint.alpha(dlg.made ? dlg.c.ok : "#3B82F6", 0.16)
                    border.width: dlg.c.mono ? 1 : 0; border.color: dlg.c.text
                    PathIcon {
                        anchors.centerIn: parent
                        size: 22; lineWidth: 2
                        path: "M15 7a4 4 0 1 0-3.7 5.5L4 19.8V21h3v-2h2v-2h2l1.5-1.5A4 4 0 0 0 15 7z M16.5 6.5h.01"
                        color: dlg.c.mono ? dlg.c.text : dlg.made ? dlg.c.ok : "#3B82F6"
                    }
                }
                Column {
                    width: parent.width - 58
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        id: title
                        width: parent.width; wrapMode: Text.Wrap
                        text: dlg.made ? qsTr("Your new recovery key") : qsTr("Make a new recovery key")
                        color: dlg.t.text
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: dlg.made ? (dlg.hadKey ? qsTr("Shown this once. The key you had before no longer opens the disk.") : qsTr("Shown this once."))
                            : ["password", "none"].includes(DiskKey.unlocksWith) ? qsTr("It opens the disk if you forget your start-up password.")
                            : qsTr("It opens the disk when the security chip can’t.")
                        color: dlg.t.muted
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            // ---- before: what happens, and what it needs ----
            Text {
                visible: !dlg.made
                width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.1
                text: dlg.hadKey
                      ? qsTr("The new key replaces the one you have: once it’s made, the old one stops working. Ferrix can’t show the old one again, so a new one is the way to see a key.")
                      : qsTr("This disk has no recovery key yet. Make one and keep it away from this computer: on paper, on a USB stick, or as a photo on your phone.")
                color: dlg.t.text
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Column {
                visible: !dlg.made && dlg.needs !== ""
                width: parent.width
                spacing: 6
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: dlg.needs === "pin" ? qsTr("Your start-up PIN: the chip unlocks the disk only with it.")
                                              : DiskKey.unlocksWith === "chip" ? qsTr("The security chip isn’t there: type your recovery key.")
                                              : qsTr("Your start-up password (or your recovery key).")
                    color: dlg.t.muted
                    font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
                }
                DialogField {
                    id: secret
                    width: parent.width
                    secret: true
                    placeholder: dlg.needs === "pin" ? qsTr("Start-up PIN") : qsTr("Start-up password")
                    name: placeholder
                    warn: DiskKey.error !== ""
                    onAccepted: dlg.go()
                }
            }
            Text {
                visible: !dlg.made
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Then the administrator’s password.")
                color: dlg.t.muted
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
            }

            // ---- after: the key, in eight groups of eight ----
            Rectangle {
                visible: dlg.made
                width: parent.width
                height: keyGrid.height + 28
                radius: dlg.c.square ? 0 : 10
                color: dlg.t.fieldBg
                border.width: 1
                border.color: dlg.t.fieldBorder
                Grid {
                    id: keyGrid
                    anchors.centerIn: parent
                    columns: 4
                    // (from the left in every language: it's copied and typed in this order)
                    property bool upright: true
                    columnSpacing: 14; rowSpacing: 8
                    Repeater {
                        model: dlg.groups
                        delegate: Rectangle {
                            required property string modelData
                            required property int index
                            width: groupText.implicitWidth + 12; height: 34
                            radius: dlg.c.square ? 0 : 6
                            color: dlg.c.mono ? dlg.c.bg : Paint.alpha(dlg.t.text, 0.05)
                            border.width: 1; border.color: dlg.t.fieldBorder
                            Text {
                                id: groupText
                                anchors.centerIn: parent
                                text: parent.modelData
                                color: dlg.t.fieldText
                                font.family: dlg.t.monoFont; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold; font.letterSpacing: 1
                            }
                            // The dash that's typed after it: the start-up screen refuses the key without them
                            Text {
                                visible: parent.index < 7
                                width: 14; x: parent.width
                                anchors.verticalCenter: parent.verticalCenter
                                horizontalAlignment: Text.AlignHCenter
                                text: "-"
                                color: dlg.t.fieldText
                                font.family: dlg.t.monoFont; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                            }
                        }
                    }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: qsTr("Recovery key: %1").arg(DiskKey.newKey.split("").join(" "))
                }
            }
            Text {
                visible: dlg.made
                width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.1
                text: qsTr("Write it down or take a photo of it, and keep it away from this computer. Ferrix asks for it at start-up when the disk can’t be unlocked otherwise: type it with the dashes.")
                color: dlg.t.text
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5)
            }

            Text {
                visible: DiskKey.error !== ""
                width: parent.width; wrapMode: Text.Wrap
                text: DiskKey.error
                color: dlg.c.bad
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                DialogButton { visible: !dlg.made; text: qsTr("Cancel"); enabled: !DiskKey.busy; onClicked: dlg.close() }
                DialogButton {
                    visible: !dlg.made
                    primary: true
                    enabled: !DiskKey.busy && (dlg.needs === "" || secret.text !== "")
                    text: DiskKey.busy ? qsTr("Making it…") : qsTr("Make a new key")
                    onClicked: dlg.go()
                }
                DialogButton { visible: dlg.made; primary: true; text: qsTr("I’ve kept it safe"); onClicked: dlg.close() }
            }
        }
    }
}
