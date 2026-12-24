import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Widgets
import Zirah.WidgetHost

// The widget host's windows: each of Zirah's own widgets placed on the
// desktop, and the "Add widgets" sheet. The look follows Control Panel ›
// Appearance, here and (through the host) in every walled widget.
Item {
    id: root

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    // What a walled widget is told of the look (its Theme is set from it)
    readonly property var look: ({ name: Theme.name, dark: Theme.dark, night: Theme.night, level: Theme.level,
                                   accent: Theme.accentOverride, textScale: Theme.textScale, uiFont: Theme.uiFont,
                                   monoFont: Theme.monoFont, rtl: Qt.application.layoutDirection === Qt.RightToLeft,
                                   lang: Qt.uiLanguage })
    onLookChanged: Host.setLook(look)
    Component.onCompleted: { Host.setLook(look); sync() }

    // Zirah's own on the desktop: one window each, kept while it stays placed
    // (a new one doesn't make the others again)
    ListModel { id: placed }
    function sync() {
        const want = Host.zirahPlaced
        for (let i = placed.count - 1; i >= 0; --i)
            if (!want.some(w => w.id === placed.get(i).pid)) placed.remove(i)
        for (const w of want) {
            let here = false
            for (let i = 0; i < placed.count; ++i) if (placed.get(i).pid === w.id) here = true
            if (!here) placed.append({ pid: w.id, json: JSON.stringify(w) })
        }
    }
    Connections { target: Host; function onPlacedChanged() { root.sync() } }
    Instantiator {
        model: placed
        delegate: ZirahPlacement {
            required property string json
            entry: JSON.parse(json)
        }
    }

    // (made by an Instantiator: a Window inside an Item waits for that
    // Item's window to show, which never comes here)
    Instantiator {
        model: 1
        delegate: Sheet {}
    }
    // A widget's key, asked for by the host itself (KeyCard.qml)
    Instantiator {
        model: 1
        delegate: KeyCard {}
    }
}
