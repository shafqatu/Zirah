import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// The top bar's tips: a see-through strip right under the bar, as wide as the
// screen. The bar's window is only as tall as the bar, so a tip drawn in it
// (HoverTip.qml, below the control) was cut off; the bar hands its tips here
// instead (TopBar's tipHost). The strip takes no input, and is on the screen
// only while a tip shows (Presence.qml): no memory or compositor time
// otherwise. Its size never changes once it's up (a resized layer surface
// keeps stale pixels with the software renderer); the tip moves inside it.
Window {
    id: win
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint
    width: Screen.width
    height: 64
    readonly property var t: Theme.t
    // The HoverTip showing here, or null
    property var tip: null
    readonly property string words: tip ? tip.words : ""
    function show(from) { tip = from; place() }
    function hide(from) { if (tip === from) tip = null }

    Component.onCompleted: {
        // (anchored at the top with no zone of its own: the compositor puts it under the bar's)
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorLeft | Layer.AnchorRight,
                    0, Layer.KeyboardNone, "zirah-bartip")
        Layer.setInputRect(win, 0, 0, 1, 1)
        presence.ready = true
    }
    Presence { id: presence; window: win; shown: win.words !== ""; linger: 120 }

    function place() {
        if (!tip || !tip.target) return
        const target = tip.target
        // (the bar is as wide as the screen and starts where this does)
        // (and this strip's own x, which differs from the screen's when it's turned
        // round for Urdu, Pashto or Arabic: src/language)
        const p = card.parent.mapFromItem(null, target.mapToItem(null, target.width / 2, 0))
        card.x = Math.round(Math.max(4, Math.min(width - card.width - 4, p.x - card.width / 2)))
    }
    onWordsChanged: place()

    Item {
        anchors.fill: parent
        opacity: win.words !== "" && win.width > 1 && win.height > 1 ? 1 : 0
        Item {
            id: card
            y: 4
            width: Math.min(label.implicitWidth, 320 - 16) + 16
            height: label.height + 8
            onWidthChanged: win.place()
            Glass { anchors.fill: parent; kind: "menu"; radius: win.t.popRadius > 0 ? 5 : 0 }
            Text {
                id: label
                x: 8; y: 4
                width: Math.min(implicitWidth, 320 - 16)
                text: win.words
                wrapMode: Text.Wrap
                color: win.t.text
                font.family: win.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }
}
