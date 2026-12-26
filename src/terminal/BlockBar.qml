import QtQuick
import Zirah.Ui
import Zirah.Terminal

// The buttons of the command under the pointer (command blocks, F1): at the
// right, just above its prompt. It stays while the pointer is on it, though
// that's no longer over the terminal's lines.
Glass {
    id: bar
    kind: "menu"
    property TerminalView view: null
    signal copyOutput(int index)
    signal copyCommand(int index)
    signal typeAgain(int index)
    signal explain(int index)
    signal findIn(int index)

    readonly property var t: Theme.t
    property int index: -1
    property var info: ({})
    readonly property bool held: hover.hovered
    function refresh() {
        if (!view) return
        const i = view.hoveredBlock
        if (i < 0 && held) return            // the pointer went from the lines onto the bar
        index = i
        info = i >= 0 ? view.blockInfo(i) : ({})
    }
    Connections {
        target: bar.view
        function onHoveredBlockChanged() { bar.refresh() }
        function onScrollChanged() { if (bar.index >= 0) bar.info = bar.view.blockInfo(bar.index) }
        function onBlocksChanged() { if (bar.index >= 0) bar.info = bar.view.blockInfo(bar.index) }
    }
    onHeldChanged: if (!held) Qt.callLater(refresh)

    visible: index >= 0 && info.ran === true && opacity > 0
    width: buttons.implicitWidth + 8
    height: 34
    x: parent ? Math.max(4, parent.width - width - 22) : 0
    // A narrow side shows the buttons without their words (names stay for screen readers)
    readonly property bool compact: parent ? parent.width < 600 : false
    y: Math.max(4, Math.min((info.top || 0) - height + 4, (parent ? parent.height : 0) - height - 4))
    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("This command")
    HoverHandler { id: hover }

    component BarButton: Rectangle {
        id: b
        property string label: ""
        property string path: ""
        property bool accent: false
        signal clicked()
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        width: row.implicitWidth + 18
        height: 26
        radius: bar.t.appRadius > 0 ? 6 : 0
        color: accent ? Qt.rgba(Theme.c.accent.r, Theme.c.accent.g, Theme.c.accent.b, mouse.containsMouse ? 0.28 : 0.18)
                      : mouse.containsMouse ? Theme.c.hover : "transparent"
        border.width: bar.t.style === "mono" && mouse.containsMouse ? 1 : 0
        border.color: Theme.c.text
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 5
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: b.path; color: b.accent ? Theme.c.accent : Theme.c.text }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: !bar.compact
                text: b.label
                color: b.accent ? Theme.c.accent : Theme.c.text
                font.family: bar.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
            }
        }
        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: b.clicked() }
        // (its words, when a narrow side hides them)
        HoverTip { target: b; hovered: mouse.containsMouse && bar.compact; text: b.label }
        Accessible.role: Accessible.Button
        Accessible.name: label
    }

    Row {
        id: buttons
        anchors.centerIn: parent
        spacing: 2
        BarButton {
            label: qsTr("Copy output")
            path: "M9 9h10v11H9z M5 15V4h10"
            onClicked: bar.copyOutput(bar.index)
        }
        BarButton {
            label: qsTr("Copy command")
            path: "M9 9h10v11H9z M5 15V4h10"
            onClicked: bar.copyCommand(bar.index)
        }
        BarButton {
            label: qsTr("Type it again")
            path: "M4 12a8 8 0 1 0 2.3-5.6 M4 4v4h4"
            onClicked: bar.typeAgain(bar.index)
        }
        BarButton {
            // Only for a command that failed: Zirah's own AI says what went wrong
            visible: bar.info.done === true && bar.info.exit > 0 && Ai.present
            accent: true
            label: qsTr("Explain")
            path: "M12 3l1.8 4.6L18.5 9l-4.7 1.6L12 15l-1.8-4.4L5.5 9l4.7-1.4z M18 15l.9 2.1L21 18l-2.1.9L18 21l-.9-2.1L15 18l2.1-.9z"
            onClicked: bar.explain(bar.index)
        }
        BarButton {
            label: qsTr("Find in it")
            path: "M16.5 10.5a6 6 0 1 1-12 0a6 6 0 1 1 12 0 M15 15l5 5"
            onClicked: bar.findIn(bar.index)
        }
    }
}
