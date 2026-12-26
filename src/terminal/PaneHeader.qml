import QtQuick
import Zirah.Ui
import Zirah.Terminal

// The top of a side, once a tab has two or more (F3): a dot in the side's
// state, where it is, and what runs in it. The side being typed in has a
// faint band; a click on another's header goes to it.
Rectangle {
    id: head
    property TerminalView view: null
    property var look: ({})
    property bool focused: false
    property bool zoomed: false
    property string program: ""
    property string closeKeys: ""        // the window's key for Close This Side (Settings › Keys)
    signal clicked()
    signal closeClicked()
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property color fg: look.fg || "white"
    height: 24
    color: focused && !mono ? Qt.rgba(fg.r, fg.g, fg.b, 0.06) : "transparent"
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: head.fg; opacity: head.mono ? 1 : 0.08 }
    Accessible.role: Accessible.Pane
    Accessible.name: name.text

    MouseArea { anchors.fill: parent; onClicked: head.clicked() }
    Row {
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 7
        width: parent.width - 40
        Rectangle {
            id: stateDot
            anchors.verticalCenter: parent.verticalCenter
            width: 7; height: 7
            radius: head.mono ? 0 : 3.5
            color: head.mono ? head.fg : head.look.palette ? (head.view && head.view.root !== "" ? head.look.palette[1]
                                                              : head.program !== "" ? head.look.palette[5] : head.look.palette[2]) : "green"
            // Its state in words: root, a program running, or ready
            HoverHandler { id: dotHover; margin: 5 }
            HoverTip { target: stateDot; hovered: dotHover.hovered; text: head.view && head.view.root !== "" ? qsTr("You are root") : head.program !== "" ? qsTr("Running") : qsTr("Ready") }
        }
        Text {
            id: name
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, parent.width - 60)
            elide: Text.ElideMiddle
            textFormat: Text.PlainText
            text: !head.view ? "" : head.view.title !== "" ? head.view.title : TerminalApp.displayPath(head.view.workingDirectory)
            color: head.fg
            opacity: head.focused ? 1 : 0.7
            font.family: head.t.font; font.pixelSize: Theme.fs(11.5); font.weight: head.focused ? Font.DemiBold : Font.Normal
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: head.program !== ""
            text: "· " + head.program
            textFormat: Text.PlainText
            color: head.fg
            opacity: 0.55
            font.family: head.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: head.zoomed
            text: qsTr("· zoomed")
            color: head.fg
            opacity: 0.55
            font.family: head.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
    Rectangle {
        anchors.right: parent.right; anchors.rightMargin: 4
        anchors.verticalCenter: parent.verticalCenter
        width: 18; height: 18
        radius: head.mono ? 0 : 9
        visible: head.focused || hover.hovered
        color: closeMouse.containsMouse ? Qt.rgba(head.fg.r, head.fg.g, head.fg.b, 0.16) : "transparent"
        PathIcon { anchors.centerIn: parent; size: 9; lineWidth: 3; path: "M6 6L18 18 M18 6L6 18"; color: head.fg }
        MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: head.closeClicked() }
        // (the key closes the side being typed in)
        HoverTip { target: closeMouse; hovered: closeMouse.containsMouse; text: qsTr("Close This Side") + (head.focused && head.closeKeys !== "" ? " (" + head.closeKeys + ")" : "") }
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Close This Side")
    }
    HoverHandler { id: hover }
}
