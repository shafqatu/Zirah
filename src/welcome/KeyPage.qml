import QtQuick
import Zirah.Ui
import Zirah.Welcome

// Step 5, Recovery key: made here (it replaces any earlier one) and shown
// once, in systemd's format, eight groups of eight letters, on a deep card;
// saved to a USB stick or written down; "I've kept it somewhere safe" is
// needed to go on. On a disk without encryption there's no key, and the page
// says why.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var h: host || ({})
    readonly property bool encrypted: Welcome.disk.encrypted === true
    // Zirah for Mac (Apple's Virtualization framework): FileVault locks the disk file (17 Dec 2026)
    readonly property bool onMac: Welcome.facts.mac === true
    readonly property bool chip: Welcome.disk.chip === true      // else a start-up password unlocks it
    readonly property var groups: Welcome.recoveryKey !== "" ? Welcome.recoveryKey.split("-") : []
    readonly property var d: Look.deep(Look.installHue)
    property bool choosing: false        // the sticks to save on, shown
    Timer { interval: 2000; repeat: true; running: page.choosing && Welcome.stickState !== "saving"; onTriggered: Welcome.refreshSticks() }

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        StepHeader {
            id: header
            width: parent.width
            eyebrow: page.host ? page.host.stepText("key") : ""
            title: page.encrypted ? qsTr("Save your recovery key") : qsTr("Recovery key")
            sub: !page.encrypted ? qsTr("The key that opens an encrypted disk when the security chip can’t.")
               : page.chip ? qsTr("Your disk is encrypted. If this computer’s security chip ever can’t unlock it, after a repair for example, you’ll need this key. We don’t keep a copy, so store it somewhere other than this computer.")
               : qsTr("Your disk is encrypted. If you ever forget your start-up password, or Zirah is repaired from the USB stick, you’ll need this key. We don’t keep a copy, so store it somewhere other than this computer.")
        }

        // ================= an encrypted disk: the key =================
        Column {
            visible: page.encrypted
            y: header.height + 14
            width: parent.width
            spacing: 12

            Deep {
                width: parent.width
                height: 172
                rings: [{ right: -40, top: -60, size: 200, width: 22 }, { right: 70, top: 90, size: 110, width: 12 }]
                // The key's picture
                Rectangle {
                    x: 22; y: 22
                    width: 46; height: 46; radius: Look.square ? 0 : 23
                    color: page.d.chip
                    border.width: 1; border.color: page.d.chipBorder
                    PathIcon {
                        anchors.centerIn: parent
                        size: 22; lineWidth: 2
                        path: "M15 7a4 4 0 1 0-3.7 5.5L4 19.8V21h3v-2h2v-2h2l1.5-1.5A4 4 0 0 0 15 7z M16.5 6.5h.01"
                        color: page.d.text
                    }
                }
                Column {
                    x: 86; y: 20
                    width: parent.width - x - 22
                    spacing: 10
                    Row {
                        width: parent.width
                        spacing: 10
                        Text {
                            text: qsTr("YOUR RECOVERY KEY")
                            color: page.d.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.9
                        }
                        Text {
                            visible: Welcome.recoveryKey !== ""
                            text: Welcome.disk.hasRecoveryKey ? qsTr("· New: a key made before no longer opens the disk") : qsTr("· Shown only here, only now")
                            color: page.d.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    // Eight groups of eight letters, four to a line
                    Grid {
                        id: keyGrid
                        visible: page.groups.length === 8
                        columns: 4
                        // Smaller letters where four groups don't fit the card (a 960-wide
                        // window): the whole key always shows, never cut off at the edge
                        TextMetrics { id: keyMetrics; font.family: Look.k.mono; font.pixelSize: Theme.fs(21); font.weight: Font.DemiBold; font.letterSpacing: 1.5; text: "mmmmmmmm" }
                        readonly property real keyFont: Math.max(11, Math.min(Theme.fs(21), Math.floor(Theme.fs(21) * (parent.width - 3 * columnSpacing - 4 * 22 - 4) / (4 * keyMetrics.advanceWidth))))
                        // (from the left in every language: it's copied and typed in this order)
                        property bool upright: true
                        columnSpacing: 20; rowSpacing: 8
                        Repeater {
                            model: page.groups
                            delegate: Rectangle {
                                required property string modelData
                                required property int index
                                width: groupText.implicitWidth + 22; height: 40
                                radius: Look.square ? 0 : 6
                                color: page.d.chip
                                border.width: 1; border.color: page.d.chipBorder
                                Text {
                                    id: groupText
                                    anchors.centerIn: parent
                                    text: parent.modelData
                                    color: page.d.text
                                    font.family: Look.k.mono; font.pixelSize: keyGrid.keyFont; font.weight: Font.DemiBold; font.letterSpacing: 1.5
                                }
                                // The dash that's typed after it: the start-up screen refuses the key without them
                                Text {
                                    visible: parent.index < 7
                                    width: 20; x: parent.width
                                    anchors.verticalCenter: parent.verticalCenter
                                    horizontalAlignment: Text.AlignHCenter
                                    text: "-"
                                    color: page.d.text
                                    font.family: Look.k.mono; font.pixelSize: keyGrid.keyFont; font.weight: Font.DemiBold
                                }
                            }
                        }
                        Accessible.role: Accessible.StaticText
                        Accessible.name: Welcome.recoveryKey.split("").join(" ")
                    }
                    Text {
                        visible: Welcome.keyBusy
                        text: qsTr("Making your key…")
                        color: page.d.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Medium
                    }
                    Column {
                        visible: !Welcome.keyBusy && Welcome.keyError !== ""
                        width: parent.width
                        spacing: 8
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: qsTr("The recovery key couldn’t be made. %1").arg(Welcome.keyError)
                            color: page.d.text
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: page.chip ? qsTr("You can go on without one: the security chip still unlocks the disk. Try again before you do, if you can.")
                                            : qsTr("You can go on without one: your start-up password still unlocks the disk. Try again before you do, if you can.")
                            color: page.d.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }

            // Saving it: a USB stick, paper, a photo
            Row {
                width: parent.width
                spacing: 10
                Btn {
                    visible: Welcome.recoveryKey !== ""
                    text: qsTr("Save to a USB stick…")
                    kind: page.choosing ? "primary" : "secondary"
                    onClicked: { page.choosing = true; Welcome.refreshSticks() }
                }
                Btn {
                    visible: !Welcome.keyBusy && Welcome.keyError !== ""
                    text: qsTr("Try again")
                    kind: "primary"
                    onClicked: Welcome.makeRecoveryKey()
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !page.choosing && Welcome.recoveryKey !== ""
                    text: qsTr("Or write it down, or take a photo of it with your phone.")
                    color: page.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
                // The sticks plugged in, one button each
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: page.choosing && Welcome.sticks.length === 0 && Welcome.stickState !== "saved"
                    text: qsTr("Plug in a USB stick: it shows here.")
                    color: page.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
                Repeater {
                    model: page.choosing && Welcome.stickState !== "saved" ? Welcome.sticks : []
                    delegate: Btn {
                        required property var modelData
                        text: qsTr("Save on %1 (%2)").arg(modelData.label).arg(modelData.size)
                        enabled: Welcome.stickState !== "saving"
                        onClicked: Welcome.saveKeyToStick(modelData.id)
                    }
                }
            }
            Row {
                visible: Welcome.stickMessage !== "" || Welcome.stickState === "saving"
                spacing: 7
                PathIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: Welcome.stickState === "saved" || Welcome.stickState === "error"
                    size: 14; lineWidth: 2.6
                    path: Welcome.stickState === "saved" ? "M5 12.5l4.5 4.5L19 7.5" : "M12 8v5 M12 16h.01"
                    color: Welcome.stickState === "saved" ? Look.tone.ok.ink : Look.tone.bad.ink
                }
                Text {
                    text: Welcome.stickState === "saving" ? qsTr("Saving…") : Welcome.stickMessage
                    color: Welcome.stickState === "error" ? Look.tone.bad.ink : Welcome.stickState === "saved" ? Look.tone.ok.ink : page.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                }
            }

            // When it's needed
            Text {
                text: qsTr("When you’d need it")
                color: page.k.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
            Row {
                width: parent.width
                spacing: 10
                Repeater {
                    model: [page.chip ? ["M7 7h10v10H7z M10 3v4 M14 3v4 M10 17v4 M14 17v4 M3 10h4 M3 14h4 M17 10h4 M17 14h4", qsTr("The security chip is reset or replaced")]
                                      : ["M4 6h16v10H4z M2 19h20", qsTr("The disk is moved to another computer")],
                            ["M14.7 6.3a4 4 0 0 0-5.4 5.2L3 17.8V21h3.2l6.3-6.3a4 4 0 0 0 5.2-5.4l-2.6 2.6-2.4-.6-.6-2.4z", qsTr("Zirah is repaired, or your files copied off, from the USB stick")],
                            page.chip ? ["M5 4h14v16H5z M8.5 8h.01 M12 8h.01 M15.5 8h.01 M8.5 12h.01 M12 12h.01 M15.5 12h.01", qsTr("You forget the start-up PIN (Strict)")]
                                      : ["M15 7a4 4 0 1 0-3.7 5.5L4 19.8V21h3v-2h2v-2h2l1.5-1.5A4 4 0 0 0 15 7z", qsTr("You forget your start-up password")]]
                    delegate: Tile {
                        id: need
                        required property var modelData
                        width: (parent.width - 20) / 3; height: 58
                        IconBox {
                            x: 12; anchors.verticalCenter: parent.verticalCenter
                            width: 30; height: 30; iconSize: 16
                            color: Look.tone.none.soft; ink: page.k.muted
                            path: need.modelData[0]
                        }
                        Text {
                            x: 52; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 62
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            text: need.modelData[1]
                            color: page.k.text
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                }
            }
            Item { width: 1; height: 2 }
            // Kept? Needed to go on
            Rectangle {
                visible: Welcome.recoveryKey !== ""
                width: parent.width
                height: keptCheck.implicitHeight + 26
                radius: page.k.r
                readonly property bool missing: page.h.attempted === true && !page.h.keyKept
                color: missing ? Look.tone.bad.soft : page.h.keyKept ? Look.tone.ok.soft : page.k.card
                border.width: 1
                border.color: missing ? Look.tone.bad.line : page.h.keyKept ? Look.tone.ok.line : page.k.cardBorder
            Check {
                id: keptCheck
                x: 14; y: 13
                width: parent.width - 28
                checked: page.h.keyKept === true
                warn: page.h.attempted === true && !page.h.keyKept
                text: qsTr("I’ve kept my recovery key somewhere safe")
                sub: page.h.attempted === true && !page.h.keyKept ? qsTr("Save your key and tick the box to continue. Without it, a repair could lock you out of your files.")
                                                                : qsTr("Not on this computer: on the stick, on paper, or on your phone.")
                onToggled: page.host.keyKept = !page.host.keyKept
            }
            }
        }

        // ================= a disk without encryption: nothing to keep =================
        Tile {
            visible: !page.encrypted
            y: header.height + 16
            width: parent.width
            height: 210
            dashed: true
            // An open padlock on a disk
            Item {
                x: 34; anchors.verticalCenter: parent.verticalCenter
                width: 120; height: 120
                Rectangle {
                    anchors.centerIn: parent
                    width: 120; height: 120; radius: Look.square ? 0 : 60
                    color: Look.mono ? Look.paper : Look.tone.none.soft
                    border.width: Look.mono ? 1 : 0; border.color: Look.ink
                }
                PathIcon {
                    anchors.centerIn: parent
                    size: 64; lineWidth: 1.6
                    path: "M7 11V8a5 5 0 0 1 9.6-2 M5 11h14v10H5z M12 15v2"
                    color: page.k.muted
                }
            }
            Column {
                x: 186; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 30
                spacing: 8
                Text {
                    text: page.onMac ? qsTr("No recovery key here") : Welcome.disk.known ? qsTr("No recovery key on this computer") : qsTr("The disk couldn’t be checked")
                    color: page.k.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    lineHeight: 1.25
                    text: page.onMac
                          ? qsTr("Zirah’s disk is a file on your Mac, and FileVault locks it with your Mac’s password. If that’s ever forgotten, your Mac’s own recovery key opens it.")
                          : Welcome.disk.known
                          ? (Welcome.facts.development
                             ? qsTr("This disk isn’t encrypted (Zirah is running from the USB stick, or a development build), so there’s nothing to unlock and no key to keep.")
                             : qsTr("This disk isn’t encrypted (Zirah is running from the USB stick), so there’s nothing to unlock and no key to keep."))
                          : qsTr("Welcome couldn’t ask about the disk: %1. It goes on as for a disk without encryption.").arg(Welcome.disk.error || "")
                    color: page.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    lineHeight: 1.25
                    visible: !page.onMac
                    text: qsTr("On a computer Install Zirah set up, the disk is encrypted at the first start, and its key shows here.")
                    color: page.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: "M15 7a4 4 0 1 0-3.7 5.5L4 19.8V21h3v-2h2v-2h2l1.5-1.5A4 4 0 0 0 15 7z"
        text: !page.encrypted ? qsTr("Nothing to keep here: go on.")
            : qsTr("Anyone with this key can open your disk. Keep it like a house key.")
        Btn { text: qsTr("Back"); onClicked: page.host.back() }
        Btn { text: qsTr("Continue"); kind: "primary"; pad: 26; enabled: !Welcome.keyBusy; onClicked: page.host.next() }
    }
}
