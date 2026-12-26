import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Files

// The sidebar panel: places with Zirah's illustrated folders, the drives
// that are plugged in (how full, eject; open, format), the Trash and the
// Computer; at the bottom, this computer's disk: free space and whether
// it's encrypted.
Item {
    id: side
    required property var host
    required property string currentPath
    signal placeClicked(string path)
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property color ring: mono ? t.sideText : t.accent
    // A solid selection colour (Gel, the classic themes, Mono), not a tint
    readonly property bool strongSel: Qt.color(t.selBg).a > 0.9 || t.selGrad.length === 2

    component SectionLabel: Text {
        leftPadding: 10; topPadding: 14; bottomPadding: 5
        // No taller than a line of Latin letters: Nastaliq's tall lines (Urdu)
        // made each heading higher, and at the window's first size Computer
        // ended up half under the disk card (27 Dec 2026). The letters keep
        // their size; only the empty room above them goes.
        height: Math.min(implicitHeight, Math.round(Theme.fs(11.5) * 1.25) + topPadding + bottomPadding)
        verticalAlignment: Text.AlignBottom
        color: side.t.sideMuted
        font.family: side.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
        font.letterSpacing: 0.2
    }

    // Where a folder is dropped to pin it (folders only; files are left alone)
    component PinTarget: Rectangle {
        id: target
        readonly property bool empty: FileOps.pins.length === 0
        width: parent ? parent.width : 0
        // (its words on two lines in Urdu touched the border: it grows to fit them)
        height: empty ? Math.max(46, pinWords.implicitHeight + 10) : 28
        radius: side.square ? 0 : 8
        color: pinDrop.ok ? (side.mono ? side.t.sideHover : Qt.rgba(Qt.color(side.t.accent).r, Qt.color(side.t.accent).g, Qt.color(side.t.accent).b, 0.14)) : "transparent"
        border.width: 1
        border.color: pinDrop.ok ? side.ring : (side.mono ? side.t.sideText : Qt.rgba(Qt.color(side.t.sideMuted).r, Qt.color(side.t.sideMuted).g, Qt.color(side.t.sideMuted).b, 0.35))
        opacity: pinDrop.ok || empty ? 1 : 0.75
        Text {
            id: pinWords
            anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: pinDrop.ok ? qsTr("Pin it here") : target.empty ? qsTr("Drag a folder here to pin it") : qsTr("+ Drop a folder to pin it")
            color: pinDrop.ok ? side.t.sideText : side.t.sideMuted
            font.family: side.t.font; font.pixelSize: Theme.fs(11.5)
        }
        DropArea {
            id: pinDrop
            anchors.fill: parent
            keys: ["text/uri-list"]
            property bool ok: false
            onEntered: (drag) => { ok = FileOps.localPaths(drag.urls).some(p => FileOps.isDir(p)); if (!ok) drag.accepted = false }
            onExited: ok = false
            onDropped: (drop) => {
                ok = false
                const dirs = FileOps.localPaths(drop.urls).filter(p => FileOps.isDir(p))
                for (const d of dirs) { const why = FileOps.pin(d); if (why) { side.host.toast(why); break } }
                drop.accept(Qt.CopyAction)   // (nothing moves: the folder stays where it is)
            }
        }
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("Pinned folders: drag a folder here to pin it")
    }

    // The row's look: lit when it's where you are, when hovered, when something it takes is over it
    component RowFace: Rectangle {
        id: face
        property bool on: false
        property bool hovered: false
        property bool dropping: false
        anchors.fill: parent
        radius: side.square ? 0 : 8
        readonly property color flat: on ? side.t.selBg : (hovered ? side.t.sideHover : "transparent")
        gradient: Gradient {
            GradientStop { position: 0; color: face.on && side.t.selGrad.length === 2 ? side.t.selGrad[0] : face.flat }
            GradientStop { position: 1; color: face.on && side.t.selGrad.length === 2 ? side.t.selGrad[1] : face.flat }
        }
        Rectangle {
            visible: face.dropping
            anchors.fill: parent
            radius: parent.radius
            color: side.mono ? "#FFFFFF" : Qt.rgba(Qt.color(side.t.accent).r, Qt.color(side.t.accent).g, Qt.color(side.t.accent).b, 0.14)
            border.width: 2; border.color: side.ring
        }
    }

    // A place's picture: Zirah's illustrated icon, or its line drawing on a tile
    component PlaceIcon: Item {
        property string fx: ""
        property string line: ""
        property string fg: "#475569"
        property string bg: "#E2E8F0"
        width: 20; height: 20
        FxIcon { id: pic; anchors.fill: parent; size: 20; iconId: parent.fx; visible: available }
        IconTile { anchors.fill: parent; visible: !pic.available; size: 20; path: parent.line; fg: parent.fg; bg: parent.bg }
    }

    component PlaceRow: Item {
        id: row
        required property var modelData
        readonly property bool on: side.currentPath === modelData.path
        readonly property bool apps: modelData.path === "applications:"
        readonly property bool trash: modelData.path === FileOps.trashPath
        // While this computer is lent (src/lend), Home is the borrower's things: "Alex’s things"
        readonly property string shown: Lend.borrower && Lend.name !== "" && modelData.path === FileOps.homePath ? qsTr("%1’s things").arg(Lend.name) : modelData.label
        width: parent ? parent.width : 0
        height: Math.max(32, Theme.fs(13) + 18)
        Accessible.role: Accessible.Button
        Accessible.name: shown
        Accessible.checked: on
        RowFace { on: row.on; hovered: mouse.containsMouse; dropping: drop.ok }
        Row {
            x: 9; anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            opacity: row.modelData.missing ? 0.45 : 1
            PlaceIcon {
                anchors.verticalCenter: parent.verticalCenter
                fx: row.modelData.fx || ""; line: row.modelData.icon; fg: row.modelData.fg || "#475569"; bg: row.modelData.bg || "#E2E8F0"
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: row.shown
                textFormat: Text.PlainText
                color: row.on ? side.t.selText : side.t.sideText
                font.family: side.t.font; font.pixelSize: Theme.fs(13)
                font.weight: row.on ? Font.DemiBold : Font.Normal
            }
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: (e) => {
                if (e.button === Qt.RightButton) { const p = mapToItem(side.host.popupMenu, e.x, e.y); side.host.placeMenu(p.x, p.y, row.modelData) }
                else side.placeClicked(row.modelData.path)
            }
        }

        // Applications takes software packages (they install, after the
        // installer's question); the Trash takes apps (they uninstall, after
        // the shell's) and files; the folders take files (moved there, or
        // copied from another disk)
        DropArea {
            id: drop
            anchors.fill: parent
            keys: row.apps ? ["text/uri-list"] : (row.trash ? ["application/x-zirah-app", "text/uri-list"] : ["text/uri-list"])
            property bool ok: false
            onEntered: (drag) => {
                if (row.apps) ok = FileOps.packagesIn(drag.urls).length > 0
                else if (row.trash) ok = drag.formats.indexOf("application/x-zirah-app") >= 0 || FileOps.localPaths(drag.urls).some(p => !p.startsWith(FileOps.trashPath + "/"))
                else ok = FileOps.canTransfer(FileOps.localPaths(drag.urls), row.modelData.path)
                if (!ok) drag.accepted = false
            }
            onExited: ok = false
            onDropped: (drop) => {
                ok = false
                if (row.apps) {
                    const pkgs = FileOps.packagesIn(drop.urls)
                    if (!pkgs.length) return
                    drop.accept(Qt.CopyAction)
                    side.host.installPackages(pkgs)
                    return
                }
                if (row.trash && drop.formats.indexOf("application/x-zirah-app") >= 0) {
                    const id = drop.getDataAsString("application/x-zirah-app")
                    drop.accept(Qt.MoveAction)
                    const why = id ? FileOps.uninstallApp(id) : ""
                    if (why) side.host.toast(why)
                    return
                }
                if (side.host.dropInto(drop.urls, row.modelData.path)) drop.accept(Qt.MoveAction)
            }
        }
    }

    // A slim bar: how full a disk is (amber past 90 %)
    component Fullness: Rectangle {
        id: fullness
        property real used: 0
        property bool onSelection: false    // drawn on the selection colour: in its text colour
        readonly property color ink: onSelection ? side.t.selText : side.t.sideText
        height: 4
        radius: side.square ? 0 : 2
        color: side.mono ? "transparent" : (onSelection ? Qt.rgba(Qt.color(ink).r, Qt.color(ink).g, Qt.color(ink).b, 0.3)
                                                        : (side.t.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1)))
        border.width: side.mono ? 1 : 0
        border.color: ink
        Rectangle {
            width: Math.max(parent.height, parent.width * Math.min(1, parent.used)); height: parent.height
            radius: parent.radius
            color: side.mono || fullness.onSelection ? fullness.ink : (parent.used > 0.9 ? side.t.warnDot : side.t.accent)
        }
    }

    // A drive: open ones show how full they are and an eject button; one
    // that isn't open yet (ext4 isn't opened by itself) opens with a click;
    // a blank one asks to be formatted. Right-click: Open, Format…, Eject.
    component DriveRow: Item {
        id: drive
        required property var modelData
        readonly property bool open: modelData.state === "open"
        readonly property bool blank: modelData.state === "blank"
        readonly property bool locked: modelData.state === "locked"
        readonly property string busy: modelData.busy || ""
        readonly property bool on: open && (side.currentPath === modelData.path || side.currentPath.startsWith(modelData.path + "/"))
        readonly property bool here: open && side.currentPath === modelData.path   // lit with the selection colour
        readonly property bool inked: here && side.strongSel                       // so its bar and words take the selection's text colour
        readonly property string status: busy === "ejecting" ? qsTr("Ejecting…")
                                       : busy === "opening" ? qsTr("Opening…")
                                       : busy === "formatting" ? qsTr("Formatting…")
                                       : open ? qsTr("%1 free").arg(modelData.freeText)
                                       : blank ? qsTr("Needs formatting")
                                       : locked ? qsTr("Locked")
                                       : qsTr("Click to open")
        width: parent ? parent.width : 0
        height: Theme.fs(13) + Theme.fs(11) + 30
        Accessible.role: Accessible.Button
        Accessible.name: open ? qsTr("%1, %2 free").arg(modelData.name).arg(modelData.freeText)
                              : blank ? qsTr("%1, %2").arg(modelData.name).arg(status)
                              : qsTr("%1, %2, %3, %4").arg(modelData.name).arg(modelData.fsText).arg(modelData.totalText).arg(status)
        RowFace { on: drive.here; hovered: driveMouse.containsMouse; dropping: driveDrop.ok }
        MouseArea {
            id: driveMouse
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: (e) => {
                if (e.button === Qt.RightButton) {
                    const p = mapToItem(side.host.popupMenu, e.x, e.y)
                    side.host.driveMenu(p.x, p.y, drive.modelData)
                } else if (drive.busy === "") {
                    if (drive.open) side.placeClicked(drive.modelData.path)
                    else if (drive.blank) side.host.formatDrive(drive.modelData)
                    else if (drive.locked) side.host.unlockDrive(drive.modelData)
                    else side.host.openDrive(drive.modelData)
                }
            }
        }
        FileIcon {
            id: driveIcon
            x: 9 - 24; y: Math.round((parent.height - 56) / 2)
            kind: "drive"
            scale: 0.4
            opacity: drive.open ? 1 : 0.55
        }
        // A padlock on a password-protected drive
        Rectangle {
            visible: drive.modelData.encrypted === true
            x: 22; y: Math.round(parent.height / 2) + 1
            width: 14; height: 14; radius: side.square ? 0 : 7
            color: side.mono ? side.t.sideText : (drive.locked ? side.t.warnDot : side.t.okDot)
            PathIcon {
                anchors.centerIn: parent
                size: 9; lineWidth: 2.2
                path: drive.locked ? "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3" : "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0"
                color: side.mono ? side.t.sideBg || "#FFFFFF" : "#FFFFFF"
            }
        }
        Column {
            x: 39; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - (eject.visible ? eject.width : 0) - (healthDot.visible ? 15 : 0) - 10
            spacing: 4
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: drive.modelData.name
                color: drive.here ? side.t.selText : side.t.sideText
                font.family: side.t.font; font.pixelSize: Theme.fs(13)
                font.weight: drive.on ? Font.DemiBold : Font.Normal
            }
            Fullness { visible: drive.open; width: parent.width; used: drive.modelData.used; onSelection: drive.inked }
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: drive.status
                color: drive.inked ? side.t.selText : side.t.sideMuted
                opacity: drive.inked ? 0.85 : 1
                font.family: side.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        // A drive that needs care (Zirah's disk watcher): a dot in its colour; Hardware › Storage says why
        Rectangle {
            id: healthDot
            visible: drive.modelData.health === "warn" || drive.modelData.health === "bad"
            anchors.right: eject.visible ? eject.left : parent.right; anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            width: 9; height: 9; radius: side.square ? 0 : 4.5
            color: side.mono ? side.t.sideText : drive.modelData.health === "bad" ? (side.t.danger || "#DC2626") : side.t.warnDot
            Accessible.role: Accessible.Button
            Accessible.name: drive.modelData.healthText || ""
            MouseArea { id: healthMouse; anchors.fill: parent; anchors.margins: -5; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: FileOps.healthDetails(drive.modelData.healthKey || "") }
            HoverTip { target: healthDot; hovered: healthMouse.containsMouse; text: drive.modelData.healthText || "" }
        }
        Rectangle {
            id: eject
            visible: drive.modelData.drive !== "" && !drive.modelData.key.startsWith("format:")
            anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
            width: 26; height: 26; radius: side.square ? 0 : 13
            color: ejectMouse.containsMouse ? (side.mono ? side.t.sideHover : (side.t.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.09))) : "transparent"
            opacity: drive.busy !== "" ? 0.4 : 1
            PathIcon {
                anchors.centerIn: parent
                size: 15; lineWidth: 2
                path: "M12 5.5l6.5 7.5h-13z M5.5 18h13"
                color: drive.inked ? side.t.selText : side.t.sideText
            }
            MouseArea {
                id: ejectMouse
                anchors.fill: parent
                hoverEnabled: true
                enabled: drive.busy === ""
                onClicked: side.host.ejectDrive(drive.modelData)
            }
            HoverTip { target: eject; hovered: ejectMouse.containsMouse; text: qsTr("Eject %1").arg(drive.modelData.name) }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Eject %1").arg(drive.modelData.name)
        }
        DropArea {
            id: driveDrop
            anchors.fill: parent
            keys: ["text/uri-list"]
            property bool ok: false
            onEntered: (drag) => { ok = drive.open && drive.busy === "" && FileOps.canTransfer(FileOps.localPaths(drag.urls), drive.modelData.path); if (!ok) drag.accepted = false }
            onExited: ok = false
            onDropped: (drop) => { ok = false; if (side.host.dropInto(drop.urls, drive.modelData.path)) drop.accept(Qt.CopyAction) }
        }
    }

    Flickable {
        id: scroller
        anchors.top: parent.top; anchors.bottom: diskCard.top; anchors.bottomMargin: 6
        width: parent.width
        clip: true
        contentHeight: column.height + 16
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height

        Column {
            id: column
            x: 10; y: 4
            width: scroller.width - 20
            spacing: 2

            SectionLabel { text: qsTr("Places") }
            Repeater { model: FileOps.places.filter(p => p.section === "places"); delegate: PlaceRow {} }
            // While this computer is lent: the owner's files, there but walled off (src/lend).
            // Not a place: nothing to click, nothing dropped on it.
            Column {
                id: walled
                visible: Lend.borrower
                width: parent.width
                Rectangle {
                    x: 4; width: parent.width - 8; height: 1
                    color: side.t.sideMuted; opacity: side.mono ? 1 : 0.25
                }
                Item { width: 1; height: 6 }
                // A Partner's folder of the owner's, to look at ("Sam’s Photos", status.share)
                Item {
                    id: shared
                    readonly property string name: Lend.status.share || ""
                    readonly property string path: name !== "" ? FileOps.homePath + "/" + name : ""
                    readonly property bool on: path !== "" && side.currentPath === path
                    visible: name !== ""
                    width: parent.width
                    height: visible ? Math.max(32, Theme.fs(13) + 18) : 0
                    Accessible.role: Accessible.Button
                    Accessible.name: name
                    Accessible.description: sharedWhy.text
                    RowFace { on: shared.on; hovered: sharedMouse.containsMouse; dropping: false }
                    Row {
                        x: 9; anchors.verticalCenter: parent.verticalCenter
                        spacing: 10
                        PlaceIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            fx: ""; line: "M2.5 12s3.5-6.5 9.5-6.5 9.5 6.5 9.5 6.5-3.5 6.5-9.5 6.5S2.5 12 2.5 12z M12 9a3 3 0 1 0 0.01 0"; fg: "#8A5A12"; bg: "#F5E6C8"
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: walled.width - 9 - 10 - 30
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            text: shared.name
                            color: shared.on ? side.t.selText : side.t.sideText
                            font.family: side.t.font; font.pixelSize: Theme.fs(13)
                            font.weight: shared.on ? Font.DemiBold : Font.Normal
                        }
                    }
                    MouseArea { id: sharedMouse; anchors.fill: parent; hoverEnabled: true; onClicked: side.placeClicked(shared.path) }
                }
                Text {
                    id: sharedWhy
                    visible: shared.visible
                    x: 9; width: parent.width - 18
                    wrapMode: Text.Wrap
                    lineHeight: 1.35
                    textFormat: Text.PlainText
                    text: qsTr("Shared by %1 to look at. %2 can’t change or delete them.").arg(Lend.ownerFirst).arg(Lend.name)
                    color: side.t.sideMuted
                    font.family: side.t.font; font.pixelSize: Theme.fs(11)
                    bottomPadding: 4
                }
                Item {
                    width: parent.width
                    height: Math.max(30, Theme.fs(12.5) + 16)
                    opacity: 0.8
                    Accessible.role: Accessible.StaticText
                    Accessible.name: walledName.text + ". " + walledWhy.text
                    Row {
                        x: 9; anchors.verticalCenter: parent.verticalCenter
                        spacing: 9
                        PathIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 15; lineWidth: 2
                            path: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3"
                            color: side.t.sideMuted
                        }
                        Text {
                            id: walledName
                            anchors.verticalCenter: parent.verticalCenter
                            width: walled.width - 9 - 15 - 9 - 6
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            text: qsTr("%1’s files").arg(Lend.ownerFirst)
                            color: side.t.sideMuted
                            font.family: side.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                    }
                }
                Text {
                    id: walledWhy
                    Accessible.ignored: true
                    x: 9; width: parent.width - 18
                    wrapMode: Text.Wrap
                    lineHeight: 1.35
                    text: qsTr("Walled off. This account can’t open them.")
                    color: side.t.sideMuted
                    font.family: side.t.font; font.pixelSize: Theme.fs(11)
                }
                Item { width: 1; height: 6 }
            }
            SectionLabel { text: qsTr("Pinned") }
            Repeater { model: FileOps.pins; delegate: PlaceRow {} }
            Item { width: 1; height: FileOps.pins.length ? 4 : 0 }
            PinTarget {}
            // Zirah for Mac: folders the Mac shares (Shared folders in the Mac app)
            SectionLabel { visible: FileOps.macFolders.length > 0; text: qsTr("Mac") }
            Repeater { model: FileOps.macFolders; delegate: PlaceRow {} }
            SectionLabel { visible: FileOps.drives.length > 0; text: qsTr("Drives") }
            Repeater { model: FileOps.drives; delegate: DriveRow {} }
            // Cloud drives (src/clouds): Google Drive, OneDrive, Nextcloud…, how full, what they're doing
            CloudSection { width: parent.width; host: side.host; currentPath: side.currentPath; onDriveClicked: (path) => side.placeClicked(path) }
            SectionLabel { text: qsTr("Other") }
            Repeater { model: FileOps.places.filter(p => p.section === "other"); delegate: PlaceRow {} }
        }
    }
    ScrollBar {
        flickable: scroller
        anchors.right: parent.right; anchors.rightMargin: 1
        y: scroller.y + 2; height: scroller.height - 4
    }

    // This computer's disk: how full, and whether it's encrypted (the disk's
    // real state, not a promise: development images are not encrypted)
    Rectangle {
        id: diskCard
        anchors.bottom: parent.bottom; anchors.bottomMargin: 10
        x: 10; width: parent.width - 20
        height: diskColumn.height + 22
        radius: side.square ? 0 : 10
        readonly property bool classic: side.t.bevel === true
        // This disk needs care (Zirah's disk watcher): the card turns red (or amber), with a line that says so
        readonly property string care: FileOps.disk.health || ""
        readonly property color careInk: care === "bad" ? (side.t.danger || "#DC2626") : (side.t.dark ? "#FBBF24" : "#B45309")
        color: side.mono ? "transparent" : (classic ? side.t.cardBg : (side.t.dark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(1, 1, 1, side.t.style === "frosted" ? 0.55 : 0.6)))
        border.width: care !== "" ? 1.5 : 1
        border.color: side.mono ? side.t.sideText : care !== "" ? careInk : (classic ? side.t.cardBorder : (side.t.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)))
        Rectangle {   // the classic themes' bevel
            visible: diskCard.classic
            anchors.fill: parent; anchors.margins: 1
            color: "transparent"; border.width: 1; border.color: side.t.bevelLight
        }
        visible: FileOps.disk.total !== undefined
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("%1 free of %2. %3").arg(FileOps.disk.freeText || "").arg(FileOps.disk.totalText || "")
                         .arg(FileOps.diskEncrypted ? qsTr("Disk encrypted") : FileOps.macFileVault ? qsTr("Locked by FileVault on your Mac") : qsTr("Disk not encrypted"))
        Column {
            id: diskColumn
            x: 12; y: 11
            width: parent.width - 24
            spacing: 7
            Item {
                width: parent.width; height: diskTitle.implicitHeight
                Text {
                    id: diskTitle
                    width: parent.width - (diskTotal.visible ? diskTotal.implicitWidth + 6 : 0)
                    elide: Text.ElideRight
                    text: qsTr("%1 free").arg(FileOps.disk.freeText || "")
                    color: side.t.sideText
                    font.family: side.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                }
                Text {
                    id: diskTotal
                    // (left out when both don't fit: at Larger text in the narrowest
                    // window "35 GB f…" lost its word, 25 Dec 2026; the bar shows it)
                    visible: diskTitle.implicitWidth + 6 + implicitWidth <= parent.width
                    anchors.right: parent.right; anchors.baseline: diskTitle.baseline
                    text: qsTr("of %1").arg(FileOps.disk.totalText || "")
                    color: side.t.sideMuted
                    font.family: side.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            Fullness { width: parent.width; used: FileOps.disk.used || 0 }
            Row {
                spacing: 5
                PathIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 13; lineWidth: 2
                    // In Zirah for Mac, FileVault on the Mac keeps Zirah's disk (a file there) locked
                    readonly property bool locked: FileOps.diskEncrypted || FileOps.macFileVault
                    color: locked ? (side.mono ? side.t.sideText : side.t.okDot) : side.t.warnDot
                    path: locked ? "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3" : "M6 11h12v9H6z M8 11V8a4 4 0 0 1 7.5-2"
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: diskColumn.width - 18
                    elide: Text.ElideRight
                    text: FileOps.diskEncrypted ? qsTr("Disk encrypted")
                        : FileOps.macFileVault ? qsTr("Locked by FileVault on your Mac")
                        : FileOps.onMac ? qsTr("Turn on FileVault on your Mac") : qsTr("Disk not encrypted")
                    color: side.t.sideMuted
                    font.family: side.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            Row {
                visible: diskCard.care !== ""
                spacing: 5
                PathIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 13; lineWidth: 2
                    color: side.mono ? side.t.sideText : diskCard.careInk
                    path: "M12 4l9 16H3z M12 10v4 M12 17h.01"
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: diskColumn.width - 18
                    wrapMode: Text.Wrap
                    text: diskCard.care === "bad" ? qsTr("May fail soon: back up now") : (FileOps.disk.healthText || "")
                    color: side.mono ? side.t.sideText : diskCard.careInk
                    font.family: side.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                    font.underline: careMouse.containsMouse
                    MouseArea { id: careMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: FileOps.healthDetails(FileOps.disk.healthKey || "") }
                }
            }
        }
    }
}
