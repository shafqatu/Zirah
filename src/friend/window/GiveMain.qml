import QtQuick
import Zirah.Ui

// "Help a friend", for the one who helps (giveapp.h): the code, the way there,
// and the friend's screen with its tools.
FriendWindow {
    id: win
    readonly property bool there: page === "screen"
    page: Give.page
    large: there
    escapes: !there             // the keys are the friend's computer's then
    name: there ? qsTr("%1’s screen — Help a friend").arg(Give.name) : qsTr("Help a friend")
    source: ({ type: "TypePage.qml", looking: "WaitPage.qml", door: "WaitPage.qml", screen: "ScreenPage.qml", over: "OverPage.qml" })[page] || ""
    onThereChanged: if (!there) small()
    onCloseWanted: Give.close()
    onEscaped: Give.close()
    Connections { target: Give; function onToast(words) { win.say(words) } }
}
