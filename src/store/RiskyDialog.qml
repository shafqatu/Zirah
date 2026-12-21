import QtQuick
import Zirah.Ui
import Zirah.Store

// The warning before installing an app that asks for full access to your
// files, all devices, or programs outside its walls. Don't install is the
// default button, so Enter and Escape both keep you safe.
Item {
    id: dialog
    visible: false
    property var app: ({})
    readonly property var walls: app.walls || ({ items: [], riskyRows: [] })
    readonly property var t: Theme.t
    function show(a) { app = a; visible = true; dont.forceActiveFocus() }
    function close() { visible = false }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, Look.mono ? 0 : 0.32) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal

    Glass {
        id: sheet
        kind: "menu"
        anchors.centerIn: parent
        width: 560
        height: col.implicitHeight + 36
        Keys.onEscapePressed: dialog.close()
        Accessible.role: Accessible.AlertMessage
        Accessible.name: title.text

        Column {
            id: col
            x: 20; y: 18
            width: parent.width - 40
            spacing: 10
            Row {
                spacing: 12
                Rectangle {
                    width: 40; height: 40; radius: Look.square ? 0 : 20
                    color: Look.tone("warn").soft
                    border.width: Look.mono ? 2 : 0; border.color: "#000000"
                    PathIcon { anchors.centerIn: parent; path: Look.icons.warn; size: 22; lineWidth: 2.2; color: Look.tone("warn").ink }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: col.width - 52
                    spacing: 2
                    Text { id: title; width: parent.width; wrapMode: Text.Wrap; text: qsTr("%1 asks for more than walled apps get").arg(dialog.app.name || ""); color: dialog.t.text; font.family: dialog.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: (dialog.app.checked ? qsTr("Its publisher is checked, but ") : qsTr("Anyone can publish a community app, and ")) +
                              ((dialog.walls.riskyRows || []).length > 1 ? qsTr("these would open its walls.") : qsTr("this would open its walls."))
                        color: dialog.t.muted; font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
            WallsDrawing {
                width: parent.width; height: 206
                roomW: 128; roomH: 140; tagW: 160
                items: dialog.walls.items || []
                appName: dialog.app.name || ""
                icon: dialog.app.icon || ""
                appId: dialog.app.id || ""
                opened: true
            }
            Repeater {
                model: dialog.walls.riskyRows || []
                delegate: Rectangle {
                    required property var modelData
                    width: col.width; height: rowText.implicitHeight + 16
                    radius: Look.ir
                    color: Look.tone("warn").soft
                    border.width: 1; border.color: Look.mono ? "#000000" : Look.rgba(Look.tone("warn").fill, 0.5)
                    PathIcon { x: 10; y: 9; path: Look.icons[modelData.icon] || Look.icons.warn; size: 17; lineWidth: 2.2; color: Look.tone("warn").ink }
                    Text {
                        id: rowText
                        x: 36; y: 8; width: parent.width - 46; wrapMode: Text.Wrap
                        textFormat: Text.StyledText
                        text: "<b>" + modelData.title + "</b> " + modelData.text
                        color: dialog.t.text; font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.15
                    }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Most apps get only the files you pick, and ask before they use the camera.")
                color: dialog.t.muted; font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                topPadding: 4
                FButton {
                    text: qsTr("Install anyway")
                    onClicked: {
                        const a = dialog.app
                        dialog.close()
                        Store.install(a.id)
                    }
                }
                FButton {
                    id: dont
                    primary: true
                    focus: true
                    text: qsTr("Don’t install")
                    onClicked: dialog.close()
                    Keys.onReturnPressed: dialog.close()
                    Keys.onEnterPressed: dialog.close()
                    Keys.onEscapePressed: dialog.close()
                    // The focus ring: this is the default
                    Rectangle {
                        anchors.fill: parent; anchors.margins: -3
                        radius: Look.square ? 0 : 9
                        color: "transparent"
                        border.width: 2; border.color: Look.mono ? "#000000" : Look.rgba(Theme.c.accent, 0.45)
                    }
                }
            }
        }
    }
}
