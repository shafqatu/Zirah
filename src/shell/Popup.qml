import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// A panel that drops down from the top bar. Open while Shell.openPanel
// equals its name; closes on Esc or when it loses focus (a click elsewhere).
//
// The window is on the screen only while open (and a moment after, see
// Presence.qml): closed panels cost no memory for pictures and no time in
// the compositor. It is laid out and sized before it goes on the screen, so
// it never resizes while shown. Mapping a layer surface on Wayfire 0.9 passes
// through a 0x0 configure: the content stays transparent until the window
// has its size ("sized"), and every frame is drawn whole (fullframes.h).
// While closed it also takes no keyboard and only a 1-pixel corner of input.
Window {
    id: win
    property string name: ""
    property string edge: "right"     // which side of the bar it hangs from
    property int margin: 6
    default property alias content: body.data
    color: "transparent"
    flags: Qt.FramelessWindowHint
    // The surface only ever grows (a resize of a shown window is the other
    // thing the software renderer repaints badly). The visible card follows
    // the content; any surplus is transparent and takes no input.
    // The panel's root item sets its own size; reading it (rather than
    // childrenRect) keeps the card position out of the layout feedback loop.
    readonly property Item page: body.children.length > 0 ? body.children[0] : null
    readonly property int contentW: (page ? Math.ceil(page.width) : 0) + 2
    readonly property int contentH: (page ? Math.ceil(page.height) : 0) + 2
    // A panel with pages behind it says how tall it can get (`mostH`): room for that is kept from the start
    readonly property int roomForH: Math.max(contentH, page && page.mostH !== undefined ? Math.ceil(page.mostH) + 2 : 0)
    // Growth waits until the panel is off the screen: a resize while it is
    // shown leaves stale pixels. Panels keep a constant layout while open anyway.
    function grow() {
        if (open && visible) return
        if (contentW > width) width = contentW
        if (roomForH > height) height = roomForH
    }
    onContentWChanged: { grow(); updateInput() }
    onContentHChanged: { grow(); updateInput() }
    onRoomForHChanged: grow()
    visible: false
    readonly property var t: Theme.t
    readonly property bool open: Shell.openPanel === name
    readonly property bool sized: width > 1 && height > 1
    property double shownAt: 0

    Component.onCompleted: {
        width = contentW; height = roomForH
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | (edge === "right" ? Layer.AnchorRight : Layer.AnchorLeft),
                    0, Layer.KeyboardNone, "zirah-panel", 4, edge === "right" ? margin : 0, 0, edge === "left" ? margin : 0)
        updateInput()
        presence.ready = true
    }
    Presence { id: presence; window: win; shown: win.open
        // (while the professor shows someone around, his card stays in front of what opens: GuideCard.qml)
        onBeforeShow: { Layer.setLayer(win, Guide.busy ? Layer.Top : Layer.Overlay); win.grow(); win.placeUnder() } }
    // Under the item it was opened from, when the person put that item at the
    // start or in the middle of the top bar (TopBar.qml, Shell.barPlace); at
    // its own edge otherwise, as always
    property bool placed: false
    function placeUnder() {
        // (a panel hung under something it knows better says so: the window menu at its spot, WindowMenu.qml)
        if (page && page.placesItself === true) return
        const p = Shell.barPlace(name)
        const fresh = p.at !== undefined && Date.now() - p.at < 2000
        if (fresh && (p.zone === "start" || p.zone === "middle")) {
            const sw = win.screen ? win.screen.width : 1280
            let left = p.zone === "middle" ? p.x + p.w / 2 - contentW / 2 : p.x
            left = Math.round(Math.max(6, Math.min(sw - contentW - 6, left)))
            if (edge === "right") Layer.setMargins(win, 4, sw - left - contentW, 0, 0)
            else Layer.setMargins(win, 4, 0, 0, left)
            placed = true
        } else if (placed) {
            Layer.setMargins(win, 4, edge === "right" ? margin : 0, 0, edge === "left" ? margin : 0)
            placed = false
        }
    }
    function updateInput() {
        // Right-hung panels keep their card at the right edge of the surface.
        const x0 = edge === "right" ? width - contentW : 0
        if (open) Layer.setInputRect(win, x0, 0, contentW, contentH)
        else Layer.setInputRect(win, 0, 0, 1, 1)
        Layer.setKeyboard(win, open ? Layer.KeyboardOnDemand : Layer.KeyboardNone)
    }
    onOpenChanged: {
        if (!open) grow()
        updateInput()
        // Repaint the whole panel just after it appears: on slow machines the
        // software renderer may otherwise show the first frame only in part.
        // Focus once the content is visible (the binding may update after this handler).
        if (open) { shownAt = Date.now(); Qt.callLater(() => body.forceActiveFocus()); repaint.kick() }
    }
    onWidthChanged: updateInput()
    onHeightChanged: updateInput()
    onActiveChanged: if (!active && open && Date.now() - shownAt > 400) Shell.closePanels()

    Item {
        id: all
        anchors.fill: parent
        // Hidden with opacity, not "visible": invisible items are not laid out,
        // so the panel would not know its real size while closed.
        opacity: win.open && win.sized ? 1 : 0
        // Right-hung panels keep their card at the right edge of the surface
        // (anchors, so no binding chain runs through the content's size).
        readonly property bool atRight: win.edge === "right"
        Glass {
            kind: "pop"; y: 0; width: win.contentW; height: win.contentH
            anchors.right: all.atRight ? parent.right : undefined
            anchors.left: all.atRight ? undefined : parent.left
        }
        Repainter { id: repaint }
        Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }
        // A focus scope, so the panel's own item (focus: true) gets the keys
        FocusScope {
            id: body
            y: 1; width: win.contentW - 2; height: win.contentH - 2
            anchors.right: all.atRight ? parent.right : undefined
            anchors.left: all.atRight ? undefined : parent.left
            anchors.rightMargin: 1; anchors.leftMargin: 1
            focus: true
            Keys.onEscapePressed: Shell.closePanels()
        }
    }
}
