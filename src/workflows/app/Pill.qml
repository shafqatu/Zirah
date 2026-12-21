import QtQuick
import Zirah.Ui

// A small coloured label with an icon: Fine, Didn’t finish, View only …
Rectangle {
    id: pill
    property string text: ""
    property string tone: "ok"       // ok | warn | bad | none
    property string icon: ""
    implicitWidth: row.width + 16
    implicitHeight: 22
    width: implicitWidth; height: implicitHeight
    radius: Tokens.square ? 0 : 11
    color: Tokens.soft(tone)
    border.width: Tokens.mono ? 1 : 0
    border.color: Tokens.ink
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 5
        PathIcon { visible: pill.icon !== ""; anchors.verticalCenter: parent.verticalCenter; path: pill.icon; size: 12; color: Tokens.toneInk(pill.tone); lineWidth: 2.2 }
        Text { anchors.verticalCenter: parent.verticalCenter; text: pill.text; color: Tokens.toneInk(pill.tone); font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; font.family: Theme.t.font }
    }
}
