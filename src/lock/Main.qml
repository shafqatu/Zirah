import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Lock

// The lock screen, drawn like the login screen (Morning steel, the same in
// every theme): the clock with "Locked", the person's picture in its ring, a
// field that takes the password or a touch of the reader, and the count of
// notifications (never what they say). One window per screen; the card is on
// the first.
Window {
    id: win
    property bool primary: true
    visible: false
    color: "#EEF2F7"
    title: qsTr("Locked")
    readonly property var t: Theme.t
    property bool largeText: false
    property bool highContrast: false
    property string menu: ""              // "", "restart", "power", "a11y"
    property bool keysShown: false        // the lock screen's own keyboard
    readonly property real textScale: largeText ? 1.12 : 1

    // Morning steel (10 Dec 2026, the person's pick of four light looks):
    // white light on brushed steel, dark steel ink, a steel-blue accent
    readonly property color ink: "#1B2633"
    readonly property color inkMuted: highContrast ? "#1B2633" : "#5A6880"
    readonly property color rule: "#D3DCE8"
    readonly property color chip: Qt.rgba(1, 1, 1, 0.72)
    readonly property color accent: "#2B5A8A"
    readonly property color accentLight: "#3E73A8"
    readonly property color accentDark: "#1E4266"
    readonly property color accentInk: "#FFFFFF"
    readonly property color warn: "#B45309"
    readonly property string displayFont: "Sora"

    // Fingers: the finger broker's word, through PAM's step
    readonly property bool fingerOn: Lock.finger !== "" && Lock.finger !== "password"
    readonly property color fingerInk: Lock.finger === "missed" || Lock.finger === "retry" ? warn : (Lock.finger === "matched" ? "#15803D" : accent)
    readonly property string fingerPath: "M12 10.8v4.2 M9.2 9.6a2.9 2.9 0 0 1 5.6 0v6.2 M14.8 18.6a6.6 6.6 0 0 1-.7 1.7 M6.6 15.2V9.8a5.4 5.4 0 0 1 10.8 0v2.4 M9.2 13.4v2.8a5 5 0 0 0 1.4 3.4 M4 12.4V9.8a8 8 0 0 1 16 0v3 M5.8 4.6a10.2 10.2 0 0 1 12.4 0"
    readonly property string lockPath: "M7 11h10v8H7z M9 11V8a3 3 0 0 1 6 0v3"
    readonly property string fingerLine: {
        const f = Lock.finger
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
                  "remote": qsTr("Someone is connected from another computer: type your password.") })[Lock.fingerNote] || ""
    }

    Image {
        anchors.fill: parent
        source: "file:///usr/share/zirah/login.png"
        fillMode: Image.PreserveAspectCrop
        sourceSize.width: Math.round(win.width * Screen.devicePixelRatio); sourceSize.height: Math.round(win.height * Screen.devicePixelRatio)
    }
    // Pictures for the docs have no login.png on the Mac side: steel lit from above
    Rectangle {
        anchors.fill: parent
        z: -1
        gradient: Gradient {
            GradientStop { position: 0; color: "#F8FAFC" }
            GradientStop { position: 0.6; color: "#E9EEF5" }
            GradientStop { position: 1; color: "#DFE7F1" }
        }
    }
    Rectangle { anchors.fill: parent; visible: win.highContrast; color: Qt.rgba(1, 1, 1, 0.6) }
    MouseArea { anchors.fill: parent; onClicked: win.menu = "" }

    // ---- top: "Locked", the clock and the date ------------------------------------------
    Column {
        id: topInfo
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 44 }
        spacing: 6
        scale: win.textScale; transformOrigin: Item.Top
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: lockedRow.implicitWidth + 22; height: 26; radius: 13
            color: win.chip; border.width: 1; border.color: win.rule
            Row {
                id: lockedRow
                anchors.centerIn: parent; spacing: 6
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; path: win.lockPath; color: win.inkMuted }
                Text { text: qsTr("Locked"); color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
            }
        }
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: Lock.timeText; color: win.ink; font.family: win.displayFont; font.pixelSize: Theme.fs(76); font.weight: Font.Medium; font.letterSpacing: -1 }
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: Lock.dateText; color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(18) }
        // How many notifications came while locked: a count only
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: Lock.notifications > 0
            width: noteText.implicitWidth + 22; height: 24; radius: 12
            color: win.chip; border.width: 1; border.color: win.rule
            Text {
                id: noteText
                anchors.centerIn: parent
                text: Lock.notifications === 1 ? qsTr("1 notification") : qsTr("%1 notifications").arg(Lock.notifications)
                color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        // From phones (Zirah Phone): a count per phone, the text hidden
        Repeater {
            model: Lock.phoneCounts
            delegate: Rectangle {
                required property var modelData
                anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
                width: phoneText.implicitWidth + 22; height: 24; radius: 12
                color: win.chip; border.width: 1; border.color: win.rule
                Text {
                    id: phoneText
                    anchors.centerIn: parent
                    text: qsTr("%1 from %2 · text hidden").arg(modelData.count).arg(modelData.phone)
                    color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
    }

    // ---- top right: battery, network, keyboard ----------------------------------------
    Row {
        anchors { right: parent.right; rightMargin: 40; top: parent.top; topMargin: 40 }
        spacing: 12
        Text { visible: Lock.battery.present === true; text: Say.digits((Lock.battery.percent || 0) + "%"); color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(13) }
        Text { text: Lock.network.up ? qsTr("Online") : qsTr("Offline"); color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(13) }
        Text { text: Lock.keyboardLayout; color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
    }

    // ---- an alarm or timer ringing (Zirah Clocks): Snooze and Stop, no password ----------
    Rectangle {
        id: alarmCard
        readonly property var r: LockAlarm.ring
        visible: win.primary && r.key !== undefined
        anchors.horizontalCenter: parent.horizontalCenter
        // Under the clock and the date; the person's card moves down while it rings
        anchors.top: topInfo.bottom; anchors.topMargin: 18
        width: 400 * win.textScale; height: alarmCol.implicitHeight + 32
        radius: 16
        color: Qt.rgba(1, 1, 1, 0.97)
        border.width: 1; border.color: win.rule
        Accessible.role: Accessible.AlertMessage
        Accessible.name: (r.name || qsTr("Alarm")) + " " + Say.date(new Date(r.at || 0), "HH:mm")
        Column {
            id: alarmCol
            x: 16; y: 16; width: parent.width - 32
            spacing: 12
            Row {
                width: parent.width; spacing: 10
                FxIcon { iconId: "clocks"; size: 30; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    width: parent.width - 40 - waveRow.width - 10
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: alarmCard.r.kind === "timer" ? qsTr("%1: time’s up").arg(alarmCard.r.name || qsTr("Timer"))
                                                           : (alarmCard.r.name ? alarmCard.r.name + " · " : "") + Say.date(new Date(alarmCard.r.at || 0), "HH:mm")
                        color: "#111827"; font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
                    }
                    Text {
                        text: (alarmCard.r.kind === "timer" ? qsTr("Timer, ringing") : qsTr("Alarm, ringing")) + (alarmCard.r.soundName ? " · " + alarmCard.r.soundName : "")
                        color: "#4B5563"; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Row {
                    id: waveRow
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    property int beat: 0
                    Timer { interval: 130; repeat: true; running: alarmCard.visible; onTriggered: waveRow.beat++ }
                    Repeater {
                        model: 9
                        delegate: Rectangle {
                            required property int index
                            width: 3; radius: 1.5
                            height: 5 + 15 * Math.abs(Math.sin((index + waveRow.beat) * 0.8))
                            anchors.verticalCenter: parent.verticalCenter
                            color: "#2563EB"
                        }
                    }
                }
            }
            Row {
                width: parent.width; spacing: 10
                Rectangle {
                    width: parent.width - 120 - 10; height: 40; radius: 9
                    color: snoozeArea.containsMouse ? Qt.darker("#2563EB", 1.1) : "#2563EB"
                    Text {
                        anchors.centerIn: parent
                        text: alarmCard.r.kind === "timer" ? qsTr("+1 min") : qsTr("Snooze %1 min").arg(alarmCard.r.snoozeMin || 9)
                        color: "#FFFFFF"; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                    }
                    MouseArea { id: snoozeArea; anchors.fill: parent; hoverEnabled: true; onClicked: LockAlarm.snooze(alarmCard.r.key) }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Snooze")
                }
                Rectangle {
                    width: 120; height: 40; radius: 9
                    color: stopArea.containsMouse ? "#E5E7EB" : "#FFFFFF"
                    border.width: 1; border.color: "#D1D5DB"
                    Text { anchors.centerIn: parent; text: qsTr("Stop"); color: "#111827"; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    MouseArea { id: stopArea; anchors.fill: parent; hoverEnabled: true; onClicked: LockAlarm.stop(alarmCard.r.key) }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Stop")
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("No password needed to snooze or stop an alarm. Nothing else opens.")
                color: "#6B7280"; font.family: win.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }

    // ---- the card --------------------------------------------------------------------
    Rectangle {
        id: card
        visible: win.primary
        anchors.centerIn: parent
        // Below a ringing alarm's card, however tall the counts above it are
        // and above the screen keyboard, so the password's dots stay in sight
        anchors.verticalCenterOffset: Math.min(40 + (alarmCard.visible ? Math.max(0, alarmCard.y + alarmCard.height + 20 - (win.height - height) / 2 - 40) : 0),
                                               lockKeys.visible ? lockKeys.y - 16 - height / 2 - win.height / 2 : 100000)
        width: 340 * win.textScale
        height: cardColumn.implicitHeight + 48
        radius: 16
        gradient: Gradient {
            GradientStop { position: 0; color: "#FFFFFF" }
            GradientStop { position: 1; color: "#FBFCFE" }
        }
        border.width: 1; border.color: win.rule
        Rectangle { anchors.fill: parent; anchors.margins: 1; radius: 15; color: "transparent"; border.width: 1; border.color: Qt.rgba(1, 1, 1, 0) }
        MouseArea { anchors.fill: parent }

        Column {
            id: cardColumn
            x: 24; y: 24
            width: parent.width - 48
            spacing: 12

            // The picture, the finger's ring around it, and its badge
            Item {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 104; height: 104
                Rectangle {
                    anchors.centerIn: parent
                    width: 104; height: 104; radius: 52
                    color: "transparent"
                    visible: win.fingerOn
                    border.width: 2; border.color: win.fingerInk
                    SequentialAnimation on opacity {
                        running: Lock.finger === "waiting"
                        loops: Animation.Infinite
                        NumberAnimation { to: 0.35; duration: Theme.durBreath; easing.type: Easing.InOutSine }
                        NumberAnimation { to: 0.9; duration: Theme.durBreath; easing.type: Easing.InOutSine }
                    }
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: 84; height: 84; radius: 42
                    gradient: Gradient {
                        GradientStop { position: 0; color: win.accentLight }
                        GradientStop { position: 0.55; color: "#285484" }
                        GradientStop { position: 1; color: win.accentDark }
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: 76; height: 76; radius: 38
                        gradient: Gradient {
                            GradientStop { position: 0; color: "#EEF2F7" }
                            GradientStop { position: 1; color: "#D7E0EB" }
                        }
                        Text {
                            anchors.centerIn: parent
                            visible: !Lock.picture
                            text: (Lock.fullName || "?").split(" ").filter(w => w).slice(0, 2).map(w => w[0].toUpperCase()).join("")
                            color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(28); font.weight: Font.DemiBold
                        }
                        Image { anchors.fill: parent; visible: !!Lock.picture; source: Lock.picture || ""; sourceSize: Qt.size(152, 152); smooth: true }
                    }
                }
                Rectangle {
                    visible: win.fingerOn || Lock.fingerNote !== ""
                    x: 72; y: 72
                    width: 28; height: 28; radius: 14
                    color: win.fingerOn ? win.fingerInk : "#E6ECF3"
                    border.width: 2; border.color: "#FFFFFF"
                    PathIcon {
                        anchors.centerIn: parent; size: 16; lineWidth: 2
                        path: win.fingerOn ? win.fingerPath : win.lockPath
                        color: win.fingerOn ? win.accentInk : win.inkMuted
                    }
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: Lock.fullName
                color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
            }

            Rectangle {
                id: field
                width: parent.width; height: 42
                radius: 9
                color: "#FFFFFF"
                border.width: 1; border.color: win.accent
                Rectangle { anchors.fill: parent; anchors.margins: -4; radius: 13; color: "transparent"; border.width: 3; border.color: Qt.rgba(43 / 255, 90 / 255, 138 / 255, password.activeFocus ? 0.22 : 0) }
                SequentialAnimation on x {
                    id: shake
                    running: false
                    NumberAnimation { to: 6; duration: 50 } NumberAnimation { to: -6; duration: 50 } NumberAnimation { to: 4; duration: 50 } NumberAnimation { to: 0; duration: 50 }
                }
                TextInput {
                    id: password
                    anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14
                    verticalAlignment: TextInput.AlignVCenter
                    echoMode: TextInput.Password
                    passwordCharacter: "•"
                    color: win.ink; selectionColor: win.accent; selectedTextColor: win.accentInk
                    font.family: win.t.font; font.pixelSize: Theme.fs(15)
                    focus: win.primary
                    enabled: Lock.state !== "busy" && Lock.state !== "unlocking"
                    onAccepted: win.submit()
                    Keys.onEscapePressed: text = ""
                    Accessible.name: qsTr("Password")
                    Text {
                        visible: password.text === ""
                        anchors.verticalCenter: parent.verticalCenter
                        text: win.fingerOn ? qsTr("Password, or touch the reader") : qsTr("Password")
                        color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(15)
                    }
                }
            }

            Rectangle {
                width: parent.width; height: 42
                radius: 9
                border.width: 1; border.color: win.accentDark
                opacity: password.enabled ? 1 : 0.6
                gradient: Gradient {
                    GradientStop { position: 0; color: unlockMouse.pressed ? "#2F6296" : win.accentLight }
                    GradientStop { position: 0.48; color: "#2F6296" }
                    GradientStop { position: 0.52; color: "#285484" }
                    GradientStop { position: 1; color: unlockMouse.containsMouse ? "#33689E" : win.accent }
                }
                Rectangle { x: 1; y: 1; width: parent.width - 2; height: 1; color: Qt.rgba(1, 1, 1, 0.16) }
                Text {
                    anchors.centerIn: parent
                    text: Lock.state === "busy" ? qsTr("Checking…") : (Lock.state === "unlocking" ? qsTr("Unlocking…") : qsTr("Unlock"))
                    color: win.accentInk; font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                }
                MouseArea { id: unlockMouse; anchors.fill: parent; hoverEnabled: true; onClicked: win.submit() }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Unlock")
            }

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                width: Math.min(implicitWidth, parent.width)
                PathIcon {
                    id: statusIcon
                    anchors.verticalCenter: parent.verticalCenter
                    visible: Lock.state !== "error" && win.fingerLine !== ""
                    size: 16; lineWidth: 2
                    path: Lock.finger === "missed" || Lock.finger === "retry" ? "M12 4l9 16H3z M12 10v4 M12 17h.01"
                        : win.fingerOn ? win.fingerPath : "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 8h.01 M11 12h1v5h1"
                    color: Lock.finger === "missed" || Lock.finger === "retry" ? win.warn : (win.fingerOn ? win.ink : win.warn)
                }
                Text {
                    width: Math.min(implicitWidth, cardColumn.width - (statusIcon.visible ? 24 : 0))
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: Lock.state === "error" ? Lock.message : (win.fingerLine !== "" ? win.fingerLine : qsTr("Type your password to unlock"))
                    color: Lock.state === "error" ? win.warn : (Lock.finger === "missed" ? win.warn : (win.fingerOn ? win.ink : (Lock.fingerNote !== "" ? win.warn : win.inkMuted)))
                    font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: Lock.fingerTries > 0 && win.fingerOn
                spacing: 5
                Repeater {
                    model: 3
                    delegate: Rectangle {
                        required property int index
                        anchors.verticalCenter: parent.verticalCenter
                        width: 10; height: 10; radius: 5
                        color: index < Lock.fingerTries ? win.warn : "transparent"
                        border.width: index < Lock.fingerTries ? 0 : 1.5
                        border.color: "#94A3B8"
                    }
                }
                Text { text: qsTr("tries on this screen"); color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(11) }
            }
        }
    }

    // ---- bottom left: the build ---------------------------------------------------------
    Rectangle {
        visible: win.primary
        anchors { left: parent.left; leftMargin: 40; bottom: parent.bottom; bottomMargin: 32 }
        width: buildRow.implicitWidth + 28; height: 30; radius: 15
        color: win.chip; border.width: 1; border.color: win.rule
        Row {
            id: buildRow
            anchors.centerIn: parent; spacing: 8
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: 4; color: "#15803D" }
            Text { text: Lock.version; color: win.inkMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
        }
    }

    // ---- bottom right: accessibility, restart, shut down --------------------------------
    component RoundButton: Rectangle {
        id: rb
        property string icon: ""
        property string label: ""
        property bool on: false
        signal clicked()
        width: 40; height: 40; radius: 20
        color: on ? Qt.rgba(43 / 255, 90 / 255, 138 / 255, 0.22) : (rbMouse.containsMouse ? "#FFFFFF" : win.chip)
        border.width: 1; border.color: on ? win.accent : win.rule
        PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2; path: rb.icon; color: win.ink }
        MouseArea { id: rbMouse; anchors.fill: parent; hoverEnabled: true; onClicked: rb.clicked() }
        Accessible.role: Accessible.Button
        Accessible.name: label
    }
    Row {
        id: corner
        visible: win.primary
        anchors { right: parent.right; rightMargin: 40; bottom: parent.bottom; bottomMargin: 28 }
        spacing: 10
        RoundButton {
            label: qsTr("Accessibility"); on: win.menu === "a11y"
            icon: "M12 4a1.5 1.5 0 1 0 0 3a1.5 1.5 0 1 0 0-3z M5 9l7 1 7-1 M12 10v4 M9 21l3-7 3 7"
            onClicked: win.menu = win.menu === "a11y" ? "" : "a11y"
        }
        // The lock screen's own on-screen keyboard (Accessibility's "a11y.osk")
        RoundButton {
            visible: Lock.keyboardButton
            label: qsTr("On-screen keyboard"); on: win.keysShown
            icon: "M3 7h18v11H3z M6 10h.01 M10 10h.01 M14 10h.01 M18 10h.01 M7 14h10"
            onClicked: { win.keysShown = !win.keysShown; password.forceActiveFocus() }
        }
        RoundButton {
            label: qsTr("Restart"); on: win.menu === "restart"
            icon: "M4 12a8 8 0 1 0 2.4-5.7 M4 4v4h4"
            onClicked: win.menu = win.menu === "restart" ? "" : "restart"
        }
        RoundButton {
            label: qsTr("Shut down"); on: win.menu === "power"
            icon: "M12 3v9 M6.3 7.3a8 8 0 1 0 11.4 0"
            onClicked: win.menu = win.menu === "power" ? "" : "power"
        }
    }

    component SteelPanel: Rectangle {
        radius: 12
        color: "#FFFFFF"
        border.width: 1; border.color: win.rule
        MouseArea { anchors.fill: parent }
    }
    // Restarting or shutting down from here asks once: open apps lose unsaved work
    SteelPanel {
        visible: win.menu === "restart" || win.menu === "power"
        anchors { right: corner.right; bottom: corner.top; bottomMargin: 10 }
        width: 280; height: confirmCol.implicitHeight + 28
        Column {
            id: confirmCol
            x: 14; y: 14; width: parent.width - 28
            spacing: 10
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: win.menu === "restart" ? qsTr("Restart now? Apps that are open lose what isn’t saved.") : qsTr("Shut down now? Apps that are open lose what isn’t saved.")
                color: win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                Repeater {
                    model: [{ label: qsTr("Cancel"), act: "cancel" }, { label: win.menu === "restart" ? qsTr("Restart") : qsTr("Shut Down"), act: "go" }]
                    delegate: Rectangle {
                        required property var modelData
                        width: actText.implicitWidth + 24; height: 32; radius: 8
                        color: modelData.act === "go" ? win.accent : (am.containsMouse ? Qt.rgba(43 / 255, 90 / 255, 138 / 255, 0.1) : win.chip)
                        border.width: 1; border.color: modelData.act === "go" ? win.accentDark : win.rule
                        Text { id: actText; anchors.centerIn: parent; text: modelData.label; color: modelData.act === "go" ? win.accentInk : win.ink; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        MouseArea {
                            id: am; anchors.fill: parent; hoverEnabled: true
                            onClicked: {
                                // Everything read before win.menu changes: the
                                // Repeater's model uses win.menu, so clearing it
                                // destroys this button (and its modelData) at once
                                const go = modelData.act === "go"
                                const which = win.menu
                                win.menu = ""
                                if (!go) return
                                if (which === "restart") Lock.restart(); else Lock.shutDown()
                            }
                        }
                    }
                }
            }
        }
    }
    SteelPanel {
        visible: win.menu === "a11y"
        anchors { right: corner.right; rightMargin: 100; bottom: corner.top; bottomMargin: 10 }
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
                    Rectangle {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: 40; height: 22; radius: 11
                        color: a11yRow.on ? win.accent : "#CBD5E1"
                        Rectangle { width: 16; height: 16; radius: 8; y: 3; x: a11yRow.on ? 21 : 3; color: a11yRow.on ? win.accentInk : win.ink }
                        MouseArea { anchors.fill: parent; onClicked: { if (a11yRow.modelData.key === "large") win.largeText = !win.largeText; else win.highContrast = !win.highContrast } }
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: a11yRow.modelData.label
                        Accessible.checked: a11yRow.on
                    }
                }
            }
        }
    }

    // ---- The keyboard: the person's layout, typed straight into the password (0.9.6) ----
    // No Fcitx here: a keyboard way's letters (KeyFaces) go into the field as
    // they are; the sign goes to the next of the person's keyboard ways.
    // Nothing of what's typed shows, and there are no candidates.
    property int wayIndex: 0
    readonly property string wayId: Lock.keyboardWays[wayIndex % Math.max(1, Lock.keyboardWays.length)] || "keyboard-us"
    readonly property var way: KeyFaces.layoutOf(wayId)
    readonly property var wayFaces: KeyFaces.faces(way.layout, way.variant)
    // The sign: the language in its own words (اردو, Deutsch, العربية), as on
    // the screen keyboard's space bar; else the layout's letters
    function ownName(code) {
        const loc = Qt.locale(code)
        const n = loc.name !== "C" ? loc.nativeLanguageName : ""
        return n ? n.charAt(0).toUpperCase() + n.slice(1) : ""
    }
    readonly property string wayName: {
        const l = way.layout, v = way.variant || ""
        if (l === "pk" && v.startsWith("urd")) return "اردو"
        if (l === "af" && v === "ps" || l === "pk" && v === "ps") return "پښتو"
        if (l === "ara") return ownName("ar")
        if (l === "ir") return ownName("fa")
        if (["us", "gb", "au", "ca", "ie", "nz", "za"].includes(l) && !v) return "English"
        return ownName(l) || (v ? l + " " + v : l).toUpperCase()
    }
    Rectangle {
        id: lockKeys
        visible: win.primary && win.keysShown && Lock.keyboardButton
        anchors.horizontalCenter: parent.horizontalCenter
        // Down beside the corner buttons when there's room for both
        anchors.bottom: parent.bottom; anchors.bottomMargin: (win.width - width) / 2 >= 250 ? 24 : 92
        width: Math.min(900, win.width - 48)
        height: lockKeyGrid.implicitHeight + 64
        radius: win.t.popRadius === 0 ? 0 : 16
        // (in the person's theme, as the desktop's keyboard)
        color: win.t.popSolid
        border.width: 1; border.color: win.t.popBorder
        // A shade under the keys, so the light keys stand out (as on the desktop)
        Rectangle {
            visible: win.t.style !== "mono"
            anchors.fill: parent; anchors.margins: 1
            radius: Math.max(0, parent.radius - 1)
            color: win.t.dark ? Qt.rgba(0, 0, 0, 0.22) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.07)
        }
        Rectangle {
            id: lockSign
            x: 12; y: 10
            width: signText.implicitWidth + 18; height: 30
            radius: win.t.popRadius === 0 ? 0 : 6
            color: win.accent
            Text {
                id: signText
                anchors.centerIn: parent
                text: win.wayName
                color: win.accentInk
                font.family: /[\u0600-\u06FF]/.test(text) ? "Noto Naskh Arabic" : win.t.font
                font.pixelSize: Theme.fs(13); font.weight: Font.Bold
            }
            MouseArea {
                anchors.fill: parent
                enabled: Lock.keyboardWays.length > 1
                cursorShape: Qt.PointingHandCursor
                onClicked: win.wayIndex = (win.wayIndex + 1) % Lock.keyboardWays.length
            }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Next way to type: %1").arg(win.wayName)
        }
        ScreenKeys {
            id: lockKeyGrid
            x: 12; y: 50
            width: parent.width - 24
            showMods: false
            keyH: 40
            faces: win.wayFaces.keys || {}
            rtl: win.wayFaces.rtl === true
            spaceLabel: win.wayName
            onTyped: (text, place) => { if (password.enabled) password.insert(password.cursorPosition, text) }
            onSpecial: (name) => {
                if (!password.enabled) return
                if (name === "BackSpace" && password.cursorPosition > 0) password.remove(password.cursorPosition - 1, password.cursorPosition)
                else if (name === "Return") win.submit()
                else if (name === "Left") password.cursorPosition = Math.max(0, password.cursorPosition - 1)
                else if (name === "Right") password.cursorPosition = Math.min(password.length, password.cursorPosition + 1)
                else if (name === "space") password.insert(password.cursorPosition, " ")
                else if (name === "Tab") password.forceActiveFocus()
            }
        }
    }

    function submit() {
        if (password.text === "") return
        Lock.submit(password.text)
        password.text = ""
    }
    Connections {
        target: Lock
        function onStateChanged() { if (Lock.state === "error") { shake.restart(); password.forceActiveFocus() } }
        function onFingerChanged() { if (Lock.finger === "missed") shake.restart() }
    }
}
