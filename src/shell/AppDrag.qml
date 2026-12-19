import QtQuick

// What an app's tile hands over when it is dragged out of the dock or the
// launcher: a real (Wayland) drag carrying the app's id, so the dock and its
// Trash can take it from any of the shell's surfaces. The MouseArea of the tile
// drives it:  drag.target: appDrag   and   appDrag.active: mouse.drag.active
Item {
    id: d
    property string appId: ""
    property Item source: null        // what the drag image shows
    property bool active: false
    signal started()
    signal finished()                 // let go, wherever, or given up
    width: source ? source.width : 1
    height: source ? source.height : 1
    Drag.dragType: Drag.Automatic
    Drag.supportedActions: Qt.MoveAction
    Drag.proposedAction: Qt.MoveAction
    Drag.keys: ["application/x-ferrix-app"]
    Drag.mimeData: ({ "application/x-ferrix-app": appId })
    Drag.hotSpot.x: width / 2
    Drag.hotSpot.y: height / 2
    Drag.active: active
    Drag.onDragStarted: { going = true; started() }
    Drag.onDragFinished: { going = false; finished() }
    // (the tile went away in the middle of it: whoever waits must still hear)
    property bool going: false
    Component.onDestruction: if (going) finished()
    // The picture is taken when the press starts, so it's ready when the drag is
    function prepare() { if (source) source.grabToImage((r) => d.Drag.imageSource = r.url) }
    onActiveChanged: if (!active) { x = 0; y = 0 }
}
