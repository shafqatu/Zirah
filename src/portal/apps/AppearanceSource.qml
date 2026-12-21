import QtQuick
import Zirah.Ui
import Zirah.App

// The desktop's look for this backend, live: Zirah.Ui's Theme follows the
// shell's settings here once for every window (the picker, Open with), and
// the Settings portal reads what it tells other apps from these properties.
QtObject {
    id: source

    property list<QtObject> bindings: [
        Binding { target: Theme; property: "name"; value: Appearance.theme },
        Binding { target: Theme; property: "night"; value: Appearance.dark },
        Binding { target: Theme; property: "level"; value: Appearance.level },
        Binding {
            target: Theme; property: "wallpaper"
            value: {
                const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
                return v === "pattern" ? "" : v
            }
        },
        Binding { target: Theme; property: "accentOverride"; value: Appearance.accent },
        Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion },
        Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont },
        Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont },
        Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }
    ]

    // What the Settings portal says (settingsportal.h)
    readonly property bool dark: Theme.t.dark === true
    readonly property color accent: Theme.t.accent
    readonly property string style: Theme.t.style
    readonly property string font: Theme.t.font || ""
    readonly property string monoFont: Theme.t.monoFont || ""
    readonly property bool reduceMotion: Appearance.reduceMotion
    // Accessibility's high contrast is the Mono look with this flag
    readonly property bool contrast: (Appearance.prefs || {})["a11y.contrast"] === true
    readonly property real textScale: Theme.textScale
}
