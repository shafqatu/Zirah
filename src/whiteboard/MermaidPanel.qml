import QtQuick
import Zirah.Ui
import Zirah.Whiteboard
import "WbIcons.js" as Icons

// The Mermaid editor docked beside the board (460 px) or below it (264 px)
// (canvas board WhiteboardMermaid): its name, kind and where it sits; the
// text; and a status line (up to date or the mistakes, where the caret is,
// what was drawn). The board draws again a moment after each change.
Rectangle {
    id: panel
    property MermaidEditor editor
    property string place: "side"
    signal closeRequested()
    signal leaveRequested()          // Esc: back to the board, the editor stays open
    signal placePicked(string place)
    readonly property bool side: place !== "below"
    readonly property alias code: code
    color: Tokens.card
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Mermaid editor")

    function focusText() { code.edit.forceActiveFocus() }
    // Ctrl+Space, and Diagram › Suggest Words: what could come at the cursor
    function suggest() { code.edit.forceActiveFocus(); code.suggest(true) }
    Connections {
        target: panel.editor
        function onTextChanged() { code.load(panel.editor.text) }
        function onDiagramChanged() {
            code.load(panel.editor.text)
            code.edit.cursorPosition = code.edit.length
        }
    }
    Component.onCompleted: code.load(editor ? editor.text : "")

    // The edge toward the board
    Rectangle { visible: panel.side; width: 1; height: parent.height; color: Tokens.line; z: 2 }
    Rectangle { visible: !panel.side; width: parent.width; height: 1; color: Tokens.line; z: 2 }

    // ---- name, kind, where it sits, close -------------------------------------------------------
    Item {
        id: header
        width: parent.width; height: 38
        Row {
            x: 12; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - placeRow.width - 24
            spacing: 8
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2; path: Icons.icons.mermaid; color: Tokens.text }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Mermaid")
                color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, parent.width - 150 - kindPill.width)
                elide: Text.ElideRight
                visible: !!panel.editor && panel.editor.name !== panel.editor.kindName
                text: panel.editor ? panel.editor.name : ""
                color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
            Rectangle {
                id: kindPill
                anchors.verticalCenter: parent.verticalCenter
                width: kindText.implicitWidth + 16; height: 20
                radius: Tokens.pillRadius
                color: Theme.c.segBg
                border.width: Theme.c.segBorder === "transparent" ? 0 : 1
                border.color: Theme.c.segBorder
                Text {
                    id: kindText
                    anchors.centerIn: parent
                    text: panel.editor ? panel.editor.kindName : ""
                    color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
        Row {
            id: placeRow
            anchors.right: parent.right; anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            // Beside or below the board
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 68; height: 28
                radius: Tokens.square ? 0 : 7
                color: Theme.c.segBg
                border.width: Theme.c.segBorder === "transparent" ? 0 : 1
                border.color: Theme.c.segBorder
                Row {
                    x: 2; y: 2
                    spacing: 2
                    Repeater {
                        model: [{ id: "side", name: qsTr("Beside the board"), icon: Icons.icons.side },
                                { id: "below", name: qsTr("Below the board"), icon: Icons.icons.below }]
                        delegate: Rectangle {
                            id: placeCell
                            required property var modelData
                            readonly property bool on: panel.place === modelData.id
                            width: 31; height: 24
                            radius: Tokens.square ? 0 : 6
                            color: on ? Theme.c.segSelBg : (placeMouse.containsMouse ? Tokens.hover : "transparent")
                            PathIcon {
                                anchors.centerIn: parent
                                size: 16; lineWidth: 2
                                path: placeCell.modelData.icon
                                color: placeCell.on ? Theme.c.segSelText : Theme.c.segText
                            }
                            MouseArea { id: placeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: panel.placePicked(placeCell.modelData.id) }
                            HoverTip { target: placeCell; hovered: placeMouse.containsMouse; text: placeCell.modelData.name }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.name
                            Accessible.checked: on
                        }
                    }
                }
            }
            ToolButton {
                width: 28; height: 28; iconSize: 14
                icon: Icons.icons.close
                tip: qsTr("Close the editor")
                onClicked: panel.closeRequested()
            }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Tokens.line }
    }

    // ---- the text ----------------------------------------------------------------------------------
    CodeArea {
        id: code
        y: header.height
        width: parent.width
        height: parent.height - header.height - status.height
        editor: panel.editor
        marks: panel.editor ? panel.editor.marks : []
        onEdited: (text) => panel.editor.typed(text)
        onEscaped: panel.leaveRequested()
    }

    // ---- status ----------------------------------------------------------------------------------
    Item {
        id: status
        y: parent.height - height
        width: parent.width; height: 30
        readonly property int errors: panel.editor ? panel.editor.errorCount : 0
        readonly property int warnings: panel.editor ? panel.editor.warningCount : 0
        Rectangle { width: parent.width; height: 1; color: Tokens.line }
        Row {
            x: 12; anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 8; height: 8
                radius: Tokens.square ? 0 : 4
                color: status.errors > 0 ? Tokens.err : status.warnings > 0 ? Tokens.warn : Tokens.okInk
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: status.errors === 1 ? qsTr("1 mistake, on line %1").arg(panel.editor.firstErrorLine)
                    : status.errors > 1 ? qsTr("%1 mistakes, the first on line %2").arg(status.errors).arg(panel.editor.firstErrorLine)
                    : status.warnings === 1 ? qsTr("Up to date · 1 line skipped")
                    : status.warnings > 1 ? qsTr("Up to date · %1 lines skipped").arg(status.warnings)
                    : qsTr("Up to date")
                color: status.errors > 0 ? Tokens.errText : Tokens.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                font.weight: status.errors > 0 ? Font.DemiBold : Font.Medium
                MouseArea {
                    anchors.fill: parent
                    enabled: status.errors > 0
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: code.goToLine(panel.editor.firstErrorLine, 0)
                }
            }
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12
            Text {
                text: qsTr("Ln %1, Col %2").arg(code.caretLine).arg(code.caretColumn + 1)
                color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.features: { "tnum": 1 }
            }
            Text {
                width: Math.min(implicitWidth, status.width * 0.45)
                elide: Text.ElideRight
                text: status.errors > 0 ? qsTr("Showing the last good drawing") : (panel.editor ? panel.editor.summary : "")
                color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }
}
