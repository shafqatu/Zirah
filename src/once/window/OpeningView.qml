import QtQuick
import Ferrix.Ui
import Ferrix.Once

// While its locker is made: what's happening, in a line. Or why it couldn't be.
FocusScope {
    id: view
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var s: Once.state
    readonly property bool failed: s.state === "failed"
    readonly property real progress: s.progress === undefined ? -1 : s.progress
    signal closeRequested()
    implicitHeight: col.implicitHeight + 40
    focus: true
    Keys.onEscapePressed: view.closeRequested()
    Keys.onReturnPressed: if (failed) view.closeRequested()

    Column {
        id: col
        x: 22; y: 20
        width: parent.width - 44
        spacing: 14
        Row {
            width: parent.width
            spacing: 14
            OnceIcon { id: pic; size: 44; kind: view.s.kind || ""; source: view.s.icon || "" }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - pic.width - 14
                spacing: 3
                Text {
                    width: parent.width; wrapMode: Text.WrapAtWordBoundaryOrAnywhere; maximumLineCount: 3; elide: Text.ElideRight
                    text: view.failed ? qsTr("%1 couldn’t be opened").arg(view.s.title || "") : (view.s.title || "")
                    textFormat: Text.PlainText
                    color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold
                    Accessible.role: Accessible.Heading
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: view.failed ? qsTr("Its locker was thrown away. Nothing on this computer changed.") : qsTr("Opening it just this once, in a locker of its own")
                    color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }
        Rectangle {   // why not
            visible: view.failed
            width: parent.width; height: whyText.implicitHeight + 20
            radius: Look.rowRadius
            color: Look.noneBg
            border.width: Look.mono ? 1 : 0; border.color: Look.ink
            PathIcon { x: 12; y: 10; size: 17; lineWidth: 2; path: Look.icons.warn; color: Look.warnInk }
            Text {
                id: whyText
                x: 38; y: 10; width: parent.width - 50; wrapMode: Text.Wrap
                text: view.s.error || ""
                textFormat: Text.PlainText
                color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
        Column {
            visible: !view.failed
            width: parent.width
            spacing: 7
            Rectangle {
                id: track
                width: parent.width; height: 8
                radius: view.c.square ? 0 : 4
                color: Look.mono ? Look.paper : view.c.tOff
                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                clip: true
                Accessible.role: Accessible.ProgressBar
                Accessible.name: view.s.step || ""
                Rectangle {
                    visible: view.progress >= 0
                    width: Math.max(8, track.width * Math.min(1, view.progress)); height: parent.height; radius: track.radius
                    color: Look.mono ? Look.ink : view.c.accent
                    Behavior on width { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durSlow } }
                }
                Rectangle {
                    id: band
                    visible: view.progress < 0
                    width: track.width * 0.3; height: parent.height; radius: track.radius
                    color: Look.mono ? Look.ink : view.c.accent
                    x: Theme.reduceMotion ? (track.width - width) / 2 : 0
                    SequentialAnimation on x {
                        running: band.visible && !Theme.reduceMotion
                        loops: Animation.Infinite
                        NumberAnimation { from: -band.width; to: track.width; duration: Theme.durRun; easing.type: Easing.InOutQuad }
                    }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: view.s.step || ""
                textFormat: Text.PlainText
                color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Row {
            anchors.right: parent.right
            PushButton { height: 32; padding: 18; primary: view.failed; text: view.failed ? qsTr("Close") : qsTr("Cancel"); onClicked: view.closeRequested() }
        }
    }
}
