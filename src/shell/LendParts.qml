import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// Lend it safely in the shell (lendshell.h), made once this person lends or
// borrows (MainParts.qml): the big cards (LendHost.qml), and on a lent desktop
// the Lent tag, its card under it, the warnings and a kept Partner's welcome.
Item {
    id: all
    required property Window host
    // The Lent card hangs under the tag, in the middle of the top bar
    function openCard() {
        const sw = all.host.screen ? all.host.screen.width : 1280
        Shell.setBarPlace("lent", { zone: "middle", x: sw / 2 - 20, w: 40, at: Date.now() })
        if (Shell.openPanel !== "lent") Shell.togglePanel("lent")
    }

    Connections { target: LendDesk; function onCardWanted() { all.openCard() } }

    LendHost { id: lendHost; screen: all.host.screen; x: all.host.x; y: all.host.y; transientParent: all.host; Component.onCompleted: Shell.prepareWindow(lendHost) }
    Lazy { when: Lend.borrower; sourceComponent: Component { LentTag { id: lentTag; onOpened: { if (Shell.openPanel === "lent") Shell.closePanels(); else all.openCard() }
        screen: all.host.screen; x: all.host.x; y: all.host.y; transientParent: all.host; Component.onCompleted: Shell.prepareWindow(lentTag) } } }
    Lazy { when: Lend.borrower && Lend.warning > 0; sourceComponent: Component { LentWarning { id: lentWarning
        screen: all.host.screen; x: all.host.x; y: all.host.y; transientParent: all.host; Component.onCompleted: Shell.prepareWindow(lentWarning) } } }
    Lazy { when: Lend.borrower && LendDesk.welcome.shown === true; sourceComponent: Component { LentWelcome { id: lentWelcome
        screen: all.host.screen; x: all.host.x; y: all.host.y; transientParent: all.host; Component.onCompleted: Shell.prepareWindow(lentWelcome) } } }
    Popup { id: lentPanel; name: "lent"; edge: "right"; margin: 6; screen: all.host.screen; x: all.host.x; y: all.host.y; transientParent: all.host; Component.onCompleted: Shell.prepareWindow(lentPanel)
        LentCard {} }
}
