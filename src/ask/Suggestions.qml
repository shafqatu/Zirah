import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// What an answer suggests, in a dashed box as on the board: each button says
// what it does ("Shows the switch; changes nothing", "Starts the app"), and
// nothing happens until it's clicked. A setting asks first (Main.qml's
// confirm box). Only things from Ai.suggestCatalog() get here.
Item {
    id: box
    // [{s: {do, id, key, value}, d: Ai.describe(s), used: bool}]
    property var items: []
    signal picked(int index)
    implicitHeight: col.implicitHeight + 22

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: Look.dashed
            strokeWidth: Look.mono ? 1 : 1.5
            strokeStyle: ShapePath.DashLine
            dashPattern: [3, 3]
            fillColor: "transparent"
            PathRectangle { x: 0.75; y: 0.75; width: box.width - 1.5; height: box.height - 1.5; radius: Look.ir }
        }
    }
    Column {
        id: col
        x: 12; y: 11
        width: parent.width - 24
        spacing: 8
        Row {
            spacing: 6
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; color: Look.muted; path: Look.icons.click }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Suggestions. Nothing happens until you click one.")
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        Flow {
            width: parent.width
            spacing: 7
            Repeater {
                model: box.items
                delegate: Rectangle {
                    id: button
                    required property var modelData
                    required property int index
                    readonly property var s: modelData.s
                    readonly property var d: modelData.d
                    width: Math.min(col.width, row.implicitWidth + 21)
                    height: 40
                    radius: Look.ir
                    color: mouse.containsMouse ? Qt.tint(Look.tile, Qt.alpha(Look.ai, Look.mono ? 0 : 0.06)) : Look.tile
                    border.width: 1
                    border.color: Look.aiLine
                    Accessible.role: Accessible.Button
                    Accessible.name: d.label + ". " + d.does
                    activeFocusOnTab: true
                    Keys.onSpacePressed: box.picked(index)
                    Keys.onReturnPressed: box.picked(index)
                    Rectangle {   // keyboard focus
                        visible: button.activeFocus
                        anchors.fill: parent; anchors.margins: -3
                        radius: Look.square ? 0 : Look.ir + 3
                        color: "transparent"; border.width: 2; border.color: Look.accent
                    }
                    Row {
                        id: row
                        x: 8
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        Item {
                            width: 22; height: 22
                            anchors.verticalCenter: parent.verticalCenter
                            // A Control Panel page: its drawing
                            FxIcon { id: fx; anchors.fill: parent; size: 22; visible: button.s.do === "page" && available; iconId: button.s.do === "page" ? (button.d.icon || "") : "" }
                            // An app: its own icon
                            AppIcon { anchors.fill: parent; size: 22; radius: Look.square ? 0 : 5; visible: button.s.do === "app"; appId: button.s.do === "app" ? (button.s.id || "") : "" }
                            // Copy, a setting, or a page without its drawing: a line sign
                            Rectangle {
                                anchors.fill: parent
                                visible: button.s.do === "copy" || button.s.do === "set" || (button.s.do === "page" && !fx.available)
                                radius: Look.square ? 0 : 6
                                color: button.s.do === "set" ? Look.aiSoft : "transparent"
                                border.width: Look.mono && button.s.do === "set" ? 1 : 0
                                border.color: Look.ink
                                PathIcon {
                                    anchors.centerIn: parent
                                    size: 16; lineWidth: 2
                                    color: button.s.do === "set" ? Look.aiInk : Look.ink
                                    path: button.s.do === "copy" ? Look.icons.copy : button.s.do === "set" ? Look.icons.sliders : Look.icons.open
                                }
                            }
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 0
                            Text {
                                text: button.d.label || ""
                                color: Look.ink
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                                elide: Text.ElideRight
                                width: Math.min(implicitWidth, col.width - 70)
                            }
                            Text {
                                text: button.modelData.used ? qsTr("Done") : (button.d.does || "")
                                color: Look.muted
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                            }
                        }
                        PathIcon {
                            visible: button.modelData.used === true
                            anchors.verticalCenter: parent.verticalCenter
                            size: 14; lineWidth: 2.4
                            color: Look.tone("ok").ink
                            path: Look.icons.check
                        }
                    }
                    MouseArea {
                        id: mouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: box.picked(button.index)
                    }
                }
            }
        }
    }
}
