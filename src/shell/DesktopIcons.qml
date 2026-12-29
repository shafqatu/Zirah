import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// The desktop's icons: Home and the Trash at the top right, then what's in
// the Desktop folder, in columns running down and then leftwards. They stay
// clear of the top bar and of the dock, wherever it sits.
// Click selects, double-click opens, right-click for a menu; Delete, Enter
// and F2 work once the desktop has been clicked.
// A workflow's icon (Zirah Workflows, "Dropped on its icon") takes files
// dragged onto it, only those it takes, and runs the workflow on them
// (canvas board WorkflowsDesktop, step "Drop on its icon").
// Trying Zirah from the install stick (the guest): Install Zirah first of
// all, and a card saying nothing here is kept (GuestCard.qml).
Item {
    id: desk
    readonly property var t: Theme.t
    readonly property int cellW: 100
    readonly property int cellH: 106
    readonly property int topGap: Shell.barHeight + 12
    // Clear of the dock, whatever its size (Control Panel › Desktop & Dock)
    readonly property int dockPlate: Math.round((34 + Math.round((Shell.prefs["dock.size"] ?? 50) * 0.24)) * 64 / 46)
    // Room for a dock on the icons' side: the right, or in a language read
    // from the right (the icons turned round to the left) a dock on the left,
    // which stays where the person put it (Dock.qml)
    readonly property int rightGap: (Shell.dockPosition === "right") !== Say.rightToLeft ? 8 + dockPlate + 16 : 12
    readonly property int bottomGap: Shell.dockPosition === "bottom" ? 8 + dockPlate + 16 : 12
    readonly property int perColumn: Math.max(1, Math.floor((height - topGap - bottomGap) / cellH))
    readonly property bool classic: t.appRadius === 0
    property var selection: []
    property string renamingPath: ""
    property string message: ""

    DesktopModel {
        id: icons
        showHome: Shell.prefs["desk.home"] !== false
        showTrash: Shell.prefs["desk.trash"] !== false
        showDrives: Shell.prefs["desk.drives"] === true
        showFiles: Shell.prefs["desk.files"] !== false
    }

    function cellX(i) { return width - rightGap - (Math.floor(i / perColumn) + 1) * cellW }
    function cellY(i) { return topGap + (i % perColumn) * cellH }
    function clear() { selection = []; renamingPath = "" }
    function isSelected(path) { return selection.indexOf(path) >= 0 }
    function select(path, mods) {
        if (mods & Qt.ControlModifier) selection = isSelected(path) ? selection.filter(p => p !== path) : selection.concat([path])
        else selection = [path]
    }
    function openPath(path) {
        const msg = icons.open(path)
        if (msg) toast(msg)
    }
    function trashSelection() {
        // Home, the Trash and drives stay put
        const list = selection.filter(p => icons.indexOfPath(p) >= 0 && !icons.isSpecial(p))
        if (!list.length) return
        const msg = icons.moveToTrash(list)
        selection = []
        toast(msg || (list.length === 1 ? qsTr("Moved to the Trash.") : qsTr("%1 items moved to the Trash.").arg(list.length)))
    }
    function newFolder() {
        const path = icons.newFolder()
        if (!path) { toast(qsTr("Couldn't make a folder on the desktop.")); return }
        selection = [path]
        renamingPath = path
    }
    function finishRename(path, name) {
        if (renamingPath !== path) return
        renamingPath = ""
        const msg = icons.rename(path, name)
        if (msg) toast(msg)
        else if (name.trim()) selection = [icons.folder + "/" + name.trim()]
        desk.forceActiveFocus()
    }
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: desk.message = "" }

    // Files dragged over a workflow's icon: what was dragged, sorted by kind
    // (DesktopModel.sortDropped), the workflow under the pointer and what of
    // it this workflow takes
    property var dropped: null
    property int dropIndex: -1
    property string dropPath: ""
    property string dropName: ""
    property string dropTakes: ""
    readonly property var dropFits: dropPath !== "" && dropped ? (dropped[dropTakes] || []) : []
    // The label of the icon that takes them: white on an accent chip
    readonly property color hotFill: classic ? t.cSelBg : (t.dark ? "#3B82F6" : t.accent)
    readonly property color hotInk: classic ? t.cSelText : "#FFFFFF"

    function cellAt(x, y) {
        const col = Math.floor((width - rightGap - x) / cellW)
        const row = Math.floor((y - topGap) / cellH)
        if (col < 0 || row < 0 || row >= perColumn) return -1
        const i = col * perColumn + row
        return i < icons.count ? i : -1
    }
    // Follows the pointer; true over a workflow that takes some of what's dragged
    function dragOver(x, y) {
        const i = cellAt(x, y)
        const c = i >= 0 ? cells.itemAt(i) : null
        const flow = c !== null && c.workflow !== ""
        dropIndex = flow ? i : -1
        dropPath = flow ? c.path : ""
        dropName = flow ? c.name : ""
        dropTakes = flow ? c.takes : ""
        return flow && dropped !== null && (dropped[c.takes] || []).length > 0
    }
    function dragDone() { dropped = null; dropIndex = -1; dropPath = ""; dropName = ""; dropTakes = "" }
    function kindWord(kind, n) {
        if (kind === "pictures") return n === 1 ? qsTr("1 picture") : qsTr("%1 pictures").arg(n)
        if (kind === "pdf") return n === 1 ? qsTr("1 PDF") : qsTr("%1 PDFs").arg(n)
        if (kind === "text") return n === 1 ? qsTr("1 text file") : qsTr("%1 text files").arg(n)
        return n === 1 ? qsTr("1 file") : qsTr("%1 files").arg(n)
    }
    function kindPlural(kind) {
        return ({ "pictures": qsTr("pictures"), "pdf": qsTr("PDFs"), "text": qsTr("text files") })[kind] || qsTr("files")
    }

    // One drop area for the whole desktop, so it can follow the pointer from
    // icon to icon and say no wherever nothing would take the files (a drop
    // area that refused on entering would never hear the drag leave). Taken
    // only as a copy: the files stay where they are.
    DropArea {
        anchors.fill: parent
        keys: ["text/uri-list"]
        onEntered: (drag) => {
            desk.dropped = icons.sortDropped(drag.urls)
            desk.dragOver(drag.x, drag.y)
            // The move that comes with every enter gives the answer (positionChanged)
            drag.accept(Qt.CopyAction)
        }
        onPositionChanged: (drag) => {
            if (desk.dragOver(drag.x, drag.y) && (drag.supportedActions & Qt.CopyAction)) drag.accept(Qt.CopyAction)
            else drag.accepted = false
        }
        onExited: desk.dragDone()
        onDropped: (drop) => {
            const ok = desk.dragOver(drop.x, drop.y) && (drop.supportedActions & Qt.CopyAction)
            const path = desk.dropPath
            const files = desk.dropFits
            desk.dragDone()
            if (!ok) { drop.accepted = false; return }
            drop.accept(Qt.CopyAction)
            const why = icons.runWorkflow(path, files)
            if (why) desk.toast(why)
        }
    }

    function iconMenu(x, y, special) {
        if (special === "drive") {
            menu.openAt(x, y, [{ id: "open", label: qsTr("Open") }, { separator: true }, { id: "eject", label: qsTr("Eject") }])
            return
        }
        if (special) {
            menu.openAt(x, y, [{ id: "open", label: qsTr("Open") }])
            return
        }
        const one = selection.length === 1
        const picture = one && /\.(jpe?g|png|webp)$/i.test(selection[0])
        const list = [
            { id: "open", label: qsTr("Open"), enabled: one },
            { id: "showInFiles", label: qsTr("Show in Files") } ]
        if (picture) list.push({ id: "wallpaper", label: qsTr("Set as Wallpaper") })
        list.push({ separator: true },
                  { id: "rename", label: qsTr("Rename…"), enabled: one && !icons.isWorkflow(selection[0]) },
                  { id: "trash", label: qsTr("Move to Trash") })
        menu.openAt(x, y, list)
    }
    function desktopMenu(x, y) {
        clear()
        menu.openAt(x, y, [
            { id: "newfolder", label: qsTr("New Folder") },
            { separator: true },
            // Widgets on the desktop (src/widgets: the widget host's sheet; Super+Shift+W)
            { id: "widgets", label: qsTr("Add widgets…") },
            { id: "appearance", label: qsTr("Appearance…") },
            { id: "overview", label: qsTr("Show Overview") } ])
    }
    function run(id) {
        switch (id) {
        case "open": if (selection.length) openPath(selection[0]); break
        case "showInFiles": Shell.openFolder(icons.folder); break
        case "wallpaper": {
            const why = Shell.setWallpaperFromFile(selection[0])
            toast(why || qsTr("It’s your wallpaper now, and it’s in your pictures in Control Panel › Wallpaper."))
            break
        }
        case "rename": renamingPath = selection[0] || ""; break
        case "trash": trashSelection(); break
        case "eject": {
            const why = icons.eject(selection[0] || "")
            toast(why || qsTr("You can pull the drive out now."))
            selection = []
            break
        }
        case "newfolder": newFolder(); break
        case "appearance": Shell.togglePanel("look"); break
        case "widgets": Plugins.showSheet(); break
        case "overview": Shell.toggleOverview(); break
        }
    }

    Keys.onPressed: (e) => {
        if (renamingPath) return
        if (e.key === Qt.Key_Delete) trashSelection()
        else if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && selection.length === 1) openPath(selection[0])
        else if (e.key === Qt.Key_F2 && selection.length === 1 && !icons.isWorkflow(selection[0])) renamingPath = selection[0]
        else if (e.key === Qt.Key_Escape) clear()
        else return
        e.accepted = true
    }

    Repeater {
        id: cells
        model: icons
        delegate: Item {
            id: cell
            required property int index
            required property string name
            required property string path
            required property string kind
            required property string special
            required property string workflow   // a workflow's id, or ""
            required property string takes
            readonly property bool selected: desk.isSelected(path)
            // A workflow with files it takes dragged over it
            readonly property bool hot: desk.dropPath === path && desk.dropFits.length > 0
            x: desk.cellX(index); y: desk.cellY(index)
            width: desk.cellW; height: desk.cellH
            Accessible.role: Accessible.ListItem
            Accessible.name: name

            // Selected: a soft square behind the icon
            Rectangle {
                visible: cell.selected && !cell.hot
                x: (parent.width - 76) / 2; y: 2
                width: 76; height: 64
                radius: desk.classic ? 0 : 8
                color: desk.t.style === "mono" ? "#000000" : Qt.rgba(0, 0, 0, 0.22)
                opacity: desk.t.style === "mono" ? 0.25 : 1
            }
            // Files it takes over it: a tinted square with an accent ring
            // (Mono: a dashed ring)
            Rectangle {
                visible: cell.hot && desk.t.style !== "mono"
                x: (parent.width - width) / 2; y: 1
                width: 66; height: 66
                radius: desk.classic ? 0 : 10
                readonly property color accent: desk.t.accent
                color: Qt.rgba(accent.r, accent.g, accent.b, 0.22)
                border.width: 2; border.color: Qt.rgba(accent.r, accent.g, accent.b, 0.8)
            }
            Shape {
                visible: cell.hot && desk.t.style === "mono"
                x: (parent.width - width) / 2; y: 1
                width: 66; height: 66
                ShapePath {
                    fillColor: desk.t.dark ? "#000000" : "#FFFFFF"
                    strokeColor: desk.t.text; strokeWidth: 2
                    strokeStyle: ShapePath.DashLine; dashPattern: [3, 2]
                    capStyle: ShapePath.FlatCap; joinStyle: ShapePath.MiterJoin
                    PathSvg { path: "M1 1H65V65H1Z" }
                }
            }
            // Try Zirah's Install Zirah: a download arrow on the installer's blue
            Rectangle {
                id: installTile
                visible: cell.kind === "install"
                x: (parent.width - width) / 2; y: 5
                width: 58; height: 58
                radius: desk.classic ? 0 : 14
                readonly property color hue: desk.t.dark && !desk.classic ? "#3B82F6" : desk.t.style === "gel" ? "#1E6FE0" : desk.t.accent
                gradient: Gradient {
                    GradientStop { position: 0; color: desk.t.style === "mono" ? "#FFFFFF" : Qt.tint(installTile.hue, Qt.rgba(1, 1, 1, 0.25)) }
                    GradientStop { position: 1; color: desk.t.style === "mono" ? "#FFFFFF" : Qt.tint(installTile.hue, Qt.rgba(0, 0, 0, 0.25)) }
                }
                border.width: desk.t.style === "mono" ? 2 : 1
                border.color: desk.t.style === "mono" ? "#000000" : Qt.rgba(1, 1, 1, 0.4)
                PathIcon {
                    anchors.centerIn: parent
                    size: 30; lineWidth: 2.2
                    path: "M12 4v11 M7.5 10.5L12 15l4.5-4.5 M5 19h14"
                    color: desk.t.style === "mono" ? "#000000" : "#FFFFFF"
                }
            }
            FileIcon {
                visible: cell.workflow === "" && cell.kind !== "install"
                x: (parent.width - width) / 2; y: 6
                kind: cell.kind
            }
            // A workflow: Zirah's drawing for Workflows, or until that's
            // installed the flow mark on a tile
            FxIcon {
                id: flowPicture
                visible: cell.workflow !== "" && available
                x: (parent.width - width) / 2; y: 6
                size: 56
                iconId: cell.workflow !== "" ? "workflows" : ""
            }
            Rectangle {
                visible: cell.workflow !== "" && !flowPicture.available
                x: (parent.width - width) / 2; y: 9
                width: 50; height: 50
                radius: desk.classic ? 0 : 12
                color: !desk.t.iconMono && desk.t.dark ? Qt.rgba(1, 1, 1, 0.14) : "#FFFFFF"
                border.width: 1; border.color: desk.t.iconMono ? "#000000" : desk.t.tileBorder
                PathIcon {
                    anchors.centerIn: parent
                    size: 32; lineWidth: 2
                    path: "M3 5h7v5H3z M14 14h7v5h-7z M10 7.5c4 0 0 9 4 9"
                    color: desk.t.iconMono ? "#000000" : (desk.t.dark ? "#FFFFFF" : desk.t.accent)
                }
            }

            // Name, on a label that reads on any wallpaper
            Rectangle {
                id: labelBg
                visible: desk.renamingPath !== cell.path
                anchors.horizontalCenter: parent.horizontalCenter
                y: 70
                width: label.width + 10; height: label.paintedHeight + 4
                radius: desk.classic ? 0 : 5
                color: cell.hot ? desk.hotFill
                     : cell.selected ? (desk.classic ? desk.t.cSelBg : desk.t.accent)
                                     : (desk.classic ? desk.t.popSolid : Qt.rgba(0, 0, 0, 0.42))
                Text {
                    id: label
                    anchors.centerIn: parent
                    width: Math.min(desk.cellW - 12, metrics.advanceWidth + 2)
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    text: cell.name
                    color: cell.hot ? desk.hotInk
                         : cell.selected ? (desk.classic ? desk.t.cSelText : desk.t.onAccent)
                                         : (desk.classic ? desk.t.text : "#FFFFFF")
                    font.family: desk.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                }
                TextMetrics { id: metrics; text: cell.name; font: label.font }
            }
            Rectangle {
                visible: desk.renamingPath === cell.path
                anchors.horizontalCenter: parent.horizontalCenter
                y: 70
                width: desk.cellW - 6; height: 22
                color: desk.t.fieldBg; border.width: 1; border.color: desk.t.accent
                radius: desk.classic ? 0 : 4
                TextInput {
                    id: renameInput
                    anchors.fill: parent; anchors.leftMargin: 4; anchors.rightMargin: 4
                    verticalAlignment: TextInput.AlignVCenter
                    horizontalAlignment: TextInput.AlignHCenter
                    clip: true
                    color: desk.t.fieldText; selectionColor: desk.t.accent; selectedTextColor: desk.t.onAccent
                    font.family: desk.t.font; font.pixelSize: Theme.fs(12)
                    Keys.onReturnPressed: desk.finishRename(cell.path, text)
                    Keys.onEnterPressed: desk.finishRename(cell.path, text)
                    Keys.onEscapePressed: { desk.renamingPath = ""; desk.forceActiveFocus() }
                    onActiveFocusChanged: if (!activeFocus) desk.finishRename(cell.path, text)
                }
                function startEdit() {
                    renameInput.text = cell.name
                    renameInput.forceActiveFocus()
                    const dot = cell.name.lastIndexOf(".")
                    renameInput.select(0, dot > 0 && cell.kind !== "folder" ? dot : cell.name.length)
                }
                onVisibleChanged: if (visible) Qt.callLater(startEdit)
                Component.onCompleted: if (visible) Qt.callLater(startEdit)
            }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onPressed: (e) => {
                    Shell.closePanels()
                    desk.forceActiveFocus()
                    if (e.button === Qt.RightButton) {
                        if (!cell.selected) desk.select(cell.path, 0)
                        const p = mapToItem(desk, e.x, e.y)
                        desk.iconMenu(p.x, p.y, cell.special)
                    } else {
                        desk.select(cell.path, e.modifiers)
                    }
                }
                onDoubleClicked: (e) => { if (e.button === Qt.LeftButton) desk.openPath(cell.path) }
            }
        }
    }

    // Beside a workflow's icon while files are dragged over it: what letting
    // go does, or (muted) what it takes when none of them fit
    Glass {
        id: dropCard
        kind: "menu"
        visible: desk.dropIndex >= 0
        readonly property int n: desk.dropFits.length
        readonly property bool ok: n > 0
        readonly property real atX: desk.dropIndex >= 0 ? desk.cellX(desk.dropIndex) : 0
        readonly property real atY: desk.dropIndex >= 0 ? desk.cellY(desk.dropIndex) : 0
        width: Math.min(262, Math.max(cardTitle.implicitWidth, cardNote.visible ? cardNote.implicitWidth : 0) + 51)
        height: cardText.implicitHeight + 20
        // On the icon's left, where the room is (the icons start at the right)
        x: atX - width >= 8 ? atX - width : atX + desk.cellW
        y: Math.max(desk.topGap, Math.min(desk.height - desk.bottomGap - height, atY + 34 - height / 2))
        Accessible.role: Accessible.ToolTip
        Accessible.name: cardTitle.text
        PathIcon {
            x: 12; y: 11
            size: 18; lineWidth: 2.2
            path: dropCard.ok ? "M7 5v14l12-7z" : "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M5.6 5.6l12.8 12.8"
            color: dropCard.ok ? desk.t.accent : desk.t.muted
        }
        Column {
            id: cardText
            x: 39; y: 10
            width: dropCard.width - x - 12
            spacing: 2
            Text {
                id: cardTitle
                width: parent.width
                wrapMode: Text.Wrap
                text: dropCard.ok ? qsTr("Run “%1” on %2").arg(desk.dropName).arg(desk.kindWord(desk.dropTakes, dropCard.n))
                                  : qsTr("Takes %1 only").arg(desk.kindPlural(desk.dropTakes))
                color: dropCard.ok ? desk.t.text : desk.t.muted
                font.family: desk.t.font; font.pixelSize: Theme.fs(13); font.weight: dropCard.ok ? Font.DemiBold : Font.Medium
            }
            Text {
                id: cardNote
                visible: dropCard.ok
                width: parent.width
                wrapMode: Text.Wrap
                text: dropCard.n === 1 ? qsTr("Let go to start. It gets this one and nothing else.")
                                       : qsTr("Let go to start. It gets these %1 and nothing else.").arg(dropCard.n)
                color: desk.t.muted
                font.family: desk.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    // Trying Zirah from the stick: what that means, until hidden
    property bool guestCardHidden: false
    Loader {
        active: icons.trying && !desk.guestCardHidden
        x: Math.round((desk.width - 470) / 2)
        y: Math.round(desk.height * 0.5)
        sourceComponent: GuestCard {
            medium: icons.medium
            onHide: desk.guestCardHidden = true
            onInstall: { desk.guestCardHidden = true; desk.openPath("zirah:install-zirah") }
            onCheck: desk.openPath("zirah:check-computer")
        }
    }

    // Messages, above the dock
    Glass {
        kind: "menu"
        visible: desk.message !== ""
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom; anchors.bottomMargin: desk.bottomGap + 12
        width: Math.min(messageText.implicitWidth + 32, desk.width - 80)
        height: messageText.implicitHeight + 18
        Text {
            id: messageText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, desk.width - 112)
            wrapMode: Text.Wrap
            text: desk.message
            color: desk.t.text; font.family: desk.t.font; font.pixelSize: Theme.fs(13)
        }
        Accessible.role: Accessible.AlertMessage
        Accessible.name: desk.message
    }

    ContextMenu { id: menu; onChosen: (id) => desk.run(id); onClosed: if (!desk.renamingPath) desk.forceActiveFocus() }
}
