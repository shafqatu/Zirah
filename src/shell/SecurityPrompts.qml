import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// The security questions (Security, src/shell/security.cpp), the helper's
// warnings (WarningCard.qml) and notifications' banners, top right below the bar. Questions: an app going online, an app that changed since it was allowed, an
// app that wants to accept connections, a USB device plugged in. Designed on
// the canvas boards "Security" and "Network Monitor".
//
// The surface never takes the keyboard, so typing in a window can't answer a
// question by accident: answers are clicks. Like the other surfaces it is on
// the screen only while it has a card (Presence.qml); only the cards take
// pointer input.
//
// An app going online can be explained by the built-in assistant
// (SecurityExplain.qml, canvas board AIDesktop "Explain this request"), when
// it's on and allowed to: the explanation streams into the card, and the
// question's timer stops while the person reads.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: 484
    height: Screen.height
    // The questions' and banners' own width; the helper's warnings are wider (WarningCard.qml)
    readonly property int narrow: 432
    readonly property var t: Theme.t
    readonly property var list: Security.questions
    // Notifications' banners show under the questions (Notifications, notifications.h)
    // (not while the clock's panel is open: they're listed there)
    readonly property var banners: Shell.openPanel === "clock" ? [] : Notifications.banners
    // Nearby Share's cards: files waiting for an answer, what's coming in, a message (NearbyCard.qml)
    readonly property var nearbyCards: Nearby.cards
    // Printing: the pages on their way to the printer, with Stop (PrintCard.qml)
    readonly property var printCards: PrintJobs.cards
    // Zirah Phone's cards (PhoneCard.qml): Do Not Disturb holds texts and other apps'
    // notifications back (they stay in Phone); calls, pairing and what you did on the phone come through
    readonly property var phoneCards: PhoneLink.cards.filter(c => !(Notifications.quiet && (c.kind === "text" || c.kind === "note" || c.kind === "missed")))
    // The earbuds' cards (EarbudCard.qml): a low battery waits while a microphone is in use or Do Not Disturb is on
    readonly property var earbudCards: EarbudCards.cards.filter(c => !(c.kind === "low" && (Notifications.quiet || (Shell.privacy || {}).mic === true)))
    // The camera's questions and Wi-Fi codes from Zirah Camera (CameraCard.qml, cameraguard.h)
    readonly property var cameraCards: CameraGuard.cards
    // A sign-in sent into the Linux box that asked for it (BoxLinkCard.qml, signins.h)
    readonly property var boxLinkCards: SignIns.cards.filter(c => c.kind === "sent")
    // The helper's warning (Warnings, warnings.h): one at a time. While the clock's
    // panel is open it's listed there, except the battery's last ones; while he shows
    // someone around (Guide.busy) the others wait too
    readonly property var warning: (Shell.openPanel === "clock" || Guide.busy) && Warnings.current.urgent !== true ? ({}) : Warnings.current
    readonly property bool hasWarning: (warning.id || "") !== ""
    // An app that keeps closing since an update: back to the day before? (DiaryOffer.qml)
    readonly property bool hasOffer: (Diary.offer.key || "") !== "" && Shell.openPanel !== "clock" && !Guide.busy
    onHasOfferChanged: { Qt.callLater(updateInput); repaint.kick() }
    // Monday's card (src/report): one professor at a time, and not over a film
    WeeklyTurn { id: weekly; held: win.hasWarning || Shell.openPanel === "clock" || Shell.openPanel === "professor" || Guide.busy || Notifications.quiet; hovered: weeklyCard.hovered }
    readonly property bool hasWeekly: weekly.week !== "" && !weekly.held
    onHasWeeklyChanged: { Qt.callLater(updateInput); repaint.kick() }
    function showWeekly() { weekly.look() }     // (pictures)
    readonly property bool square: t.popRadius === 0

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorRight | Layer.AnchorBottom,
                    -1, Layer.KeyboardNone, "zirah-security")
        updateInput()
        presence.ready = true
    }
    // A choice made on a banner, with Undo (NotifyUndoCard.qml; in the clock's panel while it's open)
    readonly property bool hasUndo: (Notifications.lastChange.key || "") !== "" && Shell.openPanel !== "clock"
    onHasUndoChanged: { Qt.callLater(updateInput); repaint.kick() }
    // The banner whose "⋯" menu is open (NotifyMenu.qml), by its id
    property int menuFor: 0
    // (pictures of the shell: the first banner's menu open; main.cpp)
    function pictureMenu() { if (banners.length > 0) menuFor = banners[0].id }
    readonly property bool hasCards: list.length > 0 || banners.length > 0 || nearbyCards.length > 0 || printCards.length > 0 || phoneCards.length > 0 || earbudCards.length > 0 || cameraCards.length > 0 || boxLinkCards.length > 0 || hasWarning || hasWeekly || hasOffer || hasUndo
    Presence { id: presence; window: win; shown: win.hasCards }
    function updateInput() {
        if (!hasCards) Layer.setInputRect(win, 0, 0, 1, 1)
        else {
            const side = hasWarning || hasWeekly ? 0 : cards.width - narrow
            Layer.setInputRect(win, Math.round(cards.x + side), Math.round(cards.y), Math.ceil(cards.width - side), Math.ceil(cards.height))
        }
    }
    onListChanged: {
        Qt.callLater(updateInput); repaint.kick()
        // An explained question that was answered (or timed out) takes its explanation along
        if (SecurityExplain.questionId !== "" && !list.some(q => q.id === SecurityExplain.questionId)) SecurityExplain.forget()
    }
    onBannersChanged: {
        Qt.callLater(updateInput); repaint.kick()
        // (a banner that went takes its "⋯" menu along)
        if (menuFor !== 0 && !banners.some(b => b.id === menuFor)) menuFor = 0
    }
    onNearbyCardsChanged: { Qt.callLater(updateInput); repaint.kick() }
    onPrintCardsChanged: { Qt.callLater(updateInput); repaint.kick() }
    onPhoneCardsChanged: { Qt.callLater(updateInput); repaint.kick() }
    onEarbudCardsChanged: { Qt.callLater(updateInput); repaint.kick() }
    onCameraCardsChanged: { Qt.callLater(updateInput); repaint.kick() }
    onBoxLinkCardsChanged: { Qt.callLater(updateInput); repaint.kick() }
    onHasWarningChanged: { Qt.callLater(updateInput); repaint.kick() }

    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    // The clock the countdowns read
    property real now: Date.now() / 1000
    Timer { interval: 1000; repeat: true; running: win.list.length > 0; onTriggered: win.now = Date.now() / 1000 }

    // Pictures (zirah-shell's ZIRAH_SHELL_PICTURE_EXPLAIN)
    function explainQuestion(id) { for (const q of list) if (q.id === id) SecurityExplain.explain(q) }
    function site(q) { return q.host || q.ip || "" }
    // An app asking to accept connections while the computer has no default
    // route (securityd's network "none")
    function noRoute(q) { return q.kind === "in" && (q.network || {}).id === "none" }
    function appName(q) {
        if (once(q)) return q.app.name.replace(/, just this once$/, "")   // (its line below says so)
        return q.app ? q.app.name : (q.name || "")
    }
    // Opened just this once: its answers go when its locker does
    function once(q) { return !!q.app && q.app.kind === "once" }
    function dateWords(secs) {
        if (!secs) return ""
        const d = new Date(secs * 1000), today = new Date()
        if (d.toDateString() === today.toDateString()) return qsTr("today at %1").arg(Say.date(d, "hh:mm"))
        return Say.date(d, "d MMM")
    }
    function sizeWords(b) {
        if (!b) return ""
        return b >= 1048576 ? Math.round(b / 1048576) + " MB" : Math.max(1, Math.round(b / 1024)) + " KB"
    }
    function title(q) {
        if (q.source === "give") return qsTr("Give “%1” to %2?").arg(q.name || qsTr("this USB device")).arg(q.box ? "“" + q.box + "”" : qsTr("a virtual machine"))
        if (q.source === "screen") return q.can === "see" ? qsTr("Someone wants to see your screen") : qsTr("Someone wants to use your screen")
        // Zirah Remote's pairing (src/shell/remotedesktop.h): the six numbers, then the question
        if (q.source === "pair-code") return qsTr("Pair an app with Zirah Remote")
        if (q.source === "pair") return qsTr("Pair “%1” with this computer?").arg(q.name || qsTr("an app"))
        if (q.source === "usb") {
            // (lent: the borrower's words, the board LendDesktop)
            if (Lend.borrower && q.kind === "storage") return qsTr("A USB stick was plugged in")
            if (q.whileAway) return qsTr("Plugged in while you were away")
            if (q.whileLocked) return qsTr("Plugged in while the screen was locked")
            if (q.kind === "keyboard") return qsTr("A keyboard was plugged in")
            if (q.kind === "pad") return qsTr("A game controller was plugged in")
            if (q.kind === "network") return qsTr("A network adapter was plugged in")
            return qsTr("A USB device was plugged in")
        }
        if (q.kind === "changed") return qsTr("%1 changed since you allowed it").arg(appName(q))
        if (q.kind === "in") return qsTr("%1 wants to accept connections").arg(appName(q))
        if (q.app && q.app.kind === "program") return qsTr("A program wants to go online")
        return qsTr("%1 wants to go online").arg(appName(q))
    }
    function sub(q) {
        // Who asked isn't shown: nothing the helper can see of it is beyond faking
        if (q.source === "give") return q.sensitive ? qsTr("Your password comes next: in the box it could type or sign in as you")
                                                    : qsTr("Say Give only if you just asked for this in Lockers")
        if (q.source === "screen") return qsTr("Remote desktop · from %1").arg(q.address)
        if (q.source === "pair-code") return qsTr("Type these numbers in the Zirah Remote app")
        if (q.source === "pair") return qsTr("Zirah Remote · from %1").arg(q.address)
        if (q.source === "usb") {
            if (Lend.borrower && q.kind === "storage" && q.name) return qsTr("“%1”, a storage stick").arg(q.name)
            // (the only keyboard: let in so the password could be typed, onlykeyboard.h)
            if (q.typing) return qsTr("It was let in so you could type: it was the only keyboard")
            if (q.whileLocked) return q.whileAway ? qsTr("It was kept blocked while you were away")
                                                  : qsTr("It was kept blocked while the screen was locked")
            if (q.kind === "keyboard") return qsTr("It can’t type anything until you allow it")
            if (q.kind === "pad") return qsTr("It can’t be used until you allow it")
            if (q.kind === "network") return qsTr("It can’t carry any traffic until you allow it")
            return qsTr("It stays blocked until you allow it")
        }
        if (q.kind === "changed") return qsTr("It stays offline until you answer")
        if (q.kind === "in") return qsTr("So other devices on this network can reach it")
        if (q.app.kind === "program")
            return q.app.from ? qsTr("Started from %1 · it has no window of its own").arg(q.app.from) : qsTr("It runs in the background, with no window of its own")
        if (Security.status.level === "strict" && q.app.origin === "Came with Zirah") return qsTr("Came with Zirah · at Strict every app asks first")
        return q.app.origin || qsTr("Going online for the first time")
    }
    function lines(q) {
        if (q.source === "pair-code") return [
            { k: qsTr("Then"), v: q.may === "see" ? qsTr("The app may see your screen after signing in with this account’s password.")
                                                  : qsTr("The app may see and use your screen after signing in with this account’s password.") }
        ]
        if (q.source === "pair") return [
            { k: qsTr("App"), v: (q.name || qsTr("An app")) + (q.system ? " · " + q.system : "") },
            { k: qsTr("Words"), v: (q.words || []).join(" · ") },
            { k: qsTr("Check"), v: qsTr("Pair only if the app shows these same four words.") }
        ]
        // Lockers giving a USB device to a virtual machine (src/lockers/vmusb.cpp)
        if (q.source === "give") return [
            { k: qsTr("Device"), v: (q.name || qsTr("A device that doesn’t give its name")) + (q.maker ? " · " + q.maker : "") },
            { k: qsTr("Meanwhile"), v: q.sensitive ? qsTr("A keyboard, mouse, security key or card reader in a virtual machine can type or sign in as you there, and this computer can’t use it until it’s back. If it’s your only keyboard or mouse, you may not get it back until the machine stops.")
                                                   : qsTr("This computer can’t use it until the box gives it back or it’s unplugged.") }
        ]
        // (the password was right: remote desktop asks only then, src/shell/remotedesktop.h)
        if (q.source === "screen") return [
            { k: qsTr("From"), v: qsTr("%1, on %2").arg((q.client ? q.client + " · " : "") + q.address).arg(q.network || qsTr("this network")) },
            { k: qsTr("Signed in"), v: qsTr("With this account’s password. Say no if it isn’t someone you expect.") }
        ]
        if (q.source === "usb") {
            const out = [{ k: qsTr("Device"), v: q.name || qsTr("A device that doesn’t give its name") }]
            // Lent: this lending only, never remembered, and the owner sees it afterwards
            if (Lend.borrower) out.push({ k: qsTr("While lent"), v: qsTr("Let it in while it’s lent? Zirah asks again next time, and %1 sees it in the note.").arg(Lend.ownerFirst) })
            else if (q.typing) out.push({ k: qsTr("If unsure"), v: qsTr("If you didn’t plug it in, choose Block and unplug it. Until you answer, it can type as if it were you.") })
            else if (q.whileLocked) out.push({ k: qsTr("If unsure"), v: qsTr("If you didn’t plug it in, choose Block and unplug it. Nothing on it was opened.") })
            else if (q.kind === "keyboard") out.push({ k: qsTr("Why ask"), v: qsTr("A keyboard can type commands as if it were you. Allow it only if you just plugged it in yourself.") })
            else if (q.kind === "pad") out.push({ k: qsTr("Why ask"), v: qsTr("A device that calls itself a controller can also type as a keyboard does. Allow it only if you just plugged in your controller yourself.") })
            else if (q.kind === "network") out.push({ k: qsTr("Why ask"), v: qsTr("A network adapter can reroute this computer’s traffic. Allow it only if you just plugged it in yourself.") })
            else if (q.kind === "unknown") out.push({ k: qsTr("Why ask"), v: qsTr("It doesn’t say what kind of device it is. Some network adapters and other risky devices work this way.") })
            else out.push({ k: qsTr("Why ask"), v: Security.status.level === "strict" ? qsTr("At the Strict level every new device asks first.") : qsTr("While you’re travelling every new device asks first.") })
            return out
        }
        if (q.kind === "changed") {
            const ch = q.changed || {}
            const was = sizeWords(ch.oldSize), now = sizeWords(ch.newSize)
            return [
                { k: qsTr("Changed"), v: (q.app && q.app.script ? qsTr("The script was edited %1") : qsTr("Its file was replaced %1")).arg(dateWords(ch.when)) + (was && now ? " (" + was + ", " + qsTr("now") + " " + now + ")" : "") },
                { k: qsTr("You said"), v: (ch.scope === "site" && ch.host ? qsTr("Always, for %1 only").arg(ch.host) : qsTr("Always, any site")) + (ch.since ? ", " + qsTr("on %1").arg(dateWords(ch.since)) : "") },
                { k: qsTr("If unsure"), v: q.app && q.app.script ? qsTr("Did you just edit it? If not, keep it offline and look at what changed in it.")
                                                                 : qsTr("Did you just update %1? If not, keep it offline and look in Applications.").arg(appName(q)) }
            ]
        }
        if (q.kind === "in") {
            const net = !q.network || q.network.name === "this Wi-Fi network" ? qsTr("this network")
                      : q.network.name === "this wired network" ? qsTr("the wired network") : q.network.name
            // No default route: securityd knows a network by its router and
            // has none to go by, so "this network" is every time the computer
            // has no way to the internet, on whatever it's joined then (a
            // Wi-Fi without internet, a hotspot it makes, a cable), and the
            // way in opens to every device there (31 Dec 2026)
            const ins = [
                { k: qsTr("From"), v: noRoute(q) ? qsTr("Any device on the networks this computer is on now. It has no way to the internet, so Zirah can’t tell one network from another.")
                                                 : qsTr("Devices on %1, the network you’re on now").arg(net) },
                { k: qsTr("Opens"), v: qsTr("One way in for %1 only (port %2). Everything else stays blocked.").arg(appName(q)).arg(q.port) }
            ]
            // Containers' ports are held by Podman's helper: say whose it is
            if (q.app && q.app.kind === "container") ins.unshift({ k: qsTr("What"), v: q.app.origin })
            return ins
        }
        const out = []
        if (q.app.kind === "program") out.push({ k: qsTr("Program"), v: q.app.name + (q.app.file ? " · " + q.app.file : "") })
        out.push({ k: qsTr("To"), v: site(q) + " · " + q.what })
        return out
    }

    Item {
        anchors.fill: parent
        opacity: win.width > 1 && win.height > 1 ? 1 : 0   // see Popup.qml
        Column {
            id: cards
            x: 8
            y: Shell.barHeight + 10
            width: win.width - 24
            spacing: 10
            onHeightChanged: win.updateInput()
            onYChanged: win.updateInput()

            Repeater {
                model: win.list.slice(0, 3)
                delegate: Rectangle {
                    id: card
                    required property var modelData
                    readonly property var q: modelData
                    readonly property bool usb: q.source === "usb"
                    readonly property bool give: q.source === "give"
                    readonly property bool screen: q.source === "screen"
                    readonly property bool pairCode: q.source === "pair-code"
                    readonly property bool pair: q.source === "pair"
                    property string can: q.can === "see" ? "see" : "use"
                    readonly property bool changed: q.kind === "changed"
                    readonly property bool incoming: q.kind === "in"
                    // The person's choices, before Allow or Block
                    property string scope: "site"
                    property string duration: win.once(q) ? "quit" : "always"
                    property string network: "this"
                    // (lent: never remembered, Lend it safely)
                    readonly property bool lent: usb && Lend.borrower
                    property bool remember: !lent
                    // Never more than it was given: the computer's clock can be set right meanwhile
                    readonly property int secondsGiven: card.screen || card.pair ? 30 : card.pairCode ? (q.seconds || 300) : card.give ? (q.seconds || 60) : 24
                    readonly property real secondsLeft: q.deadline ? Math.min(secondsGiven, Math.max(0, q.deadline - win.now)) : -1
                    // Explain this request: app-going-online questions only
                    readonly property bool goingOnline: !usb && !give && !screen && !pairCode && !pair && !changed && !incoming
                    readonly property bool explaining: SecurityExplain.questionId !== "" && SecurityExplain.questionId === q.id
                    readonly property bool held: q.held === true

                    x: cards.width - win.narrow
                    width: win.narrow
                    height: body.implicitHeight + 36
                    radius: win.t.popRadius
                    color: win.t.popSolid
                    border.width: 1
                    border.color: win.t.popBorder
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: win.title(q)

                    Column {
                        id: body
                        x: 18; y: 18
                        width: parent.width - 36
                        spacing: 12

                        Row {
                            spacing: 12
                            width: parent.width
                            Rectangle {
                                width: 46; height: 46
                                radius: win.square ? 0 : 11
                                readonly property bool hasApp: !card.usb && !card.give && !card.screen && !card.pairCode && !card.pair && card.q.app && (card.q.app.kind === "app" || card.q.app.kind === "container" || card.q.app.kind === "flatpak" || card.q.app.kind === "once")
                                color: hasApp ? "transparent" : Qt.alpha(win.t.text, 0.07)
                                border.width: win.square && !hasApp ? 1 : 0
                                border.color: win.t.popBorder
                                // The app's own icon, illustrated for the theme when it's one of Zirah's
                                AppTile {
                                    id: appIcon
                                    anchors.fill: parent
                                    visible: parent.hasApp
                                    size: 46
                                    // Containers show Lockers' icon; what's open just this once the hourglass; store apps (flatpak:ID) their own
                                    appId: parent.hasApp ? (card.q.app.kind === "container" ? "org.zirah.Lockers" : card.q.app.kind === "once" ? "org.zirah.Once" : card.q.app.key.replace(/^(app|flatpak):/, "")) : ""
                                    icon: parent.hasApp ? (card.q.app.icon || "") : ""
                                }
                                PathIcon {
                                    anchors.centerIn: parent
                                    visible: !parent.hasApp
                                    size: 26
                                    color: win.t.text
                                    path: card.screen ? "M3 4h18v12H3z M8 20h8 M12 16v4"
                                        : card.pairCode || card.pair ? "M2 5h12v9H2z M5 18h6 M8 14v4 M16 8h6v12h-6z M18.5 17h1"
                                        : card.usb || card.give ? (card.q.kind === "keyboard" ? "M3 7h18v10H3z M6.5 10.5h.01 M9.5 10.5h.01 M12.5 10.5h.01 M15.5 10.5h.01 M18 10.5h.01 M7.5 14h9"
                                                      : card.q.kind === "pad" ? "M7 8h10a4.5 4.5 0 0 1 4.4 5.4l-.6 3a2.4 2.4 0 0 1-4.2 1L15 15.5H9l-1.6 1.9a2.4 2.4 0 0 1-4.2-1l-.6-3A4.5 4.5 0 0 1 7 8z M7.5 10.5v3 M6 12h3 M15.5 11h.01 M17.5 13h.01"
                                                      : card.q.kind === "network" ? "M5 3h14v12H5z M9 19h6 M12 15v4 M8 7h8 M8 11h5"
                                                      : "M9 3h6v5H9z M7 8h10v9a4 4 0 0 1-4 4h-2a4 4 0 0 1-4-4z M11 5v1 M13 5v1")
                                          : card.q.app && card.q.app.kind === "program" ? "M4 5h16v14H4z M7.5 9.5l3 2.5-3 2.5 M12.5 15h4"
                                          : "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.7 3.8 5.7 3.8 9s-1.3 6.3-3.8 9 M12 3c-2.5 2.7-3.8 5.7-3.8 9s1.3 6.3 3.8 9"
                                }
                            }
                            Column {
                                width: parent.width - 58 - (heldChip.visible ? heldChip.width + 12 : 0)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 2
                                Text { width: parent.width; text: win.title(card.q); color: win.t.text; wrapMode: Text.Wrap
                                       font.family: win.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                                Text { width: parent.width; text: win.sub(card.q); color: win.t.muted; wrapMode: Text.Wrap
                                       font.family: win.t.font; font.pixelSize: Theme.fs(12) }
                            }
                            // The service held the timer while the person reads the explanation
                            Rectangle {
                                id: heldChip
                                visible: card.held
                                anchors.verticalCenter: parent.verticalCenter
                                width: heldRow.implicitWidth + 16; height: 22
                                radius: win.square ? 0 : 11
                                color: Qt.alpha(win.t.text, win.t.style === "mono" ? 0 : 0.07)
                                border.width: win.t.style === "mono" ? 1 : 0; border.color: win.t.text
                                Row {
                                    id: heldRow
                                    anchors.centerIn: parent
                                    spacing: 5
                                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.6; color: win.t.muted; path: "M8 5v14 M16 5v14" }
                                    Text { text: qsTr("Timer stopped"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                                }
                            }
                        }

                        // Label and value, side by side
                        Repeater {
                            model: win.lines(card.q)
                            delegate: Row {
                                required property var modelData
                                width: body.width
                                spacing: 10
                                Text { width: 70; text: modelData.k; color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5) }
                                Text { width: parent.width - 80; text: modelData.v; color: win.t.text; wrapMode: Text.Wrap; lineHeight: 1.1
                                       font.family: win.t.font; font.pixelSize: Theme.fs(12.5) }
                            }
                        }

                        // Explain this request: the professor's guess at what it is (the AI on this computer)
                        Item {
                            visible: card.goingOnline && !card.explaining && SecurityExplain.available
                            width: parent.width; height: 22
                            Row {
                                id: explainLink
                                x: 80
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 6
                                Image { anchors.verticalCenter: parent.verticalCenter; width: 18; height: 18; source: "file:///usr/share/zirah/professor/face-" + (AiLook.mono ? "pen" : "ink") + ".webp"; sourceSize: Qt.size(18 * Screen.devicePixelRatio, 18 * Screen.devicePixelRatio); smooth: true; mipmap: true }
                                Text { text: qsTr("Ask the professor what this is"); color: AiLook.ink; font.family: win.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                                       font.underline: explainMouse.containsMouse }
                            }
                            MouseArea {
                                id: explainMouse
                                x: explainLink.x - 4; width: explainLink.width + 8; height: parent.height
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                Accessible.role: Accessible.Link
                                Accessible.name: qsTr("Ask the professor what this is")
                                onClicked: SecurityExplain.explain(card.q)
                            }
                        }
                        Rectangle {
                            visible: card.explaining
                            width: parent.width
                            height: exCol.implicitHeight + 22
                            radius: win.square ? 0 : 8
                            color: AiLook.soft
                            border.width: 1
                            border.color: AiLook.line
                            readonly property var parts: SecurityExplain.parts(SecurityExplain.text)
                            Column {
                                id: exCol
                                x: 12; y: 11
                                width: parent.width - 24
                                spacing: 8
                                Row {
                                    spacing: 7
                                    Image { anchors.verticalCenter: parent.verticalCenter; width: 18; height: 18; source: "file:///usr/share/zirah/professor/face-" + (AiLook.mono ? "pen" : "ink") + ".webp"; sourceSize: Qt.size(18 * Screen.devicePixelRatio, 18 * Screen.devicePixelRatio); smooth: true; mipmap: true }
                                    Text { text: qsTr("What the professor thinks it is"); color: AiLook.ink; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                                }
                                Text {
                                    visible: text !== ""
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    textFormat: Text.StyledText
                                    text: SecurityExplain.error !== "" ? SecurityExplain.error
                                        : SecurityExplain.text === "" ? qsTr("Thinking…") : parent.parent.parts.what
                                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.12
                                }
                                Text {
                                    visible: text !== "" && SecurityExplain.error === ""
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    textFormat: Text.StyledText
                                    text: parent.parent.parts.choices
                                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.12
                                }
                                Rectangle { width: parent.width; height: 1; color: AiLook.line; opacity: 0.6 }
                                Row {
                                    width: parent.width
                                    spacing: 7
                                    PathIcon { y: 1; size: 13; lineWidth: 2; color: win.t.muted; path: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v5 M12 7.5h.01" }
                                    Text {
                                        width: parent.width - 20
                                        wrapMode: Text.Wrap
                                        text: qsTr("A guess from what Zirah gave it: the app’s name, where it came from, the address and the port. It can’t look anything up.")
                                              + (SecurityExplain.done && SecurityExplain.modelName !== "" ? " " + SecurityExplain.modelName + " · " + (SecurityExplain.ms / 1000).toFixed(1) + " s" : "")
                                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11)
                                    }
                                }
                            }
                        }

                        // The six numbers (pairing): big, in two threes, as the app asks for them
                        Text {
                            visible: card.pairCode
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: (card.q.code || "").slice(0, 3) + " " + (card.q.code || "").slice(3)
                            color: win.t.text
                            font.family: win.t.font; font.pixelSize: Theme.fs(34); font.weight: Font.DemiBold; font.letterSpacing: 4
                            Accessible.name: (card.q.code || "").split("").join(" ")
                        }
                        // Where and for how long (going online)
                        // What they may do (remote desktop)
                        Row {
                            visible: card.screen
                            width: parent.width
                            spacing: 10
                            Text { width: 70; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Let them"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5) }
                            Segmented {
                                itemHeight: 26; fontSize: 12
                                options: [{ label: qsTr("See and use the screen"), value: "use" }, { label: qsTr("Only see it"), value: "see" }]
                                current: card.can
                                onPicked: (v) => card.can = v
                            }
                        }
                        Row {
                            visible: card.goingOnline
                            width: parent.width
                            spacing: 10
                            Text { width: 70; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Allow"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5) }
                            Segmented {
                                itemHeight: 26; fontSize: 12
                                options: [{ label: qsTr("Only %1").arg(win.site(card.q).length > 26 ? "…" + win.site(card.q).slice(-24) : win.site(card.q)), value: "site" },
                                          { label: qsTr("Any site"), value: "any" }]
                                current: card.scope
                                onPicked: (v) => card.scope = v
                            }
                        }
                        Row {
                            visible: card.goingOnline
                            width: parent.width
                            spacing: 10
                            Text { width: 70; anchors.verticalCenter: parent.verticalCenter; text: qsTr("For"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5) }
                            Segmented {
                                itemHeight: 26; fontSize: 12
                                options: [{ label: qsTr("This time"), value: "once" },
                                          { label: card.q.app && card.q.app.kind === "container" ? qsTr("Until %1 stops").arg(win.appName(card.q))
                                                 : card.q.app && card.q.app.kind !== "program" && !win.once(card.q) ? qsTr("Until %1 quits").arg(win.appName(card.q)) : qsTr("Until it quits"), value: "quit" },
                                          { label: qsTr("Always"), value: "always" }].slice(0, win.once(card.q) ? 2 : 3)
                                current: card.duration
                                onPicked: (v) => card.duration = v
                            }
                        }
                        // Which networks (accepting connections)
                        Row {
                            visible: card.incoming
                            width: parent.width
                            spacing: 10
                            Text { width: 70; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Where"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5) }
                            Segmented {
                                itemHeight: 26; fontSize: 12
                                options: [{ label: win.noRoute(card.q) ? qsTr("Only while there’s no internet") : qsTr("Only on this network"), value: "this" },
                                          { label: qsTr("On any network"), value: "any" }]
                                current: card.network
                                onPicked: (v) => card.network = v
                            }
                        }
                        // Remember the device, or only for now
                        Row {
                            visible: card.usb && !card.lent
                            width: parent.width
                            spacing: 10
                            Text { width: 70; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Answer"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5) }
                            Segmented {
                                itemHeight: 26; fontSize: 12
                                options: [{ label: qsTr("Remember this device"), value: true }, { label: qsTr("Until it’s unplugged"), value: false }]
                                current: card.remember
                                onPicked: (v) => card.remember = v
                            }
                        }

                        Row {
                            width: parent.width
                            spacing: 8
                            Column {
                                width: parent.width - blockButton.width - (allowButton.visible ? allowButton.width + 8 : 0) - 8
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 5
                                Text {
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    color: win.t.muted
                                    font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
                                    text: card.pairCode ? (card.secondsLeft >= 0 ? qsTr("Open for %1:%2").arg(Math.floor(card.secondsLeft / 60)).arg(("0" + Math.floor(card.secondsLeft % 60)).slice(-2)) : "")
                                        : card.screen || card.give || card.pair ? (card.secondsLeft >= 0 ? qsTr("No answer in %1 s means no").arg(Math.ceil(card.secondsLeft)) : "")
                                        : card.usb ? (card.q.typing ? qsTr("It works until you answer") : qsTr("It stays blocked until you answer"))
                                        : card.incoming ? qsTr("It stays closed until you answer")
                                        : card.held ? qsTr("Timer stopped: take your time")
                                        : card.secondsLeft >= 0 ? qsTr("No answer in %1 s: offline this time").arg(Math.ceil(card.secondsLeft)) : ""
                                }
                                Rectangle {
                                    visible: !card.usb && !card.incoming && card.secondsLeft >= 0 && !card.held
                                    width: parent.width; height: 3; radius: win.square ? 0 : 2
                                    color: Qt.alpha(win.t.text, 0.12)
                                    Rectangle { height: 3; radius: parent.radius; color: win.t.muted; width: parent.width * Math.min(1, card.secondsLeft / card.secondsGiven) }
                                }
                            }
                            PushButton {
                                id: blockButton
                                text: card.pairCode ? qsTr("Stop pairing") : card.pair ? qsTr("Don’t pair") : card.screen ? qsTr("Turn away") : card.give ? qsTr("Don’t give") : card.changed ? qsTr("Keep offline") : qsTr("Block")
                                onClicked: Security.answer(card.q.id, { verdict: "deny", scope: card.scope, duration: card.duration, network: card.network, remember: card.remember, can: card.can })
                            }
                            PushButton {
                                id: allowButton
                                primary: true
                                visible: !card.pairCode
                                // A long name ("python3 running backup.py") would squeeze the countdown
                                text: card.pair ? qsTr("Pair") : card.give ? qsTr("Give") : card.lent ? qsTr("Allow this time") : card.changed ? (win.appName(card.q).length <= 16 ? qsTr("Allow new %1").arg(win.appName(card.q)) : qsTr("Allow the new one")) : qsTr("Allow")
                                onClicked: Security.answer(card.q.id, { verdict: "allow", scope: card.scope, duration: card.duration, network: card.network, remember: card.remember, can: card.can })
                            }
                        }

                        // What exactly is asking (going online)
                        Rectangle { visible: details.visible; width: parent.width; height: 1; color: win.t.divider !== undefined ? win.t.divider : Qt.alpha(win.t.text, 0.12) }
                        Text {
                            id: details
                            visible: !card.usb && !card.give && !card.incoming && !card.changed && !card.pairCode
                            width: parent.width
                            wrapMode: Text.Wrap
                            color: win.t.muted
                            font.family: win.t.font; font.pixelSize: Theme.fs(11)
                            text: card.pair ? qsTr("The four words come from the six numbers and both apps’ keys, so someone in between can’t make them match. This question never takes the keyboard.")
                                : card.screen ? qsTr("This question never takes the keyboard, so nobody can answer it by typing from the other computer. While they’re connected, the top bar says Screen shared.")
                                : card.q.app ? qsTr("Details: %1 · %2, port %3, %4 · Change your answer later in Security Center.")
                                                   .arg(card.q.app.file || card.q.app.name).arg(card.q.ip || "").arg(card.q.port).arg((card.q.proto || "").toUpperCase()) : ""
                        }
                    }
                }
            }

            Rectangle {
                visible: win.list.length > 3
                x: cards.width - win.narrow; width: win.narrow; height: 34
                radius: win.t.popRadius
                color: win.t.popSolid
                border.width: 1; border.color: win.t.popBorder
                Text {
                    anchors.centerIn: parent
                    text: qsTr("%n more question(s) after these", "", win.list.length - 3)
                    color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            // The camera: questions from its door and Wi-Fi codes, the newest first
            Repeater {
                model: win.cameraCards.slice(0, 3)
                delegate: CameraCard {
                    required property var modelData
                    x: cards.width - win.narrow
                    width: win.narrow
                    item: modelData
                }
            }

            // A sign-in sent into a Linux box (zirah-box-doors keeps it a few seconds)
            Repeater {
                model: win.boxLinkCards.slice(0, 1)
                delegate: BoxLinkCard {
                    required property var modelData
                    x: cards.width - win.narrow
                    width: win.narrow
                    item: modelData
                }
            }

            // Nearby Share: at most three cards, the newest first
            // An app that stopped or froze, the battery, the disk: the professor's card
            WarningCard {
                visible: win.hasWarning
                width: cards.width
                warning: win.warning
                onHeightChanged: Qt.callLater(win.updateInput)
            }
            DiaryOffer {
                visible: win.hasOffer
                x: cards.width - win.narrow; width: win.narrow
                offer: Diary.offer
                onHeightChanged: Qt.callLater(win.updateInput)
            }
            // Last week in four lines (src/report/shell)
            WeeklyCard {
                id: weeklyCard
                visible: win.hasWeekly
                width: cards.width
                week: weekly.week
                onGone: weekly.go()
                onHeightChanged: Qt.callLater(win.updateInput)
            }
            Repeater {
                model: win.nearbyCards.slice(0, 3)
                delegate: NearbyCard {
                    required property var modelData
                    x: cards.width - win.narrow
                    width: win.narrow
                    item: modelData
                }
            }

            // Zirah Phone: at most three cards, the newest first
            Repeater {
                model: win.phoneCards.slice(0, 3)
                delegate: PhoneCard {
                    required property var modelData
                    x: cards.width - win.narrow
                    width: win.narrow
                    item: modelData
                }
            }

            // The earbuds: their case, a bud out, a battery running low
            Repeater {
                model: win.earbudCards.slice(0, 3)
                delegate: EarbudCard {
                    required property var modelData
                    x: cards.width - win.narrow
                    width: win.narrow
                    item: modelData
                    onHeightChanged: Qt.callLater(win.updateInput)
                }
            }

            // Printing: at most two jobs, the newest first
            Repeater {
                model: win.printCards.slice(0, 2)
                delegate: PrintCard {
                    required property var modelData
                    x: cards.width - win.narrow
                    width: win.narrow
                    job: modelData
                }
            }

            // Notifications, for a few seconds (urgent ones until dismissed); "⋯"
            // hangs its menu under the banner, which stays while it's open
            Repeater {
                model: win.banners.slice(0, 3)
                delegate: Column {
                    id: bannerBox
                    required property var modelData
                    readonly property bool menuOpen: win.menuFor === modelData.id
                    x: cards.width - win.narrow
                    width: win.narrow
                    spacing: 4
                    onHeightChanged: Qt.callLater(win.updateInput)
                    NotificationCard {
                        width: win.narrow
                        banner: true
                        note: bannerBox.modelData
                        onMenu: (from) => {
                            const open = win.menuFor !== bannerBox.modelData.id
                            if (win.menuFor !== 0) Notifications.holdBanner(win.menuFor, false)
                            win.menuFor = open ? bannerBox.modelData.id : 0
                            if (open) Notifications.holdBanner(bannerBox.modelData.id, true)
                        }
                    }
                    Loader {
                        active: bannerBox.menuOpen
                        visible: active
                        x: parent.width - width
                        sourceComponent: NotifyMenu {
                            note: bannerBox.modelData
                            onDone: { Notifications.holdBanner(bannerBox.modelData.id, false); win.menuFor = 0 }
                        }
                    }
                }
            }
            NotifyUndoCard {
                visible: win.hasUndo
                x: cards.width - win.narrow
                width: win.narrow
            }
        }
    }
}
