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
    readonly property bool helpOff: there   // F1 too (CommandList's helpKey): it's Help on the friend's computer
    name: there ? qsTr("%1’s screen — Help a friend").arg(Give.name) : qsTr("Help a friend")
    source: ({ type: "TypePage.qml", looking: "WaitPage.qml", door: "WaitPage.qml", screen: "ScreenPage.qml", over: "OverPage.qml" })[page] || ""
    onThereChanged: if (!there) small()
    onCloseWanted: Give.close()
    onEscaped: Give.close()
    Connections { target: Give; function onToast(words) { win.say(words) } }

    // ---- every command in one list (src/ui/CommandList.qml): the menu button and the
    // top bar's menus, search and the check. On the friend's screen the keys are the
    // friend's computer's, so F10 doesn't open the card there.
    function run(id) {
        const p = win.pageItem
        switch (id) {
        case "paste": if (page === "type" && p) p.pasteCode(); break
        case "sayName": if (page === "type" && p) p.sayName(); break
        case "askToComeIn": if (Give.whole) Give.askToComeIn(); break
        case "back": Give.back(); break
        case "tryAgain": Give.tryAgain(); break
        case "askToUse": Give.askToUse(); break
        case "giveBack": Give.giveBack(); break
        case "sendFile": Give.chooseFile(); break
        case "stopFile": Give.stopFile(); break
        case "leave": Give.leave(); break
        case "point": case "draw": Give.tool = id; break
        case "note": Give.tool = "note"; Give.toast(qsTr("Press where the note should go.")); break
        case "clearMarks": Give.clearMarks(); break
        }
    }
    commands: CommandList {
        id: giveList
        window: win
        appName: qsTr("Help a friend")
        helpAbout: "app:org.zirah.Friend"
        menuKey: !win.there
        menus: [giveList.stdMenu("edit"), { id: "visit", title: qsTr("Visit"), icon: "M4 20V5h10v15 M14 8h6v12 M11 12v1" }, giveList.stdMenu("tools")]
        entries: () => {
            const p = win.page
            const there = win.there
            const typing = p === "type"
            const points = there && Give.may === "point"
            const uses = there && Give.may === "use"
            const state = Give.sending.state ?? ""
            const sending = state === "asking" || state === "going"
            const notThere = qsTr("Only on your friend’s screen")
            const noPoint = there ? qsTr("Your friend lets you only look") : notThere
            return [
                giveList.std("paste", { label: qsTr("Paste a Code"), enabled: typing, reason: qsTr("Only while typing a code") }),
                { id: "sayName", menu: "edit", label: qsTr("Say Who You Are…"), enabled: typing, reason: qsTr("Only while typing a code"), words: qsTr("my name") },
                { id: "askToComeIn", menu: "visit", label: qsTr("Ask to Come In"), enabled: typing && Give.whole,
                  reason: typing ? qsTr("Type the whole code first") : qsTr("Only while typing a code"), words: qsTr("connect join") },
                { id: "back", menu: "visit", label: qsTr("Back"), enabled: typing, reason: qsTr("Nothing to go back to") },
                { id: "tryAgain", menu: "visit", label: qsTr("Try Another Code"), enabled: p === "over", reason: qsTr("Only after a visit") },
                { separator: true, menu: "visit" },
                { id: "askToUse", menu: "visit", label: qsTr("Ask to Use It"), enabled: there && !uses && !Give.asking && !Give.paused,
                  reason: !there ? notThere : uses ? qsTr("You have the mouse") : Give.asking ? qsTr("Waiting for an answer") : qsTr("Your friend paused"),
                  words: qsTr("mouse keyboard control") },
                { id: "giveBack", menu: "visit", label: qsTr("Give It Back"), enabled: uses, reason: there ? qsTr("You don’t have the mouse") : notThere },
                { id: "sendFile", menu: "visit", label: qsTr("Send a File…"), enabled: there && !sending, reason: there ? qsTr("A file is on its way") : notThere },
                { id: "stopFile", menu: "visit", label: qsTr("Stop Sending"), enabled: there && sending, reason: qsTr("No file is on its way") },
                { id: "leave", menu: "visit", label: qsTr("Leave"), enabled: there, reason: notThere, words: qsTr("end stop disconnect hang up") },
                { id: "point", menu: "tools", label: qsTr("Point"), checked: points && Give.tool === "point", enabled: points && !Give.paused, reason: noPoint },
                { id: "draw", menu: "tools", label: qsTr("Draw"), checked: points && Give.tool === "draw", enabled: points && !Give.paused, reason: noPoint, words: qsTr("pen mark") },
                { id: "note", menu: "tools", label: qsTr("Write a Note"), checked: points && Give.tool === "note", enabled: points && !Give.paused, reason: noPoint },
                { separator: true, menu: "tools" },
                { id: "clearMarks", menu: "tools", label: qsTr("Clear My Marks"), enabled: points && Give.marks.length > 0, reason: qsTr("No marks") }
            ]
        }
        onTriggered: (id) => win.run(id)
    }
}
