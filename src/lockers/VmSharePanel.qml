import QtQuick
import Zirah.Ui
import Zirah.Lockers

// The VM window's panel for folders and USB devices, as on the board: the
// folders it sees (read and write, or read only) and the devices on this
// computer that can be given to it, then copy and paste and sound.
Glass {
    id: panel
    property var v: ({})
    property var devices: []
    property bool picking: false             // the home folders to share
    signal closed()
    kind: "menu"
    width: 660
    height: col.implicitHeight + 32
    function show(which) { devices = Machines.usbDevices(); picking = false }
    Connections { target: Machines; function onUsbChanged() { panel.devices = Machines.usbDevices() } }
    Timer { interval: 2000; repeat: true; running: panel.visible; onTriggered: panel.devices = Machines.usbDevices() }

    Column {
        id: col
        x: 16; y: 16; width: parent.width - 32
        spacing: 12
        Row {
            width: parent.width
            spacing: 16
            // ---- shared folders ----
            Column {
                width: (parent.width - 16) / 2
                spacing: 8
                Text { text: qsTr("Shared folders"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Repeater {
                    model: panel.v.shares || []
                    delegate: Rectangle {
                        id: share
                        required property var modelData
                        width: parent.width; height: 46
                        radius: Look.ir
                        color: Look.card; border.width: 1; border.color: Look.cardBorder
                        Rectangle {
                            id: folderIcon
                            x: 8; anchors.verticalCenter: parent.verticalCenter
                            width: 30; height: 24; radius: Look.square ? 0 : 4
                            color: Look.mono ? Look.paper : (Theme.t.folderC1 || "#60A5FA")
                            border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        }
                        Column {
                            anchors.left: folderIcon.right; anchors.leftMargin: 8; anchors.right: chip.left; anchors.rightMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            Text { width: parent.width; elide: Text.ElideRight; text: share.modelData.path.split("/").pop(); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: panel.v.kind === "windows" ? qsTr("Inside: a drive, with the drivers disc") : qsTr("Inside: mount -t virtiofs %1 /mnt/%1").arg(share.modelData.tag)
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                            }
                        }
                        Pill { id: chip; anchors.right: remove.left; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter; fontSize: 10.5; text: share.modelData.readOnly ? qsTr("Read only") : qsTr("Read and write"); tone: share.modelData.readOnly ? "none" : "info" }
                        IconButton { id: remove; anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter; icon: "x"; label: qsTr("Stop sharing"); onClicked: Machines.removeShare(panel.v.name, share.modelData.tag) }
                    }
                }
                Rectangle {
                    width: parent.width; height: 34
                    radius: Look.ir
                    color: addMouse.containsMouse ? Theme.c.hover : "transparent"
                    border.width: 1; border.color: Look.cardBorder
                    Text { anchors.centerIn: parent; text: panel.picking ? qsTr("Which folder?") : qsTr("+ Share a folder…"); color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
                    Accessible.role: Accessible.Button; Accessible.name: panel.picking ? qsTr("Which folder?") : qsTr("Share a folder…")
                    MouseArea { id: addMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: panel.picking = !panel.picking }
                    readonly property string command: panel.picking ? "" : "shareFolder"
                }
                // Folders in your home: share read and write, or read only
                Flow {
                    visible: panel.picking
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: Machines.homeFolders().filter(f => !(panel.v.shares || []).some(s => s.path === Machines.homePath() + "/" + f))
                        delegate: Rectangle {
                            id: pickF
                            required property var modelData
                            width: pickRow.implicitWidth + 12; height: 28
                            radius: Look.pillR
                            color: Look.cardSolid; border.width: 1; border.color: Look.cardBorder
                            Row {
                                id: pickRow
                                anchors.centerIn: parent
                                spacing: 6
                                Text { anchors.verticalCenter: parent.verticalCenter; text: pickF.modelData; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter; text: qsTr("Write"); color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                                    Accessible.role: Accessible.Button
                                    Accessible.name: qsTr("Share %1 to write").arg(pickF.modelData)
                                    MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: { const f = pickF.modelData; panel.picking = false; Machines.addShare(panel.v.name, Machines.homePath() + "/" + f, false) } }
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter; text: qsTr("Read"); color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                                    Accessible.role: Accessible.Button
                                    Accessible.name: qsTr("Share %1 to read only").arg(pickF.modelData)
                                    MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: { const f = pickF.modelData; panel.picking = false; Machines.addShare(panel.v.name, Machines.homePath() + "/" + f, true) } }
                                }
                            }
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Seen inside as a drive (virtio-fs). The rest of your home stays out of reach.")
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            // ---- USB devices ----
            Column {
                width: (parent.width - 16) / 2
                spacing: 8
                Text { text: qsTr("USB devices"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Repeater {
                    model: panel.devices.slice(0, 5)
                    delegate: Rectangle {
                        id: dev
                        required property var modelData
                        readonly property bool mine: modelData.givenTo === panel.v.name
                        readonly property bool hid: modelData.kind === "keyboard" || modelData.kind === "mouse"
                        width: parent.width; height: 46
                        radius: Look.ir
                        color: Look.card; border.width: 1; border.color: Look.cardBorder
                        Rectangle {
                            id: devIcon
                            x: 8; anchors.verticalCenter: parent.verticalCenter
                            width: 28; height: 28; radius: Look.square ? 0 : 7
                            color: Look.mono ? Look.paper : Look.heroOf(dev.modelData.kind === "key" ? "#0F766E" : dev.hid ? "#D97706" : "#64748B").soft
                            border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            PathIcon {
                                anchors.centerIn: parent; size: 15; lineWidth: 2; color: Look.ink
                                path: dev.modelData.kind === "key" ? Look.icons.key : dev.hid ? "M3 7h18v10H3z M6 10h.01 M9 10h.01 M12 10h.01 M15 10h.01 M18 10h.01 M7 14h10" : Look.icons.usb
                            }
                        }
                        Column {
                            anchors.left: devIcon.right; anchors.leftMargin: 8; anchors.right: devButton.left; anchors.rightMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            Text { width: parent.width; elide: Text.ElideRight; text: dev.modelData.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: dev.mine ? qsTr("Given to %1").arg(panel.v.name) : dev.modelData.givenTo ? qsTr("Given to %1").arg(dev.modelData.givenTo)
                                      : dev.modelData.busy ? qsTr("In use by Files: eject it first") : dev.hid ? qsTr("Asks for your password: you could lose your keyboard") : qsTr("USB · %1").arg(dev.modelData.maker || dev.modelData.id)
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                            }
                        }
                        PushButton {
                            id: devButton
                            anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                            fontSize: 11.5
                            enabled: !!panel.v.running && !dev.modelData.busy && (!dev.modelData.givenTo || dev.mine)
                            primary: !dev.mine && !dev.hid && !dev.modelData.busy
                            text: dev.mine ? qsTr("Take back") : dev.hid ? qsTr("Give…") : qsTr("Give to %1").arg(panel.v.name)
                            // Giving asks on the desktop's own card (and a keyboard or
                            // mouse takes the password too): src/lockers/vmusb.cpp
                            onClicked: {
                                if (dev.mine) Machines.takeUsb(panel.v.name, dev.modelData.path)
                                else Machines.giveUsb(panel.v.name, dev.modelData.path)
                            }
                        }
                    }
                }
                Text {
                    visible: panel.devices.length === 0
                    text: qsTr("No USB devices are plugged in.")
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("A device you give leaves this computer until %1 lets go or stops. Zirah asks you first on its own card. USB control still asks first about new devices.").arg(panel.v.name || "")
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
        Rectangle { width: parent.width; height: 1; color: Look.line }
        Item {
            width: parent.width; height: 34
            Row {
                spacing: 16
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 90
                clip: true
                Repeater {
                    model: [
                        [qsTr("Copy and paste between them"), qsTr("Text and pictures, both ways"), panel.v.clipboard !== false],
                        [qsTr("Sound"), qsTr("Through Zirah’s sound"), panel.v.sound !== false],
                        [qsTr("Microphone and camera"), qsTr("Not yet"), false]
                    ]
                    delegate: Row {
                        required property var modelData
                        spacing: 8
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 30; height: 18; radius: Look.square ? 0 : 9
                            color: modelData[2] ? Look.accentFill : Look.track
                            border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            Rectangle { width: 12; height: 12; radius: Look.square ? 0 : 6; y: 3; x: modelData[2] ? 15 : 3; color: Look.mono ? (modelData[2] ? Look.paper : Look.ink) : "#FFFFFF" }
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 150
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData[0]; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData[1]; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                    }
                }
            }
            PushButton { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Done"); primary: true; onClicked: panel.closed() }
        }
    }
}
