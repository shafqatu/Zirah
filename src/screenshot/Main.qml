import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Screenshot

// Zirah Screenshot's windows, all layer surfaces made once and kept:
//   - one capture overlay per screen (the frozen screen, the selection, the
//     bar), transparent and out of the way between captures
//   - the thumbnail at the bottom right after each picture
//   - a window per pinned picture
// (The card asking the person when another program wants a picture at once is
// drawn in the overlay of the screen in use: AskCard.qml.)
// The editor and the trim window are ordinary windows, made when needed.
Item {
    id: root

    // Every window of the app (the editor's and the recorder's too) follows the desktop's look
    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    // Per screen: the capture overlay, and the thumbnail (shown on the screen
    // the picture came from). The windows are the delegates themselves: Qt
    // only shows a window declared inside an Item once that Item's window is
    // visible, and these Items would have none.
    Instantiator {
        model: Qt.application.screens
        delegate: Overlay {}
    }
    Instantiator {
        model: Qt.application.screens
        delegate: Thumbnail {}
    }

    // What shows while recording (the recorder's bar, frame, drawing and camera
    // bubble), when the recorder's part is in this build
    Loader {
        active: ScreenshotApp.recorderAvailable
        source: "RecorderUi.qml"
    }

    // Pins come and go one at a time; a list model keeps the others' windows
    // (a plain list would remake them all, and lose where they were dragged)
    ListModel { id: pinModel }
    function syncPins() {
        const want = ScreenshotApp.pins
        const ids = want.map(p => p.id)
        for (let i = pinModel.count - 1; i >= 0; --i)
            if (ids.indexOf(pinModel.get(i).pinId) < 0) pinModel.remove(i)
        for (const p of want) {
            let found = false
            for (let i = 0; i < pinModel.count; ++i) if (pinModel.get(i).pinId === p.id) found = true
            if (!found) pinModel.append({ pinId: p.id, path: p.path, picW: p.width, picH: p.height, output: p.output, slot: p.index })
        }
    }
    Connections { target: ScreenshotApp; function onPinsChanged() { root.syncPins() } }
    Instantiator {
        model: pinModel
        delegate: PinWindow {}
    }
}
