import QtQuick
import Zirah.Ui
import "Tm.js" as Tm

// A row's picture: an app's own icon (Zirah's drawings, or the app's icon on
// its tile), a Windows app's own picture, or a line glyph on a tile in the
// look's icon style (services, the desktop, programs of their own).
Item {
    id: icon
    property string appId: ""
    property string iconName: ""
    property string picture: ""
    property string glyph: ""
    property int size: 22
    readonly property var t: Theme.t
    readonly property var tile: Tm.tile(glyph, t)
    readonly property bool app: appId !== "" && (app_.illustrated || iconName !== "")
    width: size; height: size

    AppIcon {
        id: app_
        visible: icon.app && own.status !== Image.Ready
        appId: icon.appId
        icon: icon.iconName
        size: icon.size
        radius: Math.round(icon.size * 0.26)
    }
    Image {
        id: own
        anchors.fill: parent
        visible: status === Image.Ready
        source: icon.picture !== "" ? "file://" + icon.picture : ""
        sourceSize: Qt.size(icon.size * 2, icon.size * 2)
        fillMode: Image.PreserveAspectFit
        asynchronous: true
    }
    Rectangle {
        visible: !icon.app && own.status !== Image.Ready
        anchors.fill: parent
        radius: Theme.c.square ? 0 : icon.tile.r * icon.size / 22
        border.width: 1
        border.color: icon.tile.border
        gradient: Gradient {
            GradientStop { position: 0; color: icon.tile.bg }
            GradientStop { position: 1; color: icon.tile.grad ? icon.tile.bg2 : icon.tile.bg }
        }
        PathIcon {
            anchors.centerIn: parent
            size: Math.round(icon.size * 0.64)
            lineWidth: 2.2
            path: Tm.glyph(icon.glyph)
            color: icon.tile.ink
        }
    }
}
