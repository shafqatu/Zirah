import QtQuick
import Zirah.Ui
import Zirah.Pictures
import "PicIcons.js" as Icons

// The slideshow (board step Slideshow, F5): the whole screen, one picture
// fading into the next, each moving slowly (or not, with Reduce motion), every
// few seconds; Space pauses, arrows go back and on, Esc ends it. The controls
// show when the pointer moves.
Rectangle {
    id: show
    color: "#000000"
    property bool running: true
    property int interval: (PicturesApp.settings.slideInterval || 5) * 1000
    property string effect: PicturesApp.settings.slideEffect || "pan"
    property bool shuffle: PicturesApp.settings.slideShuffle === true
    property bool repeat: PicturesApp.settings.slideRepeat !== false
    property bool showControls: true
    property real progress: 0
    property bool demo: false
    property var order: []
    property int pos: 0
    signal ended()
    focus: true

    function start() {
        const n = PicturesApp.folder.count
        let o = []
        for (let k = 0; k < n; ++k) o.push((PicturesApp.index + k) % n)
        if (shuffle) {
            const first = o.shift()
            for (let k = o.length - 1; k > 0; --k) { const j = Math.floor(Math.random() * (k + 1)); const t = o[k]; o[k] = o[j]; o[j] = t }
            o.unshift(first)
        }
        order = o
        pos = 0
        a.source = PicturesApp.folder.pathAt(order[0] ?? 0)
        a.opacity = 1; b.opacity = 0
        front = a
        running = true
        tick.restart()
        poke()
        forceActiveFocus()
    }
    property PictureView front: a
    function go(delta) {
        if (order.length === 0) return
        let p = pos + delta
        if (p >= order.length) { if (!repeat) { show.ended(); return } p = 0 }
        if (p < 0) p = order.length - 1
        pos = p
        const back = front === a ? b : a
        back.source = PicturesApp.folder.pathAt(order[pos])
        back.panPhase = (back.panPhase + 1) % 4
        fade.from = front; fade.to = back
        fade.restart()
        front = back
        PicturesApp.go(order[pos])
        progressAnim.restart()
    }
    function poke() { showControls = true; hide.restart() }
    Timer { id: hide; interval: 2500; onTriggered: if (!show.demo) show.showControls = false }
    Timer { id: tick; interval: show.interval; repeat: true; running: show.running && show.visible && !show.demo; onTriggered: show.go(1) }
    NumberAnimation on progress { id: progressAnim; from: 0; to: 1; duration: show.interval; running: show.running && show.visible && !show.demo; loops: 1 }

    component SlideView: PictureView {
        property int panPhase: 0
        anchors.fill: parent
        interactive: false
        // The slow pan: a little bigger than the screen, moving across it
        scale: show.effect === "pan" && !Theme.reduceMotion ? 1.06 : 1
        transform: Translate {
            x: show.effect === "pan" && !Theme.reduceMotion ? (panPhase % 2 ? 1 : -1) * show.progress * show.width * 0.025 : 0
            y: show.effect === "pan" && !Theme.reduceMotion ? (panPhase > 1 ? 1 : -1) * show.progress * show.height * 0.02 : 0
        }
    }
    SlideView { id: a }
    SlideView { id: b; opacity: 0 }
    ParallelAnimation {
        id: fade
        property Item from
        property Item to
        NumberAnimation { target: fade.from; property: "opacity"; to: 0; duration: show.effect === "none" || Theme.reduceMotion ? 0 : 700 }
        NumberAnimation { target: fade.to; property: "opacity"; to: 1; duration: show.effect === "none" || Theme.reduceMotion ? 0 : 700 }
    }

    MouseArea { anchors.fill: parent; hoverEnabled: true; onPositionChanged: show.poke(); onClicked: show.poke(); cursorShape: show.showControls ? Qt.ArrowCursor : Qt.BlankCursor }
    Keys.onSpacePressed: { running = !running; poke() }
    Keys.onRightPressed: { go(1); poke() }
    Keys.onLeftPressed: { go(-1); poke() }
    Keys.onEscapePressed: show.ended()

    // ---- the controls ----
    component Round: Rectangle {
        id: rd
        property string path: ""
        property string label: ""
        property string command: ""        // its tip: the command's name and keys (the window's tipOf)
        property bool on: false
        signal clicked()
        width: 36; height: 36; radius: Tokens.round ? 18 : 0
        color: on ? Qt.rgba(1, 1, 1, 0.18) : rdMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.1) : "transparent"
        Accessible.role: Accessible.Button
        Accessible.name: label
        PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2.2; path: rd.path; color: "#FFFFFF" }
        MouseArea { id: rdMouse; anchors.fill: parent; hoverEnabled: true; onClicked: { rd.clicked(); show.poke() } }
        HoverTip { target: rd; hovered: rdMouse.containsMouse && show.showControls; command: rd.command; text: rd.label }
    }
    component Opt: Rectangle {
        id: op
        property string path: ""
        property string text: ""
        property bool on: false
        signal clicked()
        anchors.verticalCenter: parent.verticalCenter
        height: 30; width: opRow.implicitWidth + 20
        radius: Tokens.square ? 0 : 15
        color: on ? Qt.rgba(1, 1, 1, 0.16) : opMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.08) : "transparent"
        Accessible.role: Accessible.Button
        Accessible.name: text
        Row {
            id: opRow
            anchors.centerIn: parent; spacing: 6
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; path: op.path; color: "#FFFFFF" }
            Text { text: op.text; font.family: Tokens.font; font.pixelSize: Theme.fs(13); font.weight: op.on ? Font.DemiBold : Font.Medium; color: "#FFFFFF" }
        }
        MouseArea { id: opMouse; anchors.fill: parent; hoverEnabled: true; onClicked: { op.clicked(); show.poke() } }
    }

    Rectangle {
        id: bar
        anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 40
        width: barRow.implicitWidth + 20; height: 52
        radius: Tokens.square ? 0 : 26
        color: Tokens.mono ? "#000000" : Qt.rgba(22 / 255, 22 / 255, 26 / 255, 0.62)
        border.width: 1; border.color: Tokens.mono ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.18)
        opacity: show.showControls ? 1 : 0
        Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.dur } }
        Row {
            id: barRow
            anchors.centerIn: parent
            spacing: 6
            Round { path: Icons.ic.skipBack; label: qsTr("Previous"); command: "previous"; onClicked: show.go(-1) }
            Round { path: show.running ? Icons.ic.pause : Icons.ic.play; label: show.running ? qsTr("Pause") : qsTr("Play"); command: "pauseSlideshow"; on: true; onClicked: show.running = !show.running }
            Round { path: Icons.ic.skipFwd; label: qsTr("Next"); command: "next"; onClicked: show.go(1) }
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 1; height: 24; color: Qt.rgba(1, 1, 1, 0.25) }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: 150; spacing: 4
                Item {
                    width: parent.width; height: 14
                    Text { text: qsTr("%1 of %2").arg(show.pos + 1).arg(show.order.length); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; color: "#FFFFFF" }
                    Text { anchors.right: parent.right; text: show.running ? qsTr("next in %1 s").arg(Math.max(1, Math.ceil((1 - show.progress) * show.interval / 1000))) : qsTr("paused"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Qt.rgba(1, 1, 1, 0.7) }
                }
                Rectangle {
                    width: parent.width; height: 4; radius: 2; color: Qt.rgba(1, 1, 1, 0.25)
                    Rectangle { width: parent.width * show.progress; height: 4; radius: 2; color: "#FFFFFF" }
                }
            }
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 1; height: 24; color: Qt.rgba(1, 1, 1, 0.25) }
            Opt {
                path: Icons.ic.speed
                text: qsTr("Every %1 s").arg(show.interval / 1000)
                onClicked: { const steps = [3, 5, 8, 15, 30]; const now = show.interval / 1000; const k = steps.indexOf(now); PicturesApp.set("slideInterval", steps[(k + 1) % steps.length]) }
            }
            Opt {
                path: Icons.ic.image
                text: show.effect === "pan" ? qsTr("Slow pan and fade") : show.effect === "fade" ? qsTr("Fade") : qsTr("Straight cut")
                on: show.effect !== "none"
                onClicked: PicturesApp.set("slideEffect", show.effect === "pan" ? "fade" : show.effect === "fade" ? "none" : "pan")
            }
            Opt { path: Icons.ic.shuffle; text: qsTr("Shuffle"); on: show.shuffle; onClicked: PicturesApp.set("slideShuffle", !show.shuffle) }
            Opt { path: Icons.ic.repeat; text: qsTr("Repeat"); on: show.repeat; onClicked: PicturesApp.set("slideRepeat", !show.repeat) }
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 1; height: 24; color: Qt.rgba(1, 1, 1, 0.25) }
            Round { path: Icons.ic.unfull; label: qsTr("End the slideshow (Esc)"); command: "endSlideshow"; onClicked: show.ended() }
        }
    }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 14
        opacity: bar.opacity
        text: qsTr("Space pauses · arrows go back and on · Esc ends the slideshow")
        font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Qt.rgba(1, 1, 1, 0.75)
    }
}
