import QtQuick
import Zirah.Ui

// The floating tool bar over the picture (the boards' pill): a row of
// PillButtons and thin separators on a rounded, see-through bar.
Item {
    id: bar
    default property alias content: row.data
    implicitWidth: row.implicitWidth + 10
    implicitHeight: 38
    Rectangle {
        visible: Tokens.pillShadow
        anchors.fill: parent; anchors.topMargin: 4; anchors.bottomMargin: -4
        radius: Tokens.pillRadius + 2
        color: Qt.rgba(0, 0, 0, Tokens.glass || Tokens.dark ? 0.35 : 0.10)
    }
    Rectangle {
        visible: Tokens.hardShadow
        x: 2; y: 2; width: parent.width; height: parent.height
        color: Tokens.ink
    }
    Rectangle {
        anchors.fill: parent
        radius: Tokens.pillRadius
        color: Tokens.pill
        border.width: 1; border.color: Tokens.pillBorder
    }
    Rectangle {
        visible: Tokens.unix
        anchors.fill: parent; anchors.margins: 1
        color: "transparent"; border.width: 1; border.color: "#E6E8EE"
    }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 2
    }
}
