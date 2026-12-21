import QtQuick

// A band rounded at the top only (a card's picture area): a rounded
// rectangle whose lower corners are cut off, as per-corner radii draw stray
// pixels without a GPU
Item {
    id: band
    property color color: "transparent"
    property real radius: 0
    default property alias content: inner.data
    clip: true
    Rectangle {
        width: parent.width
        height: parent.height + band.radius
        radius: band.radius
        color: band.color
    }
    Item {
        id: inner
        anchors.fill: parent
    }
}
