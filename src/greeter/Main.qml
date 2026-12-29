import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Greeter

// The login screen in Night steel (since 29 Dec 2026, the user's pick "H":
// Morning steel's white light on pale steel was "too much at the night time";
// dark steel and gold until 10 Dec 2026): mid steel grey, brushed, the crest
// on a soft shadow of its own, a large white clock, and a darker steel card
// with a light steel-blue ring around the person's picture, a dark password
// field and a steel-blue Sign in button. Words straight on the steel are
// white with a faint shadow (Text.Raised). The same in every theme: it shows
// before one loads.
Window {
    id: win
    visible: true
    visibility: Window.FullScreen
    color: "#717883"
    title: "Log in"
    readonly property var t: Theme.t
    property bool largeText: false
    property bool highContrast: false
    property string menu: ""              // "", "power", "a11y"
    property int userIndex: 0
    readonly property var user: Greeter.users[userIndex] || { name: "", fullName: qsTr("No accounts yet") }
    readonly property real textScale: largeText ? 1.12 : 1

    // Night steel (29 Dec 2026): white ink, light steel-blue edges, the
    // steel-blue Sign in button of Morning steel (10 Dec 2026) kept
    readonly property color ink: "#FFFFFF"
    readonly property color inkMuted: highContrast ? "#FFFFFF" : "#EEF1F4"
    readonly property color rule: "#8C95A1"
    readonly property color chip: Qt.rgba(46 / 255, 51 / 255, 58 / 255, 0.45)
    readonly property color chipHover: Qt.rgba(46 / 255, 51 / 255, 58 / 255, 0.72)
    readonly property color plateTop: "#626A74"         // the card, a darker steel plate
    readonly property color plateBottom: "#5A616B"
    readonly property color well: "#3F454D"             // fields, the switch's track
    readonly property color blueEdge: "#9CC0EC"         // light steel-blue: field edges, rings, the finger
    readonly property color picked: Qt.rgba(156 / 255, 192 / 255, 236 / 255, 0.28)
    readonly property color hover: Qt.rgba(1, 1, 1, 0.10)
    readonly property color lift: Qt.rgba(11 / 255, 15 / 255, 22 / 255, 0.45)   // the faint shadow under words on the steel
    readonly property color accent: "#2B5A8A"
    readonly property color accentLight: "#3E73A8"
    readonly property color accentDark: "#1E4266"
    readonly property color accentInk: "#FFFFFF"
    readonly property color warn: "#FFD29A"
    readonly property string displayFont: "Sora"
    // The logo over the clock: 120 px on a tall screen, smaller on a short one,
    // so the clock and the sign-in card still fit under it
    readonly property int brandSize: Math.round(Math.max(64, Math.min(120, height * 0.11)))
    // the crest itself 30% bigger than that since 0.9.8 (the user, 24 Dec 2026:
    // "30% more bigger"), as on the start-up screen; the name keeps its size
    readonly property int crestSize: Math.round(brandSize * 1.3)

    // Lend it safely (src/lend/CONTRACT.md): after a restart while it's lent the
    // screen offers just two ways in, the borrower (their PIN) and the owner
    // (Take it back). It stays as it is while one of them goes in: the borrower's
    // desktop comes up on its own terminal, in front of it. Still lent with this
    // screen up (the borrower went on, then gave it back): only Take it back.
    property bool lentActing: false
    property string lentChosen: ""        // "", "borrower", "owner"
    readonly property bool lentWays: ["restarted", "lent", "handing", "timeup"].indexOf(Lend.state) >= 0 || lentActing
    // The borrower's way in: only right after the restart, and only if the walls came back
    readonly property bool lentCanContinue: Lend.state === "restarted" && Lend.status.noContinue !== true
    readonly property bool lentPin: Lend.status.pin === true
    readonly property color brass: "#B7791F"
    readonly property color brassLight: "#E3B04B"
    readonly property string keyPath: "M15 3.5a5.5 5.5 0 1 0 0.01 0 M11.2 12.8L3.5 20.5 M5.5 18.5l2.2 2.2 M8 16l2.2 2.2 M15 7.2h.01"
    readonly property string arrowPath: "M5 12h14 M13 6l6 6-6 6"
    readonly property var ownerAccount: Greeter.users.find(u => u.name === Lend.status.owner) || ({})
    function initials(n) { return (n || "?").split(" ").filter(w => w).slice(0, 2).map(w => w[0].toUpperCase()).join("") }
    // "Lent until 15:05 · Alex’s PIN"
    function lentLine() {
        const until = Lend.status.until || 0
        const when = until > 0 ? qsTr("Lent until %1").arg(Lend.timeText(until)) : qsTr("Lent until %1 takes it back").arg(Lend.ownerFirst)
        return win.lentPin ? when + " · " + qsTr("%1’s PIN").arg(Lend.name) : when
    }
    // zirah-lendd starts the borrower's walled desktop (never greetd: every other
    // sign-in refuses a borrower's account)
    function lentContinue() {
        if (Greeter.state === "busy" || Greeter.state === "starting" || !win.lentCanContinue) return
        if (win.lentPin && (win.lentChosen !== "borrower" || lentPinField.input.text === "")) {
            win.lentChosen = "borrower"
            lentPinField.input.forceActiveFocus()
            return
        }
        win.lentChosen = "borrower"
        win.lentActing = true
        Greeter.continueLent(win.lentPin ? lentPinField.input.text : "")
        lentPinField.input.text = ""
    }
    function lentTakeBack() {
        if (Greeter.state === "busy" || Greeter.state === "starting") return
        if (win.lentChosen !== "owner" || lentOwnerField.input.text === "") {
            win.lentChosen = "owner"
            lentOwnerField.input.forceActiveFocus()
            return
        }
        win.lentActing = true
        Greeter.takeBackAndLogin(Lend.status.owner || "", lentOwnerField.input.text)
        lentOwnerField.input.text = ""
    }

    // Fingerprint login (pam_zirah_finger and the finger broker): the ring,
    // the badge and the line under Sign in
    readonly property bool fingerOn: Greeter.finger !== "" && Greeter.finger !== "password"
    readonly property color fingerInk: Greeter.finger === "missed" || Greeter.finger === "retry" ? win.warn
                                     : (Greeter.finger === "matched" ? "#86EFAC" : blueEdge)
    readonly property string fingerPath: "M12 10.8v4.2 M9.2 9.6a2.9 2.9 0 0 1 5.6 0v6.2 M14.8 18.6a6.6 6.6 0 0 1-.7 1.7 M6.6 15.2V9.8a5.4 5.4 0 0 1 10.8 0v2.4 M9.2 13.4v2.8a5 5 0 0 0 1.4 3.4 M4 12.4V9.8a8 8 0 0 1 16 0v3 M5.8 4.6a10.2 10.2 0 0 1 12.4 0"
    readonly property string fingerLine: {
        const f = Greeter.finger
        if (f === "waiting") return qsTr("Touch the reader, or type your password")
        if (f === "retry") return qsTr("Lift your finger, then touch the reader again")
        if (f === "missed") return qsTr("Not a match. Try again, or type your password.")
        if (f === "matched") return qsTr("That’s you")
        return ({ "restart": qsTr("After a restart, your password first. Then your finger works again."),
                  "travel": qsTr("While you’re travelling, only your password opens this."),
                  "hours": qsTr("It’s been 48 hours: your password this time."),
                  "misses": qsTr("Fingers rest after 5 misses in a row: type your password."),
                  "tries": qsTr("Three tries: now your password."),
                  "reader": qsTr("A different fingerprint reader: your password first."),
                  "fingers-changed": qsTr("Your fingers changed: your password first, then a finger works again."),
                  "password-changed": qsTr("Your password changed: type it once, then a finger works again."),
                  "level": qsTr("The security level changed: your password first."),
                  "lid": qsTr("The lid is closed, so the reader is too: type your password."),
                  "strict": qsTr("At Strict, a finger works only on the lock screen.") })[Greeter.fingerNote] || ""
    }

    Image {
        anchors.fill: parent
        source: "file:///usr/share/zirah/login.png"
        fillMode: Image.PreserveAspectCrop
        // Decoded at the screen's own pixels, so it stays sharp at 200%
        sourceSize.width: Math.round(win.width * Screen.devicePixelRatio); sourceSize.height: Math.round(win.height * Screen.devicePixelRatio)
    }
    // High contrast: the steel darker behind the white words
    Rectangle { anchors.fill: parent; visible: win.highContrast; color: Qt.rgba(11 / 255, 15 / 255, 22 / 255, 0.55) }

    // Click anywhere else closes the menus.
    MouseArea { anchors.fill: parent; onClicked: win.menu = "" }

    // ---- top: Zirah's logo and name, as the start-up screen shows them (22 Dec
    // 2026, the user: "L2 · Centred above clock"; until then 44 px in the corner)
    Column {
        id: brand
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: win.height < 820 ? 24 : 40 }
        spacing: Math.round(win.brandSize * 0.06)
        Accessible.role: Accessible.StaticText
        Accessible.name: "Zirah"
        // F, the crest, its blue field shining now and then (CrestMark.qml), on
        // its soft shadow (Night steel: branding/crest-shadow.svg, 1.24 times
        // the crest, its middle 2.5% of the crest lower), so the rim's darker
        // lower side doesn't melt into the steel
        CrestMark {
            id: crest
            anchors.horizontalCenter: parent.horizontalCenter; size: win.crestSize
            Image {
                z: -1
                width: Math.round(parent.width * 1.24); height: width
                anchors.centerIn: parent; anchors.verticalCenterOffset: Math.round(parent.height * 0.025)
                source: "file:///usr/share/zirah/crest-shadow.png"
                sourceSize: Qt.size(512, 512)
                smooth: true
                asynchronous: false
            }
        }
        // The wordmark: Latin in every language, as on the start-up screen
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "ZIRAH"
            color: win.ink; style: Text.Raised; styleColor: win.lift
            font.family: win.displayFont; font.weight: Font.DemiBold
            font.pixelSize: Math.round(win.brandSize * 0.2); font.letterSpacing: Math.round(win.brandSize * 0.035)
        }
    }

    // ---- the clock, under the logo -----------------------------------------------
    Column {
        id: clockColumn
        anchors { horizontalCenter: parent.horizontalCenter; top: brand.bottom; topMargin: Math.round(win.brandSize * 0.12) }
        spacing: 4
        scale: win.textScale; transformOrigin: Item.Top
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: Greeter.timeText; color: win.ink; style: Text.Raised; styleColor: win.lift; font.family: win.displayFont; font.pixelSize: Theme.fs(72); font.weight: Font.Medium; font.letterSpacing: -1 }
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: Greeter.dateText; color: win.inkMuted; style: Text.Raised; styleColor: win.lift; font.family: win.t.font; font.pixelSize: Theme.fs(18) }
    }

    // ---- top right: network and battery -------------------------------------------
    Row {
        anchors { right: parent.right; rightMargin: 40; top: parent.top; topMargin: 40 }
        spacing: 16
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: Greeter.battery.present === true
                text: Say.digits((Greeter.battery.percent || 0) + "%")
                color: win.inkMuted; style: Text.Raised; styleColor: win.lift; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: Greeter.network.up ? qsTr("Online") : qsTr("Offline")
                color: win.inkMuted; style: Text.Raised; styleColor: win.lift; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: Greeter.keyboardLayout
                color: win.inkMuted; style: Text.Raised; styleColor: win.lift; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
        }
    }

    // ---- an alarm ringing for someone who isn't logged in: the time only (Zirah Clocks)
    Rectangle {
        id: alarmCard
        readonly property var due: GreeterAlarm.due
        visible: due.key !== undefined
        anchors.horizontalCenter: parent.horizontalCenter
        // Under the clock and the date; the sign-in card moves down while it rings
        anchors.top: clockColumn.bottom; anchors.topMargin: 18
        width: 360 * win.textScale; height: alarmCol.implicitHeight + 30
        radius: 16
        color: Qt.rgba(0.95, 0.96, 0.97, 0.97)
        Accessible.role: Accessible.AlertMessage
        Accessible.name: qsTr("Alarm %1").arg(Say.date(new Date((due.at || 0) * 1000), "HH:mm"))
        Column {
            id: alarmCol
            x: 16; y: 15; width: parent.width - 32
            spacing: 10
            Row {
                spacing: 10
                Text { text: Say.date(new Date((alarmCard.due.at || 0) * 1000), "HH:mm"); color: "#111827"; font.family: win.t.font; font.pixelSize: Theme.fs(30); font.weight: Font.Bold }
                Text { anchors.verticalCenter: parent.verticalCenter; text: alarmCard.due.timer ? qsTr("A timer is ringing") : qsTr("An alarm is ringing"); color: "#4B5563"; font.family: win.t.font; font.pixelSize: Theme.fs(13) }
            }
            Row {
                width: parent.width; spacing: 10
                Rectangle {
                    width: parent.width - 110 - 10; height: 38; radius: 9; color: "#2563EB"
                    Text { anchors.centerIn: parent; text: qsTr("Snooze 9 min"); color: "#FFFFFF"; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    MouseArea { anchors.fill: parent; onClicked: GreeterAlarm.snooze() }
                    Accessible.role: Accessible.Button; Accessible.name: qsTr("Snooze")
                }
                Rectangle {
                    width: 110; height: 38; radius: 9; color: "#FFFFFF"; border.width: 1; border.color: "#D1D5DB"
                    Text { anchors.centerIn: parent; text: qsTr("Stop"); color: "#111827"; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    MouseArea { anchors.fill: parent; onClicked: GreeterAlarm.stop() }
                    Accessible.role: Accessible.Button; Accessible.name: qsTr("Stop")
                }
            }
        }
    }

    // ---- centre: the sign-in card --------------------------------------------------
    Rectangle {
        id: card
        visible: !win.lentWays
        anchors.centerIn: parent
        // Below the clock, or a ringing alarm's card under it
        readonly property real below: alarmCard.visible ? alarmCard.y + alarmCard.height + 20
                                                        : clockColumn.y + clockColumn.height * clockColumn.scale + 28
        anchors.verticalCenterOffset: Math.max(20, below - (win.height - height) / 2)
        width: 340 * win.textScale
        height: cardColumn.implicitHeight + 48
        radius: 16
        gradient: Gradient {
            GradientStop { position: 0; color: win.plateTop }
            GradientStop { position: 1; color: win.plateBottom }
        }
        border.width: 1; border.color: win.rule
        // its top edge catching the light
        Rectangle { x: 16; y: 1; width: parent.width - 32; height: 1; color: Qt.rgba(1, 1, 1, 0.10) }
        MouseArea { anchors.fill: parent }   // clicks on the card stay on it

        Column {
            id: cardColumn
            x: 24; y: 24
            width: parent.width - 48
            spacing: 12

            // Other people, when there are several
            Flow {
                visible: Greeter.users.length > 1
                width: parent.width
                spacing: 6
                Repeater {
                    model: Greeter.users
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        height: 26; width: personText.implicitWidth + 20; radius: 13
                        color: index === win.userIndex ? win.picked : win.chip
                        border.width: 1; border.color: index === win.userIndex ? win.blueEdge : win.rule
                        Text { id: personText; anchors.centerIn: parent; text: modelData.fullName; color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
                        MouseArea { anchors.fill: parent; onClicked: { win.userIndex = index; Greeter.cancel(); password.text = ""; Greeter.prepare(win.user.name); password.forceActiveFocus() } }
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.fullName
                    }
                }
            }

            // The picture in a gold ring; with fingers set up, a second ring
            // goes round it and a badge says a finger works here
            Item {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 104; height: 104
                Rectangle {
                    id: fingerRing
                    anchors.centerIn: parent
                    width: 104; height: 104; radius: 52
                    color: "transparent"
                    visible: win.fingerOn
                    border.width: 2
                    border.color: win.fingerInk
                    opacity: Greeter.finger === "waiting" ? 0.9 : 1
                    SequentialAnimation on opacity {
                        running: Greeter.finger === "waiting" && !Rest.dark   // (no breathing in the dark: rest.h)
                        loops: Animation.Infinite
                        NumberAnimation { to: 0.35; duration: Theme.durBreath; easing.type: Easing.InOutSine }
                        NumberAnimation { to: 0.9; duration: Theme.durBreath; easing.type: Easing.InOutSine }
                    }
                }
            Rectangle {
                anchors.centerIn: parent
                width: 84; height: 84; radius: 42
                gradient: Gradient {
                    orientation: Gradient.Vertical
                    GradientStop { position: 0; color: "#A8C8EF" }
                    GradientStop { position: 0.55; color: "#5B8BC4" }
                    GradientStop { position: 1; color: "#2F6296" }
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: 76; height: 76; radius: 38
                    gradient: Gradient {
                        GradientStop { position: 0; color: "#757E89" }
                        GradientStop { position: 1; color: "#616973" }
                    }
                    Text {
                        anchors.centerIn: parent
                        visible: !win.user.picture
                        text: (win.user.fullName || "?").split(" ").filter(w => w).slice(0, 2).map(w => w[0].toUpperCase()).join("")
                        color: win.ink
                        font.family: win.t.font; font.pixelSize: Theme.fs(28); font.weight: Font.DemiBold
                    }
                    // Their own picture (Control Panel › Users), round already
                    Image {
                        anchors.fill: parent
                        visible: !!win.user.picture
                        source: win.user.picture || ""
                        sourceSize: Qt.size(152, 152)
                        smooth: true
                        asynchronous: false
                    }
                }
            }
                // The badge: a finger works (gold), not now (a lock)
                Rectangle {
                    visible: win.fingerOn || Greeter.fingerNote !== ""
                    x: 72; y: 72
                    width: 28; height: 28; radius: 14
                    color: win.fingerOn ? win.fingerInk : win.well
                    border.width: 2; border.color: win.plateTop
                    PathIcon {
                        anchors.centerIn: parent; size: 16; lineWidth: 2
                        path: win.fingerOn ? win.fingerPath : "M7 11h10v8H7z M9 11V8a3 3 0 0 1 6 0v3"
                        color: win.fingerOn ? win.well : win.inkMuted
                    }
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: win.user.fullName
                color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
            }

            // Password, with a gold edge
            Rectangle {
                id: field
                width: parent.width; height: 42
                radius: 9
                color: win.well
                border.width: 1; border.color: win.blueEdge
                Rectangle { anchors.fill: parent; anchors.margins: -4; radius: 13; color: "transparent"; border.width: 3; border.color: Qt.rgba(156 / 255, 192 / 255, 236 / 255, password.activeFocus ? 0.30 : 0) }
                // Shake on a wrong password
                SequentialAnimation on x {
                    id: shake
                    running: false
                    NumberAnimation { to: 6; duration: 50 } NumberAnimation { to: -6; duration: 50 } NumberAnimation { to: 4; duration: 50 } NumberAnimation { to: 0; duration: 50 }
                }
                TextInput {
                    id: password
                    anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14
                    verticalAlignment: TextInput.AlignVCenter
                    echoMode: Greeter.state === "prompt" && Greeter.prompt !== "" ? TextInput.Normal : TextInput.Password
                    passwordCharacter: "•"
                    color: win.ink; selectionColor: win.accentLight; selectedTextColor: win.accentInk
                    font.family: win.t.font; font.pixelSize: Theme.fs(15)
                    focus: true
                    enabled: Greeter.state !== "busy" && Greeter.state !== "starting" && Greeter.users.length > 0
                    onAccepted: win.submit()
                    Keys.onEscapePressed: { text = ""; Greeter.cancel(); Greeter.prepare(win.user.name) }
                    Accessible.name: qsTr("Password")
                    Text {
                        visible: password.text === ""
                        anchors.verticalCenter: parent.verticalCenter
                        text: Greeter.state === "prompt" && Greeter.prompt !== "" ? Greeter.prompt
                            : (win.fingerOn && Greeter.finger !== "password" ? qsTr("Password, or touch the reader") : qsTr("Password"))
                        color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(15)
                    }
                }
            }

            // Sign in: polished gold
            Rectangle {
                width: parent.width; height: 42
                radius: 9
                border.width: 1; border.color: win.accentDark
                opacity: password.enabled ? 1 : 0.6
                gradient: Gradient {
                    GradientStop { position: 0; color: signMouse.pressed ? "#2F6296" : win.accentLight }
                    GradientStop { position: 0.48; color: "#2F6296" }
                    GradientStop { position: 0.52; color: "#285484" }
                    GradientStop { position: 1; color: signMouse.containsMouse ? "#33689E" : win.accent }
                }
                Rectangle { x: 1; y: 1; width: parent.width - 2; height: 1; color: Qt.rgba(1, 1, 1, 0.16) }
                Text {
                    anchors.centerIn: parent
                    text: Greeter.state === "busy" ? qsTr("Checking…") : (Greeter.state === "starting" ? qsTr("Starting…") : qsTr("Sign in"))
                    color: win.accentInk; font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                }
                MouseArea { id: signMouse; anchors.fill: parent; hoverEnabled: true; onClicked: win.submit() }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Sign in")
            }

            // What's happening: the finger, or why the password this time
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                width: Math.min(implicitWidth, parent.width)
                PathIcon {
                    id: statusIcon
                    anchors.verticalCenter: parent.verticalCenter
                    visible: win.fingerLine !== ""
                    size: 16; lineWidth: 2
                    path: Greeter.finger === "missed" || Greeter.finger === "retry" ? "M12 4l9 16H3z M12 10v4 M12 17h.01"
                        : win.fingerOn ? win.fingerPath : "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 8h.01 M11 12h1v5h1"
                    color: Greeter.finger === "missed" || Greeter.finger === "retry" ? win.warn : (win.fingerOn ? win.ink : win.warn)
                }
                Text {
                    width: Math.min(implicitWidth, cardColumn.width - (statusIcon.visible ? 24 : 0))
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: Greeter.state === "error" ? Greeter.message
                        : (Greeter.state === "starting" ? qsTr("Starting…")
                        : (Greeter.users.length === 0 ? qsTr("No accounts yet")
                        : (win.fingerLine !== "" ? win.fingerLine : qsTr("Keyboard") + " · " + Greeter.keyboardLayout)))
                    color: Greeter.state === "error" || Greeter.finger === "missed" ? (Greeter.finger === "missed" ? win.warn : win.warn)
                         : (win.fingerOn ? win.ink : (Greeter.fingerNote !== "" ? win.warn : win.inkMuted))
                    font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            // Three tries on this screen
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: Greeter.fingerTries > 0 && win.fingerOn
                spacing: 5
                Repeater {
                    model: 3
                    delegate: Rectangle {
                        required property int index
                        anchors.verticalCenter: parent.verticalCenter
                        width: 10; height: 10; radius: 5
                        color: index < Greeter.fingerTries ? win.warn : "transparent"
                        border.width: index < Greeter.fingerTries ? 0 : 1.5
                        border.color: win.rule
                    }
                }
                Text { text: qsTr("tries on this screen"); color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(11) }
            }
        }
    }


    // ---- Lend it safely: after a restart while it's lent, two ways in ----------------
    component SteelButton: Rectangle {
        id: sb
        property string label: ""
        property string icon: ""
        property bool filled: true
        property bool active: true
        signal clicked()
        implicitWidth: sbRow.implicitWidth + 28
        height: 36; radius: 9
        border.width: 1; border.color: filled ? win.accentDark : win.rule
        opacity: active ? 1 : 0.6
        color: filled ? win.accent : (sbMouse.containsMouse ? win.chipHover : win.chip)
        gradient: filled ? steelBlue : null
        Gradient {
            id: steelBlue
            GradientStop { position: 0; color: sbMouse.pressed ? "#2F6296" : win.accentLight }
            GradientStop { position: 0.48; color: "#2F6296" }
            GradientStop { position: 0.52; color: "#285484" }
            GradientStop { position: 1; color: sbMouse.containsMouse ? "#33689E" : win.accent }
        }
        Row {
            id: sbRow
            anchors.centerIn: parent; spacing: 6
            PathIcon { visible: sb.icon !== ""; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.2; path: sb.icon; color: sb.filled ? win.accentInk : win.ink }
            Text { anchors.verticalCenter: parent.verticalCenter; text: sb.label; color: sb.filled ? win.accentInk : win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
        }
        MouseArea { id: sbMouse; anchors.fill: parent; hoverEnabled: true; enabled: sb.active; onClicked: sb.clicked() }
        Accessible.role: Accessible.Button
        Accessible.name: label
    }
    component SteelField: Rectangle {
        id: sf
        property alias input: sfInput
        property string placeholder: ""
        signal accepted()
        height: 40; radius: 9
        color: win.well
        border.width: 1; border.color: win.blueEdge
        Rectangle { anchors.fill: parent; anchors.margins: -4; radius: 13; color: "transparent"; border.width: 3; border.color: Qt.rgba(156 / 255, 192 / 255, 236 / 255, sfInput.activeFocus ? 0.30 : 0) }
        TextInput {
            id: sfInput
            anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14
            verticalAlignment: TextInput.AlignVCenter
            echoMode: TextInput.Password
            passwordCharacter: "•"
            color: win.ink; selectionColor: win.accentLight; selectedTextColor: win.accentInk
            font.family: win.t.font; font.pixelSize: Theme.fs(15)
            enabled: Greeter.state !== "busy" && Greeter.state !== "starting"
            onAccepted: sf.accepted()
            Keys.onEscapePressed: { text = ""; win.lentChosen = "" }
            Accessible.name: sf.placeholder
            Text {
                visible: sfInput.text === ""
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width; elide: Text.ElideRight
                text: sf.placeholder
                color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(15)
            }
        }
    }
    // One way in: who, what it does, its button
    component WayIn: Item {
        id: way
        property string name: ""
        property string line: ""
        property bool brassy: false
        property string picture: ""
        default property alias button: buttonSlot.data
        width: parent ? parent.width : 0
        height: 52
        Rectangle {
            id: wayPic
            anchors.verticalCenter: parent.verticalCenter
            width: 36; height: 36; radius: 18
            gradient: Gradient {
                GradientStop { position: 0; color: way.brassy ? win.brassLight : "#E2E8F0" }
                GradientStop { position: 0.5; color: way.brassy ? win.brassLight : "#94A3B8" }
                GradientStop { position: 1; color: way.brassy ? win.brass : "#475569" }
            }
            Text {
                anchors.centerIn: parent
                visible: !way.picture
                text: win.initials(way.name)
                color: "#FFFFFF"; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
            }
            Image { anchors.fill: parent; visible: !!way.picture; source: way.picture; sourceSize: Qt.size(72, 72); smooth: true }
        }
        Column {
            anchors { left: wayPic.right; leftMargin: 10; right: buttonSlot.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
            Text { width: parent.width; elide: Text.ElideRight; text: way.name; color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
            Text { width: parent.width; elide: Text.ElideRight; text: way.line; color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
        }
        Item {
            id: buttonSlot
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            width: childrenRect.width; height: childrenRect.height
        }
    }
    Rectangle {
        id: lentCard
        visible: win.lentWays
        anchors.centerIn: parent
        readonly property real below: alarmCard.visible ? alarmCard.y + alarmCard.height + 20
                                                        : clockColumn.y + clockColumn.height * clockColumn.scale + 28
        anchors.verticalCenterOffset: Math.max(20, below - (win.height - height) / 2)
        width: 380 * win.textScale
        height: lentColumn.implicitHeight + 40
        radius: 16
        gradient: Gradient {
            GradientStop { position: 0; color: win.plateTop }
            GradientStop { position: 1; color: win.plateBottom }
        }
        border.width: 1; border.color: win.rule
        MouseArea { anchors.fill: parent }
        Column {
            id: lentColumn
            x: 20; y: 20
            width: parent.width - 40
            spacing: 6
            Row {
                spacing: 8
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2; color: win.inkMuted; path: "M12 4a3.6 3.6 0 1 0 0.01 0 M5 20c.7-4 3.4-6 7-6s6.3 2 7 6" }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("After a restart while it’s lent"); color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: win.lentCanContinue ? qsTr("The sign-in screen offers just two ways in:")
                    : (Lend.state === "restarted" ? qsTr("%1’s desktop couldn’t come back.").arg(Lend.name) + " " : "")
                      + qsTr("Only %1 can sign in now, and that takes it back.").arg(Lend.ownerFirst)
                color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
            }
            Item { width: 1; height: 2 }
            Rectangle { width: parent.width; height: 1; color: win.rule }
            // The borrower: their desktop, as they left it (their PIN, if they chose one)
            WayIn {
                visible: win.lentCanContinue
                name: Lend.name
                line: win.lentLine()
                brassy: true
                SteelButton {
                    filled: false; icon: win.arrowPath
                    label: win.lentChosen === "borrower" && Greeter.state === "busy" ? qsTr("Checking…")
                         : (win.lentChosen === "borrower" && Greeter.state === "starting" ? qsTr("Starting…") : qsTr("Continue"))
                    active: Greeter.state !== "busy" && Greeter.state !== "starting"
                    onClicked: win.lentContinue()
                }
            }
            SteelField {
                id: lentPinField
                visible: win.lentCanContinue && win.lentChosen === "borrower"
                width: parent.width
                placeholder: qsTr("%1’s PIN").arg(Lend.name)
                onAccepted: win.lentContinue()
            }
            Item { visible: win.lentCanContinue && win.lentChosen === "borrower"; width: 1; height: 4 }
            Rectangle { visible: win.lentCanContinue; width: parent.width; height: 1; color: win.rule }
            // The owner: their password ends the lending, then they sign in
            WayIn {
                name: Lend.ownerFirst
                line: qsTr("Takes it back")
                picture: win.ownerAccount.picture || ""
                SteelButton {
                    icon: win.keyPath
                    label: win.lentChosen === "owner" && Greeter.state === "busy" ? qsTr("Checking…")
                         : (win.lentChosen === "owner" && Greeter.state === "starting" ? qsTr("Starting…") : qsTr("Take it back", "the lent computer"))
                    active: Greeter.state !== "busy" && Greeter.state !== "starting"
                    onClicked: win.lentTakeBack()
                }
            }
            SteelField {
                id: lentOwnerField
                visible: win.lentChosen === "owner"
                width: parent.width
                placeholder: qsTr("Password")
                onAccepted: win.lentTakeBack()
            }
            // Why not: PAM's word, or zirah-lendd's
            Text {
                visible: Greeter.state === "error" && win.lentChosen !== "" && Greeter.message !== ""
                width: parent.width; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                topPadding: 4
                text: Greeter.message
                color: win.warn; font.family: win.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    // ---- bottom left: the build -----------------------------------------------------
    Rectangle {
        anchors { left: parent.left; leftMargin: 40; bottom: parent.bottom; bottomMargin: 32 }
        width: buildRow.implicitWidth + 28; height: 30; radius: 15
        color: win.chip; border.width: 1; border.color: win.rule
        Row {
            id: buildRow
            anchors.centerIn: parent; spacing: 8
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: 4; color: Greeter.developmentBuild ? win.warn : "#4ADE80" }
            Text { text: Greeter.developmentBuild ? Greeter.version + " · " + qsTr("test account enabled") : Greeter.version; color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
        }
    }

    // ---- bottom right: accessibility and power ---------------------------------------
    component RoundButton: Rectangle {
        id: rb
        property string icon: ""
        property string label: ""
        property string tip: label          // what a click does, after a short hover
        property bool on: false
        signal clicked()
        width: 40; height: 40; radius: 20
        color: on ? win.picked : (rbMouse.containsMouse ? win.chipHover : win.chip)
        border.width: 1; border.color: on ? win.blueEdge : win.rule
        PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2; path: rb.icon; color: win.ink }
        MouseArea { id: rbMouse; anchors.fill: parent; hoverEnabled: true; onClicked: rb.clicked() }
        HoverTip { target: rb; hovered: rbMouse.containsMouse; text: rb.tip }
        Accessible.role: Accessible.Button
        Accessible.name: label
    }
    Row {
        id: corner
        anchors { right: parent.right; rightMargin: 40; bottom: parent.bottom; bottomMargin: 28 }
        spacing: 10
        RoundButton {
            label: qsTr("Accessibility"); on: win.menu === "a11y"
            icon: "M12 4a1.5 1.5 0 1 0 0 3a1.5 1.5 0 1 0 0-3z M5 9l7 1 7-1 M12 10v4 M9 21l3-7 3 7"
            onClicked: win.menu = win.menu === "a11y" ? "" : "a11y"
        }
        RoundButton {
            label: qsTr("Shut down"); on: win.menu === "power"
            tip: qsTr("Restart or shut down")
            icon: "M12 3v9 M6.3 7.3a8 8 0 1 0 11.4 0"
            onClicked: win.menu = win.menu === "power" ? "" : "power"
        }
    }

    // Menus in dark steel
    component SteelPanel: Rectangle {
        radius: 12
        color: "#4A515A"
        border.width: 1; border.color: win.rule
        MouseArea { anchors.fill: parent }
    }
    SteelPanel {
        visible: win.menu === "power"
        anchors { right: corner.right; bottom: corner.top; bottomMargin: 10 }
        width: 200; height: 84
        Column {
            anchors.fill: parent; anchors.margins: 6
            Repeater {
                model: [{ label: qsTr("Restart"), act: () => Greeter.restart() }, { label: qsTr("Shut down"), act: () => Greeter.shutDown() }]
                delegate: Rectangle {
                    required property var modelData
                    width: parent.width; height: 36; radius: 7
                    color: pm.containsMouse ? win.hover : "transparent"
                    Text { x: 12; anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(14) }
                    MouseArea { id: pm; anchors.fill: parent; hoverEnabled: true; onClicked: { win.menu = ""; modelData.act() } }
                }
            }
        }
    }
    SteelPanel {
        visible: win.menu === "a11y"
        anchors { right: corner.right; rightMargin: 50; bottom: corner.top; bottomMargin: 10 }
        width: 300; height: 116
        Column {
            anchors.fill: parent; anchors.margins: 14
            Repeater {
                model: [{ label: qsTr("Larger text"), hint: qsTr("Makes this screen easier to read"), key: "large" }, { label: qsTr("High contrast"), hint: qsTr("Darkens the background behind text"), key: "contrast" }]
                delegate: Item {
                    id: a11yRow
                    required property var modelData
                    readonly property bool on: modelData.key === "large" ? win.largeText : win.highContrast
                    width: parent.width; height: 44
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 52
                        Text { text: a11yRow.modelData.label; color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                        Text { text: a11yRow.modelData.hint; color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    // A gold switch
                    Rectangle {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: 40; height: 22; radius: 11
                        color: a11yRow.on ? win.accentLight : win.well
                        border.width: 1; border.color: a11yRow.on ? win.blueEdge : win.rule
                        Rectangle { width: 16; height: 16; radius: 8; y: 3; x: a11yRow.on ? 21 : 3; color: a11yRow.on ? win.accentInk : "#C9D0D8" }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: { if (a11yRow.modelData.key === "large") win.largeText = !win.largeText; else win.highContrast = !win.highContrast }
                        }
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: a11yRow.modelData.label
                        Accessible.checked: a11yRow.on
                    }
                }
            }
        }
    }

    // Open the first person's sign-in at once, so a finger works before anything is typed
    // (not after a restart while it's lent: then only the two ways in)
    Component.onCompleted: if (Greeter.users.length > 0 && !win.lentWays) Greeter.prepare(win.user.name)

    function submit() {
        if (Greeter.state === "busy" || Greeter.state === "starting") return
        if (Greeter.state === "prompt") { Greeter.answer(password.text); password.text = ""; return }
        if (password.text === "") return
        Greeter.login(win.user.name, password.text)
        password.text = ""
    }
    Connections {
        target: Greeter
        function onStateChanged() {
            if (Greeter.state !== "error") return
            // A try on the two ways in went wrong: they're offered again, if still lent
            if (win.lentActing) win.lentActing = false
            if (win.lentWays) {
                if (win.lentChosen === "borrower") lentPinField.input.forceActiveFocus()
                else if (win.lentChosen === "owner") lentOwnerField.input.forceActiveFocus()
                return
            }
            shake.restart(); password.forceActiveFocus()
        }
    }

    // ---- nobody at it: darker after a minute, then the screen goes off (rest.h).
    // Over everything; it takes no clicks, and a key or the pointer lifts it.
    Rectangle {
        anchors.fill: parent
        z: 1000
        color: "#000000"
        opacity: Rest.dark ? 0.55 : 0
        visible: opacity > 0
        Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: 600; easing.type: Easing.InOutQuad } }
    }
    Connections {
        target: Rest
        // Menus close in the dark (a click that turns the screen on lands nowhere: rest.cpp)
        function onChanged() { if (Rest.dark) win.menu = "" }
        // Back: the crest flashes its three again
        function onWoke() { crest.flash() }
    }
    Connections {
        target: GreeterAlarm
        // An alarm rings for someone who isn't logged in: the screen comes on for it
        function onChanged() { if (GreeterAlarm.due.key !== undefined) Rest.wake() }
    }
}
