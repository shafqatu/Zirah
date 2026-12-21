import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Nearby

// A link (or text) to send, in a small window of its own: Firefox's "Send to a
// Nearby Device…" while Nearby Share's window is already open. Firefox can't
// hand over an activation token, so the open window can't come forward; a new
// window does, under Wayfire's rules, so the form opens here, in front, with
// the keyboard. It's made anew for each link (a window shown again is new to
// the compositor too) and closes after Send or Cancel.
Window {
    id: win
    width: 620
    height: Math.min(600, column.implicitHeight + titleBar.height + 2 * frame.gap + 48)
    minimumWidth: 460; minimumHeight: 300
    visible: false
    transientParent: null   // its own window, not a dialog of the main one (that stays where it is)
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Send to a Nearby Device")

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property real radius: t.appRadius
    readonly property bool mono: t.style === "mono"
    readonly property bool dark: Theme.dark

    // The same tones as the main window (ComposeForm draws with them)
    function tone(name) {
        switch (name) {
        case "ok": return mono ? c.text : (dark ? Qt.lighter(c.ok, 1.25) : Qt.darker(c.ok, 1.35))
        case "warn": return mono ? c.text : (dark ? Qt.lighter(c.warn, 1.2) : Qt.darker(c.warn, 1.6))
        case "bad": return mono ? c.text : (dark ? Qt.lighter(c.bad, 1.3) : c.bad)
        case "accent": return mono ? c.text : (dark ? Qt.lighter(c.accent, 1.2) : Qt.darker(c.accent, 1.08))
        default: return c.text
        }
    }
    function fill(name) {
        return mono ? c.text : name === "ok" ? c.ok : name === "warn" ? c.warn : name === "bad" ? c.bad : c.accent
    }
    function soft(name, a) { return mono ? "transparent" : Qt.alpha(fill(name), a === undefined ? (dark ? 0.2 : 0.13) : a) }
    function plural(n, one, many) { return (n === 1 ? one : many).arg(n) }
    function deviceName(d) { return (d && (d.myName || d.alias)) || qsTr("A device") }

    /** Show this text (a link) and the page's title, in a window the compositor sees as new. */
    function open(text, linkTitle) {
        if (visible) hide()
        form.reset(text, linkTitle)
        show()
        requestActivate()
        form.reset(text, linkTitle)   // again, now that it's shown: the text takes the keyboard
    }

    Shortcut { sequence: "Escape"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }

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
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }
        Panel {
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: frame.width - 2 * frame.gap
            height: frame.height - y - frame.gap
            Flickable {
                anchors.fill: parent
                anchors.margins: 20
                contentHeight: column.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: column
                    width: parent.width
                    spacing: 12
                    Row {
                        spacing: 10
                        AppIcon { appId: "org.zirah.Nearby"; size: 28; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Send text or a link")
                            color: Theme.c.text
                            font.family: win.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }
                    }
                    ComposeForm { id: form; width: parent.width; onDismissed: win.close() }
                }
            }
        }
    }
}
