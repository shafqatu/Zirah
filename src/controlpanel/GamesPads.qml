import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Games › Controllers (the Gaming board, step 3): each game
// controller with its battery, Test and Buzz; how to add one; what works;
// and the made-up pads apps make, apart. Test opens the button test
// (GamesTest.qml).
Column {
    id: pads
    property var page
    signal test(string id)
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    readonly property color hueColor: "#DC2626"
    function tone(name) { return mono ? c.text : name === "ok" ? (Theme.dark ? Qt.lighter(c.ok, 1.25) : Qt.darker(c.ok, 1.35)) : name === "warn" ? (Theme.dark ? Qt.lighter(c.warn, 1.2) : Qt.darker(c.warn, 1.6)) : name === "bad" ? c.bad : c.accent }
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var all: Games.state.pads || []
    readonly property var real: all.filter(p => !p.made)
    readonly property var madeUp: all.filter(p => p.made)

    function styleOf(kind) { return kind === "playstation" ? "p" : (kind === "switch" || kind === "valve") ? "n" : "x" }
    function kindWords(kind) {
        return kind === "xbox" ? qsTr("Xbox controller") : kind === "playstation" ? qsTr("PlayStation controller")
             : kind === "switch" ? qsTr("Switch controller") : kind === "valve" ? qsTr("Steam controller") : qsTr("Game controller")
    }
    function busWords(p) {
        return p.bus === "bluetooth" ? qsTr("Bluetooth") : p.bus === "usb" ? qsTr("USB cable") : qsTr("Connected")
    }

    // ---- nothing yet ----
    PageHero {
        visible: pads.real.length === 0
        width: parent.width; hue: pads.hueColor
        Row {
            width: parent.width; spacing: 22
            GamesPadArt { width: 190; style: "x"; hue: pads.hueColor; anchors.verticalCenter: parent.verticalCenter }
            Column {
                width: parent.width - 212; spacing: 6
                anchors.verticalCenter: parent.verticalCenter
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("No controller yet"); color: pads.c.text; font.family: pads.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Plug a controller in, or pair one in Bluetooth. It shows here by itself, with its battery, and on the top bar.")
                    color: pads.c.muted; font.family: pads.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Row {
                    topPadding: 6; spacing: 8
                    PushButton { primary: true; text: qsTr("Bluetooth…"); onClicked: if (pads.page.host) pads.page.host.open("bluetooth") }
                }
            }
        }
    }

    // ---- the controllers, and how to add another ----
    Flow {
        visible: pads.real.length > 0
        width: parent.width; spacing: 12
        readonly property int across: width > 780 ? 3 : 2
        readonly property real cardW: Math.floor((width - spacing * (across - 1)) / across)
        Repeater {
            model: pads.real
            Rectangle {
                id: card
                required property var modelData
                required property int index
                readonly property var pad: modelData
                readonly property bool low: pad.battery >= 0 && pad.battery < 25 && pad.charge !== "charging"
                width: parent.cardW; height: col.y + col.height + 14
                radius: pads.c.radius; color: pads.c.card; border.width: 1; border.color: pads.c.cardBorder
                clip: true
                Rectangle {
                    id: picture
                    width: parent.width; height: 128
                    radius: pads.c.square ? 0 : pads.c.radius
                    color: pads.mono ? "transparent" : pads.hue.wash
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: pads.c.cardBorder }
                    Rectangle { anchors.bottom: parent.bottom; anchors.bottomMargin: 1; width: parent.width; height: parent.radius; color: parent.color; visible: parent.radius > 0 }
                    GamesPadArt { anchors.centerIn: parent; width: 160; style: pads.styleOf(card.pad.kind); hue: pads.hueColor }
                    Rectangle {
                        x: 12; y: 10; height: 20; width: playerText.implicitWidth + 16
                        radius: pads.c.square ? 0 : 10
                        color: pads.mono ? pads.c.bg : Paint.alpha(pads.hueColor, 0.16)
                        border.width: pads.mono ? 1 : 0; border.color: pads.c.text
                        Text { id: playerText; anchors.centerIn: parent; text: qsTr("Player %1").arg(card.index + 1); color: pads.hue.ink; font.family: pads.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                    }
                }
                Column {
                    id: col
                    x: 15; y: picture.height + 12
                    width: parent.width - 30; spacing: 6
                    Text { width: parent.width; elide: Text.ElideRight; text: card.pad.name || pads.kindWords(card.pad.kind); color: pads.c.text; font.family: pads.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                    Row {
                        spacing: 6
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; color: pads.c.muted
                                   path: card.pad.bus === "bluetooth" ? "M7 7l10 10-5 5V2l5 5L7 17" : "M12 3v14 M9 6l3-3 3 3 M7 11v2l5 3 5-3v-2 M12 17a2 2 0 1 0 0 4a2 2 0 1 0 0-4z" }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: pads.busWords(card.pad) + " · " + pads.kindWords(card.pad.kind); color: pads.c.muted; font.family: pads.t.font; font.pixelSize: Theme.fs(12) }
                    }
                    // Its battery, as the pad says it
                    Row {
                        spacing: 7; height: 18
                        visible: card.pad.battery >= 0
                        readonly property color ink: pads.mono ? pads.c.text : card.low ? pads.tone("warn") : pads.tone("ok")
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2; color: parent.ink
                                   path: card.pad.charge === "charging" ? "M13 2L5 13h6l-1 9 8-11h-6z" : "M4 8h14v8H4z M20 11v2" }
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 64; height: 8; radius: pads.c.square ? 0 : 4
                            color: pads.mono ? pads.c.bg : Paint.alpha(pads.c.text, 0.1); border.width: pads.mono ? 1 : 0; border.color: pads.c.text
                            Rectangle { width: parent.width * Math.max(0, Math.min(100, card.pad.battery)) / 100; height: parent.height; radius: parent.radius; color: parent.parent.ink }
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: card.pad.charge === "charging" ? qsTr("%1% · charging").arg(card.pad.battery) : card.pad.charge === "full" ? qsTr("%1% · full").arg(card.pad.battery) : qsTr("%1%").arg(card.pad.battery)
                            color: parent.ink; font.family: pads.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        }
                    }
                    Text {
                        visible: card.pad.battery < 0
                        width: parent.width; wrapMode: Text.Wrap
                        text: card.pad.bus === "usb" ? qsTr("Powered by its cable") : qsTr("It doesn’t say how full its battery is")
                        color: pads.c.muted; font.family: pads.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Row {
                        topPadding: 2; spacing: 8
                        PushButton { text: qsTr("Test buttons"); enabled: (card.pad.event || "") !== ""; onClicked: pads.test(card.pad.id) }
                        PushButton { visible: !!card.pad.rumble; text: qsTr("Buzz"); onClicked: Games.rumble(card.pad.id) }
                    }
                }
            }
        }
        // How to add one
        Rectangle {
            width: parent.cardW; height: addCol.height + 28
            radius: pads.c.radius; color: "transparent"
            border.width: 1.5; border.color: pads.mono ? pads.c.text : Paint.alpha(pads.c.text, 0.28)
            Column {
                id: addCol
                x: 16; y: 14; width: parent.width - 32; spacing: 9
                Row {
                    spacing: 9
                    Rectangle {
                        width: 30; height: 30; radius: pads.c.square ? 0 : 8
                        readonly property var b: Paint.hue("#2563EB", pads.t, pads.c)
                        color: pads.mono ? "transparent" : b.soft; border.width: pads.mono ? 1 : 0; border.color: pads.c.text
                        PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.1; color: parent.b.ink; path: "M7 7l10 10-5 5V2l5 5L7 17" }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Add a controller"); color: pads.c.text; font.family: pads.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Plug it in, or put it in pairing mode and pair it in Bluetooth:"); color: pads.c.muted; font.family: pads.t.font; font.pixelSize: Theme.fs(12) }
                Repeater {
                    model: [qsTr("Xbox: hold the small pairing button on top until the light flashes fast"),
                            qsTr("PlayStation: hold Create and the PS button until the light blinks"),
                            qsTr("Switch Pro: hold the round sync button on top")]
                    Row {
                        required property string modelData
                        spacing: 7
                        Rectangle { y: 6; width: 6; height: 6; radius: pads.c.square ? 0 : 3; color: pads.mono ? pads.c.text : "#2563EB" }
                        Text { width: addCol.width - 14; wrapMode: Text.Wrap; text: parent.modelData; color: pads.c.text; font.family: pads.t.font; font.pixelSize: Theme.fs(12) }
                    }
                }
                PushButton { text: qsTr("Bluetooth…"); onClicked: if (pads.page.host) pads.page.host.open("bluetooth") }
            }
        }
    }

    // ---- what works ----
    Text { text: qsTr("WORKS WITH"); color: pads.c.muted; font.family: pads.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
    Row {
        width: parent.width; spacing: 10
        Repeater {
            model: [{ ok: true, a: qsTr("Xbox One and Series"), b: qsTr("USB and Bluetooth; battery shown") },
                    { ok: true, a: qsTr("PlayStation 4 and 5"), b: qsTr("USB and Bluetooth; light, battery, touch pad") },
                    { ok: true, a: qsTr("Switch Pro and Joy-Con"), b: qsTr("Bluetooth and USB; battery shown") },
                    { ok: false, a: qsTr("Xbox’s own USB dongle"), b: qsTr("needs a driver Linux doesn’t have: not yet") }]
            Rectangle {
                id: works
                required property var modelData
                width: (parent.width - 30) / 4; height: worksCol.height + 20
                radius: pads.c.radius; color: pads.c.card; border.width: 1; border.color: pads.c.cardBorder
                Column {
                    id: worksCol
                    x: 12; y: 10; width: parent.width - 24; spacing: 4
                    Row {
                        spacing: 7
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.4; color: pads.tone(works.modelData.ok ? "ok" : "warn")
                                   path: works.modelData.ok ? "M5 12.5l4.5 4.5L19 7.5" : "M12 4l9 16H3z M12 10v4 M12 17h.01" }
                        Text { width: worksCol.width - 22; wrapMode: Text.Wrap; text: works.modelData.a; color: pads.c.text; font.family: pads.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: works.modelData.b; color: pads.c.muted; font.family: pads.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
        }
    }

    // ---- on the top bar ----
    Rectangle {
        width: parent.width; height: barRow.height + 24
        radius: pads.c.radius
        color: pads.mono ? "transparent" : pads.hue.wash
        border.width: 1; border.color: pads.mono ? pads.c.text : pads.hue.border
        Row {
            id: barRow
            x: 14; y: 12; width: parent.width - 28; spacing: 16
            // A slice of the top bar: each pad's battery beside the computer's
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: barPic.implicitWidth + 24; height: 30
                radius: pads.c.square ? 0 : 7
                color: pads.mono ? pads.c.bg : pads.t.barSolid
                border.width: 1; border.color: pads.c.cardBorder
                Row {
                    id: barPic
                    anchors.centerIn: parent; spacing: 12
                    Repeater {
                        model: pads.real.length > 0 ? pads.real.slice(0, 2) : [{ battery: 72, charge: "" }]
                        Row {
                            required property var modelData
                            spacing: 4
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 1.9; color: pads.mono ? pads.c.text : pads.t.barText
                                       path: "M7 9h10a4 4 0 0 1 4 4 3 3 0 0 1-5 2.2L14.5 14h-5L8 15.2A3 3 0 0 1 3 13a4 4 0 0 1 4-4z M8 11v3 M6.5 12.5h3 M15.5 12h.01 M17.5 13.5h.01" }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: parent.modelData.battery >= 0 ? qsTr("%1%").arg(parent.modelData.battery) : ""; color: pads.mono ? pads.c.text : pads.t.barText; font.family: pads.t.font; font.pixelSize: Theme.fs(12) }
                        }
                    }
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 1.9; color: pads.mono ? pads.c.text : pads.t.barText; path: "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01" }
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 1.9; color: pads.mono ? pads.c.text : pads.t.barText; path: "M4 8h14v8H4z M20 11v2" }
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - barPic.implicitWidth - 40; wrapMode: Text.Wrap
                text: qsTr("Each controller’s battery sits next to the computer’s on the top bar; click it for this page. One note when a controller runs low, never while it charges.")
                color: pads.c.text; font.family: pads.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    // ---- the made-up pads apps make (Steam's remapping) ----
    Column {
        visible: pads.madeUp.length > 0
        width: parent.width; spacing: 8
        Text { text: qsTr("MADE UP BY STEAM OR ANOTHER APP"); color: pads.c.muted; font.family: pads.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
        Card {
            width: parent.width
            Repeater {
                model: pads.madeUp
                SettingRow {
                    required property var modelData
                    required property int index
                    title: modelData.name || qsTr("Made-up controller")
                    subtitle: qsTr("Not a controller in your hands: an app makes it, to change what the buttons do")
                    dimmed: true
                    divider: index < pads.madeUp.length - 1
                }
            }
        }
    }

    // USB protection asks once for a controller on a cable
    Rectangle {
        width: parent.width; height: usbText.implicitHeight + 20
        radius: pads.c.radius
        color: pads.mono ? "transparent" : Paint.alpha(pads.c.text, 0.05)
        border.width: 1; border.color: pads.c.cardBorder
        PathIcon { x: 12; y: 10; size: 16; lineWidth: 2; color: pads.c.muted; path: "M12 3v14 M9 6l3-3 3 3 M7 11v2l5 3 5-3v-2 M12 17a2 2 0 1 0 0 4a2 2 0 1 0 0-4z" }
        Text {
            id: usbText
            x: 38; y: 10; width: parent.width - 50; wrapMode: Text.Wrap
            text: qsTr("Plugged in by cable, a controller is a new USB device: Zirah’s USB protection asks once (“A game controller was plugged in”), then remembers it.")
            color: pads.c.text; font.family: pads.t.font; font.pixelSize: Theme.fs(12)
        }
    }
}
