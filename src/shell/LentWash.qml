import QtQuick
import QtQuick.Shapes
import Zirah.Shell

// The brass wash on a lent desktop's wallpaper (the board LendDesk): a soft
// glow from the middle of the top bar, under the Lent tag, as drawn: an ellipse
// at the top's middle, brass #E3B04B at 22% by day and 18% by night, gone at 60%
// of the way to the far corners. None in Mono. Drawn by the scene graph (no
// picture the size of the screen is kept for it).
Item {
    id: wash
    visible: !LendLook.mono
    // (CSS's "ellipse at 50% 0%" reaches the far corners at √2 × half the width
    // and √2 × the height; the glow is gone at 60% of that)
    readonly property real rx: Math.max(1, width * 0.4243)
    readonly property real ry: Math.max(1, height * 0.8485)
    readonly property color glow: Qt.alpha(LendLook.brass2, LendLook.dark ? 0.18 : 0.22)

    // A circle's gradient in a box rx high, stretched to ry
    Shape {
        x: Math.round(wash.width / 2 - wash.rx)
        width: 2 * wash.rx; height: wash.rx
        transform: Scale { yScale: wash.ry / wash.rx }
        ShapePath {
            strokeWidth: -1
            strokeColor: "transparent"
            fillGradient: RadialGradient {
                centerX: wash.rx; centerY: 0; centerRadius: wash.rx
                focalX: wash.rx; focalY: 0; focalRadius: 0
                GradientStop { position: 0; color: wash.glow }
                GradientStop { position: 1; color: Qt.alpha(LendLook.brass2, 0) }
            }
            startX: 0; startY: 0
            PathLine { x: 2 * wash.rx; y: 0 }
            PathLine { x: 2 * wash.rx; y: wash.rx }
            PathLine { x: 0; y: wash.rx }
            PathLine { x: 0; y: 0 }
        }
    }
}
