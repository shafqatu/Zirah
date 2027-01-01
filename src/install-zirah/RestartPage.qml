import QtQuick
import Zirah.Ui
import Zirah.InstallZirah

// Step 4 of the stick's first-start screen (Install Zirah run by Welcome,
// --stick), in place of Done: Zirah is installed, take out the stick and
// restart (by itself after 12 seconds), what the stick carried to the
// computer so its first start won't ask again, and what that first start
// still asks. When Zirah's Secure Boot key waits for the blue screen, the
// code shows here and nothing restarts by itself: it has to be noted first.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var d: Look.deep(Look.doneHue)
    readonly property bool sb: Setup.mok === "queued"
    readonly property var carry: Setup.carry || ({})
    readonly property var went: (Setup.carried && Setup.carried.items) || []
    // An add-on tried from the stick that couldn't go along ("addon-later:NAME")
    readonly property var later: went.filter((x) => x.indexOf("addon-later:") === 0).map((x) => x.slice(12))
    function addonWords(name) {
        return ({ "nvidia": qsTr("The NVIDIA add-on"), "nvidia-open": qsTr("The NVIDIA add-on"), "printer-drivers": qsTr("The printer drivers") })[name] || qsTr("The “%1” add-on").arg(name)
    }
    property int secondsLeft: 12

    Timer {
        running: !page.sb && !Setup.demo && page.secondsLeft > 0
        interval: 1000; repeat: true
        onTriggered: { page.secondsLeft -= 1; if (page.secondsLeft === 0) Setup.restart() }
    }

    component Chip: Rectangle {
        id: chip
        property string icon: ""
        property string text: ""
        width: chipRow.implicitWidth + 22; height: 30
        radius: Look.square ? 0 : Look.k.chipR
        color: Look.mono ? Look.paper : Look.k.tile
        border.width: 1; border.color: Look.mono ? Look.ink : Look.k.tileBorder
        Row {
            id: chipRow
            anchors.centerIn: parent
            spacing: 7
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 1.9; path: chip.icon; color: Look.k.text }
            Text { anchors.verticalCenter: parent.verticalCenter; text: chip.text; color: Look.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
        }
    }

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        Column {
            width: parent.width
            spacing: 14

            Deep {
                id: hero
                width: parent.width
                height: page.sb ? 196 : 230
                hue: Look.doneHue
                rings: [{ right: -60, top: -90, size: 260, width: 26 }, { right: 170, top: 120, size: 200, width: 18 }]
                Column {
                    x: 30; y: 26
                    width: parent.width - 60
                    spacing: 12
                    Rectangle {
                        visible: !page.sb
                        width: 54; height: 54
                        radius: Look.square ? 0 : 27
                        color: page.d.chip
                        border.width: 1; border.color: page.d.chipBorder
                        PathIcon { anchors.centerIn: parent; size: 30; lineWidth: 2.6; path: "M5 12.5l4.5 4.5L19 7.5"; color: page.d.text }
                    }
                    Text {
                        text: qsTr("Zirah is installed")
                        color: page.d.text
                        font.family: Look.mono ? Theme.t.font : (Theme.t.brandFont || Theme.t.font)
                        font.pixelSize: Theme.fs(30); font.weight: Font.Bold
                    }
                    Text {
                        width: Math.min(parent.width, 560)
                        wrapMode: Text.Wrap
                        lineHeight: 1.3
                        text: Setup.medium === "disc" ? qsTr("Take out the DVD, then restart. Zirah starts from its own disk and finishes setting up there: your account, how careful it is, your recovery key and your look.")
                                                    : qsTr("Take out the USB stick, then restart. Zirah starts from its own disk and finishes setting up there: your account, how careful it is, your recovery key and your look.")
                        color: page.d.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(14)
                    }
                    Row {
                        spacing: 12
                        // A white button on the deep card
                        Rectangle {
                            id: now
                            width: nowText.implicitWidth + 40; height: 34
                            radius: Theme.t.pRadius
                            color: Look.mono ? Look.paper : "#FFFFFF"
                            border.width: Look.mono || Look.unix ? 2 : 0; border.color: Look.mono ? Look.paper : Qt.rgba(0, 0, 0, 0.2)
                            Rectangle { anchors.fill: parent; radius: parent.radius; color: nowMouse.pressed ? Qt.rgba(0, 0, 0, 0.12) : nowMouse.containsMouse ? Qt.rgba(0, 0, 0, 0.06) : "transparent" }
                            Text { id: nowText; anchors.centerIn: parent; text: qsTr("Restart now"); color: Look.mono ? Look.ink : "#0F172A"; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            MouseArea { id: nowMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Setup.restart() }
                            Accessible.role: Accessible.Button
                            Accessible.name: nowText.text
                            activeFocusOnTab: true
                            Keys.onReturnPressed: Setup.restart()
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: page.sb ? qsTr("Note the code below first: the blue screen asks for it.")
                                          : qsTr("Restarting by itself in %1 s").arg(page.secondsLeft)
                            color: page.d.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                        }
                    }
                }
            }

            // What went with it
            Tile {
                big: true
                width: parent.width
                height: carriedCol.implicitHeight + 32
                visible: chips.count > 0
                Column {
                    id: carriedCol
                    x: 18; y: 16
                    width: parent.width - 36
                    spacing: 10
                    Text { text: qsTr("Carried to the computer, so it won’t ask again"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Flow {
                        width: parent.width
                        spacing: 8
                        Repeater {
                            id: chips
                            model: {
                                const w = page.went, c = page.carry, out = []
                                if (w.indexOf("language") >= 0) out.push(["M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.4 2.5 3.6 5.5 3.6 9s-1.2 6.5-3.6 9 M12 3c-2.4 2.5-3.6 5.5-3.6 9s1.2 6.5 3.6 9", c.languageLabel || c.language])
                                if (w.indexOf("keyboard") >= 0) out.push(["M3 7h18v10H3z M7 11h.01 M11 11h.01 M15 11h.01 M8 14h8", c.keyboardLabel || c.keyboard])
                                if (w.indexOf("timezone") >= 0) out.push(["M12 7v5l3 2 M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z", c.zoneLabel || c.timezone])
                                if (w.indexOf("wifi") >= 0) out.push(["M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M2 9a15 15 0 0 1 20 0 M12 19.5h.01", qsTr("Wi-Fi “%1”").arg(Setup.carried.wifi)])
                                // Zirah Doctor's check of this computer, and an add-on tried with it from the stick
                                if (w.indexOf("check") >= 0) out.push(["M5 5h14v10H5z M3 19h18 M9 10l2 2 4-4", qsTr("The check of this computer")])
                                for (const x of w) if (x.indexOf("addon:") === 0) out.push(["M3 7h18v10H3z M7 17v3 M11 17v3 M15 17v3 M7 10h6v4H7z", page.addonWords(x.slice(6))])
                                return out
                            }
                            delegate: Chip {
                                required property var modelData
                                icon: modelData[0]
                                text: modelData[1]
                            }
                        }
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: (page.went.indexOf("wifi") >= 0 ? qsTr("The Wi-Fi password goes with it, and is wiped from the start-up files once the computer has it. Nothing else from the stick is kept.")
                                                              : Setup.medium === "disc" ? qsTr("Nothing else from the DVD’s start is kept.") : qsTr("Nothing else from the stick is kept."))
                              + (page.later.length > 0 ? " " + qsTr("%1 didn’t fit on the start-up partition: Control Panel › Drivers offers it once the computer is online.").arg(page.later.map((n) => page.addonWords(n)).join(", ")) : "")
                        color: page.k.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }

            // What the computer's first start still asks
            Tile {
                visible: !page.sb
                big: true
                width: parent.width
                height: 122
                Text { x: 18; y: 16; text: qsTr("Asked once, on the computer"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Row {
                    id: asked
                    x: 18; y: 44
                    width: parent.width - 36
                    spacing: 10
                    Repeater {
                        model: [["M12 12a4 4 0 1 0 0-8a4 4 0 1 0 0 8z M4 21c1-4 4.5-6 8-6s7 2 8 6", qsTr("Your account")],
                                ["M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z", qsTr("Security level")],
                                ["M15 3a6 6 0 1 1-5.2 9L3 18.8V21h3v-2h2v-2h2l1.3-1.3 M16 7h.01", qsTr("Recovery key")],
                                ["M12 3a9 9 0 0 0 0 18c1.1 0 2-.9 2-2 0-.5-.2-1-.5-1.3-.3-.4-.5-.8-.5-1.3 0-1.1.9-2 2-2h2.4A4.6 4.6 0 0 0 22 9.8C22 6 17.5 3 12 3z", qsTr("Look")],
                                ["M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.4 2.5 3.6 5.5 3.6 9s-1.2 6.5-3.6 9", qsTr("Browser")],
                                ["M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3", qsTr("Privacy")]]
                        delegate: Tile {
                            required property var modelData
                            dashed: true
                            width: (asked.width - 50) / 6; height: 62
                            Column {
                                anchors.centerIn: parent
                                spacing: 6
                                PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 20; lineWidth: 1.9; path: modelData[0]; color: page.k.muted }
                                Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData[1]; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
                            }
                        }
                    }
                }
            }

            // The code for the blue screen (the next start asks to trust Zirah's key)
            Tile {
                visible: page.sb
                big: true
                width: parent.width
                height: 66
                IconBox {
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    path: "M15 3a6 6 0 1 1-5.2 9L3 18.8V21h3v-2h2v-2h2l1.3-1.3 M16 7h.01"
                    color: page.k.accSoft
                    ink: page.k.acc
                }
                Column {
                    x: 16 + 34 + 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text { text: qsTr("Your code for the blue screen"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { text: qsTr("A key within 10 seconds, then Enroll MOK, Continue, Yes, the code."); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
                Digits {
                    anchors.right: parent.right; anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    code: Setup.code
                    spacing: 6
                    boxWidth: 32; boxHeight: 40; fontSize: 20
                    radius: page.k.boxR
                    fill: page.k.tile
                    edge: page.k.tileBorder
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: "M9 3h6v6H9z M7 9h10v9a3 3 0 0 1-3 3h-4a3 3 0 0 1-3-3z"
        text: Setup.medium === "disc" ? qsTr("The DVD isn’t needed any more. Keep it for Repair.") : qsTr("The stick isn’t needed any more. Keep it for Repair.")
    }
}
