import QtQuick
import Zirah.Ui

// The Sidebar button in a window's slim row, for an app whose sidebar floats
// over the page in a narrow window (SideShade.qml): Control Panel's own
// button, a flat icon on a soft pill in the title bar's ink, so it reads on
// the clear glass rows and on the classic themes' coloured ones. Put it in
// the TitleBar's leading slot, shown while the window is narrow:
//
//   leading: [ SideButton { visible: win.narrow; ink: titleBar.ink; checked: win.sideOpen
//                           commands: commands; onClicked: win.run("sidebar") } ]
//
// (the command "sidebar" in the app's list: its words and keys are the tip)
Rectangle {
    id: pill
    objectName: "sideButton"   // (pictures: ZIRAH_SNAPSHOT_CLICK=sideButton opens the sidebar)
    property color ink: Theme.t.winText
    property bool checked: false
    property var commands: null
    property string command: "sidebar"
    property string label: qsTr("Sidebar")
    signal clicked()
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool onDark: ink.hslLightness > 0.5
    readonly property color accent: t.accent
    width: 32; height: 26   // (the window row's controls: TitleBar.controlHeight)
    anchors.verticalCenter: parent ? parent.verticalCenter : undefined
    radius: t.appRadius === 0 ? 0 : 8
    color: mono ? "transparent" : onDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05)
    border.width: mono || t.bevel ? 1 : 0
    border.color: mono ? ink : onDark ? Qt.rgba(1, 1, 1, 0.25) : Qt.rgba(0, 0, 0, 0.15)

    Item {
        id: tool
        x: 2; anchors.verticalCenter: parent.verticalCenter
        width: 28; height: 22
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: pill.label
        Accessible.checkable: true
        Accessible.checked: pill.checked
        Accessible.onPressAction: pill.clicked()
        Keys.onSpacePressed: pill.clicked()
        Keys.onReturnPressed: pill.clicked()
        Rectangle {
            anchors.fill: parent
            radius: pill.t.appRadius === 0 ? 0 : 6
            // Picked: the accent on a light row; on a dark or coloured one a light fill
            color: pill.checked ? (pill.mono ? pill.ink : pill.onDark ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(pill.accent.r, pill.accent.g, pill.accent.b, 0.16))
                 : mouse.pressed ? (pill.onDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.12))
                 : mouse.containsMouse ? (pill.onDark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.07))
                 : "transparent"
            border.width: tool.activeFocus ? 2 : 0
            border.color: pill.mono || pill.onDark ? pill.ink : pill.accent
        }
        PathIcon {
            anchors.centerIn: parent
            size: 16
            lineWidth: 2
            path: "M4 5h16v14H4z M9 5v14"
            color: !pill.checked ? pill.ink
                 : pill.mono ? (pill.onDark ? "#000000" : "#FFFFFF")
                 : pill.onDark ? pill.ink : pill.accent
            opacity: pill.checked || mouse.containsMouse ? 1 : 0.85
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: pill.clicked()
        }
        HoverTip { target: tool; hovered: mouse.containsMouse; commands: pill.commands; command: pill.command; text: pill.label }
    }
}
