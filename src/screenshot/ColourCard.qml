import QtQuick
import Zirah.Ui

// After a click in Colour: the colour, already copied as hex, with RGB and
// HSL a click away, and the recent colours (kept in the settings).
Item {
    id: card
    readonly property var t: Theme.t
    readonly property var picked: ScreenshotApp.picked
    property string copiedAs: "HEX"
    width: 314
    height: col.implicitHeight + 28
    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("Colour copied")

    Timer { id: back; interval: 2200; onTriggered: card.copiedAs = "HEX" }
    function copy(kind, value) {
        ScreenshotApp.copyText(value)
        copiedAs = kind
        back.restart()
    }
    onPickedChanged: { copiedAs = "HEX"; back.stop() }

    Glass { anchors.fill: parent; kind: "pop"; fill: Look.panel }
    MouseArea { anchors.fill: parent }

    Column {
        id: col
        x: 14; y: 14
        width: card.width - 28
        spacing: 12

        Row {
            spacing: 12
            Rectangle {
                width: 44; height: 44
                radius: Look.irR
                color: card.picked.hex || "transparent"
                border.width: 1
                border.color: Look.swBorder
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text {
                    text: card.picked.hex || ""
                    color: card.t.text
                    font.family: Look.code
                    font.pixelSize: Theme.fs(18)
                    font.weight: Font.DemiBold
                }
                Row {
                    spacing: 5
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.6; path: "M5 12l5 5 9-10"; color: Look.okInk }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: card.copiedAs === "HEX" ? qsTr("Copied") : qsTr("Copied as %1").arg(card.copiedAs)
                        color: Look.okInk
                        font.family: card.t.font
                        font.pixelSize: Theme.fs(12)
                        font.weight: Font.DemiBold
                    }
                }
            }
        }

        Column {
            width: parent.width
            Repeater {
                model: [
                    { k: "HEX", v: card.picked.hex || "" },
                    { k: "RGB", v: card.picked.rgb || "" },
                    { k: "HSL", v: card.picked.hsl || "" }
                ]
                delegate: Item {
                    id: fmt
                    required property var modelData
                    required property int index
                    width: parent.width
                    height: 32
                    Rectangle { visible: fmt.index > 0; width: parent.width; height: 1; color: card.t.divider }
                    Text {
                        x: 0; width: 34
                        anchors.verticalCenter: parent.verticalCenter
                        text: fmt.modelData.k
                        color: card.t.muted
                        font.family: card.t.font
                        font.pixelSize: Theme.fs(11.5)
                        font.weight: Font.DemiBold
                    }
                    Text {
                        x: 44
                        anchors.verticalCenter: parent.verticalCenter
                        text: fmt.modelData.v
                        color: card.t.text
                        font.family: Look.code
                        font.pixelSize: Theme.fs(12.5)
                    }
                    Item {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        width: 28; height: 26
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Copy as %1").arg(fmt.modelData.k)
                        Rectangle {
                            anchors.fill: parent; radius: Look.btnR
                            color: copyMouse.pressed ? card.t.press : (copyMouse.containsMouse ? card.t.hover : "transparent")
                        }
                        PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2; path: "M9 9h11v11H9z M5 15H4V4h11v1"; color: card.t.text }
                        MouseArea { id: copyMouse; anchors.fill: parent; hoverEnabled: true; onClicked: card.copy(fmt.modelData.k, fmt.modelData.v) }
                        HoverTip { target: copyMouse; hovered: copyMouse.containsMouse; text: qsTr("Copy as %1").arg(fmt.modelData.k) }
                    }
                }
            }
        }

        Column {
            visible: ShotSettings.recentColours.length > 1
            spacing: 6
            Text {
                text: qsTr("Recent")
                color: card.t.muted
                font.family: card.t.font
                font.pixelSize: Theme.fs(11.5)
                font.weight: Font.DemiBold
            }
            Row {
                spacing: 6
                Repeater {
                    model: ShotSettings.recentColours.slice(0, 8)
                    delegate: Rectangle {
                        id: recent
                        required property string modelData
                        width: 30; height: 30
                        radius: Look.chipR
                        color: modelData
                        border.width: 1
                        border.color: Look.swBorder
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData
                        MouseArea { id: recentMouse; anchors.fill: parent; hoverEnabled: true; onClicked: ScreenshotApp.showColour(parent.modelData) }
                        HoverTip { target: recent; hovered: recentMouse.containsMouse; text: recent.modelData }
                    }
                }
            }
        }
    }
}
