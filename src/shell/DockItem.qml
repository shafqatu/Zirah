import QtQuick
import Zirah.Ui
import Zirah.Shell

// One app in the dock: a tile that grows as the pointer nears it (the dock
// works out how much, Dock.qml's layout), a dot when the app is running, a
// bounce while it starts, and a name on hover. The dot sits on the
// screen-edge side of the tile and the tile grows away from the edge,
// whichever edge the dock is on.
Item {
    id: item
    property var app: ({})          // {id, name, icon, windows: [...], pinned}
    property string edge: "bottom"  // bottom, left, right
    property int tileSize: 46       // the tile now (Dock.qml's layout)
    property int base: 46           // the tile at rest (Control Panel › Desktop & Dock › Size)
    property int rest: base         // the tile at rest now (smaller when the dock is crowded)
    property int across: 64         // the plate's thickness
    property int grow: 14           // how much it grows at most at that size
    property bool held: false       // it's being dragged: what stays here is its place
    signal menuRequested(real x, real y)    // in the dock window's coordinates
    signal dragStarted()
    signal dragFinished()           // wherever it was let go
    readonly property var t: Theme.t
    readonly property bool vertical: edge !== "bottom"
    // At rest the tile sits in the middle of the plate (10 Dec 2026); it grows
    // away from the screen's edge, and the dot sits in the margin on that side
    readonly property int inset: Math.max(0, Math.round((across - rest) / 2))
    readonly property int dotAt: Math.max(1, Math.round(inset / 2 - 2))
    readonly property bool running: (app.windows || []).length > 0
    readonly property bool starting: Shell.launching.indexOf(app.id) >= 0
    readonly property bool hovered: mouse.containsMouse
    property real hop               // the start-up bounce, away from the edge (0 at rest)

    width: vertical ? across : tileSize + 10
    height: vertical ? tileSize + 10 : across

    AppTile {
        id: tile
        opacity: item.held ? 0.35 : 1
        appId: item.app.id || ""
        icon: item.app.icon || ""
        badge: item.app.boxLetter || ""
        badgeColor: item.app.boxHue || "#64748B"
        size: item.tileSize
        maxSize: item.base + item.grow   // decoded once, at its grown size (see AppIcon.qml)
        x: item.edge === "left" ? item.inset + item.hop
         : item.edge === "right" ? item.width - item.inset - size - item.hop
         : (item.width - size) / 2
        y: item.vertical ? (item.height - size) / 2 : item.height - item.inset - size - item.hop
    }
    // Progress and a count the app sends (com.canonical.Unity.LauncherEntry), over the tile
    readonly property var progress: AppProgress.entries[app.id || ""] || ({})
    Rectangle {
        visible: item.progress.progressVisible === true
        x: tile.x + Math.round(tile.size * 0.14)
        y: tile.y + tile.size - height - Math.round(tile.size * 0.06)
        width: tile.size - 2 * Math.round(tile.size * 0.14)
        height: Math.max(5, Math.round(tile.size * 0.11))
        radius: item.t.style === "mono" || item.t.tileRadius === 0 ? 0 : height / 2
        color: item.t.style === "mono" ? "#FFFFFF" : Qt.rgba(0.06, 0.09, 0.16, 0.62)
        border.width: item.t.style === "mono" ? 1 : 0
        border.color: "#000000"
        Rectangle {
            x: 1; y: 1
            height: parent.height - 2
            width: Math.max(0, (parent.width - 2) * (item.progress.progress || 0))
            radius: parent.radius
            color: item.t.style === "mono" ? "#000000" : "#FFFFFF"
        }
    }
    Rectangle {
        readonly property int n: item.progress.count || 0
        visible: item.progress.countVisible === true && n > 0
        width: Math.max(19, countLabel.implicitWidth + 10); height: 19
        x: tile.x + tile.size - width + 5
        y: tile.y - 5
        radius: item.t.style === "mono" || item.t.tileRadius === 0 ? 0 : height / 2
        color: item.t.style === "mono" ? "#000000" : item.t.accent
        border.width: item.t.style === "mono" ? 1 : 0
        border.color: "#FFFFFF"
        Text {
            id: countLabel
            anchors.centerIn: parent
            text: parent.n > 99 ? "99+" : parent.n
            color: item.t.style === "mono" ? "#FFFFFF" : (item.t.onAccent || "#FFFFFF")
            font.family: item.t.font; font.pixelSize: 11; font.weight: Font.Bold
        }
    }
    SequentialAnimation on hop {
        running: item.starting && !Theme.reduceMotion
        loops: Animation.Infinite
        NumberAnimation { to: 12; duration: 260; easing.type: Easing.OutQuad }
        NumberAnimation { to: 0; duration: 260; easing.type: Easing.InQuad }
        onRunningChanged: if (!running) item.hop = 0
    }
    Rectangle {
        width: 4; height: 4; radius: 2
        x: item.edge === "left" ? item.dotAt : (item.edge === "right" ? item.width - 4 - item.dotAt : (item.width - 4) / 2)
        y: item.vertical ? (item.height - 4) / 2 : item.height - 4 - item.dotAt
        color: item.running ? item.t.text : "transparent"
    }

    // Name: above the tile, or beside it on a side dock
    Rectangle {
        visible: item.hovered && !item.held
        width: nameText.implicitWidth + 20; height: 24
        x: item.edge === "left" ? tile.x + tile.size + 8
         : item.edge === "right" ? tile.x - width - 8
         : (item.width - width) / 2
        y: item.vertical ? (item.height - height) / 2 : tile.y - height - 6   // above the tile, however grown
        radius: item.t.popRadius > 0 ? 6 : 0
        color: item.t.popSolid; border.width: 1; border.color: item.t.popBorder
        Text { id: nameText; anchors.centerIn: parent; text: item.app.name || ""; color: item.t.text; font.family: item.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
    }

    // Dragging the app: along the dock it gets another place (Dock.qml), onto
    // the Trash it's uninstalled (a real drag, so it also works between the
    // launcher's and the dock's surfaces).
    AppDrag {
        id: appDrag
        appId: item.app.id || ""; source: tile; active: mouse.drag.active
        onStarted: item.dragStarted()
        onFinished: item.dragFinished()
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        drag.target: item.app.id ? appDrag : null
        drag.threshold: 14
        Accessible.role: Accessible.Button
        Accessible.name: item.app.name || ""
        onPressed: (ev) => { if (ev.button === Qt.LeftButton) appDrag.prepare() }
        onClicked: (ev) => {
            if (ev.button === Qt.MiddleButton) { Shell.launch(item.app.id); return }
            if (ev.button === Qt.RightButton) {
                const p = mouse.mapToItem(null, ev.x, ev.y)
                item.menuRequested(p.x, p.y)
                return
            }
            const wins = item.app.windows || []
            if (wins.length === 0) { Shell.launch(item.app.id); return }
            const focused = wins.find(w => w.focused)
            if (focused && wins.length === 1) { Shell.minimizeWindow(focused.id, true); return }
            // Cycle through the app's windows: the one after the focused one.
            let next = 0
            if (focused) next = (wins.indexOf(focused) + 1) % wins.length
            Shell.focusWindow(wins[next].id)
        }
    }
}
