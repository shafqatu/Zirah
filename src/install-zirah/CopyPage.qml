import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.InstallZirah

// Repair's "Copy your files": everyone's folders from the Zirah on this
// computer's disk, copied to a drive plugged in for it. The disk's files are
// encrypted: the recovery key (from Welcome) or the start-up password (a
// computer without a security chip) opens them, read-only. What's typed goes
// to the helper's standard input when Copy is pressed and is cleared here at
// once; nothing keeps it. Nothing on the disk changes.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property color orange: "#D97706"
    readonly property var h: Look.hero(orange)
    // The disk with Zirah on it (Repair's)
    readonly property var disk: {
        for (const d of (Setup.disks || [])) if (!d.isBootDisk && d.zirah && d.zirah.found) return d
        return null
    }
    readonly property var fx: disk ? disk.zirah : ({})
    property string key: ""
    property bool showKey: false
    property string target: ""
    // Drives to copy onto: partitions with a format that takes files, on any
    // disk but this one and the stick
    readonly property var drives: {
        const out = []
        const kinds = { vfat: "FAT32", exfat: "exFAT", ntfs: "NTFS", ext4: "ext4", ext3: "ext3", ext2: "ext2", btrfs: "Btrfs", xfs: "XFS" }
        for (const d of (Setup.disks || [])) {
            if (d.isBootDisk || (page.disk && d.path === page.disk.path)) continue
            for (const p of (d.partitions || [])) {
                if (!kinds[p.fs] || p.type === "c12a7328-f81f-11d2-ba4b-00a0c93ec93b") continue
                out.push({ path: p.path, model: d.model, label: p.label || "", kind: kinds[p.fs], size: p.size, free: p.free, removable: d.removable })
            }
        }
        return out
    }
    readonly property var chosen: {
        for (const d of drives) if (d.path === target) return d
        return null
    }
    onDrivesChanged: if (!chosen && drives.length > 0) target = drives[0].path
    readonly property bool mine: Setup.runKind === "copy"
    readonly property bool running: mine && Setup.running
    readonly property bool done: mine && Setup.finished
    readonly property bool wrongKey: mine && !Setup.running && Setup.errorKind === "wrongkey"
    readonly property bool failed: mine && !Setup.running && Setup.error !== "" && !wrongKey
    readonly property var copied: Setup.copied || ({})
    readonly property string driveName: chosen ? chosen.model + (chosen.label ? " · " + chosen.label : "") : ""
    function plural(n, one, many) { return n === 1 ? one : many }

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        Column {
            width: parent.width
            spacing: 14

            StepHeader {
                width: parent.width
                eyebrow: qsTr("REPAIR · YOUR FILES")
                eyebrowInk: page.h.ink
                title: qsTr("Copy your files to another drive")
                sub: page.disk ? qsTr("Read-only: nothing on %1 changes. Everyone’s folders, Documents, Pictures and the rest, go into a new folder on the drive.").arg(page.disk.model)
                               : qsTr("No Zirah was found on this computer’s disks.")
            }

            // The way the files go: the disk, through the key, onto the drive
            Hero {
                width: parent.width
                height: 112
                hue: page.done ? Look.doneHue : page.orange
                Item {
                    id: way
                    x: 22; anchors.verticalCenter: parent.verticalCenter
                    width: 300; height: 80
                    SsdPic { x: 0; y: 10; scale: 0.82; transformOrigin: Item.TopLeft; big: true }
                    Rectangle {
                        visible: page.fx.encrypted === true
                        x: 82; y: 44
                        width: 28; height: 28
                        radius: Look.square ? 0 : 14
                        color: Look.mono ? Look.paper : "#D9A93B"
                        border.width: Look.mono ? 1.5 : 2
                        border.color: Look.mono ? Look.ink : Look.dk ? "#232326" : "#FFFFFF"
                        PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.6; path: page.done || page.running ? "M7 11V8a5 5 0 0 1 9.6-2 M5 11h14v10H5z" : "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z"; color: Look.mono ? Look.ink : "#2A1C05" }
                    }
                    Shape {
                        preferredRendererType: Shape.CurveRenderer
                        anchors.fill: parent
                        ShapePath {
                            fillColor: "transparent"; strokeColor: Look.mono ? Look.ink : page.h.ink; strokeWidth: 2.4
                            strokeStyle: page.running || page.done ? ShapePath.SolidLine : ShapePath.DashLine
                            dashPattern: [3, 3]
                            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                            PathSvg { path: "M124 44h96 M212 36l9 8-9 8" }
                        }
                    }
                    Rectangle {
                        x: 158; y: 26; width: 24; height: 24; radius: 12
                        color: Look.mono ? Look.paper : Look.dk ? "#27272A" : "#FFFFFF"
                        border.width: 1.5; border.color: Look.mono ? Look.ink : page.h.ink
                        PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.3; path: "M15 3a6 6 0 1 1-5.2 9L3 18.8V21h3v-2h2v-2h2l1.3-1.3"; color: Look.mono ? Look.ink : page.h.ink }
                    }
                    StickPic { x: 232; y: 20; size: 48; lying: true }
                }
                Column {
                    x: way.x + way.width + 18
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 22
                    spacing: 4
                    Text {
                        text: page.done ? qsTr("COPIED") : page.running ? qsTr("COPYING") : qsTr("FROM %1").arg((page.disk ? page.disk.model : "").toUpperCase())
                        color: Look.hero(page.done ? Look.doneHue : page.orange).ink
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                    }
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: page.done ? qsTr("Your files are on %1").arg(page.driveName || qsTr("the drive"))
                              : page.chosen ? qsTr("To %1").arg(page.driveName) : qsTr("Plug in a drive to copy to")
                        color: page.k.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: page.done ? qsTr("%Ln file(s), %1, in the folder “%2”.", "", page.copied.files || 0).arg(Setup.gb(page.copied.bytes || 0)).arg(page.copied.folder || "")
                              : page.fx.encrypted ? qsTr("Your files are encrypted. The key opens them for this copy only, read-only, and isn’t kept.")
                              : qsTr("Read-only: the disk isn’t changed.")
                        color: page.k.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            // 1 The key, 2 the drive
            Row {
                id: two
                visible: !page.running && !page.done
                width: parent.width
                spacing: 12
                Tile {
                    width: (two.width - 12) / 2
                    height: 214
                    Column {
                        x: 16; y: 14
                        width: parent.width - 32
                        spacing: 9
                        Row {
                            spacing: 9
                            Rectangle {
                                width: 20; height: 20; radius: Look.square ? 0 : 10
                                color: page.k.accFill
                                Text { anchors.centerIn: parent; text: "1"; color: Look.mono ? Look.paper : "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                            }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("The key"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            lineHeight: 1.2
                            text: page.fx.encrypted === false
                                  ? qsTr("This disk’s files aren’t encrypted, so no key is needed.")
                                  : qsTr("Your recovery key, from Welcome: 8 groups of 8 letters. Or the start-up password, on a computer without a security chip. A PIN can’t open the disk from the stick.")
                            color: page.k.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                        Field {
                            id: keyField
                            visible: page.fx.encrypted !== false
                            width: parent.width; height: 36
                            mono: true
                            placeholder: qsTr("cbdefghi-jklnrtuv-…")
                            name: qsTr("Recovery key or start-up password")
                            warn: page.wrongKey
                            text: page.key
                            input.echoMode: page.showKey ? TextInput.Normal : TextInput.Password
                            input.passwordCharacter: "•"
                            input.inputMethodHints: Qt.ImhHiddenText | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                            onEdited: page.key = text
                            onAccepted: if (copyBtn.enabled) page.start()
                        }
                        Row {
                            visible: page.fx.encrypted !== false
                            spacing: 8
                            Rectangle {
                                width: 16; height: 16; y: 1
                                radius: Look.square ? 0 : 3
                                color: page.showKey ? page.k.accFill : "transparent"
                                border.width: 1.5; border.color: page.showKey ? page.k.accFill : page.k.ringOff
                                PathIcon { visible: page.showKey; anchors.centerIn: parent; size: 11; lineWidth: 3; path: "M5 12.5l4.5 4.5L19 7.5"; color: Look.mono ? Look.paper : "#FFFFFF" }
                                MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: page.showKey = !page.showKey }
                            }
                            Text { text: qsTr("Show what I type"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            visible: text !== ""
                            text: page.wrongKey ? Setup.error : ""
                            color: Look.tone.bad.ink
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        }
                    }
                }
                Tile {
                    width: (two.width - 12) / 2
                    height: 214
                    Column {
                        x: 16; y: 14
                        width: parent.width - 32
                        spacing: 9
                        Row {
                            spacing: 9
                            Rectangle {
                                width: 20; height: 20; radius: Look.square ? 0 : 10
                                color: page.k.accFill
                                Text { anchors.centerIn: parent; text: "2"; color: Look.mono ? Look.paper : "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                            }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("The drive"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                        }
                        Text {
                            visible: page.drives.length === 0
                            width: parent.width
                            wrapMode: Text.Wrap
                            lineHeight: 1.2
                            text: Setup.loading ? qsTr("Looking for drives…")
                                  : qsTr("Plug in a USB drive or an external disk with room for your files (formatted exFAT, FAT32, NTFS or ext4), then look again.")
                            color: page.k.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                        Repeater {
                            model: page.drives.slice(0, 3)
                            delegate: Rectangle {
                                id: drive
                                required property var modelData
                                readonly property bool on: page.target === modelData.path
                                readonly property real usedPart: modelData.free >= 0 && modelData.size > 0 ? Math.min(1, Math.max(0.02, 1 - modelData.free / modelData.size)) : -1
                                width: parent.width; height: 52
                                radius: page.k.rowR
                                color: on ? page.k.accSoft : "transparent"
                                border.width: on ? 2 : 1
                                border.color: on ? page.k.acc : page.k.ringOff
                                Radio { x: 10; anchors.verticalCenter: parent.verticalCenter; on: drive.on }
                                StickPic { x: 36; anchors.verticalCenter: parent.verticalCenter; size: 34; lying: true; visible: drive.modelData.removable }
                                SsdPic { x: 36; anchors.verticalCenter: parent.verticalCenter; visible: !drive.modelData.removable; scale: 0.62; transformOrigin: Item.Left }
                                Column {
                                    x: 80; anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 90
                                    spacing: 3
                                    Text {
                                        width: parent.width; elide: Text.ElideRight
                                        text: drive.modelData.model + (drive.modelData.label ? " · " + drive.modelData.label : "")
                                        color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                                    }
                                    Row {
                                        spacing: 8
                                        Rectangle {
                                            visible: drive.usedPart >= 0
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 60; height: 6; radius: Look.square ? 0 : 3
                                            color: page.k.track; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                            Rectangle { width: parent.width * drive.usedPart; height: parent.height; radius: parent.radius; color: Look.dsk.winUsed }
                                        }
                                        Text {
                                            text: drive.modelData.free >= 0 ? qsTr("%1 free · %2").arg(Setup.gb(drive.modelData.free)).arg(drive.modelData.kind)
                                                                            : qsTr("%1 · %2").arg(Setup.gb(drive.modelData.size)).arg(drive.modelData.kind)
                                            color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                                        }
                                    }
                                }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.target = drive.modelData.path }
                            }
                        }
                        Btn {
                            text: Setup.loading ? qsTr("Looking…") : qsTr("Look again")
                            enabled: !Setup.loading
                            onClicked: Setup.refresh()
                        }
                    }
                }
            }

            // Copying, or copied
            Deep {
                id: card
                visible: page.running || page.done
                width: parent.width
                height: 150
                hue: page.done ? Look.doneHue : Look.installHue
                rings: [{ right: -60, top: -90, size: 240, width: 24 }]
                Column {
                    x: 24; y: 22
                    width: parent.width - 48
                    spacing: 10
                    Text {
                        text: page.done ? qsTr("DONE IN %1 MIN %2 S").arg(Math.floor(Setup.elapsed / 60)).arg(Setup.elapsed % 60)
                                        : Setup.stage === "unlock" ? qsTr("OPENING YOUR FILES") : Setup.stage === "measure" ? qsTr("ADDING UP") : qsTr("COPYING · %1%").arg(Setup.stagePct)
                        color: card.d.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                    }
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: page.done ? (page.copied.skipped > 0 ? qsTr("Copied, except %1 %2").arg(page.copied.skipped).arg(page.plural(page.copied.skipped, qsTr("file the drive couldn’t take"), qsTr("files the drive couldn’t take"))) : qsTr("Everything is copied"))
                                        : Setup.message
                        color: card.d.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
                    }
                    Rectangle {
                        width: parent.width; height: 8
                        radius: Look.square ? 0 : 4
                        color: card.d.track
                        Rectangle { width: parent.width * Math.max(0.01, (page.done ? 100 : Setup.stage === "copy" ? Setup.stagePct : 2) / 100); height: parent.height; radius: parent.radius; color: card.d.fill }
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: page.done ? qsTr("You can take the drive out. Open the folder “%1” on another computer to find everyone’s folders.").arg(page.copied.folder || "")
                                        : qsTr("Read-only from %1. Keep the drive plugged in until it’s done.").arg(page.disk ? page.disk.model : "")
                        color: card.d.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            // Something went wrong (not the key: that's said under the field)
            Tile {
                visible: page.failed
                big: true
                width: parent.width
                height: failText.implicitHeight + 28
                color: Look.tone.bad.soft
                edge: Look.tone.bad.line
                PathIcon { x: 14; y: 14; size: 18; lineWidth: 2.2; path: "M12 3l9.5 17h-19z M12 10v4.5 M12 17.5h.01"; color: Look.tone.bad.ink }
                Text {
                    id: failText
                    x: 44; y: 14
                    width: parent.width - 60
                    wrapMode: Text.Wrap
                    text: Setup.error
                    color: Look.tone.bad.ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
            }
        }
    }

    function start() {
        if (!page.disk || !page.chosen) return
        const secret = page.key
        page.key = ""
        page.showKey = false
        Setup.copyFiles(page.disk.path, page.target, secret)
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        text: page.done ? qsTr("Zirah on %1 is as it was.").arg(page.disk ? page.disk.model : "")
              : page.running ? qsTr("Copying can take a while: about a minute for each 5 GB on a USB 3 drive.")
              : !page.chosen ? qsTr("Plug in a drive to copy to.")
              : qsTr("Nothing on %1 changes. The copy goes into a new folder on %2.").arg(page.disk ? page.disk.model : "").arg(page.chosen.model)
        Btn {
            text: qsTr("Back")
            enabled: !page.running
            onClicked: { Setup.reset(); page.host.step = "repair" }
        }
        Btn {
            id: copyBtn
            visible: !page.done
            text: qsTr("Copy files")
            kind: "primary"
            pad: 20
            enabled: !!page.disk && !!page.chosen && !page.running && (page.fx.encrypted === false || page.key !== "")
            onClicked: page.start()
        }
        Btn {
            visible: page.done
            text: qsTr("Done")
            kind: "primary"
            pad: 20
            onClicked: { Setup.reset(); page.host.step = "repair" }
        }
    }
}
