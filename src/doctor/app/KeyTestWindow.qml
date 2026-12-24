import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Doctor

// The keyboard test (the repair shop's Hardware page): a window of its own,
// so every key comes here and none is a shortcut. Each key lights on the
// drawn keyboard when it comes. One that never comes, or comes again by
// itself (it repeats while nobody holds it, or bounces twice in a press),
// sticks. Done hands the answer to Hardware.keyboardDone.
Window {
    id: win
    width: 900; height: 520
    minimumWidth: 640; minimumHeight: 420
    visible: false
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Keyboard test")
    signal finished()

    readonly property var t: Theme.t
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    property var lit: ({})
    property var down: ({})
    property var repeats: ({})            // code → true: came by itself
    property var released: ({})           // code → when it was let go (ms), for a bounce
    property bool answered: false
    readonly property int litCount: Object.keys(lit).length
    readonly property int keyCount: keys.keys.length

    function open() {
        lit = ({}); down = ({}); repeats = ({}); released = ({})
        answered = false
        show(); raise(); requestActivate()
        catcher.forceActiveFocus()
    }
    function finish() {
        const missed = [], repeating = []
        for (const k of keys.keys) {
            if (win.repeats[k.code] === true) repeating.push(k.name)
            else if (win.lit[k.code] !== true) missed.push(k.name)
        }
        Hardware.keyboardDone(missed, repeating, keys.keys.length)
        answered = true
        close()
    }
    onClosing: if (!answered) Qt.callLater(win.finished)
    onVisibleChanged: if (!visible && answered) win.finished()

    // A key, by its place: the keyboard's own number (X and Wayland give it plus 8)
    function codeOf(event) { return event.nativeScanCode > 8 ? event.nativeScanCode - 8 : 0 }
    function pressed(event) {
        event.accepted = true
        const code = codeOf(event)
        if (!keys.has(code)) return
        const now = Date.now()
        // Held past its repeat delay, or a second press a moment after the first was let go
        if (event.isAutoRepeat || (released[code] !== undefined && now - released[code] < 45 && lit[code] === true)) {
            const r = Object.assign({}, repeats); r[code] = true; repeats = r
        }
        const l = Object.assign({}, lit); l[code] = true; lit = l
        const d = Object.assign({}, down); d[code] = true; down = d
    }
    function let_go(event) {
        event.accepted = true
        const code = codeOf(event)
        if (event.isAutoRepeat || !keys.has(code)) return
        const r = Object.assign({}, released); r[code] = Date.now(); released = r
        const d = Object.assign({}, down); delete d[code]; down = d
    }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap
        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }
        Panel {
            id: content
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: frame.width - 2 * frame.gap
            height: frame.height - y - frame.gap
            // Every key comes here first
            FocusScope {
                id: catcher
                anchors.fill: parent
                focus: true
                Keys.priority: Keys.BeforeItem
                Keys.onPressed: (event) => win.pressed(event)
                Keys.onReleased: (event) => win.let_go(event)
                Keys.onShortcutOverride: (event) => event.accepted = true
                Column {
                    x: 24; y: 20
                    width: parent.width - 48
                    spacing: 16
                    Row {
                        width: parent.width
                        spacing: 12
                        StatusIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 28
                            tone: Object.keys(win.repeats).length > 0 ? "warn" : win.litCount === win.keyCount ? "ok" : "now"
                        }
                        Column {
                            width: parent.width - 40
                            spacing: 3
                            Text {
                                width: parent.width
                                text: qsTr("Press each key once")
                                wrapMode: Text.Wrap
                                color: DoctorLook.text
                                font.family: Theme.t.brandFont || Theme.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold
                                Accessible.role: Accessible.Heading
                            }
                            Text {
                                width: parent.width
                                text: qsTr("Each key lights when it comes. One that never lights, or lights again by itself, sticks. Press briefly: a key held down repeats.")
                                wrapMode: Text.Wrap
                                color: DoctorLook.muted
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.15
                            }
                        }
                    }
                    Item {
                        width: parent.width
                        height: keys.height
                        KeyMap {
                            id: keys
                            anchors.horizontalCenter: parent.horizontalCenter
                            keySize: Math.max(24, Math.min(52, (parent.width - 14 * 4) / 15))
                            gap: 4
                            lit: win.lit
                            down: win.down
                            stuck: Object.keys(win.repeats).map((c) => keys.nameOf(Number(c)))
                        }
                    }
                    Text {
                        width: parent.width
                        text: {
                            const left = win.keyCount - win.litCount
                            const again = Object.keys(win.repeats).length
                            const parts = [left === 0 ? qsTr("Every key came.") : left === 1 ? qsTr("1 key hasn’t come yet.") : qsTr("%1 keys haven’t come yet.").arg(left)]
                            if (again === 1) parts.push(qsTr("1 key came again by itself."))
                            else if (again > 1) parts.push(qsTr("%1 keys came again by themselves.").arg(again))
                            return parts.join(" ")
                        }
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                        color: DoctorLook.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        Accessible.role: Accessible.StaticText
                    }
                }
                Row {
                    anchors.right: parent.right; anchors.bottom: parent.bottom
                    anchors.margins: 18
                    spacing: 8
                    PushButton {
                        text: qsTr("Start again")
                        icon: DoctorLook.icons.refresh
                        onClicked: { win.lit = ({}); win.down = ({}); win.repeats = ({}); win.released = ({}); catcher.forceActiveFocus() }
                    }
                    PushButton {
                        text: qsTr("Done")
                        primary: true
                        onClicked: win.finish()
                    }
                }
                Text {
                    anchors.left: parent.left; anchors.bottom: parent.bottom
                    anchors.margins: 22
                    width: parent.width / 2
                    text: qsTr("Keys the desktop keeps for itself, like the Zirah key, aren’t on the map.")
                    wrapMode: Text.Wrap
                    color: DoctorLook.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }
    }
}
