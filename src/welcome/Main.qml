import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Welcome

// Welcome, the first start: the steps down the side (as Install Zirah draws
// them) and the step beside them, in the frame every Zirah app has (the
// theme's backdrop with the panels floating on it). At the first start greetd
// runs it full screen: the theme's wallpaper, and the window on it, as the
// design board's Welcome sits over the desktop. Nothing is kept until Done,
// but the recovery key, which is made on its own step.
//
// Started from the install stick, it asks first what to do (ChoicePage):
// install (the language, then Install Zirah inside this screen), try (the
// language, then a guest desktop) or keep Zirah on the stick (the usual
// steps). On a computer installed from the stick, the language, keyboard and
// time zone the stick carried are picked already (Welcome.carried).
Window {
    id: win
    property string startLevel: ""          // --level, for pictures
    readonly property bool fullScreen: Welcome.session || Welcome.size.width > 0
    width: Welcome.size.width > 0 ? Welcome.size.width : 1068
    height: Welcome.size.height > 0 ? Welcome.size.height : 742
    minimumWidth: 960; minimumHeight: 680
    visibility: Welcome.session ? Window.FullScreen : Window.AutomaticVisibility
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: mode === "stick" ? qsTr("Zirah") : qsTr("Welcome")

    // The look being chosen, at once (Look): the whole screen follows it
    Binding { target: Theme; property: "name"; value: win.theme }
    Binding { target: Theme; property: "night"; value: win.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: { const v = Theme.defaultWallpaper(win.theme); return v === "pattern" ? "" : v }
    }
    Binding { target: Theme; property: "accentOverride"; value: win.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t

    // ---- where we are --------------------------------------------------------------
    // On the install stick: what to do first (install, try or keep: then the
    // usual steps, "full"); elsewhere the usual steps
    property string mode: Welcome.stick ? "stick" : "full"
    property string intent: "install"      // on the stick: install or try
    // On the stick: Try Zirah, and Zirah Doctor's "Will Zirah work on this computer?" once the desktop is up
    property bool checkFirst: false
    // …and it goes on after the stick started again for it (the first screen says so while Try opens)
    property bool checkGoesOn: false
    readonly property var fullSteps: ["welcome", "region", "account", "security", "key", "look", "browser", "privacy", "updates", "ai", "done"]
    readonly property var stickSteps: ["choice", "stickregion", "install", "restart"]
    readonly property var steps: mode === "stick" ? stickSteps : fullSteps
    property string step: mode === "stick" ? "choice" : "welcome"
    readonly property int stepNumber: steps.indexOf(step) + 1
    // "STEP 3 OF 10", for each page's eyebrow
    function stepText(name) { return qsTr("STEP %1 OF %2").arg(steps.indexOf(name) + 1).arg(steps.length) }
    // The computer's first start after installing from the stick: what it carried
    readonly property bool fromStick: Object.keys(Welcome.carried).length > 0
    property int reached: 1                 // the furthest step so far: the sidebar opens those
    property bool attempted: false          // Continue was pressed with something missing: say what
    onStepChanged: { attempted = false; Welcome.clearError(); makeKeyIfDue() }

    // ---- the choices -----------------------------------------------------------------
    // Language & region (Control Panel's Language & Region and Keyboard lists)
    readonly property var languageList: Region.languageChoices()
    readonly property var regionList: Region.regionChoices()
    readonly property var layoutList: Input.allLayouts
    property string language: "en_US"
    property string formats: "en_US"
    property bool formatsFollow: true       // the formats follow the language until chosen apart
    property string keyboard: Welcome.keyboardNow.layout || "us"
    property string variant: Welcome.keyboardNow.variant || ""
    property var zone: Region.clock         // {zone, city, country, abbreviation, time, x, y}
    property bool zonePicked: false         // chosen by the person: no longer guessed from the language
    property bool zoneGuessed: false        // guessed from the language (guessZone)
    onLanguageChanged: { if (formatsFollow) formats = language; if (mode === "stick") guessZone() }
    // On the stick: the time zone the language's country most likely has, while
    // this computer's clock says nothing better (UTC) and none was picked
    function guessZone() {
        const sys = Region.clock
        if (zonePicked || (sys && sys.zone && sys.zone !== "UTC" && sys.zone !== "Etc/UTC")) return
        const z = Welcome.zoneForLanguage(language)
        if (!z) return
        const hits = Region.findZones(z.split("/").pop().replace(/_/g, " ")).filter(h => h.zone === z)
        if (hits.length) { zone = hits[0]; zoneGuessed = true }
    }
    // On the stick, a language picked (the list, or the first screen's chip):
    // when Welcome speaks it differently, it starts again in it at once, with
    // every choice kept, so this screen, Install Zirah and the guest's desktop
    // speak it (zirah-welcome-session; the keyboard picked goes with it)
    function pickLanguage(v) {
        language = v
        if (mode !== "stick" || !Welcome.session || Welcome.state !== "" || Welcome.installerRunning) return
        if (Welcome.speaksFor(language) === Welcome.speaksFor(Welcome.languageNow)) return
        Welcome.restartWith(keyboard, variant, language, step, choices())
    }
    function zoneOf(name) {
        const hits = Region.findZones(name.split("/").pop().replace(/_/g, " ")).filter(h => h.zone === name)
        return hits.length ? hits[0] : null
    }
    // Your account
    property string fullName: ""
    property string userName: ""
    property bool userNameTyped: false      // typed by the person: no longer follows the name
    property string password: ""
    property string password2: ""
    property int pictureColor: 0
    readonly property var pictureColors: ["#2563EB", "#7C3AED", "#DB2777", "#EA580C", "#16A34A", "#0D9488"]
    onFullNameChanged: if (!userNameTyped) userName = Welcome.userNameFor(fullName)
    // Security level, with Strict's PIN on a disk the security chip unlocks;
    // on an encrypted disk without the chip, the start-up password (in pin)
    property string level: startLevel === "strict" ? "strict" : "standard"
    property string pin: ""
    property string pin2: ""
    // Recovery key
    property bool keyKept: false
    // Look
    property string theme: Appearance.theme
    property bool dark: Appearance.dark
    property string accent: Appearance.accent
    // Privacy
    property bool camera: true   // off: no app can use it (Control Panel › Privacy's switch)
    property bool mic: true      // off: apps hear silence
    // Firmware updates: whether Zirah looks at the LVFS's list (daily, manual or never; "Once a day" picked)
    property string firmware: "daily"
    // How Zirah's own updates come: auto (by themselves, picked), ask or manual (UpdatesStep.qml)
    property string updates: "auto"
    // Problem reports (src/problems), while this Zirah has a report server: ask
    // (picked), itself (by themselves: the words of version 1, and when) or never
    property string problems: "ask"
    // The AI assistant: off unless turned on; the model Zirah picked for this
    // computer (the AI service's), or the one chosen instead. Step 8 fills
    // them in from Ai (read there, not here: in this window's own bindings the
    // compiled lookup of the Ai singleton crashed Welcome at start)
    property bool aiOn: false
    property string aiModel: ""
    property string aiModelName: ""
    // Your web browser: Firefox is built in; the others come from Flathub after setup
    property string browser: "firefox"
    property bool webApps: true

    // ---- what the choices say --------------------------------------------------------
    function labelOf(list, value, fallback) {
        for (const o of list) if (o.value === value) return o.label
        return fallback !== undefined ? fallback : value
    }
    readonly property string languageName: labelOf(languageList, language)
    readonly property string formatsName: labelOf(regionList, formats)
    readonly property string keyboardName: labelOf(layoutList, keyboard, keyboard.toUpperCase())
    readonly property string zoneName: zone && zone.city ? zone.city : qsTr("UTC")
    // Your web browser's choices (the made-up letter tiles' colours, Flathub's sizes)
    readonly property var browserList: [
        { value: "firefox", label: "Firefox", letter: "F", color: "#EA580C", mb: 0, line: qsTr("Ready now · Passwords fill in"), tag: qsTr("Built in") },
        { value: "chrome", label: "Chrome", letter: "C", color: "#2563EB", mb: 162, line: qsTr("%1 MB · from Google").arg(162) },
        { value: "edge", label: "Edge", letter: "E", color: "#0D9488", mb: 217, line: qsTr("%1 MB · Microsoft").arg(217) },
        { value: "brave", label: "Brave", letter: "B", color: "#DC2626", mb: 237, line: qsTr("%1 MB · verified").arg(237) },
        { value: "chromium", label: "Chromium", letter: "C", color: "#475569", mb: 187, line: qsTr("%1 MB · open source").arg(187) }
    ]
    readonly property string browserName: labelOf(browserList, browser)
    // Edge isn't made for ARM computers
    readonly property bool arm: /^(arm|aarch)/.test(Welcome.facts.arch || "")
    onArmChanged: if (arm && browser === "edge") browser = "firefox"
    function initials(n) {
        let out = ""
        for (const part of n.trim().split(/\s+/).filter(p => p.length)) { out += part[0].toUpperCase(); if (out.length === 2) break }
        return out
    }
    readonly property bool encrypted: Welcome.disk.encrypted === true
    // Encrypted, but no security chip unlocks it: a start-up password at every start, whatever the level
    readonly property bool needsPassword: encrypted && Welcome.disk.chip !== true
    readonly property string nameProblem: fullName.trim() === "" ? qsTr("Your name is needed.")
                                        : /[:,\\]/.test(fullName) ? qsTr("A name can’t have a colon, a comma or a backslash in it.")
                                        : fullName.length > 64 ? qsTr("That’s too long for a name.") : ""
    readonly property string userProblem: Welcome.checkUserName(userName)
    readonly property string passwordProblem: password.length < 8 ? qsTr("At least 8 characters.")
                                            : password !== password2 ? qsTr("The two passwords aren’t the same.") : ""
    readonly property string pinProblem: needsPassword ? (pin.length < 8 ? qsTr("At least 8 characters.")
                                                        : pin !== pin2 ? qsTr("The two passwords aren’t the same.") : "")
                                       : level !== "strict" || !encrypted ? ""
                                       : !/^[0-9]{6,32}$/.test(pin) ? qsTr("6 or more digits, only digits.")
                                       : pin !== pin2 ? qsTr("The two PINs aren’t the same.") : ""
    // The key kept (or it couldn't be made: then Continue says so, and goes on)
    readonly property bool keyDone: !encrypted || keyKept || (Welcome.keyError !== "" && !Welcome.keyBusy)
    function problemOf(s) {
        if (s === "account") return nameProblem || userProblem || passwordProblem
        if (s === "security") return pinProblem
        if (s === "key") return keyDone ? "" : qsTr("Keep your key, then tick the box.")
        return ""
    }

    // For Welcome to start again with a new keyboard, and to say what was chosen at Done
    function choices() {
        return { fullName: fullName.trim(), userName: userName, initials: initials(fullName), userNameTyped: userNameTyped,
                 pictureColor: pictureColors[pictureColor], pictureIndex: pictureColor, pictureInk: "#FFFFFF",
                 language: language, formats: formats, formatsFollow: formatsFollow, keyboard: keyboard, variant: variant,
                 timeZone: zone && zone.zone ? zone.zone : "", zoneMap: zone,
                 level: level, theme: theme, dark: dark, accent: accent, camera: camera, mic: mic, firmware: firmware, updates: updates,
                 problems: problems,
                 ai: aiOn && aiModel !== "", aiModel: aiModel, aiModelName: aiModelName, reached: reached,
                 browser: browser, webApps: webApps, mode: mode, intent: intent, zonePicked: zonePicked, zoneGuessed: zoneGuessed,
                 check: intent === "try" && checkFirst }
    }
    function restore(c) {
        if (!c) return
        formatsFollow = c.formatsFollow !== false
        language = c.language || language; formats = c.formats || formats
        keyboard = c.keyboard || keyboard; variant = c.variant || ""
        if (c.zoneMap && c.zoneMap.zone) zone = c.zoneMap
        userNameTyped = c.userNameTyped === true
        fullName = c.fullName || ""; userName = c.userName || userName
        pictureColor = c.pictureIndex || 0
        level = c.level || level; theme = c.theme || theme; dark = c.dark === true; accent = c.accent || ""
        camera = c.camera !== false; mic = c.mic !== false
        firmware = ["daily", "manual", "never"].indexOf(c.firmware) >= 0 ? c.firmware : "daily"
        updates = ["auto", "ask", "manual"].indexOf(c.updates) >= 0 ? c.updates : "auto"
        problems = ["ask", "itself", "never"].indexOf(c.problems) >= 0 ? c.problems : "ask"
        aiOn = c.ai === true; aiModel = c.aiModel || ""; aiModelName = c.aiModelName || ""
        browser = ["firefox", "chrome", "edge", "brave", "chromium"].indexOf(c.browser) >= 0 ? c.browser : "firefox"
        webApps = c.webApps !== false
        if (c.mode === "stick" || c.mode === "full") mode = c.mode
        intent = c.intent === "try" ? "try" : "install"
        checkFirst = c.check === true
        zonePicked = c.zonePicked === true
        zoneGuessed = c.zoneGuessed === true
        reached = Math.max(reached, c.reached || 1)
    }

    // ---- moving on -------------------------------------------------------------------------
    function canGoTo(s) {
        if (Welcome.state !== "") return s === step
        return steps.indexOf(s) + 1 <= reached
    }
    function go(s) { if (canGoTo(s)) step = s }
    function back() {
        if (Welcome.state !== "") return
        // "Keep Zirah on this stick": back from the first usual step to the stick's choice
        if (step === "welcome" && Welcome.stick) { mode = "stick"; step = "choice"; reached = 1; return }
        if (stepNumber > 1) step = steps[stepNumber - 2]
    }
    function next() {
        if (problemOf(step) !== "") { attempted = true; return }
        const i = steps.indexOf(step)
        // Installed from the stick: the language and region came with it
        if (step === "welcome" && fromStick) { reached = Math.max(reached, 3); step = "account"; return }
        reached = Math.max(reached, i + 2)
        // A new keyboard: Welcome starts again with it, so the password is
        // typed on the keyboard it will be typed on at the login screen (and
        // on the stick, so Install Zirah and the guest type with it)
        const now = Welcome.keyboardNow
        if ((step === "region" || step === "stickregion") && Welcome.session && (keyboard !== now.layout || variant !== (now.variant || ""))) {
            Welcome.restartWith(keyboard, variant, step === "stickregion" ? language : "", step === "stickregion" ? "stickregion" : steps[i + 1], choices())
            return
        }
        if (step === "stickregion") { stickGo(); return }
        step = steps[i + 1]
    }

    // ---- on the install stick --------------------------------------------------------------
    // The first screen's choice: install or try (the language first), keep
    // Zirah on the stick (the usual steps), or repair the Zirah found here
    function stickChoose(what) {
        if (Welcome.state !== "" || Welcome.installerRunning) return
        if (what === "keep") { mode = "full"; step = "welcome"; reached = 1; return }
        if (what === "repair") { Welcome.runInstaller({}, true); return }
        // "Check this computer": Try Zirah, with the check open on the desktop
        checkFirst = what === "check"
        intent = what === "try" || what === "check" ? "try" : "install"
        reached = Math.max(reached, 2)
        step = "stickregion"
    }
    // What goes to the computer (Install Zirah --carry)
    function carry() {
        return { language: language, languageLabel: languageName, keyboard: keyboard, variant: variant,
                 keyboardLabel: keyboardName, timezone: zone && zone.zone ? zone.zone : "", zoneLabel: zone && zone.zone ? zone.zone : "" }
    }
    function stickGo() {
        reached = Math.max(reached, 3)
        if (intent === "try") { Welcome.tryZirah(choices()); return }
        step = "install"
        Welcome.runInstaller(carry(), false)
    }
    // Try Zirah: greetd logs the guest in with no password (an empty answer to its prompt)
    property bool guestLogin: false
    property int guestAnswers: 0
    function makeKeyIfDue() {
        if (step === "key" && encrypted && Welcome.recoveryKey === "" && !Welcome.keyBusy && Welcome.keyError === "") Welcome.makeRecoveryKey()
    }
    function start() {
        if (Welcome.state === "ready") { logIn(); return }
        Welcome.finish(choices(), password, pin)
    }
    function logIn() {
        if (Welcome.session) Greeter.login(userName, password)
    }
    property string greetdState: ""
    // Zirah for Mac: start from the Mac's language, keyboard, time zone and
    // light or dark (host.json, src/mac/macd.h). Once, and not over what the
    // person chose: not after the first steps, nor when Welcome started again
    property bool macTaken: false
    function fromMac() {
        const m = Welcome.mac
        if (macTaken || !m || !m.connected || Welcome.demo || (Welcome.resumed && Welcome.resumed.choices) || reached > 2) return
        macTaken = true
        if (m.language && languageList.some(o => o.value === m.language)) language = m.language
        const kb = m.keyboard || {}
        if (kb.layout && layoutList.some(o => o.value === kb.layout)) { keyboard = kb.layout; variant = kb.variant || "" }
        if (m.timeZone) {
            const hits = Region.findZones(m.timeZone.split("/").pop().replace(/_/g, " ")).filter(z => z.zone === m.timeZone)
            if (hits.length) zone = hits[0]
        }
        if (typeof m.dark === "boolean") dark = m.dark
    }
    Connections {
        target: Welcome
        function onMacChanged() { win.fromMac() }
        function onDiskChanged() { win.makeKeyIfDue() }
        function onStateChanged() { if (Welcome.state === "ready") win.logIn() }
        function onInstallerEnded(code) {
            // 10: Back to the language; 11 (or anything else): to the start
            win.step = code === 10 ? "stickregion" : "choice"
        }
        function onGuestReady() {
            if (!Welcome.session) return
            win.guestLogin = true
            win.guestAnswers = 0
            Greeter.login("zirah-guest", "")
        }
    }
    Connections {
        target: Welcome.session ? Greeter : null
        ignoreUnknownSignals: true
        function onStateChanged() {
            // The password prompt waits ("ready"): the guest's answer is no password
            if (win.guestLogin && Greeter.state === "ready" && win.guestAnswers < 2) {
                win.guestAnswers += 1
                Greeter.login("zirah-guest", "")
            }
        }
    }

    Component.onCompleted: {
        // greetd's client (src/greeter), connected now so it's ready at Done
        if (Welcome.session) greetdState = Greeter.state
        // Try Zirah's guest, logged out: gone (its home was in memory)
        Welcome.endGuest()
        if (Welcome.stick) Welcome.findZirah()
        fromMac()
        const r = Welcome.resumed
        // Installed from the stick: what it carried, picked already
        if (fromStick && !(r && r.choices)) {
            const c = Welcome.carried
            if (c.language && languageList.some(o => o.value === c.language)) language = c.language
            if (c.keyboard && layoutList.some(o => o.value === c.keyboard)) { keyboard = c.keyboard; variant = c.variant || "" }
            const z = c.timezone ? zoneOf(c.timezone) : null
            if (z) zone = z
        }
        // The computer's own language (a stick can have one set), else US English
        const own = Welcome.languageNow
        if (!fromStick && !(r && r.choices) && own && languageList.some(o => o.value === own)) language = own
        if (mode === "stick" && !(r && r.choices)) guessZone()
        if (r && r.choices) restore(r.choices)
        // The stick started again for Zirah Doctor's check (an add-on tried from the stick):
        // Try Zirah opens by itself, in that Try's language, and the check goes on
        const cr = Welcome.checkResume
        if (mode === "stick" && cr.on && !(r && r.choices)) {
            if (cr.language && languageList.some(o => o.value === cr.language)) language = cr.language
            if (cr.formats && regionList.some(o => o.value === cr.formats)) formats = cr.formats
            if (cr.keyboard && layoutList.some(o => o.value === cr.keyboard)) { keyboard = cr.keyboard; variant = cr.variant || "" }
            const cz = cr.timezone ? zoneOf(cr.timezone) : null
            if (cz) zone = cz
            intent = "try"
            checkFirst = true
            checkGoesOn = true
            Qt.callLater(() => { if (Welcome.state === "" && !Welcome.installerRunning) Welcome.tryZirah(choices()) })
        }
        let s = r && r.step ? r.step : Welcome.startStep
        if (s && steps.indexOf(s) >= 0) {
            // Pictures of a later step: as if the steps before were done (Alex, in London)
            const at = steps.indexOf(s)
            if (Welcome.demo && !(r && r.choices) && mode === "stick") {
                // The stick's pictures: in the United States' English, the clock in Berlin, as the board has it
                const berlin = zoneOf("Europe/Berlin")
                if (berlin) zone = berlin
            } else if (Welcome.demo && !(r && r.choices) && !fromStick && at >= steps.indexOf("region")) {
                language = "en_GB"; keyboard = "gb"
                const london = Region.findZones("London")
                if (london.length) zone = london[0]
                if (at >= steps.indexOf("account")) { fullName = "Alex Lee"; password = "correct-horse-battery"; password2 = password }
                if (at >= steps.indexOf("security") && level === "strict") { pin = "204816"; pin2 = pin }
                if (at >= steps.indexOf("security") && needsPassword) { pin = "lantern-meadow"; pin2 = pin }
                keyKept = at > steps.indexOf("key")
            }
            reached = Math.max(reached, steps.indexOf(s) + 1)
            step = s
        }
    }

    Shortcut { sequence: "Ctrl+W"; enabled: !Welcome.session; onActivated: win.close() }

    // ---- the screen: the wallpaper, and the window on it (FirstStartFrame) ------------------
    FirstStartFrame {
        fullScreen: win.fullScreen
        title: win.title
        onRestartAsked: Welcome.restart()
        onPowerOffAsked: Welcome.powerOff()
        sideBar: win.mode === "stick" ? stickSide : fullSide
        Loader {
            id: page
            x: 24; y: 20
            width: parent.width - 48; height: parent.height - 36
            source: ({ welcome: "WelcomePage.qml", region: "RegionPage.qml", account: "AccountPage.qml", security: "SecurityPage.qml",
                       key: "KeyPage.qml", look: "LookPage.qml", browser: "BrowserPage.qml", privacy: "PrivacyPage.qml", updates: "UpdatesStep.qml", ai: "AssistantPage.qml",
                       done: "DonePage.qml", choice: "ChoicePage.qml", stickregion: "StickLanguagePage.qml", install: "StickLanguagePage.qml",
                       restart: "StickLanguagePage.qml" })[win.step] ?? "WelcomePage.qml"
            onLoaded: item.host = win
        }
        // Long lists (languages, keyboards) over the page
        PickerPopup { id: pickerPopup }
    }
    Component { id: fullSide; Sidebar { host: win } }
    Component {
        id: stickSide
        StickSteps {
            medium: Welcome.medium
            at: win.stepNumber
            reached: win.reached
            subs: [win.reached > 1 && win.step !== "choice" ? (win.intent === "try" ? qsTr("Try it first") : qsTr("Install on this computer")) : "",
                   win.reached > 2 && win.step !== "stickregion" ? [win.languageName.replace(/ \(.*\)$/, ""), win.keyboard.toUpperCase()].join(" · ") : "",
                   win.intent === "try" ? qsTr("Or from the desktop, later") : "",
                   ""]
            canOpen: (n) => n <= 2 && n <= win.reached && Welcome.state === "" && !Welcome.installerRunning
            onOpened: (n) => win.step = n === 1 ? "choice" : "stickregion"
            footSub: [Welcome.facts.version ? qsTr("Zirah %1").arg(Welcome.facts.version) : "", qsTr("nothing changed yet")].filter(s => s !== "").join(" · ")
        }
    }
    property alias picker: pickerPopup
}
