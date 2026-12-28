import QtQuick
import QtQuick.Window
import Zirah.Ui

// The pages, one under the other on the desk (continuous scroll). Pages
// near the view are drawn; the rest are placeholders of the right size.
// Scrolling is by wheel, touchpad, scroll bars and keys, so that dragging
// on a page selects text or draws.
Item {
    id: pv
    required property var pane
    required property var win
    readonly property var doc: pane.doc
    readonly property var t: Theme.t
    readonly property real gap: 16
    readonly property real margin: 20
    readonly property real zoom: pane.effectiveZoom
    readonly property real dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1
    property var tops: []
    property real contentW: 0
    property real contentH: 0
    readonly property alias flick: flick
    readonly property int firstVisible: pageAt(flick.contentY)
    readonly property int lastVisible: pageAt(flick.contentY + flick.height)
    // Where a drag is (for selecting across pages and scrolling while dragging)
    property bool dragging: false
    property real dragY: 0

    function relayout() {
        const sizes = pane.sizes
        const list = []
        let y = margin, w = 0
        for (let i = 0; i < sizes.length; ++i) {
            list.push(y)
            y += sizes[i].h * zoom + gap
            w = Math.max(w, sizes[i].w * zoom)
        }
        tops = list
        contentW = w + 2 * margin
        contentH = y - gap + margin
    }
    function pageAt(y) {
        const n = tops.length
        if (n === 0) return 0
        let lo = 0, hi = n - 1
        while (lo < hi) {
            const mid = (lo + hi + 1) >> 1
            if (tops[mid] <= y) lo = mid
            else hi = mid - 1
        }
        return lo
    }
    function pageX(i) {
        const s = pane.sizes[i]
        return s ? Math.max(margin, (flick.contentWidth - s.w * zoom) / 2) : margin
    }
    // A point in the flickable's content to { page, x, y } with x, y as page fractions.
    // (In a window read from the right the pages aren't mirrored with it, PageItem:
    // a page's left is at its right among the content's places.)
    function locate(cx, cy) {
        const i = pageAt(cy)
        const s = pane.sizes[i]
        if (!s) return null
        const x = (cx - pageX(i)) / (s.w * zoom)
        return { page: i, x: Say.rightToLeft ? 1 - x : x, y: (cy - tops[i]) / (s.h * zoom) }
    }
    function goTo(page, top) {
        if (page < 0 || page >= tops.length) return
        const s = pane.sizes[page]
        const y = tops[page] + (top || 0) * s.h * zoom - (top > 0 ? 24 : gap / 2)
        flick.contentY = Math.max(0, Math.min(Math.max(0, flick.contentHeight - flick.height), y))
    }
    // Scroll so a rectangle (page fractions) is in view
    function reveal(page, r) {
        if (page < 0 || page >= tops.length) return
        const s = pane.sizes[page]
        const top = tops[page] + r.y * s.h * zoom, bottom = top + r.h * s.h * zoom
        if (top < flick.contentY + 20 || bottom > flick.contentY + flick.height - 20)
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, top - flick.height / 3))
        // (the rectangle's start on screen, 40 in: the content's right in a turned window)
        const rtl = Say.rightToLeft
        const left = pageX(page) + (rtl ? 1 - r.x - r.w : r.x) * s.w * zoom, right = left + r.w * s.w * zoom
        if (left < flick.contentX || right > flick.contentX + flick.width)
            flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, rtl ? right + 40 - flick.width : left - 40))
    }
    function scrollBy(dx, dy) {
        flick.contentY = Math.max(0, Math.min(Math.max(0, flick.contentHeight - flick.height), flick.contentY + dy))
        flick.contentX = Math.max(0, Math.min(Math.max(0, flick.contentWidth - flick.width), flick.contentX + dx))
    }

    // Keep the same spot in view when the zoom changes: anchor = a point in the view
    property real anchorX: width / 2
    property real anchorY: height / 3
    property var anchorAt: null
    property real lastZoom: zoom
    onZoomChanged: {
        const oldTops = tops
        const ratio = zoom / lastZoom
        const ay = flick.contentY + anchorY
        let i = 0
        for (let k = 0; k < oldTops.length; ++k) if (oldTops[k] <= ay) i = k
        const s = pane.sizes[i]
        const frac = s ? (ay - (oldTops[i] || 0)) / (s.h * lastZoom) : 0
        const fx = (flick.contentX + anchorX) * ratio
        lastZoom = zoom
        relayout()
        if (s && tops.length > i) flick.contentY = Math.max(0, Math.min(Math.max(0, contentH - flick.height), tops[i] + frac * s.h * zoom - anchorY))
        flick.contentX = Math.max(0, Math.min(Math.max(0, contentW - flick.width), fx - anchorX))
        anchorX = width / 2
        anchorY = height / 3
    }
    Connections {
        target: pv.pane
        function onSizesChanged() { pv.relayout() }
    }
    Component.onCompleted: relayout()

    // The page in the middle of the view is the current one
    Binding {
        target: pv.pane
        property: "currentPage"
        value: pv.pageAt(flick.contentY + flick.height / 2)
        when: pv.visible && pv.tops.length > 0 && !pv.pane.jumping
        restoreMode: Binding.RestoreNone
    }

    Rectangle {
        anchors.fill: parent
        color: pv.pane.deskColor
    }

    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: Math.max(width, pv.contentW)
        contentHeight: Math.max(height, pv.contentH)

        Repeater {
            model: pv.doc.pageCount
            delegate: PageItem {
                required property int index
                page: index
                view: pv
                pane: pv.pane
                win: pv.win
                x: pv.pageX(index)
                y: pv.tops[index] || 0
                width: (pv.pane.sizes[index] ? pv.pane.sizes[index].w : 612) * pv.zoom
                height: (pv.pane.sizes[index] ? pv.pane.sizes[index].h : 792) * pv.zoom
                near: index >= pv.firstVisible - 1 && index <= pv.lastVisible + 1
            }
        }
    }

    // Wheel and touchpad: scroll; Ctrl + wheel: zoom around the pointer
    WheelHandler {
        // Qt on Wayland reports every wheel as a touchpad's
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        target: null
        onWheel: (e) => {
            if (e.modifiers & Qt.ControlModifier) {
                pv.anchorX = e.x
                pv.anchorY = e.y
                const steps = e.angleDelta.y !== 0 ? e.angleDelta.y / 120 : e.pixelDelta.y / 40
                pv.pane.zoomTo(pv.zoom * Math.pow(1.1, steps))
                return
            }
            let dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
            let dx = e.pixelDelta.x !== 0 ? e.pixelDelta.x : e.angleDelta.x / 120 * 60
            if ((e.modifiers & Qt.ShiftModifier) && dx === 0) { dx = dy; dy = 0 }
            pv.scrollBy(-dx, -dy)
        }
    }

    // While dragging near the top or bottom edge, keep scrolling
    Timer {
        interval: 30
        repeat: true
        running: pv.dragging && (pv.dragY < 30 || pv.dragY > pv.height - 30)
        onTriggered: pv.scrollBy(0, pv.dragY < 30 ? -Math.max(4, (30 - pv.dragY)) : Math.max(4, pv.dragY - pv.height + 30))
    }

    ScrollBar {
        flickable: flick
        anchors.right: parent.right; anchors.top: parent.top
        anchors.bottom: parent.bottom; anchors.bottomMargin: hbar.visible ? hbar.height : 0
    }
    ScrollBar {
        id: hbar
        flickable: flick
        horizontal: true
        anchors.left: parent.left; anchors.bottom: parent.bottom
        anchors.right: parent.right; anchors.rightMargin: 12
    }
}
