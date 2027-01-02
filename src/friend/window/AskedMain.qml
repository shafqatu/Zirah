import QtQuick
import Zirah.Ui

// "Get help from a friend", for the one who is helped (askedapp.h). While the
// friend is in, the window is away: the desktop draws the bar then.
FriendWindow {
    id: win
    page: Asked.page
    shown: Asked.shown
    large: page === "known" || page === "stop" || page === "sure" || page === "how" || page === "door" || page === "after"
    name: page === "start" ? qsTr("Help between friends") : qsTr("Get help from a friend")
    source: ({ start: "StartPage.qml", ask: "AskPage.qml", known: "KnownPage.qml", stop: "StopPage.qml", sure: "SurePage.qml", how: "HowPage.qml",
               making: "MakingPage.qml", code: "CodePage.qml",
               door: "DoorPage.qml", after: "AfterPage.qml", trouble: "TroublePage.qml" })[page] || ""
    onCloseWanted: Asked.close()
    // (from the explanation back to where one was: a code may be waiting there)
    onEscaped: if (page === "how") Asked.show(""); else Asked.close()
    Connections {
        target: Asked
        function onToast(words) { win.say(words) }
        function onWordsWanted() { win.showWords() }
    }

    // ---- every command in one list (src/ui/CommandList.qml): the menu button and F10,
    // the top bar's menus, search and the check. A page's own choices stay on it.
    function run(id) {
        const p = win.pageItem
        switch (id) {
        case "next": if (page === "ask" && p) p.go(); break
        case "makeCode": if (page === "known" && p) p.make(); break
        // (the slow way's own page: its code comes only from the button held down there)
        case "rangMyself": Asked.show("sure"); break
        case "newCode": Asked.newCode(); break
        case "copyWords": Asked.copyWords(); break
        case "copyLink": Asked.copyLink(); break
        case "cancel": Asked.cancel(); break
        case "letIn": if (page === "door" && p) p.letIn(); break
        case "sendAway": Asked.sendAway(); break
        case "chooseWindow": if (page === "door" && p) p.chooseWindow(); break
        case "back": Asked.show(page === "how" ? "" : page === "known" ? "ask" : "start"); break
        case "helpAFriend": Asked.helpAFriend(); break
        case "pastVisits": Asked.openSecurity(); break
        case "openSharing": Asked.openSharing(); break
        case "openNetwork": Asked.openNetwork(); break
        case "how": Asked.show(page === "how" ? "" : "how"); break
        case "responsible": win.showWords(); break
        }
    }
    commands: CommandList {
        id: askedList
        window: win
        appName: qsTr("Help between friends")
        helpAbout: "app:org.zirah.Friend"
        menus: [askedList.stdMenu("go"), { id: "code", title: qsTr("Code"), icon: "M4 6h16v12H4z M8 10h2 M12 10h4 M8 14h8" },
                { id: "visit", title: qsTr("Visit"), icon: "M4 20V5h10v15 M14 8h6v12 M11 12v1" }, askedList.stdMenu("tools")]
        entries: () => {
            const p = win.page, item = win.pageItem
            const hasCode = p === "code"
            const who = FriendLook.plain(Asked.friendName)
            const noCode = qsTr("No code is out")
            const noVisit = qsTr("Nobody is at the door")
            return [
                { id: "back", menu: "go", label: qsTr("Back"), enabled: p === "ask" || p === "known" || p === "how", reason: qsTr("Nothing to go back to") },
                { id: "next", menu: "go", label: qsTr("Next"), enabled: p === "ask" && !!item && item.pick !== "",
                  reason: p === "ask" ? qsTr("Say how this started first") : qsTr("Pick “Get help from a friend” first"), words: qsTr("continue how did this start") },
                { id: "makeCode", menu: "code", label: qsTr("Make a Code"), enabled: p === "known" && !!item && item.sure,
                  reason: p === "known" ? qsTr("Tick that you asked them yourself first") : p === "sure" ? qsTr("Hold the button on the page down") : qsTr("Say how this started first"),
                  words: qsTr("start share number pictures") },
                { id: "rangMyself", menu: "code", label: qsTr("I Rang Them Myself…"), enabled: p === "stop", reason: qsTr("Only after a warning"),
                  words: qsTr("make a code anyway") },
                { id: "newCode", menu: "code", label: qsTr("New Code"), enabled: hasCode || p === "trouble", reason: noCode },
                { id: "copyWords", menu: "code", label: qsTr("Copy as Words"), enabled: hasCode, reason: noCode, words: qsTr("clipboard text") },
                { id: "copyLink", menu: "code", label: qsTr("Copy a Link"), enabled: hasCode && Asked.site !== "",
                  reason: hasCode ? qsTr("No page for a friend without Zirah") : noCode, words: qsTr("clipboard web page") },
                { id: "cancel", menu: "code", label: qsTr("Cancel the Code"), enabled: hasCode || p === "making", reason: noCode },
                { id: "letIn", menu: "visit", label: who !== "" ? qsTr("Let %1 In").arg(who) : qsTr("Let Them In"),
                  enabled: p === "door" && !!item && item.sure, reason: p === "door" ? qsTr("Choose a window first") : noVisit, words: qsTr("allow accept") },
                { id: "sendAway", menu: "visit", label: qsTr("Send Away"), enabled: p === "door", reason: noVisit, words: qsTr("refuse deny") },
                { id: "chooseWindow", menu: "visit", label: qsTr("Choose a Window…"), enabled: p === "door", reason: noVisit,
                  words: qsTr("one window instead of the whole screen") },
                { id: "helpAFriend", menu: "tools", label: qsTr("Help a Friend"), words: qsTr("their screen type a code") },
                { id: "pastVisits", menu: "tools", label: qsTr("Past Visits"), words: qsTr("security center history") },
                { id: "openSharing", menu: "tools", label: qsTr("Open Remote access"), words: qsTr("control panel") },
                { id: "openNetwork", menu: "tools", label: qsTr("Open Network"), words: qsTr("control panel") },
                { id: "how", menu: "help", label: qsTr("How the Two of You Meet"), checked: p === "how" },
                { id: "responsible", menu: "help", label: qsTr("Who’s Responsible"), words: qsTr("liable liability warranty law legal scam") }
            ]
        }
        onTriggered: (id) => win.run(id)
    }
}
