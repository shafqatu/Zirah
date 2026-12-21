import QtQuick
import Zirah.Ui
import Zirah.Shell

// Visual alerts (Control Panel › Accessibility › Hearing, "When a sound
// alerts you, also"): the window that rang glows amber for a moment, or the
// whole screen flashes pale amber (a11ykeys.cpp decides which, and when).
// Drawn in the Overlay's surface, above everything, taking no input. With
// Reduce motion the flash is a plain one, shown and gone without a fade.
// Mono: black, as everything there.
Item {
    id: flash
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray"
    readonly property bool still: Theme.reduceMotion === true
    property string kind: ""
    property rect area: Qt.rect(0, 0, 0, 0)
    // Showing now: the Overlay is on the screen for it (Presence.qml)
    readonly property bool active: shown.opacity > 0
    enabled: false   // never takes a click

    Connections {
        target: A11yKeys
        function onFlash(kind, rect) {
            flash.kind = kind
            flash.area = rect
            fade.stop()
            shown.opacity = 1
            if (A11yKeys.holdFlash) return
            if (flash.still) plain.restart()
            else fade.restart()
        }
    }
    Timer { id: plain; interval: 180; onTriggered: shown.opacity = 0 }
    NumberAnimation { id: fade; target: shown; property: "opacity"; from: 1; to: 0; duration: 520; easing.type: Easing.InQuad }

    Item {
        id: shown
        anchors.fill: parent
        opacity: 0
        visible: opacity > 0

        // The screen
        Rectangle {
            visible: flash.kind === "screen"
            anchors.fill: parent
            color: flash.mono ? "#000000" : flash.t.night ? "#FBBF24" : "#FDE68A"
            opacity: flash.mono ? 0.45 : 0.55
        }

        // The window: a glow around it and a light wash over it
        Rectangle {
            visible: flash.kind === "window"
            x: flash.area.x - 6; y: flash.area.y - 6
            width: flash.area.width + 12; height: flash.area.height + 12
            radius: flash.square || flash.mono ? 0 : 14
            color: "transparent"
            border.width: 6
            border.color: flash.mono ? "#000000" : Qt.rgba(0.96, 0.62, 0.04, 0.45)
        }
        Rectangle {
            visible: flash.kind === "window"
            x: flash.area.x - 2; y: flash.area.y - 2
            width: flash.area.width + 4; height: flash.area.height + 4
            radius: flash.square || flash.mono ? 0 : 10
            color: flash.mono ? "transparent" : Qt.rgba(0.99, 0.90, 0.54, 0.28)
            border.width: flash.mono ? 3 : 2.5
            border.color: flash.mono ? "#000000" : "#F59E0B"
        }
    }
}
