import QtQuick
import Zirah.Ui

// What a step shows above its footer, scrolling when it's taller than the
// room there: Urdu and Pashto's Nastaliq letters stand much taller than
// Latin ones, a person may pick bigger text, and a small screen at 150 %
// (1440 × 900) is 960 × 600 (Welcome's steps use it too). In English at the
// usual size on a bigger screen nothing scrolls and no scroll bar shows.
// Only the children that are visible count (the Where page has two ways).
Item {
    id: body
    default property alias content: inner.data
    // The footer's height and the gap above it
    property real footerRoom: 47 + 8
    readonly property bool scrolls: flick.contentHeight > flick.height + 0.5
    anchors.bottomMargin: footerRoom

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: {
            let h = 0
            for (const c of inner.children) if (c.visible) h = Math.max(h, c.y + c.height)
            return h
        }
        clip: body.scrolls
        interactive: body.scrolls
        boundsBehavior: Flickable.StopAtBounds
        Item {
            id: inner
            width: flick.width
            height: flick.contentHeight
        }
    }
    ScrollBar {
        flickable: flick
        anchors.right: parent.right; anchors.rightMargin: -14
        anchors.top: parent.top; anchors.bottom: parent.bottom
    }
}
