import QtQuick
import Zirah.Ui
import Zirah.Passwords

// Travel mode (src/travel): only the passwords marked for the trip are here.
// The rest wait at home, and this says so, so that nothing seems lost.
Rectangle {
    id: note
    readonly property int rest: Travel.away ? Travel.trip.passwordsHome || 0 : 0
    readonly property var c: Theme.c
    readonly property bool dark: Theme.t.dark === true
    visible: rest > 0
    height: words.implicitHeight + 22
    radius: c.square ? 0 : 10
    color: c.mono ? c.card : Qt.alpha("#2F5F9E", dark ? 0.26 : 0.12)
    border.width: 1
    border.color: c.mono ? c.text : Qt.alpha("#2F5F9E", dark ? 0.6 : 0.35)
    Accessible.role: Accessible.StaticText
    Accessible.name: first.text + ". " + second.text
    PathIcon { id: house; x: 12; anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2; path: "M4 11l8-7 8 7v9h-5v-6H9v6H4z"; color: note.c.mono ? note.c.text : note.dark ? "#93B4E0" : "#234A7D" }
    Column {
        id: words
        anchors { left: house.right; leftMargin: 11; right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
        spacing: 2
        Text { id: first; width: parent.width; wrapMode: Text.Wrap; text: note.rest === 1 ? qsTr("1 password waits at home") : qsTr("%n passwords wait at home", "", note.rest); color: note.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
        Text { id: second; width: parent.width; wrapMode: Text.Wrap; text: Travel.trip.backText ? qsTr("You’re travelling, back on %1. They come back when you unpack.").arg(Travel.trip.backText) : qsTr("You’re travelling. They come back when you unpack."); color: note.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
    }
}
