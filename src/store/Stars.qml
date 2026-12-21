import QtQuick
import Zirah.Ui
import Zirah.Store

// "★ 4.4 · 96 MB": the rating from ODRS (when reviews are shown) and a size.
Row {
    id: stars
    property string rating: ""
    property int reviews: 0
    property string after: ""
    property bool full: false
    property real fontSize: 11.5
    property color ink: Theme.c.muted
    spacing: 5
    PathIcon {
        visible: stars.rating !== ""
        anchors.verticalCenter: parent.verticalCenter
        path: Look.icons.star; size: Math.round(stars.fontSize * 1.1); lineWidth: 2
        color: Look.mono ? Look.ink : "#D97706"
    }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: {
            const parts = []
            if (stars.rating !== "") parts.push(stars.full ? (stars.reviews === 1 ? qsTr("%1 · 1 review").arg(stars.rating) : qsTr("%1 · %2 reviews").arg(stars.rating).arg(stars.reviews)) : stars.rating)
            if (stars.after !== "") parts.push(stars.after)
            return parts.join(" · ")
        }
        color: stars.ink
        font.family: Theme.t.font; font.pixelSize: Theme.fs(stars.fontSize)
    }
}
