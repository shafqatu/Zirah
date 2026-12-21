import QtQuick
import Zirah.Ui
import Zirah.Terminal

// The tabs, shown once a window has more than one, along the top of the
// terminal's panel, on the page's own colour: the current tab is a soft pill
// of the page's text colour (solid in Mono), the others its faded text.
// Middle-click or × closes a tab.
Item {
    id: strip
    property var model
    property var views
    property int currentIndex: 0
    property color pageColor: "black"
    property color pageText: "white"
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
                readonly property string label: !view ? "" : (view.title !== "" ? view.title : TerminalApp.displayPath(view.workingDirectory))
                readonly property color text: tab.current ? (strip.mono ? strip.pageColor : strip.pageText) : strip.ink(0.62)
                width: Math.max(96, Math.min(220, (strip.width - 16) / Math.max(1, strip.model.count) - 4))
                height: 26
                Accessible.role: Accessible.PageTab
                Accessible.name: label
                Accessible.selected: current

                Rectangle {
                    anchors.fill: parent
                    radius: strip.square ? 0 : 7
                    color: tab.current ? (strip.mono ? strip.pageText : strip.ink(0.14))
                                       : (mouse.containsMouse ? strip.ink(0.07) : "transparent")
                    border.width: strip.mono && !tab.current ? 1 : 0
                    border.color: strip.pageText
                }
                Text {
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 40
                    elide: Text.ElideMiddle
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
