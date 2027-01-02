import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Screenshot

// "Terminal wants a picture of your screen": a program other than the shell
// asked for a picture taken at once (`zirah-screenshot --screen` or
// `--window`, or the D-Bus calls Screen and Window; see callers.h). The same
// kind of card the screen-sharing portal shows (src/portal/ShareCard.qml):
// the screen dimmed, the card in the theme's menu colours, who asks and from
// which program, Don't allow / Take the picture. Esc says no. The answer
// waits a moment after the card appears, so a click or an Enter meant for the
// window underneath can't give it.
//
// Drawn in the capture overlay of the screen in use (Overlay.qml), which is
// always mapped and leaves itself out of every picture, and which gives the
// card the pointer and the keyboard while it shows. A layer surface of its
// own would have to be mapped and unmapped for each question, which Wayfire
// 0.9 doesn't reliably do for this program's windows.
Item {
    id: ask
    required property string output
    readonly property var t: Theme.t
    readonly property var a: ScreenshotApp.asking
    readonly property bool shown: (a.what || "") !== "" && a.output === output
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property bool wantsWindow: a.what === "window"
    readonly property string appName: (a.name || "") !== "" ? a.name : qsTr("A program")
    readonly property bool knownIcon: (a.appId || "") !== "" || (a.icon || "") !== ""
    property bool ready: false
    property bool answered: false
    visible: shown

    onShownChanged: {
        if (!shown) return
        ready = false
        answered = false
        readyTimer.restart()
        takeFocus()
    }
    function takeFocus() { Qt.callLater(() => card.forceActiveFocus()) }

    Timer { id: readyTimer; interval: 700; onTriggered: ask.ready = true }

    function answer(allow) {
        if (!shown || answered || (allow && !ready)) return
        answered = true
        ScreenshotApp.answerAsking(allow)
    }

    Rectangle { anchors.fill: parent; color: ask.t.ovBg }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal

    Glass {
        id: card
        kind: "menu"
        width: Math.min(560, ask.width - 32)
        height: col.implicitHeight + 44
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(56, Math.round((ask.height - height) / 3))
        focus: true
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text
        Keys.onEscapePressed: ask.answer(false)
        Keys.onReturnPressed: ask.answer(true)
        Keys.onEnterPressed: ask.answer(true)

        Column {
            id: col
            x: 22; y: 22
            width: parent.width - 44
            spacing: 16

            // Who asks, and for what
            Row {
                width: parent.width
                spacing: 14
                Item {
                    width: 52; height: 52
                    AppIcon { visible: ask.knownIcon; anchors.fill: parent; size: 52; appId: ask.a.appId || ""; icon: ask.a.icon || "" }
                    // No icon to show: the portal's tile, with a camera
                    Rectangle {
                        visible: !ask.knownIcon
                        anchors.fill: parent
                        radius: ask.square ? 0 : 12
                        border.width: ask.mono ? 2 : 0
                        border.color: "#000000"
                        gradient: Gradient {
                            GradientStop { position: 0; color: ask.mono ? "#FFFFFF" : "#38BDF8" }
                            GradientStop { position: 1; color: ask.mono ? "#FFFFFF" : "#2563EB" }
                        }
                        PathIcon {
                            anchors.centerIn: parent
                            size: 28; lineWidth: 2
                            color: ask.mono ? "#000000" : "#FFFFFF"
                            path: "M4 7h3l2-3h6l2 3h3v12H4z M12 10a3.5 3.5 0 1 0 0 7a3.5 3.5 0 0 0 0-7z"
                        }
                    }
                }
                Column {
                    width: parent.width - 66
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Text {
                        id: title
                        width: parent.width; wrapMode: Text.Wrap
                        text: ask.wantsWindow ? qsTr("%1 wants a picture of the window you’re using").arg(ask.appName)
                                              : qsTr("%1 wants a picture of your screen").arg(ask.appName)
                        color: ask.t.text; font.family: ask.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: ask.a.copyOnly ? qsTr("Screenshot would take it as Print Screen does and put it on the clipboard, where apps can read it.")
                                             : qsTr("Screenshot would take it as Print Screen does, and apps can read it afterwards.")
                        color: ask.t.muted; font.family: ask.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            // Which program asked: a name can be borrowed, the program file can't
            Text {
                visible: (ask.a.program || "") !== ""
                width: parent.width
                wrapMode: Text.WrapAnywhere
                text: qsTr("Asked by %1").arg(ask.a.program || "")
                color: ask.t.muted; font.family: ask.t.monoFont || ask.t.font; font.pixelSize: Theme.fs(11)
            }

            // Protected windows
            Row {
                width: parent.width
                spacing: 8
                PathIcon { size: 15; lineWidth: 2.2; color: ask.t.muted; path: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3"; y: 1 }
                Text {
                    width: parent.width - 23
                    wrapMode: Text.Wrap
                    lineHeight: 1.15
                    text: qsTr("Passwords, password prompts and the lock screen show as black in the picture.")
                    color: ask.t.muted; font.family: ask.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            // The answer
            Item {
                width: parent.width
                height: 14 + 32
                Rectangle { width: parent.width; height: 1; color: ask.t.style === "glass" && ask.t.dark ? Qt.rgba(1, 1, 1, 0.22) : ask.t.divider }
                Row {
                    anchors.right: parent.right
                    y: 14
                    spacing: 8
                    FButton { text: qsTr("Don’t allow"); onClicked: ask.answer(false) }
                    FButton {
                        primary: true
                        padding: 20
                        text: qsTr("Take the picture")
                        enabled: ask.ready
                        onClicked: ask.answer(true)
                    }
                }
            }
        }
    }
}
