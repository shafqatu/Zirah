import QtQuick
import Ferrix.Ui

// "Get help from a friend", for the one who is helped (askedapp.h). While the
// friend is in, the window is away: the desktop draws the bar then.
FriendWindow {
    id: win
    page: Asked.page
    shown: Asked.shown
    large: page === "stop" || page === "how" || page === "door" || page === "after"
    name: page === "start" ? qsTr("Help between friends") : qsTr("Get help from a friend")
    source: ({ start: "StartPage.qml", ask: "AskPage.qml", stop: "StopPage.qml", how: "HowPage.qml", making: "MakingPage.qml", code: "CodePage.qml",
               door: "DoorPage.qml", after: "AfterPage.qml", trouble: "TroublePage.qml" })[page] || ""
    onCloseWanted: Asked.close()
    // (from the explanation back to where one was: a code may be waiting there)
    onEscaped: if (page === "how") Asked.show(""); else Asked.close()
    Connections { target: Asked; function onToast(words) { win.say(words) } }
}
