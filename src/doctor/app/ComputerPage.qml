import QtQuick
import Zirah.Ui
import Zirah.Doctor

// Doctor › This computer: "Will Zirah work on this computer?" (board PcCheck,
// 28 Dec 2026). The minute by itself (a laptop whose parts light up as each
// is looked at), six tries the person does, the verdicts (Works / Works after
// a step / Not yet / Not here) with each step in plain words, a step tried
// from the stick (NVIDIA's add-on), sleep and leaving it running, and the
// report: kept on the stick, sent only from the problem report window.
DocPage {
    id: page
    property string view: "main"          // main | addon | long | report
    property string pick: ""              // the try shown
    property var how: ({})                // steps whose "Show me how" is open
    readonly property string st: ThisComputer.state
    readonly property var parts: ThisComputer.parts
    readonly property var counts: ThisComputer.counts
    readonly property var head: ThisComputer.headline
    readonly property var pc: ThisComputer.computer

    showDoctor: false
    title: view === "report" ? qsTr("The report")
         : view === "long" ? qsTr("Sleep, and leaving it running")
         : view === "addon" ? qsTr("Trying the NVIDIA add-on")
         : qsTr("Will Zirah work here?")
    text: view === "report" ? qsTr("Plain words, as you saw them. It’s yours: keep it, save a copy, or send it.")
        : view === "long" ? qsTr("The last try, and one you can leave for a quarter of an hour while you make tea.")
        : view === "addon" ? qsTr("Onto the stick, one restart, and the check goes on where it was.")
        : st === "idle" ? qsTr("Zirah Doctor looks at each part of this computer, then you try a few. About five minutes. Nothing on it changes.")
        : (pc.name + " · " + (ThisComputer.stick && ThisComputer.medium === "disc" ? qsTr("checked from the DVD with Zirah %1. Nothing on it changed.").arg(pc.version)
                            : ThisComputer.stick ? qsTr("checked from the USB stick with Zirah %1. Nothing on it changed.").arg(pc.version)
                                                 : qsTr("checked with Zirah %1.").arg(pc.version)))
    tools: [
        FButton {
            visible: page.view === "main" && (page.st === "tries" || page.st === "done")
            text: qsTr("Check again")
            onClicked: { page.pick = ""; ThisComputer.start(false) }
        },
        FButton {   // (the report and the long run are long: the way back is up here too, not only at their foot)
            visible: page.view !== "main"
            text: page.st === "done" ? qsTr("Back to the verdicts") : qsTr("Back to the tries")
            onClicked: page.view = "main"
        }
    ]

    // ---- what each part looks like ----
    readonly property var hueHex: ({ wifi: "#0EA5E9", bluetooth: "#3B82F6", speakers: "#EC4899", mic: "#EC4899", camera: "#8B5CF6",
                                     graphics: "#22C55E", touchpad: "#64748B", keys: "#64748B", sleep: "#8B5CF6", battery: "#F59E0B",
                                     fingerprint: "#14B8A6", disk: "#3B82F6", secureboot: "#14B8A6", printers: "#F97316" })
    readonly property var icon: ({
        wifi: "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01",
        bluetooth: "M7 7l10 10-5 4V3l5 4L7 17",
        speakers: "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M16 9a4 4 0 0 1 0 6 M18.5 6.5a7.5 7.5 0 0 1 0 11",
        mic: "M9 4a3 3 0 0 1 6 0v7a3 3 0 0 1-6 0z M5 11a7 7 0 0 0 14 0 M12 18v3",
        camera: "M4 8h4l2-3h4l2 3h4v11H4z M12 10a3.5 3.5 0 1 0 0.01 0",
        graphics: "M3 7h18v10H3z M7 17v3 M11 17v3 M15 17v3 M7 10h6v4H7z M16.5 12h.01",
        touchpad: "M4 5h16v14H4z M4 15h16 M12 15v4",
        keys: "M3 7h18v10H3z M6.5 10.5h.01 M9.5 10.5h.01 M12.5 10.5h.01 M15.5 10.5h.01 M18 10.5h.01 M7 14h10",
        sleep: "M20 14.5A8 8 0 1 1 9.5 4a6.5 6.5 0 0 0 10.5 10.5z",
        battery: "M3 8h15v8H3z M21 11v2 M6 11v2 M9 11v2",
        fingerprint: "M12 11v3a6 6 0 0 1-1.5 4 M8.5 9.5A4 4 0 0 1 16 11v2 M5.5 8a7 7 0 0 1 13 3v1.5 M8 12v1a3.5 3.5 0 0 1-1 2.5 M15.5 16a9 9 0 0 1-1 3",
        disk: "M4 6h16v12H4z M4 13h16 M8 16h.01",
        secureboot: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5",
        printers: "M7 9V4h10v5 M5 9h14v7h-2 M7 16H5V9 M7 13h10v7H7z",
        // the keys' own
        sun: "M12 8a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M12 2v2 M12 20v2 M4.9 4.9l1.4 1.4 M17.7 17.7l1.4 1.4 M2 12h2 M20 12h2 M4.9 19.1l1.4-1.4 M17.7 6.3l1.4-1.4",
        sunlow: "M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M12 5v1 M12 18v1 M5 12h1 M18 12h1",
        mute: "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M16 9.5l5 5 M21 9.5l-5 5",
        voldown: "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M16 12h4",
        volup: "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M16 12h5 M18.5 9.5v5",
        micoff: "M9 4a3 3 0 0 1 6 0v7a3 3 0 0 1-6 0z M5 11a7 7 0 0 0 14 0 M12 18v3 M4 4l16 16",
        kblight: "M3 13h18v7H3z M7 16.5h10 M12 4v3 M6 6l1.5 1.5 M18 6l-1.5 1.5",
        stick: "M8 2h8v6H8z M6 8h12v13a1 1 0 0 1-1 1H7a1 1 0 0 1-1-1z M10 4h.01 M14 4h.01",
        send: "M3 11l18-8-8 18-2-8z M11 13l10-10",
        globe: "M12 3a9 9 0 1 0 0.01 0 M3 12h18 M12 3c2.5 2.6 3.5 5.6 3.5 9s-1 6.4-3.5 9c-2.5-2.6-3.5-5.6-3.5-9s1-6.4 3.5-9",
        download: "M12 3v12 M7 10l5 5 5-5 M4 19h16",
        restart: "M4 12a8 8 0 1 0 2.5-5.8 M4 4v4h4",
        laptop: "M5 5h14v10H5z M3 19h18 M9 10l2 2 4-4"
    })
    function hue(key) { return DoctorLook.hueOf(hueHex[key] || "#64748B") }
    function toneOf(v) { return ({ works: "ok", step: "warn", notyet: "bad", nothere: "none", untried: "info" })[v] || "none" }
    function verdictWord(v) {
        return ({ works: qsTr("Works"), step: qsTr("Works after a step"), notyet: qsTr("Not yet"), nothere: qsTr("Not here"), untried: qsTr("Try it") })[v] || ""
    }
    function partOf(key) { for (let i = 0; i < parts.length; ++i) if (parts[i].key === key) return parts[i]; return null }
    function partsWith(v) { return parts.filter((p) => p.verdict === v) }
    readonly property var tries: ["speakers", "mic", "camera", "touchpad", "keys", "sleep"].filter((k) => { const p = partOf(k); return p && p.needsTry })
    readonly property int triesDone: tries.filter((k) => (ThisComputer.tried[k] || "") !== "").length
    // An add-on tried from a DVD or Ventoy: it needs a restart, which forgets it
    function addonForgotten(id) { return (id || "").startsWith("addon:") && ThisComputer.stick && ThisComputer.medium !== "" }
    // A command to type, kept on one line: no-break spaces, and a word joiner after
    // each "/" (where a line could break otherwise, leaving "bcdedit /" alone)
    function unbroken(command) { return command.replace(/ /g, "\u00A0").replace(/\//g, "/\u2060") }
    function howText(id) {
        return ({
            "bitlocker": qsTr("In Windows: Settings › Privacy & security › Device encryption (or Control Panel › BitLocker), then Turn off. It takes a while; let it finish, then start from this stick again."),
            "windows-off": qsTr("In Windows, hold Shift while you click Shut down. Or turn Fast Startup off: Control Panel › Power Options › Choose what the power buttons do."),
            "raid-ahci": qsTr("In Windows first: open Command Prompt as administrator and type %1. Restart into the computer’s start-up settings (often F2 or Del as it starts), find SATA or storage mode, pick AHCI instead of RAID or Intel RST (on some computers: turn “VMD controller” off), and save. Windows then starts in Safe Mode and learns AHCI: open Command Prompt as administrator again, type %2 and restart. If Windows uses BitLocker, have its recovery key at hand.")
                         .arg(unbroken("bcdedit /set {current} safeboot minimal")).arg(unbroken("bcdedit /deletevalue {current} safeboot"))
        })[id] || ""
    }

    // ---- small pieces ----
    component PartIcon: Rectangle {
        property string key: ""
        property int box: 30
        readonly property var h: page.hue(key)
        width: box; height: box
        radius: DoctorLook.square ? 0 : Math.round(box * 0.28)
        color: h.soft
        border.width: DoctorLook.mono || DoctorLook.classic ? 1 : 0
        border.color: h.line
        Accessible.ignored: true
        PathIcon { anchors.centerIn: parent; size: Math.round(parent.box * 0.56); path: page.icon[parent.key] || ""; color: parent.h.ink; lineWidth: 2.1 }
    }
    component VerdictPill: Rectangle {
        id: pill
        property string verdict: "works"
        property string words: ""
        readonly property var tn: DoctorLook.tone(page.toneOf(verdict))
        height: 21
        width: pillRow.width + 14
        radius: DoctorLook.pillR
        color: DoctorLook.mono ? DoctorLook.paper : tn.soft
        border.width: 1
        border.color: DoctorLook.mono ? DoctorLook.ink : tn.line
        Row {
            id: pillRow
            anchors.centerIn: parent
            spacing: 4
            PathIcon {
                anchors.verticalCenter: parent.verticalCenter
                size: 12; lineWidth: 2.8; color: pill.tn.ink
                path: ({ works: DoctorLook.icons.check, step: DoctorLook.icons.warn, notyet: DoctorLook.icons.x, nothere: DoctorLook.icons.clock, untried: DoctorLook.icons.info })[pill.verdict] || ""
            }
            Text {
                text: pill.words !== "" ? pill.words : page.verdictWord(pill.verdict)
                color: pill.tn.ink
                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold
            }
        }
    }
    component Words: Text {
        width: parent ? parent.width : 100
        wrapMode: Text.Wrap
        color: DoctorLook.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        lineHeight: 1.15
    }
    component Head: Text {
        color: DoctorLook.text
        font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
        Accessible.role: Accessible.Heading
    }

    // =========================================================== not started yet
    DocCard {
        visible: page.st === "idle"
        area: "hardware"
        Row {
            width: parent.width
            spacing: 18
            Laptop { id: idleLaptop; width: 220; height: 150; lit: false }
            Column {
                width: parent.width - idleLaptop.width - 18
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Head { text: qsTr("Will Zirah work on this computer?") }
                Words {
                    text: ThisComputer.stick
                          ? (ThisComputer.medium !== ""
                             ? qsTr("Wi-Fi, Bluetooth, sound, the camera, graphics, the touchpad and keys, sleep, the battery, the fingerprint reader, the disk and Secure Boot. A minute by itself, then six short tries. The report stays until you turn the computer off: install Zirah now to take it along.")
                             : qsTr("Wi-Fi, Bluetooth, sound, the camera, graphics, the touchpad and keys, sleep, the battery, the fingerprint reader, the disk and Secure Boot. A minute by itself, then six short tries. The report stays on this stick, and Install Zirah takes it along."))
                          : qsTr("The same check the install stick offers: Wi-Fi, Bluetooth, sound, the camera, graphics, the touchpad and keys, sleep, the battery, the fingerprint reader, the disk and Secure Boot.")
                }
                Row {
                    spacing: 8
                    FButton { primary: true; text: qsTr("Check this computer"); onClicked: ThisComputer.start(false) }
                }
            }
        }
    }
    DocCard {
        visible: page.st === "idle" && ThisComputer.earlier.made !== undefined
        Row {
            width: parent.width
            spacing: 12
            PartIcon { key: "laptop"; box: 30; anchors.verticalCenter: parent.verticalCenter }
            Column {
                width: parent.width - 42 - earlierButtons.width - 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    text: ThisComputer.earlier.fromStick ? qsTr("Checked from the stick on %1").arg(ThisComputer.earlier.made) : qsTr("Checked on %1").arg(ThisComputer.earlier.made)
                    color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Words {
                    readonly property var c: ThisComputer.earlier.counts || ({})
                    text: qsTr("%1 worked, %2 after a step, %3 not yet.").arg(c.works || 0).arg(c.step || 0).arg(c.notyet || 0)
                }
            }
            Row {
                id: earlierButtons
                spacing: 8
                anchors.verticalCenter: parent.verticalCenter
                FButton { text: qsTr("Check again"); onClicked: ThisComputer.start(false) }
            }
        }
    }

    // =========================================================== the minute by itself
    DocCard {
        visible: page.st === "looking"
        Row {
            width: parent.width
            spacing: 20
            Column {
                width: 300
                spacing: 12
                Laptop { width: 300; height: 200; lit: true }
                BarTrack { width: 300; value: ThisComputer.progress; fill: DoctorLook.accent }
                Words { width: 300; text: ThisComputer.progressWords }
                Row {
                    spacing: 6
                    PathIcon { size: 13; path: DoctorLook.icons.info; color: DoctorLook.muted; anchors.verticalCenter: parent.verticalCenter }
                    Words { width: 280; font.pixelSize: Theme.fs(11.5); text: qsTr("It only looks: nothing is joined, installed or changed.") }
                }
            }
            Column {
                width: parent.width - 320
                spacing: 4
                Head { text: qsTr("Found so far") }
                Repeater {
                    model: page.parts
                    delegate: Row {
                        required property var modelData
                        width: parent.width
                        height: 32
                        spacing: 10
                        PartIcon { key: modelData.key; box: 24; anchors.verticalCenter: parent.verticalCenter }
                        Column {
                            width: parent.width - 24 - 22 - 20
                            anchors.verticalCenter: parent.verticalCenter
                            Text { text: modelData.name; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: modelData.asking ? qsTr("looking…") : modelData.verdict === "untried" ? qsTr("you’ll try it next") : modelData.value
                                color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        StatusIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 18
                            tone: modelData.asking ? "now" : modelData.verdict === "untried" ? "info" : page.toneOf(modelData.verdict)
                        }
                    }
                }
            }
        }
    }

    // =========================================================== the six tries
    Column {
        visible: page.st === "tries" && page.view === "main"
        width: parent ? parent.width : 0
        spacing: 12
        Flow {
            width: parent.width
            spacing: 8
            Repeater {
                model: page.tries
                delegate: Rectangle {
                    required property string modelData
                    readonly property var p: page.partOf(modelData)
                    readonly property string said: ThisComputer.tried[modelData] || ""
                    readonly property bool now: page.pick === modelData
                    width: (page.innerWidth - 8 * 5) / 6
                    height: 92
                    radius: DoctorLook.cardR
                    color: now ? DoctorLook.accentSoft : DoctorLook.card
                    border.width: now ? 2 : 1
                    border.color: now ? DoctorLook.accent : DoctorLook.cardBorder
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: (p ? p.name : "") + ", " + (said !== "" ? page.verdictWord(p ? p.verdict : "") : qsTr("not tried yet"))
                    Keys.onReturnPressed: page.pick = modelData
                    Keys.onSpacePressed: page.pick = modelData
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.pick = parent.modelData }
                    Column {
                        x: 10; y: 10
                        width: parent.width - 20
                        spacing: 4
                        Row {
                            width: parent.width
                            PartIcon { key: modelData; box: 26 }
                            Item { width: parent.width - 26 - 18; height: 1 }
                            StatusIcon { size: 18; tone: said === "" ? "none" : page.toneOf(p ? p.verdict : ""); visible: said !== "" }
                        }
                        Text { width: parent.width; elide: Text.ElideRight; text: p ? p.name : ""; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: said !== "" ? (p ? p.value : "") : modelData === "sleep" ? qsTr("20 seconds") : qsTr("not tried yet")
                            color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                }
            }
        }
        // The try shown
        DocCard {
            visible: page.pick !== ""
            Loader {
                width: parent.width
                sourceComponent: ({ speakers: trySpeakers, mic: tryMic, camera: tryCamera, touchpad: tryPad, keys: tryKeys, sleep: trySleep })[page.pick] || null
            }
        }
        DocCard {
            visible: page.pick === ""
            Row {
                width: parent.width
                spacing: 10
                PathIcon { size: 18; path: DoctorLook.icons.info; color: DoctorLook.muted; anchors.verticalCenter: parent.verticalCenter }
                Words {
                    width: parent.width - 28
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Pick a try above. Each takes under a minute, and you say what you saw or heard. Wi-Fi only listed networks: you join one when you want to.")
                }
            }
        }
        Row {
            spacing: 8
            layoutDirection: Qt.RightToLeft
            width: parent.width
            FButton {
                primary: page.triesDone === page.tries.length
                text: page.triesDone === page.tries.length ? qsTr("See the verdicts") : qsTr("Carry on")
                onClicked: {
                    const next = page.tries.find((k) => (ThisComputer.tried[k] || "") === "")
                    if (next !== undefined && page.pick !== next && page.triesDone < page.tries.length) page.pick = next
                    else ThisComputer.finishTries()
                }
            }
            FButton { text: qsTr("Skip the tries"); visible: page.triesDone < page.tries.length; onClicked: ThisComputer.finishTries() }
        }
    }

    Component {
        id: trySpeakers
        Column {
            spacing: 10
            Head { text: qsTr("Speakers: a tone on the left, then the right") }
            Words { width: parent.width; text: qsTr("Turn the sound up a little. Each button plays a short tone on one side.") }
            Row {
                spacing: 8
                FButton { text: Hardware.soundStep === "left" ? qsTr("Playing…") : qsTr("Play left"); onClicked: Hardware.playSide("left") }
                FButton { text: Hardware.soundStep === "right" ? qsTr("Playing…") : qsTr("Play right"); onClicked: Hardware.playSide("right") }
            }
            Text { text: qsTr("Which did you hear?"); color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Row {
                spacing: 8
                FButton { primary: true; text: qsTr("Both"); onClicked: ThisComputer.answer("speakers", "both") }
                FButton { text: qsTr("Only the left"); onClicked: ThisComputer.answer("speakers", "left") }
                FButton { text: qsTr("Only the right"); onClicked: ThisComputer.answer("speakers", "right") }
                FButton { text: qsTr("Neither"); onClicked: ThisComputer.answer("speakers", "none") }
            }
        }
    }
    Component {
        id: tryMic
        Column {
            spacing: 10
            Head { text: qsTr("Microphone: 3 seconds of you, played back") }
            Words { width: parent.width; text: qsTr("Press Record and say something. Zirah plays it back straight away; nothing is kept.") }
            Row {
                spacing: 8
                FButton {
                    text: Hardware.soundStep === "listening" ? qsTr("Listening…") : Hardware.soundStep === "playing" ? qsTr("Playing back…") : qsTr("Record 3 seconds")
                    onClicked: Hardware.echo()
                }
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Repeater {
                        model: Hardware.micBars
                        delegate: Rectangle {
                            required property var modelData
                            width: 4; height: Math.max(3, 26 * Number(modelData))
                            anchors.verticalCenter: parent.verticalCenter
                            radius: DoctorLook.square ? 0 : 1
                            color: page.hue("mic").fill
                        }
                    }
                }
            }
            Text { text: qsTr("Did you hear yourself?"); color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Row {
                spacing: 8
                FButton { primary: true; text: qsTr("Yes"); onClicked: ThisComputer.answer("mic", "yes") }
                FButton { text: qsTr("No"); onClicked: ThisComputer.answer("mic", "no") }
            }
        }
    }
    Component {
        id: tryCamera
        Column {
            spacing: 10
            Head { text: qsTr("Camera: see yourself") }
            Words { width: parent.width; text: qsTr("Zirah Camera opens. Look for your picture, and for the light beside the camera. Nothing is recorded unless you press its button.") }
            FButton { text: qsTr("Open Camera"); onClicked: ThisComputer.openCamera() }
            Text { text: qsTr("Did you see yourself?"); color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Row {
                spacing: 8
                FButton { primary: true; text: qsTr("Yes"); onClicked: ThisComputer.answer("camera", "yes") }
                FButton { text: qsTr("No picture"); onClicked: ThisComputer.answer("camera", "no") }
            }
        }
    }
    Component {
        id: tryPad
        Column {
            id: padTry
            property bool scrolled: false
            property bool oneDone: false
            property bool twoDone: false
            readonly property bool all: scrolled && oneDone && twoDone
            onAllChanged: if (all) ThisComputer.answer("touchpad", "yes")
            spacing: 10
            Head { text: qsTr("Touchpad: scroll, tap and click") }
            Words { width: parent.width; text: qsTr("On the pad below: scroll with two fingers, tap or click with one, then tap with two fingers (or click its right corner).") }
            Rectangle {
                width: Math.min(parent.width, 420); height: 160
                radius: DoctorLook.cardR
                color: DoctorLook.track
                border.width: 1
                border.color: DoctorLook.cardBorder
                Accessible.role: Accessible.Pane
                Accessible.name: qsTr("The touchpad’s try")
                WheelHandler { acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad; onWheel: padTry.scrolled = true }
                TapHandler {
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onTapped: (point, button) => { if (button === Qt.RightButton) padTry.twoDone = true; else padTry.oneDone = true }
                }
                Row {
                    anchors.centerIn: parent
                    spacing: 10
                    Repeater {
                        model: [{ label: qsTr("Scroll"), done: padTry.scrolled }, { label: qsTr("Tap or click"), done: padTry.oneDone }, { label: qsTr("Two fingers"), done: padTry.twoDone }]
                        delegate: Rectangle {
                            required property var modelData
                            width: 104; height: 30
                            radius: DoctorLook.pillR
                            color: modelData.done ? DoctorLook.tone("ok").soft : DoctorLook.card
                            border.width: 1
                            border.color: modelData.done ? DoctorLook.tone("ok").line : DoctorLook.cardBorder
                            Row {
                                anchors.centerIn: parent
                                spacing: 5
                                StatusIcon { size: 14; tone: modelData.done ? "ok" : "none"; anchors.verticalCenter: parent.verticalCenter }
                                Text { text: modelData.label; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                            }
                        }
                    }
                }
            }
            FButton { text: qsTr("It didn’t work"); onClicked: ThisComputer.answer("touchpad", "no") }
        }
    }
    Component {
        id: tryKeys
        Column {
            spacing: 10
            Head { text: qsTr("Keys: the ones on top") }
            Words {
                width: parent.width
                text: ThisComputer.keysRunning ? qsTr("Press each key on the top row (with Fn if it needs it). A tile lights when its key did what it shows.")
                                               : qsTr("Light, sound and the radios: Zirah watches what each key does. Start, then press them one by one.")
            }
            Flow {
                width: parent.width
                spacing: 8
                Repeater {
                    model: ThisComputer.keys
                    delegate: Rectangle {
                        required property var modelData
                        width: 92; height: 64
                        radius: DoctorLook.itemR
                        color: modelData.done ? DoctorLook.tone("ok").soft : DoctorLook.card
                        border.width: modelData.done ? 2 : 1
                        border.color: modelData.done ? DoctorLook.tone("ok").fill : DoctorLook.cardBorder
                        Accessible.role: Accessible.StaticText
                        Accessible.name: modelData.label + (modelData.done ? ", " + qsTr("answered") : "")
                        Column {
                            anchors.centerIn: parent
                            spacing: 4
                            PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 20; path: page.icon[modelData.icon] || ""; color: modelData.done ? DoctorLook.tone("ok").ink : DoctorLook.muted; lineWidth: 2 }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.label; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                    }
                }
            }
            Row {
                spacing: 8
                FButton { visible: !ThisComputer.keysRunning; primary: true; text: qsTr("Start"); onClicked: ThisComputer.startKeys() }
                FButton { visible: ThisComputer.keysRunning; primary: true; text: qsTr("Done"); onClicked: ThisComputer.finishKeys() }
                FButton { visible: !ThisComputer.keysRunning; text: qsTr("Skip the keys"); onClicked: ThisComputer.answer("keys", "0/0") }
            }
        }
    }
    Component {
        id: trySleep
        Column {
            spacing: 10
            Head { text: qsTr("Sleep and wake: 20 seconds") }
            Words {
                width: parent.width
                text: ThisComputer.sleepState === "sleeping" ? qsTr("Going to sleep… The screen goes dark and comes back by itself in about 20 seconds. Don’t touch it.")
                    : ThisComputer.sleepState === "error" ? ThisComputer.sleepWords
                    : ThisComputer.sleepState !== "" ? page.partOf("sleep").value + (ThisComputer.wifiBackSeconds >= 0 ? " · " + qsTr("Wi-Fi joined again in %n second(s)", "", ThisComputer.wifiBackSeconds) : "")
                    : qsTr("It sleeps for 20 seconds and wakes by itself, as a lid closed and opened again would. Close nothing.")
            }
            Row {
                spacing: 8
                FButton { primary: true; enabled: ThisComputer.sleepState !== "sleeping"; text: ThisComputer.sleepState === "" ? qsTr("Sleep for 20 seconds") : qsTr("Try again"); onClicked: ThisComputer.testSleep() }
                FButton { text: qsTr("Leave it running…"); visible: ThisComputer.sleepState !== "" && ThisComputer.sleepState !== "sleeping"; onClicked: page.view = "long" }
            }
        }
    }

    // =========================================================== the verdicts
    Column {
        visible: page.st === "done" && page.view === "main"
        width: parent ? parent.width : 0
        spacing: 12
        // The answer, first
        Rectangle {
            readonly property var tn: DoctorLook.tone(page.head.tone || "ok")
            width: parent.width
            height: heroRow.height + 28
            radius: DoctorLook.cardR
            color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.mix(DoctorLook.card, tn.fill, DoctorLook.dk ? 0.14 : 0.08)
            border.width: 1
            border.color: DoctorLook.mono ? DoctorLook.ink : tn.line
            Row {
                id: heroRow
                x: 18; y: 14
                width: parent.width - 36
                spacing: 16
                StatusIcon { size: 54; tone: page.head.tone || "ok"; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    width: parent.width - 70
                    spacing: 5
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: page.head.title || ""
                        color: DoctorLook.text
                        font.family: Theme.t.brandFont || Theme.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.Bold
                        Accessible.role: Accessible.Heading
                    }
                    Words { text: page.head.text || "" }
                    // One block per part, in its verdict's colour
                    Row {
                        width: parent.width
                        height: 12
                        spacing: 3
                        Repeater {
                            model: page.parts.filter((p) => p.verdict !== "nothere")
                            delegate: Rectangle {
                                required property var modelData
                                width: (parent.width - 3 * (page.parts.filter((p) => p.verdict !== "nothere").length - 1)) / Math.max(1, page.parts.filter((p) => p.verdict !== "nothere").length)
                                height: 12
                                radius: DoctorLook.square ? 0 : 3
                                readonly property string tone: page.toneOf(modelData.verdict)
                                color: DoctorLook.mono ? (tone === "ok" ? DoctorLook.ink : "transparent") : DoctorLook.tone(tone).fill
                                border.width: DoctorLook.mono && tone !== "ok" ? 1.5 : 0
                                border.color: DoctorLook.ink
                                Accessible.ignored: true
                            }
                        }
                    }
                    Flow {
                        width: parent.width
                        spacing: 6
                        VerdictPill { verdict: "works"; words: qsTr("%n working", "", page.counts.works || 0); visible: (page.counts.works || 0) > 0 }
                        VerdictPill { verdict: "step"; words: qsTr("%n after a step", "", page.counts.step || 0); visible: (page.counts.step || 0) > 0 }
                        VerdictPill { verdict: "notyet"; words: qsTr("%n not yet", "", page.counts.notyet || 0); visible: (page.counts.notyet || 0) > 0 }
                        VerdictPill { verdict: "untried"; words: qsTr("%n not tried", "", page.counts.untried || 0); visible: (page.counts.untried || 0) > 0 }
                        Text { text: ThisComputer.checkedWords; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); height: 21; verticalAlignment: Text.AlignVCenter }
                    }
                }
            }
        }
        // The steps, in plain words
        Row {
            visible: page.partsWith("step").length > 0
            spacing: 8
            Head { text: page.partsWith("step").length === 1 ? qsTr("One step") : qsTr("%n steps", "", page.partsWith("step").length) }
            Words { width: 300; text: qsTr("in plain words, with what each one needs"); height: 20; verticalAlignment: Text.AlignBottom }
        }
        Flow {
            width: parent.width
            spacing: 10
            Repeater {
                model: page.partsWith("step")
                delegate: DocCard {
                    required property var modelData
                    required property int index
                    readonly property var s: modelData.step || ({})
                    width: page.partsWith("step").length > 2 ? (page.innerWidth - 20) / 3 : (page.innerWidth - 10) / 2
                    area: ""
                    Row {
                        width: parent.width
                        spacing: 8
                        Rectangle {
                            width: 24; height: 24
                            radius: DoctorLook.square ? 0 : 12
                            color: page.hue(modelData.key).fill
                            Text { anchors.centerIn: parent; text: index + 1; color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                        }
                        PartIcon { key: modelData.key; box: 24 }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.name; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: s.title || ""
                        color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold
                    }
                    Words { text: s.text || "" }
                    Words { visible: page.how[s.id] === true; color: DoctorLook.text; text: page.howText(s.id) }
                    // From a DVD or Ventoy: an add-on comes in at the start, and the restart forgets it
                    Words {
                        visible: page.addonForgotten(s.id)
                        color: DoctorLook.text
                        text: ThisComputer.medium === "ventoy"
                              ? qsTr("Trying the driver needs a restart, and Zirah started from Ventoy forgets it. Write Zirah to a USB stick of its own to try it.")
                              : qsTr("Trying the driver needs a restart, and a DVD forgets it. Use a USB stick to try it.")
                    }
                    Row {
                        spacing: 8
                        VerdictPill { visible: s.done === true; verdict: "works"; words: qsTr("Done") }
                        FButton {
                            visible: (s.button || "") !== "" && s.done !== true && !page.addonForgotten(s.id)
                            primary: s.when === "now"
                            enabled: s.when === "now" || page.howText(s.id) !== ""
                            text: s.button || ""
                            onClicked: {
                                if (page.howText(s.id) !== "") { const h = Object.assign({}, page.how); h[s.id] = !h[s.id]; page.how = h; return }
                                if ((s.id || "").startsWith("addon:") && ThisComputer.stick) page.view = "addon"
                                ThisComputer.doStep(s.id)
                            }
                        }
                    }
                }
            }
        }
        // Not yet
        Head { visible: page.partsWith("notyet").length > 0; text: qsTr("Not yet") }
        Repeater {
            model: page.partsWith("notyet")
            delegate: Rectangle {
                required property var modelData
                width: parent.width
                height: nyRow.height + 20
                radius: DoctorLook.cardR
                color: DoctorLook.card
                border.width: 1
                border.color: DoctorLook.tone("bad").line
                Rectangle { width: 4; height: parent.height; radius: DoctorLook.square ? 0 : 2; color: DoctorLook.tone("bad").fill }
                Row {
                    id: nyRow
                    x: 16; y: 10
                    width: parent.width - 32
                    spacing: 12
                    PartIcon { key: modelData.key; box: 28; anchors.verticalCenter: parent.verticalCenter }
                    Column {
                        width: parent.width - 40 - sendNy.width - 12
                        spacing: 2
                        Row {
                            spacing: 8
                            Text { text: modelData.name; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                            VerdictPill { verdict: "notyet" }
                        }
                        Words { text: modelData.text !== "" ? modelData.text : modelData.value }
                    }
                    FButton { id: sendNy; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Send the report…"); onClicked: page.view = "report" }
                }
            }
        }
        // Works
        Row {
            visible: page.partsWith("works").length > 0
            spacing: 8
            Head { text: qsTr("Works") }
            Words { width: 300; text: qsTr("%n part(s), as they are", "", page.partsWith("works").length); height: 20; verticalAlignment: Text.AlignBottom }
        }
        Grid {
            width: parent.width
            columns: page.innerWidth > 760 ? 5 : 3
            spacing: 7
            Repeater {
                model: page.partsWith("works")
                delegate: Rectangle {
                    required property var modelData
                    width: (page.innerWidth - 7 * (parent.columns - 1)) / parent.columns
                    height: 54
                    radius: DoctorLook.itemR
                    color: DoctorLook.card
                    border.width: 1
                    border.color: DoctorLook.cardBorder
                    Accessible.role: Accessible.StaticText
                    Accessible.name: modelData.name + ", " + qsTr("works") + ", " + modelData.value
                    Row {
                        x: 9; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 18
                        spacing: 8
                        PartIcon { key: modelData.key; box: 26; anchors.verticalCenter: parent.verticalCenter }
                        Column {
                            width: parent.width - 34
                            anchors.verticalCenter: parent.verticalCenter
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.name; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.value; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                        }
                    }
                }
            }
        }
        Words {
            visible: page.partsWith("nothere").length > 0
            text: qsTr("Not in this computer: %1").arg(page.partsWith("nothere").map((p) => p.name).join(", "))
        }
        Words {
            visible: page.partsWith("untried").length > 0
            text: qsTr("Not tried: %1.").arg(page.partsWith("untried").map((p) => p.name).join(", "))
        }
        Footer {
            note: ThisComputer.kept === "stick" && ThisComputer.medium !== "" ? qsTr("The report stays until you turn the computer off. Install Zirah now to take it along.")
                : ThisComputer.kept === "stick" ? qsTr("The report is kept on this stick. Install Zirah takes it along.")
                : ThisComputer.kept === "home" ? qsTr("The report is kept in your own folder.")
                : ThisComputer.kept === "failed" ? qsTr("The report couldn’t be kept.") : ""
            FButton { text: qsTr("Report…"); onClicked: page.view = "report" }
            FButton { text: qsTr("Leave it running…"); onClicked: page.view = "long" }
            FButton { visible: ThisComputer.stick; primary: true; text: qsTr("Install Zirah…"); onClicked: Doctor.openApp("org.zirah.InstallZirah") }
        }
    }

    // =========================================================== a step from the stick: the add-on
    Column {
        id: addonView
        visible: page.view === "addon"
        width: parent ? parent.width : 0
        spacing: 12
        readonly property var a: ThisComputer.addon
        readonly property string s: a.state || ""
        Stage {
            n: 1; icn: "download"
            title: qsTr("Onto the stick")
            words: qsTr("About %1 MB onto the stick’s own space, checked against Zirah’s signature.").arg(addonView.a.mb || 180)
            mark: addonView.s === "ready" || addonView.s === "restarting" || addonView.s === "on" ? "ok" : addonView.s === "bad" ? "bad" : addonView.s === "" ? "none" : "now"
            value: addonView.s === "installing" ? (addonView.a.progress || 0) / 100 : -1
        }
        Stage {
            n: 2; icn: "restart"
            title: qsTr("Start the stick again")
            words: qsTr("Graphics add-ons come in at the start. Try Zirah opens again by itself, and the check goes on where it was. If the screen stays dark, the stick starts without it next time.")
            mark: addonView.s === "restarting" ? "now" : addonView.s === "on" ? "ok" : "none"
            value: -1
        }
        Stage {
            n: 3; icn: "graphics"
            title: qsTr("Check the graphics again")
            words: qsTr("Doctor looks at the card with its driver, and the verdict says whether it drew.")
            mark: addonView.s === "on" ? "ok" : "none"
            value: -1
        }
        DocCard {
            visible: addonView.s === "bad"
            tone: "bad"
            Words { color: DoctorLook.text; text: (addonView.a.error || "") !== "" ? addonView.a.error : qsTr("The add-on couldn’t come onto the stick.") }
        }
        Footer {
            note: qsTr("Nothing on this computer’s disk changes: only the stick.")
            FButton { text: qsTr("Back to the verdicts"); onClicked: page.view = "main" }
            FButton { visible: ThisComputer.addon.state === "ready"; primary: true; text: qsTr("Start the stick again"); onClicked: ThisComputer.restartForAddon() }
        }
    }

    // =========================================================== sleep, and leaving it running
    Column {
        id: longView
        visible: page.view === "long"
        width: parent ? parent.width : 0
        spacing: 12
        readonly property var lr: ThisComputer.longRun
        DocCard {
            Row {
                width: parent.width
                spacing: 10
                PartIcon { key: "sleep"; box: 30 }
                Column {
                    width: parent.width - 40 - sleepPill.width - 10
                    Text { text: qsTr("Sleep and wake"); color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                    Words { text: page.partOf("sleep") ? page.partOf("sleep").value : "" }
                }
                VerdictPill { id: sleepPill; verdict: page.partOf("sleep") ? page.partOf("sleep").verdict : "untried" }
            }
            Words { visible: ThisComputer.wifiBackSeconds >= 0; text: qsTr("Wi-Fi joined again in %n second(s)", "", ThisComputer.wifiBackSeconds) }
            FButton {   // (not where it can't sleep, as in a virtual machine: the try would only fail)
                visible: !page.partOf("sleep") || page.partOf("sleep").verdict !== "nothere"
                enabled: ThisComputer.sleepState !== "sleeping"; text: ThisComputer.sleepState === "" ? qsTr("Sleep for 20 seconds") : qsTr("Sleep again"); onClicked: ThisComputer.testSleep()
            }
        }
        DocCard {
            // (a computer without a Wi-Fi card has nothing here to leave running)
            visible: longView.lr.running === true || !page.partOf("wifi") || page.partOf("wifi").verdict !== "nothere"
            Row {
                width: parent.width
                spacing: 10
                PartIcon { key: "wifi"; box: 30 }
                Column {
                    width: parent.width - 40
                    Text { text: qsTr("Wi-Fi, kept busy with the router"); color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                    Words { text: qsTr("No internet traffic: a few small knocks on the router every few seconds, so a card that falls over is seen falling.") }
                }
            }
            BarTrack {
                visible: longView.lr.running === true
                value: longView.lr.minutes > 0 ? 1 - longView.lr.secondsLeft / (longView.lr.minutes * 60) : 0
                fill: page.hue("wifi").fill
            }
            Words {
                visible: longView.lr.running === true
                text: qsTr("%1 min left · fell over %n time(s) so far", "", longView.lr.drops || 0).arg(Math.ceil((longView.lr.secondsLeft || 0) / 60))
            }
            Repeater {
                model: longView.lr.events || []
                delegate: Row {
                    required property var modelData
                    spacing: 8
                    StatusIcon { size: 16; tone: modelData.tone; anchors.verticalCenter: parent.verticalCenter }
                    Text { text: modelData.at; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); width: 52 }
                    Text { text: modelData.words; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
            Words {
                visible: !longView.lr.running && (longView.lr.batteryFrom || -1) >= 0 && (longView.lr.watched || 0) > 0
                text: qsTr("Battery went from %1% to %2%.").arg(longView.lr.batteryFrom).arg(longView.lr.batteryTo)
            }
            Row {
                spacing: 8
                FButton { visible: !longView.lr.running; primary: true; text: qsTr("Leave it running 15 minutes"); onClicked: ThisComputer.startLongRun(15) }
                FButton { visible: longView.lr.running === true; text: qsTr("Stop"); onClicked: ThisComputer.stopLongRun() }
            }
        }
        Footer {
            note: ThisComputer.stick ? qsTr("Sleep needs no password on the stick, as Install Zirah does.") : ""
            FButton { text: page.st === "done" ? qsTr("See the verdicts") : qsTr("Back to the tries"); primary: true; onClicked: page.view = "main" }
        }
    }

    // =========================================================== the report
    Column {
        visible: page.view === "report"
        width: parent ? parent.width : 0
        spacing: 12
        Row {
            width: parent.width
            spacing: 14
            Rectangle {
                id: paper
                width: Math.min(420, parent.width * 0.48)
                height: paperText.height + 36
                radius: DoctorLook.itemR
                color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.dk ? DoctorLook.mix(DoctorLook.card, "#FFFFFF", 0.06) : "#FFFFFF"
                border.width: 1
                border.color: DoctorLook.cardBorder
                Text {
                    id: paperText
                    x: 18; y: 18
                    width: parent.width - 36
                    wrapMode: Text.Wrap
                    text: ThisComputer.reportText
                    color: DoctorLook.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                    lineHeight: 1.2
                    textFormat: Text.PlainText
                    Accessible.role: Accessible.StaticText
                }
            }
            Column {
                width: parent.width - paper.width - 14
                spacing: 10
                DocCard {
                    Row {
                        spacing: 10
                        PartIcon { key: "stick"; box: 30 }
                        Column {
                            Text { text: ThisComputer.stick && ThisComputer.medium !== "" ? qsTr("Kept until you turn it off") : ThisComputer.stick ? qsTr("Kept on this stick") : qsTr("Kept in your own folder"); color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold }
                            Words { width: 260; text: ThisComputer.stick && ThisComputer.medium !== "" ? qsTr("In memory only: Zirah started from a DVD or Ventoy keeps nothing.") : ThisComputer.stick ? qsTr("Not on this computer. Still there after you turn it off.") : qsTr("Only on this computer.") }
                        }
                    }
                    Words {
                        visible: ThisComputer.stick
                        text: ThisComputer.medium !== "" ? qsTr("Install Zirah now, before turning off, and it takes the report onto the new disk. Doctor › This computer shows it there.")
                              : qsTr("Install Zirah takes it onto the new disk, and Doctor › This computer shows it there. A stick tried on several computers keeps one report each.")
                    }
                    Row {
                        spacing: 7
                        FButton { text: qsTr("Save a copy…"); onClicked: ThisComputer.saveCopy() }
                        FButton { text: ThisComputer.stick ? qsTr("Delete from the stick") : qsTr("Delete it"); enabled: ThisComputer.kept !== ""; onClicked: ThisComputer.forget() }
                    }
                }
                DocCard {
                    Row {
                        spacing: 10
                        PartIcon { key: "send"; box: 30 }
                        Column {
                            Text { text: qsTr("Send it with a problem report"); color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold }
                            Words { width: 260; text: qsTr("So what doesn’t work yet is counted, and faults get fixed.") }
                        }
                    }
                    Words { text: qsTr("Opens the usual problem report window. You read every line first, and nothing goes until you press Send there. It goes only to Zirah’s own receiver.") }
                    Row {
                        spacing: 9
                        FButton { primary: true; text: qsTr("Look and send…"); onClicked: ThisComputer.send() }
                        Words { width: 160; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Never sent by itself.") }
                    }
                }
                DocCard {
                    Row {
                        spacing: 10
                        PartIcon { key: "globe"; box: 30 }
                        Column {
                            Text { text: qsTr("The public list of tested computers"); color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold }
                            Words { width: 260; text: qsTr("On zirah.org, so others can see what works.") }
                        }
                    }
                    Words {
                        visible: (ThisComputer.earlier.listed || "") !== ""
                        color: DoctorLook.text
                        text: qsTr("This computer is on the list as report %1. The code that takes it off again is kept with this report.").arg(ThisComputer.earlier.listed || "")
                    }
                    Words {
                        text: qsTr("In the problem report window, a second tick adds this computer to it. It starts off. Only one row appears: the maker and model, the chips, the Zirah version, the month and what worked. Never your name, files, networks, where you are or the computer’s serial number. It stays until you remove it with the code in the report.")
                    }
                    // The row as it would appear
                    Rectangle {
                        width: parent.width
                        height: 30
                        radius: DoctorLook.itemR
                        color: "transparent"
                        border.width: 1
                        border.color: DoctorLook.cardBorder
                        Row {
                            x: 9; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 18
                            spacing: 8
                            Text { id: rowName; text: page.pc.name || ""; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                            Text {
                                width: parent.width - rowName.width - rowBars.width - 16; elide: Text.ElideRight
                                text: [page.pc.cpu, page.pc.gpu, page.pc.version].filter((x) => x).join(" · ")
                                color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                            }
                            Row {
                                id: rowBars
                                spacing: 2
                                anchors.verticalCenter: parent.verticalCenter
                                Repeater {
                                    model: page.parts
                                    delegate: Rectangle {
                                        required property var modelData
                                        width: 4; height: 12; radius: DoctorLook.square ? 0 : 1
                                        color: DoctorLook.mono ? (modelData.verdict === "works" ? DoctorLook.ink : "transparent") : DoctorLook.tone(page.toneOf(modelData.verdict)).fill
                                        border.width: DoctorLook.mono && modelData.verdict !== "works" ? 1 : 0
                                        border.color: DoctorLook.ink
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        Footer {
            note: qsTr("Nothing was sent. The report waits until you choose.")
            FButton { text: qsTr("Back to the verdicts"); onClicked: page.view = "main" }
            FButton { visible: ThisComputer.stick; primary: true; text: qsTr("Install Zirah…"); onClicked: Doctor.openApp("org.zirah.InstallZirah") }
        }
    }

    // ---- the parts the views share ----
    component Footer: Item {
        property string note: ""
        default property alias buttons: footRow.data
        width: parent ? parent.width : 0
        height: 48
        Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
        Text {
            anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 6
            width: parent.width - footRow.width - 16; elide: Text.ElideRight
            text: parent.note
            color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Row {
            id: footRow
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 6
            spacing: 8
        }
    }
    component Stage: DocCard {
        property int n: 1
        property string icn: ""
        property string title: ""
        property string words: ""
        property string mark: "none"
        property real value: -1
        Row {
            width: parent.width
            spacing: 12
            Rectangle {
                width: 26; height: 26
                radius: DoctorLook.square ? 0 : 13
                color: DoctorLook.accent
                Text { anchors.centerIn: parent; text: n; color: DoctorLook.onAccent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
            }
            Column {
                width: parent.width - 26 - 24 - 24
                spacing: 3
                Text { text: title; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold }
                Words { text: words }
                BarTrack { visible: value >= 0; value: Math.max(0, value); fill: DoctorLook.accent }
            }
            StatusIcon { size: 20; tone: mark }
        }
    }
    // A laptop, drawn: its parts' dots light up as each is looked at (board PcCheck step 2)
    component Laptop: Item {
        id: lap
        property bool lit: true
        readonly property var spots: ({ camera: [0.5, 0.06], mic: [0.6, 0.06], wifi: [0.88, 0.1], bluetooth: [0.12, 0.1], graphics: [0.5, 0.34],
                                        secureboot: [0.3, 0.34], disk: [0.7, 0.34], speakers: [0.1, 0.8], keys: [0.4, 0.78], touchpad: [0.5, 0.92],
                                        fingerprint: [0.74, 0.86], battery: [0.9, 0.8], sleep: [0.22, 0.56], printers: [0.78, 0.56] })
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("A laptop whose parts light up as each is looked at")
        Rectangle {   // the screen
            x: lap.width * 0.1; y: 0
            width: lap.width * 0.8; height: lap.height * 0.68
            radius: DoctorLook.square ? 0 : 8
            color: DoctorLook.dk ? "#1E2433" : DoctorLook.mono ? DoctorLook.paper : "#E8ECF3"
            border.width: 2
            border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.dk ? "#3A4357" : "#9AA4B6"
            Rectangle {
                anchors.fill: parent; anchors.margins: 8; anchors.topMargin: 14
                radius: DoctorLook.square ? 0 : 3
                color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.mix(DoctorLook.accent, DoctorLook.dk ? "#0F172A" : "#FFFFFF", 0.82)
            }
        }
        Rectangle {   // the base
            x: 0; y: lap.height * 0.68
            width: lap.width; height: lap.height * 0.32
            radius: DoctorLook.square ? 0 : 8
            color: DoctorLook.dk ? "#283044" : DoctorLook.mono ? DoctorLook.paper : "#D5DBE6"
            border.width: 2
            border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.dk ? "#3A4357" : "#9AA4B6"
            Rectangle {   // the touchpad
                anchors.horizontalCenter: parent.horizontalCenter
                y: parent.height * 0.52
                width: parent.width * 0.26; height: parent.height * 0.36
                radius: DoctorLook.square ? 0 : 3
                color: "transparent"
                border.width: 1.5
                border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.dk ? "#4A5470" : "#A9B2C3"
            }
        }
        Repeater {
            model: lap.lit ? page.parts : []
            delegate: Rectangle {
                required property var modelData
                readonly property var at: lap.spots[modelData.key] || [0.5, 0.5]
                readonly property string tone: modelData.asking ? "info" : modelData.verdict === "untried" ? "info" : page.toneOf(modelData.verdict)
                x: lap.width * at[0] - width / 2; y: lap.height * at[1] - height / 2
                width: 14; height: 14
                radius: DoctorLook.square ? 0 : 7
                color: modelData.asking ? "transparent" : DoctorLook.dotFill(tone)
                border.width: modelData.asking ? 2 : DoctorLook.dotRing(tone)
                border.color: modelData.asking ? DoctorLook.tone("info").fill : DoctorLook.ink
                SequentialAnimation on opacity {
                    running: modelData.asking && !Theme.reduceMotion
                    loops: Animation.Infinite
                    NumberAnimation { from: 1; to: 0.35; duration: 600 }
                    NumberAnimation { from: 0.35; to: 1; duration: 600 }
                }
            }
        }
    }
}
