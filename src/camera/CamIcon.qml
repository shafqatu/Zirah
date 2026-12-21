import QtQuick
import Zirah.Ui
import Zirah.Camera

// Zirah Camera's illustrated icon (FxIcon "camera"), or the webcam's;
// a line camera on a tinted tile while the pictures aren't installed
Item {
    id: ci
    property int size: 34
    property string iconId: "camera"
    width: size; height: size
    FxIcon { id: fx; anchors.fill: parent; size: ci.size; iconId: ci.iconId }
    Rectangle {
        visible: !fx.available
        anchors.fill: parent
        radius: Tokens.square ? 0 : ci.size * 0.24
        color: Tokens.mono ? Tokens.monoBg : Qt.rgba(14 / 255, 165 / 255, 233 / 255, 0.16)
        border.width: Tokens.mono ? 1 : 0; border.color: Tokens.monoInk
        PathIcon { anchors.centerIn: parent; size: ci.size * 0.6; lineWidth: 2; color: Tokens.mono ? Tokens.monoInk : "#0284C7"
                   path: "M4 8a2 2 0 0 1 2-2h2l1.5-2h5L16 6h2a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2z M12 10a2.5 2.5 0 1 0 0 5a2.5 2.5 0 1 0 0-5z" }
    }
}
