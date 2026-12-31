import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Files
import Zirah.Clouds

// The details pane: a big preview of what's chosen, its name and kind,
// quick actions, and what's known about it (size, dates, where it is,
// what opens it; for a folder what's inside and how much space that
// takes). With nothing chosen, the folder itself; with several, a little
// stack of them and their total size.
Item {
    id: pane
    required property var host
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property var fm: host.folderModel
    readonly property var sel: host.selection
    readonly property int count: sel.length
    readonly property bool apps: fm.isApps
    readonly property bool trash: fm.isTrash
    // The chosen row's roles (looked up again when the folder changes)
    property int revision: 0
    readonly property var item: {
        revision
        if (count !== 1 || host.selectedRow < 0) return null
        const m = fm.itemAt(host.selectedRow)
        return m && m.path ? m : null
    }
    readonly property var info: details.info
    readonly property bool real: info.exists === true

    // (nothing is looked at while the pane is hidden)
    ItemDetails {
        id: details
        path: !pane.host.detailsShown ? "" : pane.count === 1 ? (pane.apps ? "" : pane.sel[0]) : (pane.count === 0 && !pane.apps ? pane.fm.path : "")
    }
    Connections {
        target: pane.fm
        function onContentsChanged() { pane.revision++; if (pane.count === 1) details.reload() }
    }

    // The place's own picture when nothing is chosen (Home, Pictures, the Trash…)
    readonly property var place: {
        const p = fm.path
        for (const x of FileOps.places) if (x.path === p) return x
        for (const d of FileOps.drives) if (d.path && d.path === p) return { fx: "", drive: true, label: d.name }
        return null
    }
    // The drive whose top folder this is (its file system, eject, format)
    readonly property var driveHere: {
        if (count !== 0 || !fm.path) return null
        for (const d of FileOps.drives) if (d.state === "open" && d.path === fm.path) return d
        return null
    }

    // What the pane says, for each case
    readonly property string title: count === 0 ? fm.title
                                   : count === 1 ? (item ? item.name : "")
                                   : qsTr("%1 items").arg(count)
    readonly property var measured: count > 1 ? fm.measure(sel) : ({})
    readonly property string subtitle: {
        if (count === 0) return apps ? qsTr("Your installed apps") : (trash ? qsTr("Deleted things wait here")
                                : (place && place.drive ? qsTr("Drive") : qsTr("Folder")))
        if (count === 1) return item ? (item.kindLabel || "") : ""
        const parts = []
        if (measured.folders) parts.push(measured.folders === 1 ? qsTr("1 folder") : qsTr("%1 folders").arg(measured.folders))
        if (measured.files) parts.push(measured.files === 1 ? qsTr("1 file") : qsTr("%1 files").arg(measured.files))
        return parts.join(", ")
    }
    readonly property var rows: {
        const list = []
        const add = (label, value, link) => { if (value) list.push({ label: label, value: value, link: link || "" }) }
        if (count > 1) {
            if (measured.files) add(qsTr("Size"), measured.folders ? qsTr("%1, and what the folders hold").arg(measured.sizeText) : measured.sizeText)
            return list
        }
        if (count === 0 && apps) {
            add(qsTr("Installed"), fm.count === 1 ? qsTr("1 app") : qsTr("%1 apps").arg(fm.count))
            add(qsTr("Tip"), qsTr("Drag an app to the Trash to uninstall it, or a software package here to install it."))
            return list
        }
        if (count === 1 && item && apps) {
            add(qsTr("About"), item.mime)
            add(qsTr("Installed"), item.modifiedText)
            return list
        }
        if (!real) return list
        if (count === 1 && trash) add(qsTr("Came from"), item ? item.sub.replace(/^From /, "") : "")
        if (info.isDir) {
            add(qsTr("Holds"), info.itemsText)
            add(qsTr("Size"), details.measuring ? qsTr("Working it out…") : details.contentsSize)
            add(qsTr("Inside"), details.measuring ? "" : details.contentsText)
        } else {
            add(qsTr("Size"), info.sizeText)
            add(item && item.kind === "image" ? qsTr("Dimensions") : qsTr("Pages"), details.extraText)
        }
        if (trash && count === 1) add(qsTr("Deleted"), item ? item.modifiedText : "")
        else if (!(trash && count === 0)) {
            add(qsTr("Modified"), info.modified)
            add(qsTr("Created"), info.created)
        }
        if (!trash) add(qsTr("Where"), info.where, count === 1 && item && item.where ? "reveal" : "")
        add(qsTr("Opens with"), info.opensWith)
        // Its marks (src/once): where from, which opens the whole story, and when
        const from = count === 1 && !trash && item && !item.isDir ? FileOps.cameFrom(sel[0]) : ({ known: false })
        if (from.known) {
            add(qsTr("Came from"), from.line, "origin")
            add(from.kind === "nearby" || from.kind === "remote" ? qsTr("Received") : qsTr("Saved"), [info.arrived, from.check].filter(x => !!x).join(" · "))
        }
        add(qsTr("Links to"), info.linksTo)
        if (count === 0 && host.volume.freeText) add(qsTr("Free space"), qsTr("%1 of %2").arg(host.volume.freeText).arg(FileOps.sizeText(host.volume.total)))
        if (count === 1 && item && item.tags && item.tags.length)
            add(qsTr("Tags"), item.tags.map(k => FileOps.tagColors.find(c => c.key === k).label).join(", "))
        if (driveHere) {
            add(qsTr("Format"), driveHere.fsText)
            add(qsTr("Drive"), driveHere.driveText)
        }
        if (info.readOnly && !trash && fm.path !== "/") add(qsTr("Access"), qsTr("Read only"))
        return list
    }
    readonly property var actions: {
        const open = { id: "open", label: qsTr("Open"), icon: "M14 4h6v6 M20 4l-9 9 M18 14v5a1 1 0 0 1-1 1H5a1 1 0 0 1-1-1V7a1 1 0 0 1 1-1h5" }
        const trashIt = { id: "trash", label: pane.host.inCloud ? qsTr("Delete") : qsTr("Trash", "button: move to the Trash"), icon: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13 M10 11v6 M14 11v6", danger: true }
        if (count === 0) {
            if (apps || fm.isRecent || fm.isNetwork) return []
            if (trash) return FileOps.trashEmpty ? [] : [{ id: "empty", label: qsTr("Empty", "button: empty the bin"), icon: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13", danger: true }]
            const here = [{ id: "newfolder", label: qsTr("New Folder"), icon: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z M12 10.5v5 M9.5 13h5" }]
            if (FileOps.canPaste) here.push({ id: "paste", label: qsTr("Paste"), icon: "M9 4h6v3H9z M7 5H5v15h14V5h-2" })
            if (driveHere) {
                here.push({ id: "eject", label: qsTr("Eject"), icon: "M12 5.5l6.5 7.5h-13z M5.5 18h13", enabled: !driveHere.busy })
                here.push({ id: "format", label: qsTr("Format"), icon: "M8 20h12 M4.5 15.5l9.5-9.5l5 5l-9 9H8.5z M10 10l5 5", danger: true, enabled: driveHere.canFormat })
            }
            return here
        }
        if (apps) return count === 1 ? [open, { id: "uninstall", label: qsTr("Uninstall"), icon: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13", danger: true }] : []
        if (trash) return [{ id: "restore", label: qsTr("Put Back"), icon: "M9 14L4 9l5-5 M4 9h11a5 5 0 0 1 0 10h-3" },
                           { id: "delete", label: qsTr("Delete"), icon: "M6 6l12 12 M18 6L6 18", danger: true }]
        if (count > 1) return [{ id: "copy", label: qsTr("Copy"), icon: "M8 8h11v12H8z M5 16V4h11" }, trashIt]
        const list = [open]
        if (item && item.where) list.push({ id: "reveal", label: qsTr("Show in Folder"), icon: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z M10 13h6 M13 10l3 3l-3 3" })
        list.push({ id: "rename", label: qsTr("Rename"), icon: "M4 20h4L19 9l-4-4L4 16z M13.5 6.5l4 4" })
        list.push(trashIt)
        return list
    }
    // The window's commands (Main.qml's run); a drive's are this drive's
    function act(id) {
        switch (id) {
        case "eject": host.ejectDrive(driveHere); break
        case "format": host.formatDrive(driveHere); break
        case "newfolder": host.run("newFolder"); break
        default: host.run(id)
        }
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        clip: true
        contentHeight: column.height + 28
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height

        Column {
            id: column
            x: 16; y: 16
            width: pane.width - 32
            spacing: 0

            // ---- the preview ----
            Rectangle {
                id: stage
                width: parent.width
                height: Math.round(Math.min(230, Math.max(150, width * 0.78)))
                radius: pane.square ? 0 : 12
                readonly property bool classic: pane.t.bevel === true
                color: pane.mono ? pane.t.cBg : (classic ? pane.c.bg : (pane.t.dark ? Qt.rgba(1, 1, 1, 0.045) : Qt.rgba(1, 1, 1, pane.t.style === "frosted" ? 0.6 : 0.75)))
                border.width: 1
                border.color: pane.mono ? pane.t.cText : (classic ? pane.t.bevelLight : (pane.t.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)))
                // A soft light in the middle, so the picture sits on something
                Rectangle {
                    visible: !pane.mono && !pane.square
                    anchors.centerIn: parent
                    width: parent.width * 0.62; height: width; radius: width / 2
                    color: Qt.rgba(Qt.color(pane.t.accent).r, Qt.color(pane.t.accent).g, Qt.color(pane.t.accent).b, pane.t.dark ? 0.07 : 0.06)
                }
                Item {   // bevel in the classic themes: sunk in
                    visible: pane.t.bevel === true
                    anchors.fill: parent
                    Rectangle { width: parent.width; height: 1; color: pane.t.bevelDark }
                    Rectangle { width: 1; height: parent.height; color: pane.t.bevelDark }
                }

                // Nothing chosen: the place itself
                Item {
                    visible: pane.count === 0
                    anchors.centerIn: parent
                    width: 104; height: 104
                    FxIcon { id: placeFx; anchors.centerIn: parent; size: 96; iconId: pane.place && pane.place.fx ? pane.place.fx : ""; visible: available }
                    IconTile {
                        anchors.centerIn: parent
                        visible: !placeFx.available && !!pane.place && !pane.place.drive && !!pane.place.icon && !pane.place.fx
                        size: 84
                        path: pane.place && pane.place.icon ? pane.place.icon : ""
                        fg: pane.place && pane.place.fg ? pane.place.fg : "#475569"
                        bg: pane.place && pane.place.bg ? pane.place.bg : "#E2E8F0"
                    }
                    FileIcon {
                        anchors.centerIn: parent
                        visible: !placeFx.available && (!pane.place || pane.place.drive || !!pane.place.fx || !pane.place.icon)
                        kind: pane.trash ? "trash" : (pane.place && pane.place.drive ? "drive" : "folder")
                        scale: 1.55
                    }
                }
                // One chosen: its preview, or its drawing
                ItemIcon {
                    visible: pane.count === 1 && !!pane.item
                    anchors.centerIn: parent
                    readonly property bool big: !!pane.item && (pane.item.thumb === true)
                    width: big ? stage.width - 28 : Math.min(132, stage.width - 40)
                    height: big ? stage.height - 28 : 108
                    large: true
                    kind: pane.item ? pane.item.kind : "doc"
                    path: pane.item ? pane.item.path : ""
                    thumb: pane.item ? pane.item.thumb === true : false
                    modified: pane.item ? pane.item.modified : 0
                    iconSource: pane.item ? pane.item.icon : ""
                    appId: pane.item ? pane.item.appId : ""
                    badge: pane.item ? pane.item.badge === true : false
                    web: pane.item ? pane.item.web === true : false
                    glyph: pane.item && pane.item.isDir ? (pane.host.placeGlyphs[pane.item.path] || "") : ""
                }
                // Several: a small stack of the first three
                Item {
                    visible: pane.count > 1
                    anchors.centerIn: parent
                    width: 150; height: 120
                    Repeater {
                        model: Math.min(3, pane.count)
                        delegate: ItemIcon {
                            required property int index
                            readonly property var found: pane.fm.itemAt(pane.fm.indexOfPath(pane.sel[Math.min(2, pane.count - 1) - index]))
                            readonly property var it: found && found.path ? found : null
                            anchors.centerIn: parent
                            anchors.horizontalCenterOffset: (index - 1) * 22 * (Math.min(3, pane.count) === 2 ? 1.4 : 1)
                            anchors.verticalCenterOffset: Math.abs(index - 1) * 4
                            rotation: (index - (Math.min(3, pane.count) - 1) / 2) * 9
                            z: index === 1 ? 2 : (index === 0 ? 1 : 0)
                            width: 92; height: 78
                            kind: it ? it.kind : "doc"
                            path: it ? it.path : ""
                            thumb: it ? it.thumb === true : false
                            modified: it ? it.modified : 0
                            iconSource: it ? it.icon : ""
                            appId: it ? it.appId : ""
                            badge: it ? it.badge === true : false
                        }
                    }
                    Rectangle {
                        anchors.right: parent.right; anchors.top: parent.top
                        z: 5
                        width: Math.max(26, countText.implicitWidth + 14); height: 26
                        radius: pane.square ? 0 : 13
                        color: pane.host.selStrong
                        border.width: pane.mono ? 1 : 2
                        border.color: pane.mono ? pane.t.cBg : pane.t.sideSolid
                        Text {
                            id: countText
                            anchors.centerIn: parent
                            text: Say.digits(String(pane.count))
                            color: pane.host.selStrongText
                            font.family: pane.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold
                        }
                    }
                }
            }

            Item { width: 1; height: 14 }

            // ---- name and kind ----
            Text {
                width: parent.width
                text: pane.title
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                maximumLineCount: 3
                elide: Text.ElideRight
                color: pane.t.sideText
                font.family: pane.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Item { width: 1; height: 3 }
            Text {
                width: parent.width
                visible: text !== ""
                text: pane.subtitle
                elide: Text.ElideRight
                color: pane.t.sideMuted
                font.family: pane.t.font; font.pixelSize: Theme.fs(12.5)
            }

            // ---- quick actions ----
            Item { width: 1; height: pane.actions.length ? 16 : 0 }
            Row {
                id: actionRow
                visible: pane.actions.length > 0
                width: parent.width
                readonly property real each: pane.actions.length ? Math.floor(width / Math.max(3, pane.actions.length)) : 0
                Repeater {
                    model: pane.actions
                    delegate: Item {
                        id: action
                        required property var modelData
                        readonly property bool usable: modelData.enabled !== false
                        // The ones with a key: their tip is the window's command, "Rename (F2)"
                        readonly property string command: ({ open: "open", rename: "rename", trash: "trash", "delete": "delete", copy: "copy",
                                                             paste: "paste", newfolder: "newFolder", uninstall: "uninstall" })[modelData.id] || ""
                        width: actionRow.each; height: button.height + label.implicitHeight + 6
                        opacity: usable ? 1 : 0.4
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.label
                        Rectangle {
                            id: button
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 40; height: 40
                            radius: pane.square ? 0 : 12
                            readonly property color ink: action.modelData.danger && !pane.mono ? pane.t.danger : pane.t.sideText
                            color: pane.mono ? (actMouse.pressed ? pane.t.sideHover : pane.t.cBg)
                                 : actMouse.pressed ? (pane.t.dark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1))
                                 : actMouse.containsMouse ? (pane.t.dark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(1, 1, 1, 0.98))
                                 : (pane.t.dark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(1, 1, 1, 0.72))
                            border.width: 1
                            border.color: pane.mono ? pane.t.cText : (pane.t.dark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1))
                            Item {   // classic bevel
                                visible: pane.t.bevel === true
                                anchors.fill: parent; anchors.margins: 1
                                Rectangle { width: parent.width; height: 1; color: pane.t.bevelLight }
                                Rectangle { width: 1; height: parent.height; color: pane.t.bevelLight }
                                Rectangle { y: parent.height - 1; width: parent.width; height: 1; color: pane.t.bevelDark }
                                Rectangle { x: parent.width - 1; width: 1; height: parent.height; color: pane.t.bevelDark }
                            }
                            PathIcon {
                                anchors.centerIn: parent
                                size: 18; lineWidth: 1.9
                                path: action.modelData.icon
                                color: button.ink
                            }
                        }
                        Text {
                            id: label
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: button.height + 6
                            width: parent.width - 2
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                            text: action.modelData.label
                            color: action.modelData.danger && !pane.mono ? pane.t.danger : pane.t.sideMuted
                            font.family: pane.t.font; font.pixelSize: Theme.fs(11)
                        }
                        MouseArea {
                            id: actMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: action.usable
                            onClicked: pane.act(action.modelData.id)
                        }
                        HoverTip { target: action; hovered: actMouse.containsMouse && action.command !== ""; command: action.command; text: action.modelData.label }
                    }
                }
            }

            // ---- what's known ----
            // In a cloud drive: where it is, keeping a folder here, a conflict, links
            Item { width: 1; height: cloudCard.visible ? 16 : 0 }
            CloudCard {
                id: cloudCard
                width: parent.width
                host: pane.host
                visible: cloudCard.drive.id !== undefined && (pane.count === 1 || (pane.count === 0 && !pane.fm.isTrash))
                path: pane.count === 1 ? (pane.sel[0] || "") : (pane.count === 0 ? pane.fm.path : "")
                isDir: pane.count === 1 ? (pane.item ? pane.item.isDir === true : false) : true
                size: pane.count === 1 && pane.item ? pane.item.size : 0
            }
            // Its older versions (src/versions): the last three, and the way to all
            VersionsSection {
                width: parent.width
                path: pane.host.detailsShown && pane.count === 1 && pane.item && !pane.item.isDir && pane.real && pane.host.hasVersions(pane.sel[0]) ? pane.sel[0] : ""
                onOpened: (key) => pane.host.showVersions(pane.sel[0], key)
            }
            Item { width: 1; height: pane.rows.length ? 18 : 0 }
            Rectangle { visible: pane.rows.length > 0; width: parent.width; height: 1; color: pane.mono ? pane.t.sideText : pane.c.divider }
            Item { width: 1; height: pane.rows.length ? 12 : 0 }
            Text {
                visible: pane.rows.length > 0
                bottomPadding: 6
                text: qsTr("Information")
                color: pane.t.sideMuted
                font.family: pane.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                font.letterSpacing: 0.2
            }
            Repeater {
                model: pane.rows
                delegate: Item {
                    id: info
                    required property var modelData
                    width: column.width
                    height: Math.max(keyText.implicitHeight, valueText.implicitHeight) + 9
                    Accessible.role: Accessible.StaticText
                    Accessible.name: modelData.label + ": " + modelData.value
                    Text {
                        id: keyText
                        y: 3
                        width: Math.round(parent.width * 0.36)
                        text: info.modelData.label
                        elide: Text.ElideRight
                        color: pane.t.sideMuted
                        font.family: pane.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Text {
                        id: valueText
                        y: 3
                        x: keyText.width + 8
                        width: parent.width - x
                        text: info.modelData.value
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        maximumLineCount: 4
                        elide: Text.ElideRight
                        color: info.modelData.link ? (pane.mono ? pane.t.sideText : pane.t.accent) : pane.t.sideText
                        font.family: pane.t.font; font.pixelSize: Theme.fs(12)
                        font.underline: !!info.modelData.link && linkMouse.containsMouse
                        MouseArea {
                            id: linkMouse
                            anchors.fill: parent
                            enabled: !!info.modelData.link
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: pane.act(info.modelData.link)
                        }
                    }
                }
            }
        }
    }
    ScrollBar {
        flickable: scroller
        anchors.right: parent.right; anchors.rightMargin: 1
        y: 4; height: parent.height - 8
    }
}
