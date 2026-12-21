import QtQuick
import Zirah.Ui

// One of the three places, with what each is good at and what it costs.
Rectangle {
    id: card
    property string kind: "drive"
    property string title: ""
    property string text: ""
    property var good: []
    property var cost: []
    property bool on: false
    property bool can: true
    default property alias more: extra.data
    signal picked()
    radius: VirusLook.heroR
    color: VirusLook.card
    border.width: on || activeFocus ? 2 : 1
    border.color: on || activeFocus ? VirusLook.accent : VirusLook.cardBorder
    opacity: can ? 1 : 0.6
    implicitHeight: below.implicitHeight + 28 + 120
    activeFocusOnTab: true
    Accessible.role: Accessible.RadioButton
    Accessible.name: card.title
    Accessible.description: card.good.concat(card.cost).join(". ")
    Accessible.checked: on
    Keys.onSpacePressed: card.picked()
    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: card.picked() }
    TopRound {
        id: sky
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: below.top; margins: card.border.width; bottomMargin: 14 }
        radius: Math.max(0, card.radius - card.border.width)
        color: TravelLook.art.sky
        WhereArt { anchors.centerIn: parent; kind: card.kind; width: Math.min(parent.width - 20, (parent.height - 12) * 160 / 124); height: width * 124 / 160 }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: VirusLook.line }
    }
    Column {
        id: below
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 16; rightMargin: 16; bottomMargin: 14 }
        spacing: 9
        Item {
            width: parent.width; height: Math.max(18, two.implicitHeight)
            RadioDot { id: dot; on: card.on; anchors.verticalCenter: parent.verticalCenter }
            TwoLines { id: two; anchors { left: dot.right; leftMargin: 10; right: parent.right; verticalCenter: parent.verticalCenter } title: card.title; text: card.text; titleSize: 14; textSize: 11.5 }
        }
        Column { id: extra; width: parent.width; spacing: 6; visible: children.length > 0 }
        Repeater {
            model: card.good.map((t) => ({ t: t, ok: true })).concat(card.cost.map((t) => ({ t: t, ok: false })))
            Item {
                required property var modelData
                width: below.width; height: words.implicitHeight
                PathIcon { y: 3; size: 13; lineWidth: 3; path: parent.modelData.ok ? VirusLook.icons.check : VirusLook.icons.cross; color: parent.modelData.ok ? VirusLook.okInk : VirusLook.warnInk }
                Line { id: words; x: 22; width: parent.width - 22; text: parent.modelData.t; size: 12.5 }
            }
        }
    }
}
