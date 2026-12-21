import QtQuick
import Zirah.Ui

// A moment: the number is being taken at the meeting point. On a busy day that takes it up to half a minute.
WaitBody {
    id: page
    property bool slow: false
    Timer { running: true; interval: 7000; onTriggered: page.slow = true }
    title: qsTr("Making your code…")
    text: qsTr("A number and three pictures, for one person and one visit.")
    note: page.slow ? qsTr("The meeting point is slow to answer. A little patience…") : qsTr("Nobody can see anything yet.")
    move: "thinking"
    buttons: PushButton { text: qsTr("Cancel"); property string command: "cancel"; onClicked: Asked.cancel() }
}
