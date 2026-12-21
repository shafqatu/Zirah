import QtQuick
import Zirah.Ui

// The pinstripes of the Gray Classic and Mono title bars: an 11 px band of
// 1 px lines. Draws nothing in themes without stripes.
Item {
    id: stripes
    readonly property var t: Theme.t
    implicitHeight: 11
    visible: t.stripeA !== ""

    Rectangle { anchors.fill: parent; color: stripes.t.stripeA || "transparent" }
    Column {
        anchors.fill: parent
        Repeater {
            model: Math.floor(stripes.height / 2)
            delegate: Item {
                width: stripes.width; height: 2
                Rectangle { y: 1; width: parent.width; height: 1; color: stripes.t.stripeB || "transparent" }
            }
        }
    }
}
