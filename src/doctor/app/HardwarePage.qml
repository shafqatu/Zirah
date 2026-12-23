import QtQuick
import Zirah.Ui
import Zirah.Doctor

// Hardware (board LendDesktop, step 5 "Repair preset"): the repair shop's own
// tests, for an account the computer is lent to with "The Doctor’s hardware
// tests" on (Shop). Six tiles — battery, keyboard, memory, disk, screen,
// speakers and mic — each a click away; Run all tests does them one after
// another. Every result goes into the Doctor's log and the shop's check-up
// (Shop.recordTest), which the owner sees afterwards. Under them, the driver
// add-ons and firmware updates the shop may put in.
DocPage {
    id: page
    title: qsTr("Hardware")
    text: qsTr("Tests for the repair shop. Nothing of %1’s is on this desktop.").arg(Shop.ownerFirst)
    showHead: false

    readonly property real contentWidth: Math.min(page.innerWidth, 1300)
    readonly property int columns: contentWidth >= 760 ? 3 : contentWidth >= 480 ? 2 : 1
    readonly property real tileWidth: (contentWidth - (columns - 1) * 12) / columns
    // Run all tests: the ones that need the shop go one after another; memory runs beside them
    property var queue: []
    readonly property bool runningAll: queue.length > 0

    Component.onCompleted: {
        Hardware.refresh(false)
        if (Shop.addons) ShopDrivers.refresh()
        if (Shop.firmware) ShopFirmware.refresh()
    }

    function runAll() {
        Hardware.refresh(true)
        if (!Hardware.memory.running) Hardware.startMemory()
        queue = Hardware.soundTools ? ["keyboard", "screen", "sound"] : ["keyboard", "screen"]
        Qt.callLater(next)
    }
    function next() {
        if (queue.length === 0) return
        const now = queue[0]
        if (now === "keyboard") keyTest.open()
        else if (now === "screen") screenTest.open()
        else if (now === "sound") soundSheet.begin()
    }
    function stepDone(which) {
        if (queue.length === 0 || queue[0] !== which) return
        queue = queue.slice(1)
        Qt.callLater(next)
    }
    function notYet(what) { return { tone: "none", value: qsTr("Not tested yet"), text: what } }

    // ---- the head: the doctor, the title, Run all tests (the board's) ----
    Item {
        width: page.contentWidth
        height: Math.max(56, headWords.height)
        ProfessorCorner {
            id: doctor
            size: 56
            move: page.runningAll || Hardware.memory.running ? "watch" : "calm"
            anchors.verticalCenter: parent.verticalCenter
        }
        Column {
            id: headWords
            x: doctor.width + 12
            width: parent.width - x - runAllButton.width - 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3
            Text {
                width: parent.width
                text: page.title
                wrapMode: Text.Wrap
                color: DoctorLook.text
                font.family: Theme.t.brandFont || Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold
                Accessible.role: Accessible.Heading
            }
            Text {
                width: parent.width
                text: page.text
                wrapMode: Text.Wrap
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.15
            }
        }
        PushButton {
            id: runAllButton
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            primary: true
            icon: DoctorLook.icons.steth
            enabled: !page.runningAll
            text: page.runningAll ? qsTr("Testing…") : qsTr("Run all tests")
            onClicked: page.runAll()
        }
    }

    // ---- the six tests ----
    Grid {
        id: tiles
        width: page.contentWidth
        columns: page.columns
        spacing: 12
        // A tile is as tall as the tallest in its row
        readonly property var all: [battery, keyboard, memory, disk, screen, sound]
        function rowHeight(i) {
            const c = page.columns, start = Math.floor(i / c) * c
            let h = 0
            for (let k = start; k < Math.min(start + c, all.length); ++k) h = Math.max(h, all[k].natural)
            return h
        }

        HwTile {
            id: battery
            readonly property var r: Hardware.battery
            width: page.tileWidth; minHeight: tiles.rowHeight(0)
            title: qsTr("Battery")
            icon: DoctorLook.icons.battery
            tone: r.done ? r.tone : "none"
            value: r.done ? r.value : qsTr("Looking…")
            text: r.text || ""
            onActivated: Hardware.refresh(true)
            BarTrack {
                visible: (battery.r.health || -1) >= 0
                thickness: 6
                value: (battery.r.health || 0) / 100
                fill: DoctorLook.mono ? DoctorLook.ink : DoctorLook.tone(battery.r.tone || "none").fill
            }
        }
        HwTile {
            id: keyboard
            readonly property var r: Hardware.keyboard.done ? Hardware.keyboard : page.notYet(qsTr("Press each key once"))
            width: page.tileWidth; minHeight: tiles.rowHeight(1)
            title: qsTr("Keyboard")
            icon: DoctorLook.icons.keyboard
            tone: r.tone
            busy: keyTest.visible
            value: r.value
            text: r.text
            onActivated: keyTest.open()
            KeyMap {
                compact: true
                keySize: Math.max(11, Math.min(17, (keyboard.width - 24 - 9 * 2) / 10))
                stuck: Hardware.keyboard.stuck || []
                lit: ({})
            }
        }
        HwTile {
            id: memory
            readonly property var r: Hardware.memory
            readonly property bool running: r.running === true
            width: page.tileWidth; minHeight: tiles.rowHeight(2)
            title: qsTr("Memory test")
            icon: DoctorLook.icons.memory
            busy: running
            tone: r.done ? r.tone : "none"
            value: running ? qsTr("Testing… %1%").arg(Math.round((r.fraction || 0) * 100)) : r.done ? r.value : qsTr("Not tested yet")
            text: running ? qsTr("Testing %1, what the system gives it").arg(r.tested || "") : r.done ? r.text : qsTr("A few minutes; the computer stays usable")
            onActivated: running ? Hardware.stopMemory() : Hardware.startMemory()
            BarTrack {
                visible: memory.running
                thickness: 6
                value: memory.r.fraction || 0
            }
            Text {
                visible: !memory.running && (memory.r.honest || "") !== ""
                width: parent.width
                text: memory.r.honest || ""
                wrapMode: Text.Wrap
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
            }
            Text {
                visible: memory.running
                text: qsTr("Click to stop")
                color: DoctorLook.accent
                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            }
        }
        HwTile {
            id: disk
            readonly property var r: Hardware.disk
            width: page.tileWidth; minHeight: tiles.rowHeight(3)
            title: qsTr("Disk")
            icon: DoctorLook.icons.disk
            tone: r.done ? r.tone : "none"
            value: r.done ? r.value : qsTr("Looking…")
            text: r.text || ""
            onActivated: Hardware.refresh(true)
        }
        HwTile {
            id: screen
            readonly property var r: Hardware.screen.done ? Hardware.screen : page.notYet(qsTr("Plain colours, full screen"))
            width: page.tileWidth; minHeight: tiles.rowHeight(4)
            title: qsTr("Screen")
            icon: DoctorLook.icons.laptop
            busy: screenTest.visible
            tone: r.tone
            value: r.value
            text: r.text
            onActivated: screenTest.open()
        }
        HwTile {
            id: sound
            readonly property var r: Hardware.sound.done ? Hardware.sound
                                   : Hardware.soundTools ? page.notYet(qsTr("Left, right, echo test"))
                                   : ({ tone: "none", value: qsTr("Can’t test here"), text: qsTr("PipeWire’s sound tools aren’t on this computer") })
            width: page.tileWidth; minHeight: tiles.rowHeight(5)
            title: qsTr("Speakers, mic")
            icon: DoctorLook.icons.sound
            busy: soundSheet.visible
            tone: r.tone
            value: r.value
            text: r.text
            onActivated: if (Hardware.soundTools) soundSheet.begin()
        }
    }

    // ---- drivers and firmware (the board's card) ----
    DocCard {
        id: extras
        visible: Shop.addons || Shop.firmware
        width: page.contentWidth
        padding: 14
        spacing: 12
        readonly property var addons: Shop.addons ? ShopDrivers.list : []
        readonly property var updates: Shop.firmware ? ShopFirmware.parts.filter((p) => !!p.update || p.state === "done" || (ShopFirmware.job.id || "") === p.id) : []
        Item {
            width: parent.width
            height: Math.max(capsLabel.height, seeNote.height)
            Text {
                id: capsLabel
                width: parent.width - seeNote.implicitWidth - 12
                text: Shop.addons && Shop.firmware ? qsTr("Drivers and firmware") : Shop.addons ? qsTr("Drivers") : qsTr("Firmware")
                font.capitalization: Font.AllUppercase
                elide: Text.ElideRight
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold; font.letterSpacing: 0.6
                Accessible.role: Accessible.Heading
            }
            Text {
                id: seeNote
                anchors.right: parent.right; anchors.baseline: capsLabel.baseline
                text: qsTr("%1 sees all of these afterwards").arg(Shop.ownerFirst)
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        Repeater {
            model: extras.addons
            delegate: AddonRow {
                required property var modelData
                a: modelData
            }
        }
        Repeater {
            model: extras.updates
            delegate: FirmwareRow {
                required property var modelData
                p: modelData
            }
        }
        Text {
            visible: extras.addons.length === 0 && extras.updates.length === 0
            width: parent.width
            text: (Shop.addons && !ShopDrivers.loaded) || (Shop.firmware && !ShopFirmware.loaded) ? qsTr("Looking…")
                : qsTr("No driver add-ons or firmware updates for this computer’s parts.")
            wrapMode: Text.Wrap
            color: DoctorLook.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Text {
            visible: ShopDrivers.error !== ""
            width: parent.width
            text: ShopDrivers.error
            wrapMode: Text.Wrap
            color: DoctorLook.tone("warn").ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    // ---- the tests' own windows and sheet ----
    KeyTestWindow {
        id: keyTest
        onFinished: page.stepDone("keyboard")
    }
    ScreenTestWindow {
        id: screenTest
        onFinished: page.stepDone("screen")
    }
    SoundSheet {
        id: soundSheet
        parent: page
        onFinished: page.stepDone("sound")
    }
}
