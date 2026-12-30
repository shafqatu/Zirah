import QtQuick
import Zirah.Ui
import Zirah.Paint

// Under the picture: the zoom (a click offers others), the picture's size,
// where the pointer is, and the layer being painted on
Item {
    id: bar
    property var canvas
    signal zoomClicked(Item from)
    implicitHeight: Theme.footerHeight   // (every app's footer)

    Rectangle { width: parent.width; height: 1; color: Tokens.line }
    Row {
        id: leftRow
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 14
        Rectangle {
            id: zoomChip
            anchors.verticalCenter: parent.verticalCenter
            width: zoomText.implicitWidth + 16; height: Theme.footerHeight - 6
            radius: Tokens.boxR
            color: zoomMouse.containsMouse ? Qt.darker(Tokens.iconBg, Tokens.dark ? 0.8 : 1.06) : Tokens.iconBg
            border.width: Tokens.mono ? 1 : 0; border.color: Tokens.iconRing
            Text {
                id: zoomText
                anchors.centerIn: parent
                text: (bar.canvas ? bar.canvas.zoomPercent : 100) + "%"
                color: Tokens.text; font.family: Tokens.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
            MouseArea { id: zoomMouse; anchors.fill: parent; hoverEnabled: true; onClicked: bar.zoomClicked(zoomChip) }
            Accessible.role: Accessible.ButtonMenu
            Accessible.name: qsTr("Zoom %1%").arg(bar.canvas ? bar.canvas.zoomPercent : 100)
            HoverTip { target: zoomChip; hovered: zoomMouse.containsMouse; text: qsTr("Zoom") }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("%1 × %2 px").arg(PaintApp.pictureWidth).arg(PaintApp.pictureHeight)
            color: Tokens.muted; font.family: Tokens.font; font.pixelSize: Theme.fs(12.5)
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: bar.canvas && bar.canvas.pointerInside
            text: bar.canvas ? qsTr("x %1 · y %2").arg(bar.canvas.pointer.x).arg(bar.canvas.pointer.y) : ""
            color: Tokens.muted; font.family: Tokens.font; font.pixelSize: Theme.fs(12.5)
        }
    }
    Text {
        id: layerLine
        anchors.right: parent.right; anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        // (cut short before the zoom, the size and the pointer at the left)
        width: Math.max(0, Math.min(Math.ceil(layerWords.advanceWidth) + 1, bar.width - 12 - leftRow.width - 24 - 12))
        horizontalAlignment: Text.AlignRight
        elide: Text.ElideMiddle
        TextMetrics { id: layerWords; text: layerLine.text; font: layerLine.font }
        text: PaintApp.hasSelection ? qsTr("Layer: %1 · %2 × %3 selected").arg(PaintApp.currentLayerName).arg(PaintApp.selectionBounds.width).arg(PaintApp.selectionBounds.height)
                                    : qsTr("Layer: %1").arg(PaintApp.currentLayerName)
        color: Tokens.muted; font.family: Tokens.font; font.pixelSize: Theme.fs(12.5)
    }
}
