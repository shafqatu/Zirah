import QtQuick
import Zirah.Ui
import Zirah.Terminal

// The tabs, shown once a window has more than one, along the top of the
// terminal's panel, on the page's own colour: the current tab is a soft pill
// of the page's text colour (solid in Mono), the others its faded text.
// Each has a dot for what's happening in it (blue: a command runs, red: the
// last one failed, green: it worked, yellow: the bell rang while you were
// elsewhere), a thin bar while a program shows its progress, and a red tint
// while it is root. Middle-click or × closes a tab.
Item {
    id: strip
    property var model
    property var views
    property int currentIndex: 0
    property color pageColor: "black"
    property color pageText: "white"
    property var palette: []
    signal selected(int index)
    signal closeRequested(int index)
    readonly property var t: Theme.t
    readonly property bool square: t.appRadius === 0
    readonly property bool mono: t.style === "mono"
    function ink(a) { return Qt.rgba(pageText.r, pageText.g, pageText.b, a) }

    Rectangle { anchors.bottom: parent.bottom; x: 0; width: parent.width; height: 1; color: strip.mono ? strip.pageText : strip.ink(0.12) }

    Row {
        x: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4
        Repeater {
            model: strip.model
            delegate: Item {
                id: tab
                required property int index
                readonly property bool current: index === strip.currentIndex
                readonly property var view: strip.views && strip.views.count >= 0 ? strip.views.itemAt(index) : null
                readonly property string name: !view ? "" : view.profile.name ? view.profile.name
                                               : (view.title !== "" ? view.title : TerminalApp.displayPath(view.workingDirectory))
                readonly property string label: view && view.sides > 1 ? qsTr("%1 · %2 sides").arg(name).arg(view.sides) : name
                readonly property bool root: !!view && view.root !== "" && TerminalApp.rootTint
                readonly property color text: tab.current ? (strip.mono ? strip.pageColor : strip.pageText) : strip.ink(0.62)
                // The dot: what's happening in it
                readonly property string state: !view ? "" : view.running ? "run" : view.rang ? "bell" : view.lastExit > 0 ? "bad" : view.lastExit === 0 ? "ok" : ""
                readonly property color dot: state === "run" ? "#2563EB" : state === "bell" ? "#EAB308" : state === "bad" ? "#DC2626" : "#16A34A"
                width: Math.max(96, Math.min(220, (strip.width - 16) / Math.max(1, strip.model.count) - 4))
                height: 26
                Accessible.role: Accessible.PageTab
                Accessible.name: root ? qsTr("%1, as root").arg(label) : label
                readonly property string stateWords: state === "run" ? qsTr("A command is running") : state === "bad" ? qsTr("The last command failed")
                                                   : state === "bell" ? qsTr("It rang") : state === "ok" ? qsTr("The last command worked") : ""
                Accessible.description: stateWords
                Accessible.selected: current

                Rectangle {
                    anchors.fill: parent
                    radius: strip.square ? 0 : 7
                    color: tab.current ? (strip.mono ? strip.pageText : strip.ink(0.14))
                                       : (mouse.containsMouse ? strip.ink(0.07) : "transparent")
                    border.width: strip.mono && (!tab.current || tab.root) ? (tab.root ? 2 : 1) : 0
                    border.color: strip.pageText
                }
                // Root: a red tint over it
                Rectangle {
                    anchors.fill: parent
                    visible: tab.root && !strip.mono
                    radius: strip.square ? 0 : 7
                    color: Qt.rgba(0.86, 0.15, 0.15, tab.current ? 0.3 : 0.2)
                    border.width: 1
                    border.color: Qt.rgba(0.86, 0.15, 0.15, 0.7)
                }
                Rectangle {
                    id: dotMark
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    visible: tab.state !== ""
                    width: 7; height: 7
                    radius: strip.square ? 0 : 3.5
                    color: strip.mono ? tab.text : tab.dot
                    SequentialAnimation on opacity {
                        running: tab.state === "run" && !Theme.reduceMotion
                        loops: Animation.Infinite
                        alwaysRunToEnd: true
                        NumberAnimation { to: 0.35; duration: Theme.durBreath }
                        NumberAnimation { to: 1; duration: Theme.durBreath }
                    }
                    HoverHandler { id: dotHover; margin: 5 }
                    HoverTip { target: dotMark; hovered: dotHover.hovered; text: tab.stateWords }
                }
                // How far a program is (OSC 9;4), along the bottom
                Rectangle {
                    visible: !!tab.view && tab.view.progress >= 0 && TerminalApp.showProgress
                    x: 8; anchors.bottom: parent.bottom; anchors.bottomMargin: 2
                    width: parent.width - 16; height: 2.5
                    radius: strip.square ? 0 : 1.25
                    color: strip.ink(0.15)
                    Rectangle {
                        height: parent.height
                        radius: parent.radius
                        width: parent.width * Math.max(0, Math.min(100, tab.view ? tab.view.progress : 0)) / 100
                        color: strip.mono ? tab.text : tab.view && tab.view.progressState === "error" ? "#DC2626"
                             : tab.view && tab.view.progressState === "paused" ? "#EAB308" : Theme.c.accent
                    }
                }
                Text {
                    x: dotMark.visible ? 23 : 12
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 28
                    elide: Text.ElideMiddle
                    textFormat: Text.PlainText
                    text: tab.label
                    color: tab.text
                    font.family: strip.t.font; font.pixelSize: Theme.fs(12)
                    font.weight: tab.current ? Font.DemiBold : Font.Normal
                }
                // Close
                Rectangle {
                    visible: tab.current || mouse.containsMouse
                    anchors.right: parent.right; anchors.rightMargin: 5
                    anchors.verticalCenter: parent.verticalCenter
                    width: 18; height: 18
                    radius: strip.square ? 0 : 9
                    color: closeMouse.containsMouse ? (strip.mono ? strip.pageColor : strip.ink(0.18)) : "transparent"
                    PathIcon {
                        anchors.centerIn: parent; size: 10; lineWidth: 3
                        path: "M6 6L18 18 M18 6L6 18"
                        color: closeMouse.containsMouse && strip.mono ? strip.pageText : tab.text
                    }
                    MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: strip.closeRequested(tab.index) }
                    HoverTip { target: closeMouse; hovered: closeMouse.containsMouse; text: qsTr("Close Tab") }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Close Tab")
                }
                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    z: -1
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                    onClicked: (e) => {
                        if (e.button === Qt.MiddleButton) strip.closeRequested(tab.index)
                        else strip.selected(tab.index)
                    }
                }
            }
        }
    }
}
