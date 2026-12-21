import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// "A little stricter until you're home" (board TravelHome, Stricter away): six
// locks, a switch each. Five are the security service's (zirah-securityd,
// locks.h) and hold while away; the PIN is the disk's own.
Column {
    id: view
    property var page
    spacing: 14
    readonly property var locks: Travel.locks
    readonly property var disk: DiskKey.status
    readonly property bool known: locks.usb !== undefined
    readonly property bool canPin: disk.encrypted === true && disk.chip === true && disk.tpm !== false
    readonly property bool strict: locks.level === "strict"
    readonly property bool allOn: known && locks.usb && locks.finger && locks.idle && locks.vpn && locks.hidden && (disk.hasPin === true || !canPin)
    readonly property var cards: [
        { id: "pin", hue: TravelLook.house, title: qsTr("A PIN before it starts"),
          text: disk.encrypted !== true ? qsTr("This computer’s disk isn’t encrypted, so there’s nothing to unlock")
              : disk.hasPassword ? qsTr("No security chip here: your start-up password is asked already")
              : !canPin ? qsTr("Set a start-up password in Security Center")
              : strict && disk.hasPin ? qsTr("On already: this computer is Strict") : disk.hasPin && !Travel.pinForTrip ? qsTr("On already, and stays after the trip") : qsTr("The disk stays shut without it"),
          a: "M14.1 24a2.9 2.9 0 1 0 5.8 0a2.9 2.9 0 1 0 -5.8 0z M24.1 24a2.9 2.9 0 1 0 5.8 0a2.9 2.9 0 1 0 -5.8 0z M34.1 24a2.9 2.9 0 1 0 5.8 0a2.9 2.9 0 1 0 -5.8 0z M44.1 24a2.9 2.9 0 1 0 5.8 0a2.9 2.9 0 1 0 -5.8 0z", b: "M6 13h52v22H6z" },
        { id: "finger", hue: "#7C3AED", title: qsTr("Your password, not your finger"), text: qsTr("At sign-in and at the lock screen"),
          a: "", b: "M19 31c1.4-3.5 1.8-6 1.8-9.5a11.2 11.2 0 0 1 22.4 0c0 4.5-.4 8-1.4 11.5 M25.5 35c1.5-4.5 1.9-8.5 1.9-13a4.6 4.6 0 0 1 9.2 0c0 5.5-.6 10-2 14.5 M24 9.5c2.3-1.6 5-2.5 8-2.5s5.7.9 8 2.5 M11 41L53 5" },
        { id: "usb", hue: "#DC2626", title: qsTr("New USB devices wait"), text: strict ? qsTr("On already: this computer is Strict") : qsTr("Even a mouse has to be let in"),
          a: "M34 15h20v16H34z", b: "M4 23h14 M14 18l5 5-5 5 M26 8v30" },
        { id: "idle", hue: "#B45309", title: qsTr("Locks when the lid closes"), text: strict ? qsTr("On already: this computer is Strict") : qsTr("And after %1 minutes, not %2").arg(Say.digits("2")).arg(Say.digits("5")),
          a: "M8 34h48l4 5H4z", b: "M14 31L24 10h28 M33 25v-3a4 4 0 0 1 8 0v3 M31 25h12v7H31z" },
        { id: "vpn", hue: "#0F766E", title: qsTr("VPN first on open Wi-Fi"), text: locks.vpns === 0 ? qsTr("You have no VPN yet. Add one, and nothing goes out before it’s up") : qsTr("Nothing goes out before it’s up"),
          a: "M29 36a3 3 0 1 0 6 0a3 3 0 1 0 -6 0z", b: "M12 18a28 28 0 0 1 40 0 M19 26a18 18 0 0 1 26 0 M50 30v10 M45 35h10" },
        { id: "hidden", hue: "#64748B", title: qsTr("Not seen by others"), text: qsTr("Nearby Share, Bluetooth and remote login off"),
          a: "M27 23a5 5 0 1 0 10 0a5 5 0 1 0 -10 0z", b: "M18 10a18 18 0 0 0 0 26 M46 10a18 18 0 0 1 0 26 M10 42L54 4" }]
    function isOn(id) { return id === "pin" ? disk.hasPin === true || disk.hasPassword === true : locks[id] === true && !(id === "vpn" && locks.vpns === 0) }
    function canTurn(id) { return id === "pin" ? canPin && !(strict && disk.hasPin) && (disk.hasPin !== true || Travel.pinForTrip) : id === "vpn" ? locks.vpns !== 0 : known }
    function turn(id, on) {
        if (id === "pin") view.page.askPin(on ? "road" : "roadoff")
        else Travel.setLock(id, on)
    }
    function all(on) {
        for (const id of ["usb", "finger", "idle", "vpn", "hidden"]) if ((locks[id] === true) !== on) Travel.setLock(id, on)
        if (canPin && on && !disk.hasPin) view.page.askPin("road")
        else if (!on && canTurn("pin") && disk.hasPin) view.page.askPin("roadoff")
    }
    HeroCard {
        width: parent.width; height: Math.max(150, head.implicitHeight + 32)
        hue: TravelLook.house
        Door { id: door; x: 28; anchors.verticalCenter: parent.verticalCenter; size: 112 }
        Column {
            id: head
            anchors { left: door.right; leftMargin: 28; right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
            spacing: 4
            Line { width: parent.width; text: qsTr("A little stricter until you’re home"); size: 23; font.weight: Font.Bold; color: TravelLook.homeInk }
            Line { width: parent.width; size: 13; soft: true; text: Travel.away ? qsTr("Six locks for the road. They open again when you unpack.") : qsTr("Six locks for the road. They hold from the moment your trip is packed, and open again when you unpack.") }
        }
    }
    Grid {
        id: grid
        width: parent.width
        columns: width > 620 ? 2 : 1
        spacing: 14
        Repeater {
            model: view.cards
            PlainCard {
                id: card
                required property var modelData
                readonly property var h: VirusLook.hue(modelData.hue)
                readonly property bool on: view.isOn(modelData.id)
                width: (grid.width - (grid.columns - 1) * 14) / grid.columns
                height: Math.max(112, words.implicitHeight + 30)
                Rectangle {
                    id: pic
                    x: 18; anchors.verticalCenter: parent.verticalCenter
                    width: 100; height: 76; radius: VirusLook.square ? 0 : VirusLook.boxR
                    color: card.h.soft
                    border.width: VirusLook.mono ? 1 : 0; border.color: VirusLook.ink
                    opacity: card.on ? 1 : 0.5
                    VirusArt {
                        anchors.centerIn: parent; width: 84; height: 60; vw: 64; vh: 46
                        VirusPath { visible: card.modelData.a !== ""; d: card.modelData.a || "M0 0"; fill: VirusLook.mono ? VirusLook.ink : VirusLook.dk || VirusLook.classic ? card.h.mid : card.modelData.hue }
                        VirusPath { d: card.modelData.b; stroke: VirusLook.mono ? VirusLook.ink : card.h.ink; line: 2 }
                    }
                }
                Column {
                    id: words
                    anchors { left: pic.right; leftMargin: 17; right: flip.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 3
                    TwoLines { width: parent.width; title: card.modelData.title; text: card.modelData.text; titleSize: 14; textSize: 12 }
                    LinkText { visible: card.modelData.id === "vpn" && view.locks.vpns === 0; text: qsTr("Add a VPN…"); onClicked: view.page.host.open("network/vpn") }
                }
                Toggle {
                    id: flip
                    anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter }
                    name: card.modelData.title
                    checked: card.on
                    enabled: view.canTurn(card.modelData.id)
                    onToggled: (on) => view.turn(card.modelData.id, on)
                }
            }
        }
    }
    Item {
        width: parent.width; height: Math.max(32, note.implicitHeight)
        Line { id: note; anchors { left: parent.left; right: buttons.left; rightMargin: 16; verticalCenter: parent.verticalCenter } soft: true; size: 12.5; text: Travel.problem || (Travel.away ? qsTr("While you’re away, turning one off asks for your password.") : qsTr("The PIN asks for an administrator’s password once.")) }
        Row {
            id: buttons
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 8
            PushButton { height: 32; text: qsTr("All off"); enabled: view.known; onClicked: view.all(false) }
            PushButton { height: 32; primary: true; text: view.allOn ? qsTr("They’re on until you’re home") : qsTr("Keep these on until I’m home"); enabled: view.known && !view.allOn; onClicked: view.all(true) }
        }
    }
}
