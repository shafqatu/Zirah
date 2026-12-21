import QtQuick
import Zirah.Ui

Rectangle {
    id: tag
    property string text: ""
    property bool bad: false
    implicitWidth: label.implicitWidth + 20
    implicitHeight: 24
    radius: VirusLook.pillR
    color: bad ? VirusLook.badSoft : VirusLook.noneSoft
    border.width: VirusLook.mono ? 1 : 0
    border.color: VirusLook.ink
    Text { id: label; anchors.centerIn: parent; text: tag.text; color: tag.bad ? VirusLook.badInk : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
}
