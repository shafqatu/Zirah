import QtQuick
import Zirah.Ui
import Zirah.Shell

// A small rounded pill in a tone: "Keyring locks", "New", "2 copied"
Rectangle {
    id: pill
    property string text: ""
    property string tone: "ok"
    property string icon: ""
    readonly property var tn: LendLook.tone(tone)
    implicitWidth: row.implicitWidth + 18
    implicitHeight: 22
    width: implicitWidth; height: implicitHeight
    radius: LendLook.chipRadius
    color: tn.soft
    border.width: tn.border
    border.color: tn.ink
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 5
        PathIcon {
            visible: pill.icon !== ""
            anchors.verticalCenter: parent.verticalCenter
            size: 11; lineWidth: 2.6
            color: pill.tn.ink
            path: pill.icon
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: pill.text
            color: pill.tn.ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        }
    }
}
