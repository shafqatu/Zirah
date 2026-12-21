import QtQuick
import Zirah.Ui
import Zirah.Office

// Zirah Office's illustrated icons (the DocumentsIcon board: office,
// doctext, docsheet, docslides) for the current theme, from the image's
// rendered set; drawn plainly here when the picture isn't installed.
Item {
    id: icon
    property string kind: "office"        // office, document, sheet, slides
    property int size: 32
    width: size; height: size
    readonly property string iconId: kind === "office" ? "office" : kind === "sheet" ? "docsheet" : kind === "slides" ? "docslides" : "doctext"
    FxIcon { id: fx; anchors.fill: parent; size: icon.size; iconId: icon.iconId }
    Rectangle {
        visible: !fx.available
        anchors.fill: parent
        radius: Look.square ? 0 : icon.size * 0.24
        color: Look.mono ? "#FFFFFF" : Look.hue(icon.kind === "office" ? "#1D4ED8" : Look.kindHue(icon.kind)).soft
        border.width: Look.mono || Look.classic ? 1 : 0
        border.color: Look.mono ? "#000000" : Look.cardBorder
        PathIcon {
            anchors.centerIn: parent
            size: Math.round(icon.size * 0.58)
            lineWidth: 1.9
            color: Look.mono ? "#000000" : Look.hue(icon.kind === "office" ? "#1D4ED8" : Look.kindHue(icon.kind)).deep
            path: Look.icons[icon.kind === "sheet" ? "sheet" : icon.kind === "slides" ? "slides" : "doc"]
        }
    }
}
