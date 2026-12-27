import QtQuick
import Zirah.Ui

// A moment: the number is being taken at the meeting point. On a busy day that takes it up to half a minute.
WaitBody {
    id: page
    property bool slow: false
    // (one made by itself waits a moment before it's asked for)
    Timer { running: true; interval: Asked.renewed ? 11000 : 7000; onTriggered: page.slow = true }
    title: qsTr("Making your code…")
    text: Asked.renewed ? qsTr("Someone tried a wrong code, so a new one is on its way.") : qsTr("A number and three pictures, for one person and one visit.")
    note: page.slow ? qsTr("The meeting point is slow to answer. A little patience…") : qsTr("Nobody can see anything yet.")
    move: "thinking"
    buttons: PushButton { text: qsTr("Cancel"); property string command: "cancel"; onClicked: Asked.cancel() }
}
