import QtQuick
import Zirah.Ui

// The helper's side when it didn't work, or is over.
SorryBody {
    id: page
    readonly property string who: Give.name || qsTr("Your friend")
    readonly property var ask: ({ d: FriendLook.icons.phone, hue: FriendLook.blue, title: qsTr("Ask them for a new code"), text: qsTr("“New code” in their window makes one in a moment.") })
    readonly property var type: ({ d: FriendLook.icons.keys, hue: FriendLook.teal, title: qsTr("Then type that one here"), text: qsTr("A number and three pictures, in the order they say them.") })
    readonly property var home: ({ d: FriendLook.icons.home, hue: FriendLook.teal, title: qsTr("On the same network it still works"), text: qsTr("If you can go to them, bring your computer.") })
    readonly property var later: ({ d: FriendLook.icons.clock, hue: FriendLook.blue, title: qsTr("Or try again in a few minutes"), text: qsTr("It’s a public server, and it’s usually back soon.") })
    readonly property var restart: ({ d: FriendLook.icons.restart, hue: FriendLook.blue, title: qsTr("If it goes wrong again"), text: qsTr("Restart the computer, then try once more.") })
    readonly property var p: ({
        nobody: { move: "thinking", sign: "clock", hue: FriendLook.slate, title: qsTr("Nobody has that code"),
                  text: qsTr("There’s no such code on this network or at the meeting point. Perhaps the ten minutes are over, or a word was heard wrongly."),
                  rows: [{ d: FriendLook.icons.keys, hue: FriendLook.teal, title: qsTr("Go through it once more"), text: qsTr("The number first, then the three pictures.") }, ask] },
        used: { move: "thinking", sign: "cross", hue: FriendLook.slate, title: qsTr("That code has been used"),
                text: qsTr("A code lets one person in, once. Somebody already used this one, or it’s dead."), rows: [ask, type] },
        wrong: { move: "sad", sign: "cross", hue: FriendLook.amber, title: qsTr("The pictures didn’t fit"),
                 text: qsTr("One wrong try and a code is dead, so that nobody can guess. This one is dead now too."), rows: [ask, type] },
        blocked: { move: "thinking", title: qsTr("The way between you is blocked"),
                   text: qsTr("One of the two networks doesn’t let two computers talk directly. It happens about one time in five, and it’s nobody’s fault.") },
        lost: { move: "sad", sign: "network", hue: FriendLook.amber, title: qsTr("The connection broke off"),
                text: Give.name ? qsTr("%1’s computer can’t be reached any more.").arg(Give.name) : qsTr("Your friend’s computer can’t be reached any more."),
                rows: [{ d: FriendLook.icons.network, hue: FriendLook.teal, title: qsTr("Is the internet there?"), text: qsTr("Look at the Wi-Fi sign in the top bar, and ask them to look too.") }, ask] },
        bye: { move: "happy", sign: "check", hue: FriendLook.green, title: qsTr("%1 ended the visit").arg(page.who),
               text: qsTr("You don’t see their screen any more, and the code is dead."), rows: [{ d: ask.d, hue: ask.hue, title: qsTr("Is something still open?"), text: qsTr("They can make a new code at any time.") }] },
        "sent-away": { move: "calm", sign: "home", hue: FriendLook.slate, title: qsTr("%1 said no this time").arg(page.who),
                       text: qsTr("You saw nothing of their screen, and the code is dead."), rows: [{ d: ask.d, hue: ask.hue, title: qsTr("Ring them"), text: qsTr("Perhaps they didn’t recognise your name. They can make a new code.") }] },
        left: { move: "happy", sign: "check", hue: FriendLook.green, title: qsTr("You’ve left"),
                text: Give.name ? qsTr("You don’t see %1’s screen any more, and the code is dead.").arg(Give.name) : qsTr("You don’t see their screen any more, and the code is dead."),
                rows: [{ d: ask.d, hue: ask.hue, title: qsTr("Is something still open?"), text: qsTr("They can make a new code at any time.") }] },
        refused: { move: "thinking", sign: "people", hue: FriendLook.slate, title: qsTr("The meeting point says no just now"),
                   text: qsTr("The public server that introduces two homes to each other doesn’t take us at the moment, and nobody on this network has that code."), rows: [home, later] },
        unreachable: { move: "thinking", sign: "people", hue: FriendLook.slate, title: qsTr("The meeting point can’t be reached"),
                       text: qsTr("It’s the public server that introduces two homes to each other. Either it’s away just now, or this computer has no internet. Nobody on this network has that code."), rows: [home, later] },
        off: { move: "thinking", sign: "home", hue: FriendLook.slate, title: qsTr("Help between two homes is turned off"),
               text: qsTr("It’s turned off on this computer, and nobody on this network has that code."),
               rows: [{ d: FriendLook.icons.network, hue: FriendLook.teal, title: qsTr("Turn it on"), text: qsTr("In Control Panel › Remote access. Then try the code again.") },
                      { d: FriendLook.icons.home, hue: FriendLook.blue, title: qsTr("Or go to your friend"), text: qsTr("On the same network it works without it.") }] },
        rubbish: { move: "surprised", sign: "cross", hue: FriendLook.red, title: qsTr("The other side didn’t speak as it should"),
                   text: qsTr("What came from there made no sense, so Zirah stopped at once."),
                   rows: [{ d: ask.d, hue: ask.hue, title: qsTr("Ask them to update their computer"), text: qsTr("Then try once more with a new code.") },
                          { d: FriendLook.icons.warn, hue: FriendLook.amber, title: qsTr("If it happens again, leave it"), text: qsTr("Then something isn’t right at the other end.") }] },
        setup: { move: "sad", sign: "warn", hue: FriendLook.amber, title: qsTr("It couldn’t be set up"),
                 text: qsTr("Something on this computer didn’t start as it should."), rows: [ask, restart] },
        crashed: { move: "sad", sign: "warn", hue: FriendLook.amber, title: qsTr("Something broke on this computer"),
                   text: qsTr("The part that speaks with your friend stopped by itself. The visit is over."), rows: [ask, restart] }
    })
    readonly property var now: p[Give.why] ?? p.setup
    turned: true
    title: now.title; text: now.text; move: now.move
    sign: now.sign ? FriendLook.icons[now.sign] : ""
    signHue: now.hue ?? FriendLook.amber
    ways: Give.why === "blocked"
    todo: rows.length > 1 ? qsTr("What to do now") : ""
    rows: now.rows ?? []
    onEnterPressed: Give.tryAgain()
    buttons: [
        PushButton { text: qsTr("Close"); onClicked: Give.close() },
        PushButton { primary: true; text: qsTr("Try another code"); property string command: "tryAgain"; onClicked: Give.tryAgain() }
    ]
}
