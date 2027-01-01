import QtQuick
import Zirah.Ui

// The code didn't get anybody in, or the visit broke off: what happened, and
// what to do now.
SorryBody {
    id: page
    readonly property string who: Asked.friendName || qsTr("Your friend")
    readonly property var again: ({ d: FriendLook.icons.refresh, hue: FriendLook.teal, title: qsTr("Make a new code"), text: qsTr("It takes a moment, and the old one stays dead.") })
    readonly property var ring: ({ d: FriendLook.icons.phone, hue: FriendLook.blue, title: qsTr("Stay on the phone"), text: qsTr("Read it out, and wait until they’ve typed it.") })
    readonly property var here: ({ d: FriendLook.icons.home, hue: FriendLook.teal, title: qsTr("On the same network it still works"), text: qsTr("If your friend is in the house, just make a new code.") })
    readonly property var later: ({ d: FriendLook.icons.clock, hue: FriendLook.blue, title: qsTr("Or try again in a few minutes"), text: qsTr("It’s a public server, and it’s usually back soon.") })
    readonly property var p: ({
        wrong: { move: "surprised", sign: "cross", hue: FriendLook.red, title: qsTr("That wasn’t the code"),
                 text: qsTr("Someone tried to come in with a wrong code. It’s dead now, so nobody can go on guessing. Nobody saw your screen."),
                 rows: [{ d: again.d, hue: again.hue, title: qsTr("Was it your friend?"), text: qsTr("Make a new code and read it out slowly.") },
                        { d: FriendLook.icons.warn, hue: FriendLook.amber, title: qsTr("Was nobody you know typing just then?"), text: qsTr("Then don’t make a new one. Someone else was trying.") }] },
        guessing: { move: "surprised", sign: "cross", hue: FriendLook.red, title: qsTr("Someone keeps trying wrong codes"),
                    text: qsTr("Three codes in a row were tried with wrong pictures, so no new one is made by itself for now. Nobody saw your screen."),
                    rows: [{ d: FriendLook.icons.clock, hue: FriendLook.blue, title: qsTr("Try again later"), text: qsTr("In a few minutes, make a new code and read it out slowly.") },
                           { d: FriendLook.icons.warn, hue: FriendLook.amber, title: qsTr("Was nobody you know typing just then?"), text: qsTr("Then don’t make a new one. Someone else was trying.") }] },
        expired: { move: "watch", sign: "clock", hue: FriendLook.slate, title: qsTr("The ten minutes are over"),
                   text: qsTr("A code lives for ten minutes. Nobody came in with this one, and now it’s dead."), rows: [again, ring] },
        blocked: { move: "thinking", title: qsTr("The way between you is blocked"),
                   text: qsTr("One of the two networks doesn’t let two computers talk directly. It happens about one time in five, and it’s nobody’s fault. Nothing was shown.") },
        lost: { move: "sad", sign: "network", hue: FriendLook.amber, title: qsTr("The connection broke off"),
                text: qsTr("Your friend’s computer can’t be reached any more. Nobody sees your screen now."),
                rows: [again, { d: FriendLook.icons.network, hue: FriendLook.blue, title: qsTr("Is the internet there?"), text: qsTr("Look at the Wi-Fi sign in the top bar, and ask your friend to look too.") }] },
        refused: { move: "thinking", sign: "people", hue: FriendLook.slate, title: qsTr("The meeting point says no just now"),
                   text: qsTr("The public server that introduces two homes to each other doesn’t take us at the moment. Nothing of yours was sent."), rows: [here, later] },
        unreachable: { move: "thinking", sign: "people", hue: FriendLook.slate, title: qsTr("The meeting point can’t be reached"),
                       text: qsTr("It’s the public server that introduces two homes to each other. Either it’s away just now, or this computer has no internet."), rows: [here, later] },
        off: { move: "thinking", sign: "home", hue: FriendLook.slate, title: qsTr("Help between two homes is turned off"),
               text: qsTr("It’s turned off in Control Panel › Remote access. On the same network it works all the same."),
               rows: [here, { d: FriendLook.icons.network, hue: FriendLook.blue, title: qsTr("Is your friend somewhere else?"), text: qsTr("Then turn it on first, and make a code after that."), link: qsTr("Open Remote access"), act: () => Asked.openSharing() }] },
        rubbish: { move: "surprised", sign: "cross", hue: FriendLook.red, title: qsTr("The other side didn’t speak as it should"),
                   text: qsTr("What came from there made no sense, so Zirah stopped at once. Nobody sees your screen."),
                   rows: [{ d: again.d, hue: again.hue, title: qsTr("Was it your friend?"), text: qsTr("Ask them to update their computer, then make a new code.") },
                          { d: FriendLook.icons.warn, hue: FriendLook.amber, title: qsTr("If it happens again, leave it"), text: qsTr("Then something isn’t right at the other end.") }] },
        setup: { move: "sad", sign: "warn", hue: FriendLook.amber, title: qsTr("It couldn’t be set up"),
                 text: qsTr("Something on this computer didn’t start as it should. Nothing was shown to anyone."), rows: [again, restart] },
        crashed: { move: "sad", sign: "warn", hue: FriendLook.amber, title: qsTr("Something broke on this computer"),
                   text: qsTr("The part that speaks with your friend stopped by itself. The visit is over, and nobody sees your screen."), rows: [again, restart] }
    })
    readonly property var restart: ({ d: FriendLook.icons.restart, hue: FriendLook.blue, title: qsTr("If it goes wrong again"), text: qsTr("Restart the computer, then try once more.") })
    readonly property var now: p[Asked.why] ?? p.setup
    title: now.title; text: now.text; move: now.move
    sign: now.sign ? FriendLook.icons[now.sign] : ""
    signHue: now.hue ?? FriendLook.amber
    ways: Asked.why === "blocked"
    openNetwork: true
    onNetworkWanted: Asked.openNetwork()
    todo: qsTr("What to do now")
    rows: now.rows ?? []
    note: qsTr("Nobody can see anything.")
    // (no Enter for "New code" after a wrong try: that one is worth a thought)
    onEnterPressed: if (Asked.why !== "wrong" && Asked.why !== "guessing" && Asked.why !== "rubbish") Asked.newCode()
    buttons: [
        PushButton { text: qsTr("Close"); onClicked: Asked.close() },
        PushButton { primary: true; text: qsTr("New code"); property string command: "newCode"; onClicked: Asked.newCode() }
    ]
}
