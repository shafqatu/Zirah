import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// The card of the tour and of "Show me on my screen" (GuideHost.qml): him, what
// to do, and the buttons. In the middle of the screen it asks; beside the dock
// it goes along; under his face in the top bar it says where he is. It doesn't
// take the keyboard by itself, so typing and the open panel stay as they are, and
// everything around it works as always; Super+F1 gives it the keyboard (Tab and
// Enter; Escape goes back), and so does asking for the tour. With the professor switched off the
// card is narrower and the words do it alone.
Window {
    id: win
    property string spot: "corner"       // mid, corner, up
    property bool atLeft: false          // the corner at the other side: what he shows is in this one
    property real screenWidth: 1280
    property var card: null              // { move, loop, title, body, keys, steps: [at, of], buttons: [{ key, label, primary }], x }
    signal pressed(string key)
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool him: Shell.prefs["professor.show"] !== false
    readonly property var now: card || last
    property var last: ({})
    onCardChanged: {
        if (card) { last = card; Qt.callLater(updateInput) }
        else giveBack()
    }
    // (the card is written anew whenever a window moves: the same buttons stay, with the keyboard on them)
    readonly property string buttonsAre: JSON.stringify(now.buttons || [])
    property var buttons: []
    onButtonsAreChanged: { buttons = JSON.parse(buttonsAre); if (keys && spot !== "mid") Qt.callLater(firstButton) }
    property var host: null              // GuideHost.qml
    property bool keys: false
    Connections { target: win.host; function onKeysWanted() { win.takeKeys() } }
    function takeKeys() {
        if (!card) return
        keys = true
        // (exclusive for a moment, or the compositor leaves it where it is)
        Layer.setKeyboard(win, Layer.KeyboardExclusive)
        settle.restart()
        // Asked by itself at the start, no button is ready for a stray Enter: Tab first
        if (spot === "mid") plate.forceActiveFocus(); else firstButton()
    }
    function firstButton() { const b = row.children.find(c => c.visible && c.activeFocusOnTab); if (b) b.forceActiveFocus() }
    function giveBack() { if (keys) { keys = false; settle.stop(); Layer.setKeyboard(win, Layer.KeyboardNone) } }
    Timer { id: settle; interval: 400; onTriggered: if (win.keys) Layer.setKeyboard(win, Layer.KeyboardOnDemand) }
    onActiveChanged: if (!active && !settle.running) giveBack()
    function press(key) { giveBack(); pressed(key) }
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: him ? 460 : 380
    // The card stands at the bottom (under the bar: at the top) of it; taller when its words
    // are (Urdu's Nastaliq letters stand high)
    height: Math.max(Math.round(Theme.fs(270)), plate.height + 4)
    readonly property string edge: Shell.dockPosition

    Component.onCompleted: {
        const gap = 14
        Layer.setup(win, Layer.Overlay, spot === "mid" ? Layer.AnchorNone : spot === "up" ? Layer.AnchorTop | Layer.AnchorRight : Layer.AnchorBottom | Layer.AnchorRight,
                    0, Layer.KeyboardNone, "zirah-guide", spot === "up" ? 8 : 0, gap, gap, 0)
        place()
        presence.ready = true
    }
    // Clear of the dock, wherever it is
    readonly property int dockSpace: 34 + Math.round((Shell.prefs["dock.size"] ?? 50) * 0.24) + 40
    function place() {
        if (spot !== "corner") return
        // (Layer swaps left and right on a desktop turned round: then "right" is the left margin)
        const near = Say.rightToLeft ? "left" : "right", far = Say.rightToLeft ? "right" : "left"
        const right = atLeft ? screenWidth - width - (edge === far ? dockSpace : 14) : edge === near ? dockSpace : 14
        Layer.setMargins(win, 0, right, edge === "bottom" ? dockSpace : 14, 0)
    }
    onAtLeftChanged: place()
    onWidthChanged: place()
    onEdgeChanged: place()
    onDockSpaceChanged: place()
    Presence { id: presence; window: win; shown: win.card !== null }
    function updateInput() {
        if (card) Layer.setInputRect(win, 0, plate.y, width, plate.height)
        else Layer.setInputRect(win, -8, -8, 1, 1)
    }

    Rectangle {
        id: plate
        width: parent.width
        height: top.height + foot.height + 2
        y: win.spot === "up" ? 0 : win.spot === "mid" ? Math.round((parent.height - height) / 2) : parent.height - height
        // (its place changes after its height: the clicks go by where it ends up)
        onHeightChanged: win.updateInput()
        onYChanged: win.updateInput()
        radius: win.t.popRadius
        color: win.t.popSolid
        border.width: 1
        border.color: win.t.winOutline      // (it often lies over an open panel of its own colour)
        opacity: win.card ? 1 : 0
        Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.dur } }
        // Escape: "Not now" to the question, otherwise the keyboard goes back
        Keys.onEscapePressed: {
            const b = win.buttons
            if (win.spot === "corner" || !b.length) win.giveBack(); else win.press(b[b.length - 1].key)
        }
        Accessible.role: Accessible.AlertMessage
        Accessible.name: (win.now.title || "") + " " + (win.now.say || win.now.body || "") + (win.spot === "corner" ? " " + qsTr("Super and F1 for this card’s buttons.") : "")

        Item {
            id: top
            x: 1; y: 1
            width: parent.width - 2
            height: Math.max(win.him ? 168 : 60, words.implicitHeight + 30)
            Professor {
                visible: win.him
                active: win.him && win.card !== null
                x: -2
                anchors.bottom: parent.bottom
                anchors.bottomMargin: -1
                width: 170; height: 170
                move: win.now.move || "calm"
                loop: win.now.loop === true
                description: qsTr("The professor. Press to see his move again.")
            }
            Column {
                id: words
                x: win.him ? 170 : 18
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 20
                spacing: 5
                // How far: a tick for each thing done, a ring around this one
                Row {
                    visible: (win.now.steps || [0, 0])[1] > 0
                    spacing: 4
                    bottomPadding: 3
                    Accessible.role: Accessible.StaticText
                    Accessible.name: qsTr("Step %1 of %2").arg((win.now.steps || [0, 0])[0]).arg((win.now.steps || [0, 0])[1])
                    Repeater {
                        model: (win.now.steps || [0, 0])[1]
                        delegate: PathIcon {
                            required property int index
                            readonly property int at: (win.now.steps || [0, 0])[0]
                            readonly property bool done: index + 1 < at || (index + 1 === at && win.now.praise === true)
                            readonly property bool now: index + 1 === at && !done
                            size: 18
                            lineWidth: done || now ? 2.4 : 1.6
                            color: done || now ? (win.mono ? win.t.text : win.t.dark ? win.t.accent : "#1C4FD6") : Qt.alpha(win.t.text, 0.45)
                            path: done ? "M4 13l5 5L20 6" : now ? "M6 6.5C9 3 17 3 19.5 9S17 20.5 11 20.5S2.500 14 5 8" : "M12 6a6 6 0 1 0 0.01 0"
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: win.now.title || ""
                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold
                }
                Text {
                    visible: text !== ""
                    width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
                    textFormat: Text.PlainText
                    text: win.now.body || ""
                    color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(14.5)
                }
                // Keys, as they look on the keyboard
                Row {
                    visible: (win.now.keys || []).length > 0
                    topPadding: 4
                    spacing: 6
                    Repeater {
                        model: win.now.keys || []
                        delegate: KeyCap { required property string modelData; text: modelData; anchors.verticalCenter: parent.verticalCenter }
                    }
                }
            }
        }
        Rectangle {
            id: foot
            readonly property var buttons: win.buttons
            visible: buttons.length > 0
            x: 1
            anchors.top: top.bottom
            width: parent.width - 2
            height: visible ? row.implicitHeight + 25 : 0
            color: win.mono ? win.t.popSolid : Qt.alpha(win.t.text, 0.04)
            bottomLeftRadius: Math.max(0, plate.radius - 1)
            bottomRightRadius: Math.max(0, plate.radius - 1)
            Rectangle { width: parent.width; height: 1; color: win.mono ? win.t.text : win.t.divider }
            Flow {
                id: row
                x: 13; y: 12
                width: parent.width - 26
                spacing: 8
                Repeater {
                    model: foot.buttons
                    delegate: PushButton {
                        id: answer
                        required property var modelData
                        required property int index
                        primary: modelData.primary === true
                        fontSize: 14; padding: 16; height: 38
                        text: modelData.label
                        onClicked: win.press(modelData.key)
                        // Escape answers with the last one (away from the corner)
                        HoverHandler { id: answerHover }
                        HoverTip { target: answer; hovered: answerHover.hovered && win.spot !== "corner" && answer.index === foot.buttons.length - 1; text: answer.text + " (Esc)" }
                    }
                }
            }
        }
    }
}
