import QtQuick
import QtQuick.Window
import Zirah.Shell

// What's on the main screen while a friend is there (friendhelp.h; board
// HelpGet, steps Sam points and Sam asks): the frame round the screen, the bar
// with Stop, what the friend points at, and what they ask. None of it is in
// the picture the friend gets, and their mouse can't reach it: the compositor
// knows these windows by their name ("zirah-capture-hidden…", src/capture).
Item {
    id: all
    required property Window host
    Connections { target: PrintJobs; function onCardsChanged() { FriendHelp.prints(PrintJobs.cards) } }
    Repeater {
        model: 4
        delegate: Item {
            id: side
            required property int index
            FriendEdge { id: edge; side: side.index; screen: all.host.screen; x: all.host.x; y: all.host.y; transientParent: all.host; Component.onCompleted: Shell.prepareWindow(edge) }
        }
    }
    FriendMarks { id: marks; screen: all.host.screen; x: all.host.x; y: all.host.y; transientParent: all.host; Component.onCompleted: Shell.prepareWindow(marks) }
    FriendBar { id: bar; screen: all.host.screen; x: all.host.x; y: all.host.y; transientParent: all.host; Component.onCompleted: Shell.prepareWindow(bar) }
    FriendAsk { id: ask; screen: all.host.screen; x: all.host.x; y: all.host.y; transientParent: all.host; Component.onCompleted: Shell.prepareWindow(ask) }
}
