import QtQuick
import QtQuick.Window
import Zirah.Ui

// Glass's sky, reflected on the pane (0.9.14): two diagonal bands of light
// across the whole window, drawn under the words (WindowBackdrop over the
// glass's tint, Panel over its paint), so text never loses its contrast.
// Placed in the window's co-ordinates, so the bands run on unbroken from the
// glass onto the panels printed on it. Nothing in the other looks.
Item {
    id: sheen
    anchors.fill: parent
    clip: true
    readonly property var bands: Theme.t.sheen || []
    visible: bands.length === 3
    // Where this piece lies in its window, and the window's size
    property point at: Qt.point(0, 0)
    readonly property real winW: Window.width > 0 ? Window.width : width
    readonly property real winH: Window.height > 0 ? Window.height : height
    function place() {
        if (!visible || !Window.contentItem) return
        const p = sheen.mapToItem(Window.contentItem, 0, 0)
        if (p.x !== at.x || p.y !== at.y) at = Qt.point(p.x, p.y)
    }
    onWidthChanged: Qt.callLater(place)
    onHeightChanged: Qt.callLater(place)
    onVisibleChanged: Qt.callLater(place)
    Component.onCompleted: Qt.callLater(place)
    // The panel moving in its window (a sidebar hidden, a guide shown)
    Connections {
        target: sheen.parent
        ignoreUnknownSignals: true
        function onXChanged() { Qt.callLater(sheen.place) }
        function onYChanged() { Qt.callLater(sheen.place) }
    }

    // A CSS gradient at 112°: along a line tilted 22° down from the
    // horizontal, as long as the window's diagonal seen along it
    Rectangle {
        readonly property real len: sheen.winW * 0.927 + sheen.winH * 0.375
        width: len
        height: sheen.winW + sheen.winH
        x: -sheen.at.x + (sheen.winW - width) / 2
        y: -sheen.at.y + (sheen.winH - height) / 2
        rotation: 22
        antialiasing: false
        readonly property var b: sheen.bands
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.04; color: Qt.rgba(1, 1, 1, 0) }
            GradientStop { position: 0.11; color: Qt.rgba(1, 1, 1, sheen.bands[0] || 0) }
            GradientStop { position: 0.14; color: Qt.rgba(1, 1, 1, (sheen.bands[0] || 0) * 0.6) }
            GradientStop { position: 0.20; color: Qt.rgba(1, 1, 1, sheen.bands[1] || 0) }
            GradientStop { position: 0.27; color: Qt.rgba(1, 1, 1, 0) }
            GradientStop { position: 0.57; color: Qt.rgba(1, 1, 1, 0) }
            GradientStop { position: 0.605; color: Qt.rgba(1, 1, 1, sheen.bands[2] || 0) }
            GradientStop { position: 0.645; color: Qt.rgba(1, 1, 1, 0) }
        }
    }
}
