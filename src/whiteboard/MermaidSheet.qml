import QtQuick
import Zirah.Ui
import Zirah.Whiteboard
import "WbIcons.js" as Icons

// Mermaid templates (canvas board WhiteboardMermaidTemplates): one for every
// Mermaid kind, in diagrams, charts and plans, drawn in the board's style.
// Preview shows the drawing and its text side by side; the text can change
// there first. Added linked to its text, or as plain shapes.
Sheet {
    id: sheet
    property MermaidEditor editor
    property BoardCanvas canvas
    property string chosen: "flowchart"
    property string filter: ""
    property string search: ""
    property bool previewing: false
    property string previewText: ""
    property bool sketchy: true
    property bool linked: true
    readonly property var all: editor ? editor.templates() : []
    readonly property var shown: all.filter((t) => (filter === "" || t.group === filter)
        && (search === "" || (t.name + " " + t.description + " " + t.id).toLowerCase().indexOf(search) >= 0))
    readonly property var chosenTemplate: { for (const t of all) if (t.id === chosen) return t; return all.length ? all[0] : null }
    readonly property var checked: editor && previewing ? editor.check(previewText) : ({})
    signal added(int id)
    signal openFileRequested()

    title: qsTr("Mermaid templates")
    subtitle: qsTr("Drawn in the board’s style, then yours to change")
    showTitle: !previewing
    cardWidth: 1100
    cardTop: 14

    function openGallery() {
        previewing = false
        sketchy = canvas.defaults.style !== "normal"
        search = ""
        searchField.text = ""
        open()
    }
    function preview() {
        if (!chosenTemplate) return
        previewText = chosenTemplate.text
        previewing = true
        code.load(previewText)
        code.edit.cursorPosition = 0
    }
    function add() {
        const id = canvas.addDiagram(previewText, -1, -1, linked, sketchy ? 1 : 0)
        close()
        if (id) added(id)
    }
    Keys.onReturnPressed: previewing ? add() : preview()
    onClosed: previewing = false

    // ---- the gallery --------------------------------------------------------------------------------
    Row {
        visible: !sheet.previewing
        width: parent.width
        spacing: 10
        Field {
            id: searchField
            width: 220
            placeholder: qsTr("Search templates")
            name: qsTr("Search templates")
            onEdited: sheet.search = text.toLowerCase()
            onAccepted: { if (sheet.shown.length) { sheet.chosen = sheet.shown[0].id; sheet.preview() } }
            Keys.onEscapePressed: sheet.close()
        }
        Item { width: parent.width - 220 - 300 - 20; height: 1 }
        Choice {
            width: 300
            anchors.verticalCenter: parent.verticalCenter
            cellHeight: 26
            options: [{ label: qsTr("All"), value: "" }, { label: qsTr("Diagrams"), value: "Diagram" },
                      { label: qsTr("Charts"), value: "Chart" }, { label: qsTr("Plans"), value: "Plan" }]
            current: sheet.filter
            onPicked: (v) => sheet.filter = v
        }
    }
    Grid {
        id: grid
        visible: !sheet.previewing
        width: parent.width
        columns: 6
        spacing: 8
        Repeater {
            model: sheet.visible && !sheet.previewing ? sheet.shown : []
            delegate: Item {
                id: tile
                required property var modelData
                readonly property bool on: sheet.chosen === modelData.id
                width: (grid.width - 40) / 6
                height: 102
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.btnRadius
                    color: tile.on ? (Tokens.mono ? Tokens.card : Theme.c.selBg) : (tileMouse.containsMouse ? Tokens.hover : "transparent")
                    border.width: 2
                    border.color: tile.on ? Tokens.hi : Tokens.line
                }
                Rectangle {
                    x: 6; y: 6; width: parent.width - 12; height: 64
                    color: Tokens.dark ? "#171D29" : "#FFFFFF"
                    border.width: 1; border.color: Tokens.line
                    BoardThumb {
                        anchors.fill: parent
                        mermaid: tile.modelData.text
                        sketchy: sheet.sketchy
                        darkPaper: Tokens.dark
                        paper: false
                        padding: 5
                        normalFont: Theme.t.font
                        handFont: WhiteboardApp.handFont
                    }
                }
                Text {
                    x: 8; y: 76
                    width: parent.width - 16 - groupPill.width
                    elide: Text.ElideRight
                    text: tile.modelData.name
                    color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
                Rectangle {
                    id: groupPill
                    anchors.right: parent.right; anchors.rightMargin: 7
                    y: 77
                    width: groupText.implicitWidth + 14; height: 18
                    radius: Tokens.pillRadius
                    color: Tokens.laterBg
                    border.width: Tokens.mono ? 1 : 0
                    border.color: Tokens.ink
                    Text {
                        id: groupText
                        anchors.centerIn: parent
                        text: ({ Diagram: qsTr("Diagram"), Chart: qsTr("Chart"), Plan: qsTr("Plan") })[tile.modelData.group] || ""
                        color: Tokens.laterFg; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                    }
                }
                MouseArea {
                    id: tileMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: sheet.chosen = tile.modelData.id
                    onDoubleClicked: { sheet.chosen = tile.modelData.id; sheet.preview() }
                }
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.name
                Accessible.description: modelData.description
                Accessible.checked: on
            }
        }
    }
    Text {
        visible: !sheet.previewing && sheet.shown.length === 0
        width: parent.width; height: 60
        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        text: qsTr("No template by that name.")
        color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
    Item {
        visible: !sheet.previewing
        width: parent.width; height: 32
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - buttons.width - 16
            elide: Text.ElideRight
            text: qsTr("Each template is ordinary Mermaid text, laid out by Whiteboard itself.")
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            id: buttons
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton { text: qsTr("Open a .mmd file…"); onClicked: { sheet.close(); sheet.openFileRequested() } }
            PushButton { text: qsTr("Preview"); primary: true; onClicked: sheet.preview() }
        }
    }

    // ---- one template, before adding it ---------------------------------------------------------------
    Row {
        visible: sheet.previewing
        width: parent.width; height: 30
        spacing: 10
        ToolButton {
            width: 30; height: 30; iconSize: 14
            icon: Icons.icons.backArrow
            tip: qsTr("Back to templates")
            onClicked: sheet.previewing = false
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: sheet.chosenTemplate ? sheet.chosenTemplate.name : ""
            color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: sheet.chosenTemplate ? sheet.chosenTemplate.description : ""
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        }
    }
    Row {
        visible: sheet.previewing
        width: parent.width
        spacing: 16
        // How it will look
        Rectangle {
            id: look
            width: Math.min(620, parent.width * 0.58); height: 430
            color: Tokens.dark ? "#171D29" : "#FFFFFF"
            border.width: 1; border.color: Tokens.line
            BoardThumb {
                anchors.fill: parent
                mermaid: sheet.previewing ? sheet.previewText : ""
                sketchy: sheet.sketchy
                darkPaper: Tokens.dark
                paper: false
                padding: 24
                maxScale: 1.25
                normalFont: Theme.t.font
                handFont: WhiteboardApp.handFont
            }
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("How it will look")
        }
        Column {
            width: parent.width - look.width - 16
            spacing: 14
            Rectangle {
                width: parent.width; height: 300
                radius: Tokens.btnRadius
                color: "transparent"
                border.width: 1; border.color: Tokens.line
                clip: true
                Row {
                    x: 12; height: 30
                    spacing: 7
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: Icons.icons.mermaid; color: Tokens.text }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Mermaid text")
                        color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("change it here or after adding")
                        color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Rectangle { y: 30; width: parent.width; height: 1; color: Tokens.line }
                CodeArea {
                    id: code
                    x: 1; y: 31
                    width: parent.width - 2; height: parent.height - 32
                    editor: sheet.editor
                    marks: sheet.checked.marks || []
                    onEdited: (text) => sheet.previewText = text
                    onEscaped: sheet.close()
                }
            }
            Row {
                spacing: 10
                Text {
                    width: 64; anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Style")
                    color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                }
                Choice {
                    width: 200
                    cellHeight: 26
                    options: [{ label: qsTr("Sketchy"), value: true }, { label: qsTr("Normal"), value: false }]
                    current: sheet.sketchy
                    onPicked: (v) => sheet.sketchy = v
                }
            }
            Row {
                spacing: 10
                Text {
                    width: 64; anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Add as")
                    color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                }
                Choice {
                    width: 300
                    cellHeight: 26
                    options: [{ label: qsTr("Linked to its text"), value: true }, { label: qsTr("Plain shapes"), value: false }]
                    current: sheet.linked
                    onPicked: (v) => sheet.linked = v
                }
            }
            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                text: qsTr("Linked: the shapes follow the text, and the text follows the shapes. Plain shapes: drawn once, then they’re ordinary shapes.")
                color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                lineHeight: 1.2
            }
        }
    }
    Item {
        visible: sheet.previewing
        width: parent.width; height: 32
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - previewButtons.width - 16
            elide: Text.ElideRight
            readonly property int errors: sheet.checked.errors || 0
            text: errors === 1 ? qsTr("1 mistake in the text: the board keeps the text, and draws it once it’s right")
                : errors > 1 ? qsTr("%1 mistakes in the text: the board keeps the text, and draws it once it’s right").arg(errors)
                             : (sheet.checked.summary ? qsTr("%1 · added at the middle of what you see").arg(sheet.checked.summary)
                                                      : qsTr("Added at the middle of what you see"))
            color: errors > 0 ? Tokens.errText : Tokens.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            id: previewButtons
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton { text: qsTr("Cancel"); onClicked: sheet.close() }
            PushButton { text: qsTr("Add to board"); primary: true; onClicked: sheet.add() }
        }
    }
}
