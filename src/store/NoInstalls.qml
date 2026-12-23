import QtQuick
import Zirah.Ui
import Zirah.Store

// While this computer is lent to a child, or lent without installing apps
// (src/lend): where Install would be, why there's none.
Rectangle {
    id: card
    readonly property color brass: "#B7791F"
    readonly property color ink: Look.mono ? Look.ink : Look.dark ? Look.mix("#E3B04B", "#FFFFFF", 0.2) : Look.mix(brass, "#000000", 0.25)
    implicitWidth: Math.min(330, Math.max(titleText.implicitWidth, lineText.implicitWidth) + 62)
    implicitHeight: Math.max(52, texts.implicitHeight + 20)
    radius: Look.ir
    color: Look.mono ? Look.paper : Look.rgba(brass, Look.dark ? 0.16 : 0.10)
    border.width: 1
    border.color: Look.mono ? Look.ink : Look.rgba(brass, Look.dark ? 0.45 : 0.35)
    Accessible.role: Accessible.StaticText
    Accessible.name: titleText.text + ". " + lineText.text
    Rectangle {
        id: mark
        x: 10; anchors.verticalCenter: parent.verticalCenter
        width: 30; height: 30; radius: Look.square ? 0 : 15
        color: Look.mono ? Look.paper : Look.rgba(card.brass, Look.dark ? 0.24 : 0.16)
        border.width: Look.mono ? 1 : 0; border.color: Look.ink
        PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.2; color: card.ink; path: "M15 3.5a5.5 5.5 0 1 0 0.01 0 M11.2 12.8L3.5 20.5 M5.5 18.5l2.2 2.2 M8 16l2.2 2.2 M15 7.2h.01" }
    }
    Column {
        id: texts
        anchors { left: mark.right; leftMargin: 10; right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
        spacing: 1
        Text {
            id: titleText
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("Installing isn’t part of this lending")
            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        }
        Text {
            id: lineText
            width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
            text: qsTr("%1 lent this computer to %2 without new apps.").arg(Lend.ownerFirst).arg(Lend.name)
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
}
