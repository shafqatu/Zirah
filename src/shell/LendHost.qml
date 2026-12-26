import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// Lend it safely's big cards, above everything (LendDesk.face): the owner's
// Lend sheet, Switching and the note afterwards; the borrower's Hello and Give
// it back. A full-screen surface by the overlay's own name, so a password on
// it is drawn black in captures like the overlay's (Overlay.qml's `secret`).
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: Screen.width; height: Screen.height
    readonly property var t: Theme.t
    readonly property string face: LendDesk.face
    readonly property bool modal: face === "sheet" || face === "hello" || face === "giveback"
    readonly property bool dim: face === "sheet" || face === "giveback" || face === "switching"
    readonly property var card: face === "sheet" ? sheetLoader.item : face === "switching" ? switchLoader.item : face === "note" ? noteLoader.item
                                : face === "hello" ? helloLoader.item : face === "giveback" ? giveLoader.item : null
    readonly property real top: Shell.barHeight + 12

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorBottom | Layer.AnchorLeft | Layer.AnchorRight,
                    -1, Layer.KeyboardNone, "zirah-overlay")
        updateInput()
        presence.ready = true
    }
    Presence { id: presence; window: win; linger: 200; shown: win.face !== "" }
    function updateInput() {
        if (face === "") Layer.setInputRect(win, 0, 0, 1, 1)
        else if (face === "note" && card) {
            // (where the note is on the screen: its own x and y are inside its loader)
            // (the whole card: its own 0, 0 is its right end in a window turned round for Urdu)
            const p = card.mapToItem(null, 0, 0, card.width, card.height)
            Layer.setInputRect(win, Math.floor(p.x), Math.floor(p.y), Math.ceil(p.width) + 1, Math.ceil(p.height) + 1)
        }
        else Layer.setInputRect(win, 0, 0, width, height)
        Layer.setKeyboard(win, modal ? Layer.KeyboardExclusive
                               : face === "note" || (face === "switching" && LendDesk.phase === "failed") ? Layer.KeyboardOnDemand : Layer.KeyboardNone)
    }
    onFaceChanged: { Qt.callLater(updateInput); repaint.kick(); Qt.callLater(() => { if (win.card) win.card.forceActiveFocus() }) }
    onCardChanged: Qt.callLater(updateInput)
    Connections { target: LendDesk; function onPhaseChanged() { Qt.callLater(win.updateInput) } }
    Connections {
        target: win.card
        ignoreUnknownSignals: true
        function onHeightChanged() { if (win.face === "note") Qt.callLater(win.updateInput) }
    }

    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    Rectangle {
        anchors.fill: parent
        visible: win.dim
        color: win.t.ovBg
    }

    // (each made on first use, then kept while this person lends or borrows)
    Loader {
        id: sheetLoader
        // (kept while it switches: a refused password comes back to the same picks)
        active: win.face === "sheet" || win.face === "switching"
        visible: win.face === "sheet"
        x: Math.round((win.width - width) / 2)
        y: Math.round(Math.max(win.top, (win.height - height) / 2))
        sourceComponent: LendSheet {
            width: Math.min(972, win.width - 32)
            maxHeight: win.height - win.top - 12
            menu: lendMenu
        }
    }
    Loader {
        id: switchLoader
        active: win.face === "switching"
        x: Math.round((win.width - width) / 2)
        y: Math.round(Math.max(win.top, (win.height - height) / 2 - 40))
        sourceComponent: LendSwitching {}
    }
    Loader {
        id: noteLoader
        active: win.face === "note"
        x: Math.round((win.width - width) / 2)
        y: Math.round(Shell.barHeight + 36)
        sourceComponent: LendNote { width: Math.min(996, win.width - 32) }
    }
    Loader {
        id: helloLoader
        active: win.face === "hello"
        x: Math.round((win.width - width) / 2)
        y: Math.round(Math.max(win.top + 48, (win.height - height) / 2))
        sourceComponent: LendHello { width: Math.min(884, win.width - 32); menu: lendMenu }
    }
    Loader {
        id: giveLoader
        active: win.face === "giveback"
        x: Math.round((win.width - width) / 2)
        y: Math.round(Math.max(win.top, (win.height - height) / 2 - 40))
        sourceComponent: LendGiveBack { width: Math.min(816, win.width - 32); menu: lendMenu }
    }
    // Hello's tag, above its card
    LendTagPill {
        visible: win.face === "hello" && helloLoader.item !== null
        anchors.horizontalCenter: parent.horizontalCenter
        y: helloLoader.y - height - 26
        fontSize: 13
        text: Number(Lend.status.until || 0) > 0 ? qsTr("Lent by %1 · until %2").arg(Lend.ownerFirst).arg(Lend.timeText(Number(Lend.status.until)))
                                                 : qsTr("Lent by %1 · no end time").arg(Lend.ownerFirst)
    }

    // The menus of the sheet's and Hello's choices
    ContextMenu { id: lendMenu }
}
