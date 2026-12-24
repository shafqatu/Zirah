import QtQuick
import Zirah.Ui

// A few TitleTool buttons kept together on a soft pill, as Files groups
// back/forward and its views.
Rectangle {
    id: pill
    property color ink: Theme.t.winText
    default property alias buttons: row.data
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool onDark: ink.hslLightness > 0.5
    width: row.width + 4; height: 22   // (the slim title row's controls: TitleBar.controlHeight)
    anchors.verticalCenter: parent ? parent.verticalCenter : undefined
    radius: t.appRadius === 0 ? 0 : 8
    color: mono ? "transparent" : onDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05)
    border.width: mono || t.bevel ? 1 : 0
    border.color: mono ? ink : onDark ? Qt.rgba(1, 1, 1, 0.25) : Qt.rgba(0, 0, 0, 0.15)
    Row {
        id: row
        x: 2; anchors.verticalCenter: parent.verticalCenter
    }
}
