import QtQuick
import Zirah.Ui
import Zirah.Whiteboard

// New board (board WhiteboardMore › Templates): blank, flowchart, mind map,
// task board or meeting notes, drawn in the chosen style; recent boards beside them.
Sheet {
    id: sheet
    property string chosen: "blank"
    property bool sketchy: true
    property bool hand: true
    signal openBoardsRequested()
    title: qsTr("New board")
    cardWidth: 1020
    cardTop: 40

    readonly property var templates: [
        { id: "blank", name: qsTr("Blank"), sub: qsTr("An empty board") },
        { id: "flowchart", name: qsTr("Flowchart"), sub: qsTr("Steps, decisions, arrows") },
        { id: "mindmap", name: qsTr("Mind map"), sub: qsTr("One idea in the middle, branches out") },
        { id: "taskboard", name: qsTr("Task board"), sub: qsTr("To do, doing, done") },
        { id: "meeting", name: qsTr("Meeting notes"), sub: qsTr("Agenda, notes and actions") }
    ]
    function create() {
        WhiteboardApp.newBoard(chosen)
        close()
    }
    Keys.onReturnPressed: create()

    Row {
        width: parent.width
        spacing: 18
        Grid {
            id: grid
            width: parent.width - recentColumn.width - 18
            columns: 3
            spacing: 12
            Repeater {
                model: sheet.templates
                delegate: Item {
                    id: tile
                    required property var modelData
                    readonly property bool on: sheet.chosen === modelData.id
                    width: (grid.width - 24) / 3
                    height: 170
                    Rectangle {
                        anchors.fill: parent
                        radius: Tokens.square ? 0 : 10
                        color: tile.on ? (Tokens.mono ? Tokens.card : Theme.c.selBg) : (tileMouse.containsMouse ? Tokens.hover : "transparent")
                        border.width: 2
                        border.color: tile.on ? Tokens.hi : Tokens.line
                    }
                    Rectangle {
                        x: 10; y: 10; width: parent.width - 20; height: 112
                        radius: Tokens.square ? 0 : 6
                        color: Tokens.dark ? "#171D29" : "#FFFFFF"
                        border.width: 1; border.color: Tokens.line
                        BoardThumb {
                            anchors.fill: parent
                            visible: tile.modelData.id !== "blank"
                            templateName: tile.modelData.id === "blank" ? "" : tile.modelData.id
                            sketchy: sheet.sketchy
                            hand: sheet.hand
                            darkPaper: Tokens.dark
                            paper: false
                            padding: 10
                            normalFont: Theme.t.font
                            handFont: WhiteboardApp.handFont
                        }
                    }
                    Text {
                        x: 12; y: 128
                        text: tile.modelData.name
                        color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Text {
                        x: 12; y: 147
                        width: parent.width - 24
                        elide: Text.ElideRight
                        text: tile.modelData.sub
                        color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    MouseArea {
                        id: tileMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: sheet.chosen = tile.modelData.id
                        onDoubleClicked: { sheet.chosen = tile.modelData.id; sheet.create() }
                    }
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.name
                    Accessible.checked: on
                }
            }
        }
        Column {
            id: recentColumn
            width: 260
            spacing: 6
            Text {
                text: qsTr("Recent")
                color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Repeater {
                model: WhiteboardApp.recentBoards
                delegate: Item {
                    id: rec
                    required property var modelData
                    width: recentColumn.width; height: 44
                    Rectangle {
                        anchors.fill: parent
                        radius: Tokens.square ? 0 : 7
                        color: recMouse.containsMouse ? Tokens.hover : "transparent"
                    }
                    Column {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 20
                        spacing: 2
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: rec.modelData.name
                            color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                        }
                        Text {
                            text: rec.modelData.when
                            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                    MouseArea {
                        id: recMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: { WhiteboardApp.openBoard(rec.modelData.path); sheet.close() }
                    }
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.name
                }
            }
            Text {
                visible: WhiteboardApp.recentBoards.length === 0
                width: parent.width
                wrapMode: Text.WordWrap
                text: qsTr("Boards you've worked on show here.")
                color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }
    Rectangle { width: parent.width; height: 1; color: Tokens.line }
    Item {
        width: parent.width; height: 32
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Boards save themselves in Documents › Boards.")
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton { text: qsTr("Open a board…"); onClicked: { sheet.close(); sheet.openBoardsRequested() } }
            PushButton { text: qsTr("Create"); primary: true; onClicked: sheet.create() }
        }
    }
}
