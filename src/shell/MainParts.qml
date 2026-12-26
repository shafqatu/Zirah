import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// What only the main screen has, each a layer-shell window of its own on the
// host's screen: the top bar, the dock, the launcher, the top bar's panels,
// the security questions and the dialogs. Each also takes the host's place
// on the screen (see ScreenDesktop.qml). Each is on the screen only while it
// shows something (Presence.qml); the rarely used ones are made on first use
// (Lazy.qml).
Item {
    id: parts
    required property Window host

    // The bar's tips, in a strip under it (BarTip.qml)
    BarTip { id: barTip; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(barTip) }
    TopBar { id: bar; tipHost: barTip; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(bar) }
    Dock { id: dock; overlay: overlay; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(dock) }
    Launcher { id: launcher; overlay: overlay; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(launcher) }

    Popup { id: p1; name: "quick";    edge: "right"; margin: 6;   screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p1); QuickSettings {} }
    Popup { id: p2; name: "look";     edge: "right"; margin: 6;   screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p2); LookPanel {} }
    Popup { id: p3; name: "clock";    edge: "right"; margin: 6;   screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p3); ClockPanel {} }
    Popup { id: p4; name: "security"; edge: "right"; margin: 60;  screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p4); SecurityPanel {} }
    Popup { id: p5; name: "more";     edge: "right"; margin: 120; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p5); MorePanel {} }
    Popup { id: p6; name: "power";    edge: "right"; margin: 6;   screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p6); PowerMenu {} }
    Popup { id: p7; name: "screenshared"; edge: "right"; margin: 240; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p7); ScreenSharedPanel {} }
    Popup { id: p8; name: "capture";  edge: "right"; margin: 240; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p8); CapturePanel {} }
    // Cast: the panel (Quick settings, the top bar) and the rose light's card
    Popup { id: p10; name: "cast";    edge: "right"; margin: 6;   screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p10); CastPanel {} }
    Popup { id: p11; name: "casting"; edge: "right"; margin: 240; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p11); CastingPanel {} }
    // Now playing: the card under the top bar's capsule (NowPlayingPanel.qml)
    Popup { id: p12; name: "media";   edge: "right"; margin: 240; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p12); NowPlayingPanel {} }
    // Zirah Phone: the panel under the top bar's phone (PhonePanel.qml), and the
    // reply box for its cards, which takes the keyboard only once Reply is clicked
    Popup { id: p30; name: "phone";   edge: "right"; margin: 160; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p30); PhonePanel {} }
    Lazy { when: PhoneLink.replying !== ""; sourceComponent: Component { PhoneReply { id: phoneReply; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(phoneReply) } } }
    // Cloud drives: the panel under the top bar's cloud capsule (CloudsPanel.qml)
    // The camera and microphone capsule's panel: who uses them now, Stop, today (PrivacyPanel.qml)
    Popup { id: p40; name: "privacy"; edge: "right"; margin: 160; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p40); PrivacyPanel {} }
    Popup { id: p31; name: "clouds";  edge: "right"; margin: 200; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p31); CloudsPanel {} }
    // Open it just this once: the list under the bar's pill (OnceList.qml), which moves with what else is in the bar
    Popup { id: p41; name: "once";    edge: "right"; margin: 200; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p41)
        onOpenChanged: if (open && Once.pill.width > 0) Layer.setMargins(p41, 4, Math.max(6, Math.min(Math.round(bar.width - Once.pill.x - Once.pill.width), bar.width - width - 6)), 0, 0)
        OnceList {} }
    // A sign-in coming back to a Linux box: the card under the bar's light (SignInPanel.qml),
    // and which box a link of a box app's own kind goes to, when two could take it (BoxLinkAsk.qml)
    Popup { id: p43; name: "signin";  edge: "right"; margin: 200; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p43); SignInPanel {} }
    Lazy { when: (SignIns.which.id || "") !== ""; sourceComponent: Component { BoxLinkAsk { id: boxLinkAsk; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(boxLinkAsk) } } }
    // Travel mode: the card under the bar's suitcase (TravelPanel.qml), which it stays under
    Popup { id: p42; name: "travel";  edge: "right"; margin: 200; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p42)
        onOpenChanged: if (open && TravelGuard.pill.width > 0) Layer.setMargins(p42, 4, Math.max(6, Math.min(Math.round(bar.width - TravelGuard.pill.x - TravelGuard.pill.width - 275), bar.width - width - 6)), 0, 0)
        TravelPanel {} }
    // Zirah Clocks: the timers' panel under the bar's pill (TimersPanel.qml), a timer
    // that's done (TimerBanner.qml), and an alarm ringing, over everything (AlarmCard.qml)
    Popup { id: p32; name: "timers";  edge: "right"; margin: 220; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p32); TimersPanel {} }
    Lazy { when: Clocks.timerRings.length > 0; sourceComponent: Component { TimerBanner { id: timerBanner; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(timerBanner) } } }
    Lazy { when: Clocks.alarmRing.key !== undefined; sourceComponent: Component { AlarmCard { id: alarmCard; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(alarmCard) } } }
    // Zirah Workflows: the panel under the bar's workflow pill (WorkflowsPanel.qml, workflowbridge.h)
    Popup { id: p70; name: "workflows"; edge: "right"; margin: 220; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p70); WorkflowsPanel {} }
    // The professor's card under his face in the top bar (ProfessorPanel.qml): the
    // one door to Zirah Help and the AI on this computer
    Popup { id: p50; name: "professor"; edge: "right"; margin: 14; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p50); ProfessorPanel {} }
    Popup { id: p9; name: "windowmenu"; edge: "left"; margin: 72;  screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p9); WindowMenu {} }
    // A right click on the top bar (BarMenu.qml), under the pointer; and arranging the bar on
    // the bar itself, with its shelf, then "Your top bar is saved" with Undo (ArrangeBar.qml)
    Popup { id: p13; name: "barmenu"; edge: "right"; margin: 6;   screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p13); BarMenu {} }
    // A right click on the bell: Do Not Disturb for a while, which apps may notify (BellMenu.qml)
    Popup { id: p14; name: "bellmenu"; edge: "right"; margin: 6;  screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p14); BellMenu {} }
    // A plugin's item on the bar: its menu, drawn here from its data (PluginMenu.qml, plugins.h)
    Popup { id: p15; name: "pluginmenu"; edge: "right"; margin: 6; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p15); PluginMenu {} }
    // The plugins' names and symbols, for the arranging and wherever the bar is drawn
    Binding { target: BarItems; property: "pluginNames"; value: Plugins.names }
    Binding { target: BarItems; property: "pluginSymbols"; value: Plugins.symbols }
    property bool arrangeSaved: false
    Lazy { when: Shell.arrangingBar || parts.arrangeSaved; sourceComponent: Component { ArrangeBar { id: arrangeBar; onSavedChanged: parts.arrangeSaved = saved; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(arrangeBar) } } }
    // Security questions (apps going online, USB devices), top right; they never take the keyboard
    SecurityPrompts { id: prompts; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(prompts) }
    // Live captions' bar, while they are on (CaptionsBar.qml, captions.h); it never takes the keyboard
    Lazy { when: Captions.on; sourceComponent: Component { CaptionsBar { id: captionsBar; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(captionsBar) } } }
    // The screen reader's speech panel, bottom centre (ReaderPanel.qml, reader.h); it never takes the keyboard
    Lazy { when: Reader.state === "on"; sourceComponent: Component { ReaderPanel { id: readerPanel; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(readerPanel) } } }
    // Typing (typing.h): the typing menu under the top bar's "EN", the Ctrl+Space
    // strip, the on-screen keyboard (none take the keyboard), Fcitx's look
    Popup { id: p20; name: "typing";  edge: "right"; margin: 280; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(p20); TypingMenu {} }
    Lazy { when: Typing.switching; sourceComponent: Component { TypingSwitch { id: typingSwitch; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(typingSwitch) } } }
    Lazy { when: Typing.keyboardShown || Shell.prefs["a11y.osk"] === true; sourceComponent: Component { OnScreenKeyboard { id: osk; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(osk) } } }
    TypingLook {}
    // Clipboard history (Super+V) and the emoji picker (Super+.): they take the keyboard while open.
    // The shortcuts are heard here: the windows are made on first use (Lazy.qml)
    Connections { target: Shell; function onClipboardRequested() { Clipboard.toggle() } }
    Connections { target: Shell; function onEmojiRequested() { Emoji.toggle() } }
    Lazy { when: Clipboard.open; sourceComponent: Component { ClipboardPanel { id: clipPanel; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(clipPanel) } } }
    Lazy { when: Emoji.open; sourceComponent: Component { EmojiPicker { id: emojiPicker; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(emojiPicker) } } }
    // Voice typing's card beside the pointer (Ctrl twice, voicetyping.h): never takes the keyboard
    Lazy { when: VoiceTyping.state !== "off"; sourceComponent: Component { VoiceTypingCard { id: voiceCard; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(voiceCard) } } }
    // Read aloud's card above the dock (Super+R, readaloud.h): the keyboard only to read the selection
    Lazy { when: ReadAloud.state !== "off"; sourceComponent: Component { ReadAloudCard { id: readCard; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(readCard) } } }
    // Zirah Dictionary's Look up card (Super+Shift+D, lookup.h): takes the keyboard while open
    Lazy { when: LookUp.open; sourceComponent: Component { LookUpCard { id: lookUpCard; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(lookUpCard) } } }
    // The shortcut sheet (hold Super; Super+/ keeps it open, keysheet.h)
    Lazy { when: KeySheet.up !== ""; sourceComponent: Component { ShortcutSheet { id: shortcutSheet; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(shortcutSheet) } } }
    // The tour and Help's "Show me on my screen" (GuideHost.qml, guide.h): his card in the
    // middle (the question), beside the dock (along the way) or under his face (the end),
    // and his pen's ring. None takes the keyboard by itself (Super+F1 gives it)
    GuideHost { id: guide; bar: bar; dock: dock; launcher: launcher; quick: p1; screenSize: Qt.size(parts.host.screen ? parts.host.screen.width : 1280, parts.host.screen ? parts.host.screen.height : 800) }
    Lazy { when: guide.middle !== null; sourceComponent: Component { GuideCard { id: guideMiddle; spot: "mid"; host: guide; card: guide.middle; onPressed: (key) => guide.pressed(key); screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(guideMiddle) } } }
    Lazy { when: guide.corner !== null; sourceComponent: Component { GuideCard { id: guideCorner; spot: "corner"; host: guide; atLeft: guide.cardLeft; screenWidth: guide.screenSize.width; card: guide.corner; onPressed: (key) => guide.pressed(key); screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(guideCorner) } } }
    Lazy { when: guide.up !== null; sourceComponent: Component { GuideCard { id: guideUp; spot: "up"; host: guide; card: guide.up; onPressed: (key) => guide.pressed(key); screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(guideUp) } } }
    Lazy { when: guide.aim !== null; sourceComponent: Component { GuideMark { id: guideMark; target: guide.aim ? guide.aim.rect : Qt.rect(0, 0, 0, 0); kind: guide.aim ? guide.aim.kind : "ring"; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(guideMark) } } }
    // A friend who helps: the frame, the bar with Stop, what they point at and ask (src/friend)
    Lazy { when: FriendHelp.live; sourceComponent: Component { FriendHost { host: parts.host } } }
    // Logging out: Zirah's lit steel over everything until the session ends
    Lazy { when: Shell.leaving; sourceComponent: Component { GoodbyeScreen { id: goodbye; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(goodbye) } } }
    // Lend it safely (lendshell.h): the Lend sheet, Switching, the note; Hello, the Lent tag and card
    Lazy { when: LendDesk.wanted; sourceComponent: Component { LendParts { host: parts.host } } }
    // Dialogs (uninstall, administrator's password) and the app menus, above everything
    Overlay { id: overlay; screen: parts.host.screen; x: parts.host.x; y: parts.host.y; transientParent: parts.host; Component.onCompleted: Shell.prepareWindow(overlay) }
}
