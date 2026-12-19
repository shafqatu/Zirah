import QtQuick
import Ferrix.Ui

// How far: 0…1, or -1 while nobody can say (a piece that goes to and fro).
Rectangle {
    id: bar
    property real value: 0
    property string name: ""
    implicitHeight: 12
    radius: VirusLook.square ? 0 : height / 2
    color: VirusLook.track
    border.width: VirusLook.mono ? 1 : 0
    border.color: VirusLook.ink
    clip: true
    Accessible.role: Accessible.ProgressBar
    Accessible.name: name
    Accessible.description: value >= 0 ? Math.round(value * 100) + " %" : ""
    Rectangle {
        id: piece
        property real to
        x: bar.value < 0 ? to * (bar.width - width) : 0
        width: bar.value < 0 ? bar.width * 0.22 : Math.max(value01 > 0 ? bar.height : 0, bar.width * value01)
        readonly property real value01: Math.max(0, Math.min(1, bar.value))
        height: parent.height
        radius: parent.radius
        color: VirusLook.vFill
        Behavior on width { enabled: bar.value >= 0; NumberAnimation { duration: Theme.dur } }
        SequentialAnimation on to {
            running: bar.value < 0 && bar.visible && !Theme.reduceMotion && Theme.level !== "Basic"
            loops: Animation.Infinite
            NumberAnimation { from: 0; to: 1; duration: Theme.durRun; easing.type: Easing.InOutQuad }
            NumberAnimation { from: 1; to: 0; duration: Theme.durRun; easing.type: Easing.InOutQuad }
        }
    }
}
