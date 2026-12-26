import QtQuick
import Zirah.Ui
import Zirah.Whiteboard
import "WbIcons.js" as Icons

// The bar over a selected picture (board Whiteboard › Pictures): Crop, Draw
// on it, Copy, Send to back.
Item {
    id: bar
    property BoardCanvas canvas
    signal act(string id)          // a command of the window's list (Main.qml run())
    implicitWidth: row.implicitWidth + 6
    implicitHeight: 34

    Rectangle {
        anchors.fill: parent
        radius: Tokens.radius
        color: Tokens.card
        border.width: 1
        border.color: Tokens.cardBorder
    }
    Rectangle {
        visible: Tokens.hardShadow
        z: -1
        x: 2; y: 2; width: parent.width; height: parent.height
        color: "#000000"; opacity: Tokens.mono ? 1 : 0.3
    }
    Row {
        id: row
        x: 3; y: 3
        spacing: 2
        Repeater {
            model: [
                { id: "crop", label: bar.canvas.cropping ? qsTr("Done") : qsTr("Crop"), icon: "crop" },
                { id: "drawOnPicture", label: qsTr("Draw on it"), icon: "draw" },
                { id: "copy", label: qsTr("Copy"), icon: "copy", key: "Ctrl+C" },
                { id: "back", label: qsTr("Send to back"), icon: "back", key: "Ctrl+Shift+[" }
            ]
            delegate: Item {
                id: act
                required property var modelData
                property string command: modelData.id
                width: actRow.implicitWidth + 18; height: 28
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.btnRadius
                    color: (act.modelData.id === "crop" && bar.canvas.cropping) ? Tokens.toolOnBg : (actMouse.containsMouse ? Tokens.hover : "transparent")
                }
                Row {
                    id: actRow
                    anchors.centerIn: parent
                    spacing: 5
                    PathIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 14; lineWidth: 2
                        path: Icons.icons[act.modelData.icon]
                        color: (act.modelData.id === "crop" && bar.canvas.cropping) ? Tokens.toolOnFg : Tokens.text
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: act.modelData.label
                        color: (act.modelData.id === "crop" && bar.canvas.cropping) ? Tokens.toolOnFg : Tokens.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                MouseArea {
                    id: actMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: bar.act(act.command)
                }
                // (the ones with a key name it)
                HoverTip { target: act; hovered: actMouse.containsMouse && !!act.modelData.key; text: qsTr("%1 (%2)").arg(act.modelData.label).arg(Tokens.keys(act.modelData.key || "")) }
                Accessible.role: Accessible.Button
                Accessible.name: modelData.label
            }
        }
    }
}
