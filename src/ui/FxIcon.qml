import QtQuick
import QtQuick.Window

// One of Zirah's illustrated icons, drawn for the current theme
// (branding/icons, rendered to /usr/share/zirah/icons/<theme>/<id>.png by
// the image build). `available` is false when the picture isn't installed,
// so callers can fall back to a line icon.
Item {
    id: icon
    property string iconId: ""
    property int size: 48
    // The largest size it will be drawn at. An icon that grows and shrinks (the
    // dock's tiles under the pointer) sets it, so its picture is decoded once at
    // that size instead of again at every step of the animation.
    property int maxSize: size
    readonly property string themeKey: ({ "Frosted": "frosted", "Glass": "glass", "Gel": "gel", "Unix Classic": "unix",
                                          "Gray Classic": "gray", "Mono": "mono" })[Theme.name] || "frosted"
    readonly property bool available: pic.status === Image.Ready
    width: size; height: size
    Image {
        id: pic
        anchors.fill: parent
        source: icon.iconId ? "file:///usr/share/zirah/icons/" + icon.themeKey + "/" + icon.iconId + ".png" : ""
        // At the screen's own pixels (the pictures are 256 pixels; see mkosi.build.chroot)
        sourceSize: {
            const px = Math.min(256, Math.ceil(Math.max(icon.size, icon.maxSize) * Math.max(1, Screen.devicePixelRatio)))
            return Qt.size(px, px)
        }
        smooth: true
        mipmap: true
    }
}
