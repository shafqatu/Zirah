import QtQuick
import QtQuick.Shapes
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// Zirah Remote's covered screen (remotecover.h; the board "The covered
// screen", decided 30 Dec 2026): on each of this computer's own screens while
// someone uses it from a paired computer and nobody was here. Above
// everything, in a look of its own, the same in every theme. It takes no
// keyboard: the compositor keeps this computer's keys from the desktop and
// hands what's typed to RemoteCover, which fills the password field here.
// The mouse does nothing (the compositor switches this computer's pointers
// off while it's covered).
Window {
    id: win
    required property var target          // the QScreen it covers
    screen: target
    visible: false
    color: "#0B0E14"
    flags: Qt.FramelessWindowHint
    x: target ? target.virtualX : 0
    y: target ? target.virtualY : 0
    width: target ? target.width : 1
    height: target ? target.height : 1
    // Wayfire 0.9 maps a layer surface through a 0×0 configure (Popup.qml)
    readonly property bool sized: width > 1 && height > 1
    property bool told: false
    onFrameSwapped: {
        if (told || !sized) return
        told = true
        RemoteCover.screenShown(target.name)
    }

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorBottom | Layer.AnchorLeft | Layer.AnchorRight,
                    -1, Layer.KeyboardNone, "zirah-remote-cover")
        visible = true
    }

    readonly property color ink: "#E5E7EB"
    readonly property color muted: "#9CA3AF"
    readonly property string firstName: String(Shell.fullName || Shell.userName || "").split(" ")[0]

    // The board's night: a soft light above the middle, fading to near black
    Shape {
        anchors.fill: parent
        ShapePath {
            strokeColor: "transparent"
            fillGradient: RadialGradient {
                centerX: win.width / 2; centerY: win.height * 0.35
                focalX: centerX; focalY: centerY
                centerRadius: Math.max(win.width, win.height) * 0.7
                GradientStop { position: 0; color: "#2A3140" }
                GradientStop { position: 1; color: "#0B0E14" }
            }
            PathRectangle { x: 0; y: 0; width: win.width; height: win.height }
        }
    }

    // As the top bar has it, small: Screen shared, and the time
    Row {
        anchors.right: parent.right; anchors.rightMargin: 12
        y: 5
        height: 20
        spacing: 10
        Rectangle {
            height: 20
            width: shared.implicitWidth + 25
            radius: 6
            color: "#DC2626"
            Rectangle { x: 8; anchors.verticalCenter: parent.verticalCenter; width: 6; height: 6; radius: 3; color: "#FFFFFF" }
            Text {
                id: shared
                x: 19; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Screen shared")
                color: "#FFFFFF"
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: Shell.timeText
            color: win.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.round(win.height * 0.18)
        width: Math.min(win.width - 48, 640)
        spacing: 16

        CrestMark { anchors.horizontalCenter: parent.horizontalCenter; size: 104; shine: false }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("In use from another computer")
            color: win.ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(28); font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            lineHeight: 1.5
            text: (RemoteCover.who !== "" ? qsTr("%1 has been using this Zirah since %2.").arg(RemoteCover.who).arg(RemoteCover.sinceText)
                                          : qsTr("Someone has been using this Zirah from another computer."))
                  + "\n" + qsTr("Type your password to end it and come back.")
            color: win.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(14)
        }
        // The password field: what's typed shows as dots; Return checks it
        Item { width: 1; height: 10 }
        Rectangle {
            id: field
            anchors.horizontalCenter: parent.horizontalCenter
            width: 320; height: 40
            radius: 8
            color: Qt.rgba(1, 1, 1, 0.08)
            border.width: 1
            border.color: RemoteCover.note !== "" ? "#F87171" : Qt.rgba(1, 1, 1, 0.22)
            Accessible.role: Accessible.EditableText
            Accessible.name: placeholder.text
            PathIcon {
                id: lockIcon
                x: 14; anchors.verticalCenter: parent.verticalCenter
                size: 15; lineWidth: 2; color: win.muted
                path: "M8 11V8a4 4 0 0 1 8 0v3 M6 11h12v9H6z"
            }
            Text {
                id: placeholder
                x: lockIcon.x + lockIcon.width + 10
                anchors.verticalCenter: parent.verticalCenter
                visible: RemoteCover.typed === 0 && !RemoteCover.checking
                text: win.firstName !== "" ? qsTr("%1’s password").arg(win.firstName) : qsTr("Password")
                color: win.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
            Row {
                x: lockIcon.x + lockIcon.width + 10
                anchors.verticalCenter: parent.verticalCenter
                spacing: 5
                visible: !placeholder.visible
                Repeater {
                    model: Math.min(RemoteCover.typed, 24)
                    Rectangle { width: 8; height: 8; radius: 4; color: win.ink }
                }
            }
            // Checking: a slow pulse along the field's edge
            Rectangle {
                anchors.fill: parent
                radius: parent.radius
                color: "transparent"
                border.width: 1
                border.color: win.ink
                visible: RemoteCover.checking
                SequentialAnimation on opacity {
                    running: RemoteCover.checking && !Theme.reduceMotion
                    loops: Animation.Infinite
                    NumberAnimation { from: 0.2; to: 0.9; duration: 600 }
                    NumberAnimation { from: 0.9; to: 0.2; duration: 600 }
                }
            }
        }
        // Away (W3): their line dropped and their app may come back; Esc ends it
        Repeater {
            model: RemoteDesktop.sessions.filter(s => s.away === true)
            Text {
                required property var modelData
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Coming back for %1…").arg(modelData.name || modelData.address)
                color: win.ink
                font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
            }
        }
        Text {
            width: parent.width
            visible: RemoteDesktop.sessions.some(s => s.away === true)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("Press Esc to end it.")
            color: win.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: RemoteCover.note !== "" ? RemoteCover.note : qsTr("Other keys and the mouse do nothing here while it’s covered.")
            color: RemoteCover.note !== "" ? "#FCA5A5" : win.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
    }

    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom; anchors.bottomMargin: 30
        width: Math.min(win.width - 48, 900)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: qsTr("When they leave, this screen locks again.") + (RemoteCover.quiet ? " " + qsTr("Sound stays quiet here while it’s covered.") : "")
        color: win.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
}
