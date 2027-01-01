import QtQuick
import Zirah.Ui
import Zirah.Welcome

// Step 4, Security level: Standard or Strict as the board draws them, each
// with what it does and, in plain words, what it protects against. Strict on
// a disk the security chip unlocks asks for a start-up PIN (typed twice). An
// encrypted disk on a computer without the chip takes a start-up password
// instead, at either level, in the same place. On a disk without encryption
// there's nothing for a PIN to lock, and the page says so.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var h: host || ({})
    readonly property bool strict: h.level === "strict"
    readonly property bool encrypted: Welcome.disk.encrypted === true
    // No security chip: a start-up password at every start (in host.pin), whatever the level
    readonly property bool password: encrypted && Welcome.disk.chip !== true
    readonly property bool asks: password || (strict && encrypted)
    readonly property bool show: h.attempted === true

    readonly property var cards: [
        { key: "standard", title: qsTr("Standard"), badge: qsTr("Recommended"),
          d: "M12 3l7 3v5c0 4.5-3 8.5-7 10c-4-1.5-7-5.5-7-10V6z M9 12l2 2l4-4",
          body: qsTr("Safe without effort. You’re asked only when it matters."),
          points: [qsTr("Apps from the app store go online without asking"), qsTr("Unknown apps ask once, in plain words"),
                   qsTr("New USB devices are blocked while the screen is locked"),
                   page.password ? qsTr("The disk unlocks with your start-up password") : qsTr("The disk unlocks with the security chip")],
          against: qsTr("A thief who takes the disk out or starts it with another system: your files stay locked. Unknown apps going online quietly. A USB device plugged in while you’re away.") },
        { key: "strict", title: qsTr("Strict"), badge: "",
          d: "M12 3l7 3v5c0 4.5-3 8.5-7 10c-4-1.5-7-5.5-7-10V6z M12 8v4 M12 15h.01",
          body: qsTr("Maximum control. Expect more questions."),
          points: [qsTr("Every app asks before going online"), qsTr("Every new USB device asks first"),
                   page.password ? qsTr("Your start-up password, as at Standard") : qsTr("A PIN is needed each time the computer starts"),
                   qsTr("The screen locks sooner")],
          against: page.password ? qsTr("Any app going online without your say. A USB device you didn’t expect. Someone at the computer while you’re away, sooner.")
                                 : qsTr("Also someone who has the whole computer: without your PIN the disk won’t open, even in it. Any app going online without your say. A USB device you didn’t expect.") }
    ]

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        StepHeader {
            id: header
            width: parent.width
            eyebrow: page.host ? page.host.stepText("security") : ""
            title: qsTr("How careful should your computer be?")
            sub: qsTr("You can change this anytime in Security Center.")
        }

        Row {
            id: cardsRow
            y: header.height + 16
            width: parent.width
            spacing: 14
            // Both as tall as the taller one
            readonly property real tall: {
                let t = 240
                for (let i = 0; i < children.length; ++i) if (children[i].wanted) t = Math.max(t, children[i].wanted)
                return t
            }
            Accessible.role: Accessible.Grouping
            Accessible.name: qsTr("Security level")
            Repeater {
                model: page.cards
                delegate: Rectangle {
                    id: card
                    required property var modelData
                    readonly property bool on: page.h.level === modelData.key
                    readonly property real wanted: body.implicitHeight + 16 + 14 + against.implicitHeight + 40
                    width: (cardsRow.width - 14) / 2
                    height: cardsRow.tall
                    radius: page.k.r
                    color: on ? (Look.mono ? Look.paper : page.k.accSoft) : page.k.card
                    border.width: on ? 2 : 1
                    border.color: on ? page.k.acc : page.k.cardBorder
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.title
                    Accessible.checked: on
                    Rectangle { visible: Look.classic && !card.on; x: 1; y: 1; width: parent.width - 2; height: 1; color: page.k.cardBevel }
                    Column {
                        id: body
                        x: 16; y: 15
                        width: parent.width - 32
                        spacing: 9
                        Row {
                            width: parent.width
                            spacing: 10
                            Radio { anchors.verticalCenter: parent.verticalCenter; on: card.on }
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 22; lineWidth: 1.9; path: card.modelData.d; color: page.k.acc }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: card.modelData.title
                                color: page.k.text
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                            }
                            Pill { visible: card.modelData.badge !== ""; anchors.verticalCenter: parent.verticalCenter; kind: "info"; text: card.modelData.badge }
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: card.modelData.body
                            color: page.k.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        Column {
                            width: parent.width
                            spacing: 5
                            Repeater {
                                model: card.modelData.points
                                delegate: Row {
                                    required property string modelData
                                    width: parent.width
                                    spacing: 8
                                    PathIcon { y: 2; size: 14; lineWidth: 2.4; path: "M5 12l4 4l10-10"; color: page.k.acc }
                                    Text {
                                        width: parent.width - 22
                                        wrapMode: Text.Wrap
                                        text: parent.modelData
                                        color: page.k.text
                                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                                    }
                                }
                            }
                        }
                    }
                    // What it protects against, in plain words, under a line
                    Item {
                        id: protects
                        x: 16; anchors.bottom: parent.bottom; anchors.bottomMargin: 14
                        width: parent.width - 32
                        height: against.implicitHeight + 26
                        readonly property var tone: card.modelData.key === "strict" ? Look.tone.warn : Look.tone.ok
                        Rectangle { width: parent.width; height: 1; color: page.k.line }
                        Row {
                            y: 10
                            spacing: 6
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.4; path: "M12 3l7 3v5c0 4.5-3 8.5-7 10c-4-1.5-7-5.5-7-10V6z"; color: protects.tone.ink }
                            Text {
                                text: qsTr("PROTECTS AGAINST")
                                color: protects.tone.ink
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold; font.letterSpacing: 0.8
                            }
                        }
                        Text {
                            id: against
                            y: 27
                            width: parent.width
                            wrapMode: Text.Wrap
                            lineHeight: 1.12
                            text: card.modelData.against
                            color: page.k.text
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        enabled: !card.on
                        onClicked: page.host.level = card.modelData.key
                    }
                }
            }
        }

        // ---- the disk: the chip alone, the chip and a PIN, or nothing to lock ----
        Tile {
            id: diskTile
            y: cardsRow.y + cardsRow.height + 12
            width: parent.width
            height: Math.max(92, tileText.implicitHeight + 28)
            dashed: !page.encrypted
            IconBox {
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: 40; height: 40; iconSize: 20
                readonly property string tint: page.asks ? "#F59E0B" : "#8B5CF6"
                readonly property var hue: Look.hue(tint)
                color: Look.mono ? Look.paper : Look.dk ? Look.alpha(tint, 0.2) : hue.soft
                ink: hue.ink
                path: !page.encrypted ? "M7 11V8a5 5 0 0 1 9.6-2 M5 11h14v10H5z"
                    : page.password ? "M15 7a4 4 0 1 0-3.7 5.5L4 19.8V21h3v-2h2v-2h2l1.5-1.5A4 4 0 0 0 15 7z M16.5 6.5h.01"
                    : page.strict ? "M5 4h14v16H5z M8.5 8h.01 M12 8h.01 M15.5 8h.01 M8.5 12h.01 M12 12h.01 M15.5 12h.01 M8.5 16h.01 M12 16h.01 M15.5 16h.01"
                    : "M7 7h10v10H7z M10 3v4 M14 3v4 M10 17v4 M14 17v4 M3 10h4 M3 14h4 M17 10h4 M17 14h4"
            }
            Column {
                id: tileText
                x: 70; anchors.verticalCenter: parent.verticalCenter
                width: page.asks ? parent.width - x - pinFields.width - 30 : parent.width - x - 16
                spacing: 3
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    // Zirah for Mac: the disk is a file on the Mac, FileVault's to lock (17 Dec 2026)
                    text: !page.encrypted ? (Welcome.facts.mac === true ? qsTr("No PIN here: your Mac locks this disk") : qsTr("No PIN here: this disk isn’t encrypted"))
                        : page.password ? qsTr("Your start-up password")
                        : page.strict ? qsTr("Your start-up PIN") : qsTr("The security chip unlocks the disk")
                    color: page.k.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: !page.encrypted && Welcome.facts.mac === true
                        ? (Welcome.mac.fileVault === false
                              ? qsTr("Zirah’s disk is a file on your Mac, so your Mac’s own encryption, FileVault, is what locks it. FileVault is off: turn it on in System Settings › Privacy & Security on your Mac. The rest of the level still applies.")
                              : qsTr("Zirah’s disk is a file on your Mac, locked by FileVault, your Mac’s own encryption, so there’s nothing for a PIN to lock. The rest of the level still applies."))
                        : !page.encrypted ? (Welcome.facts.development
                              ? qsTr("Zirah is running from the USB stick (or a development build), whose disk isn’t encrypted, so there’s nothing for the chip or a PIN to lock. The rest of the level still applies.")
                              : qsTr("Zirah is running from the USB stick, whose disk isn’t encrypted, so there’s nothing for the chip or a PIN to lock. The rest of the level still applies."))
                        : page.password ? qsTr("This computer has no security chip, so Zirah asks for this at every start, before anything else. 8 or more characters. Forget it, and the recovery key (next) opens the disk.")
                        : page.strict ? qsTr("6 or more digits, typed each time the computer starts, before anything else. Forget it, and the recovery key (next) opens the disk.")
                        : qsTr("Only in this computer, and only with Zirah’s own signed system. Taken out or started with something else, the disk stays locked.")
                    color: page.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Column {
                id: pinFields
                visible: page.asks
                anchors.right: parent.right; anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                width: 250
                spacing: 6
                Row {
                    spacing: 10
                    Repeater {
                        model: [{ which: "pin", label: page.password ? qsTr("Password") : qsTr("PIN") }, { which: "pin2", label: qsTr("Again") }]
                        delegate: Field {
                            required property var modelData
                            width: 120; height: 34
                            placeholder: modelData.label
                            name: page.password ? (modelData.which === "pin" ? qsTr("Start-up password") : qsTr("Start-up password again"))
                                                : (modelData.which === "pin" ? qsTr("Start-up PIN") : qsTr("Start-up PIN again"))
                            input.echoMode: TextInput.Password
                            input.passwordCharacter: "•"
                            input.inputMethodHints: page.password ? Qt.ImhHiddenText | Qt.ImhNoPredictiveText : Qt.ImhDigitsOnly
                            input.validator: RegularExpressionValidator { regularExpression: page.password ? /.{0,256}/ : /[0-9]{0,32}/ }
                            warn: page.show && page.h.pinProblem !== ""
                            text: page.h[modelData.which] || ""
                            onEdited: page.host[modelData.which] = text
                        }
                    }
                }
                Text {
                    width: parent.width
                    text: page.show && page.h.pinProblem !== "" ? page.h.pinProblem
                        : (page.h.pin || "") !== "" && page.h.pin === page.h.pin2 && page.h.pinProblem === ""
                          ? (page.password ? qsTr("✓ The same, %1 characters").arg(page.h.pin.length) : qsTr("✓ The same, %1 digits").arg(page.h.pin.length))
                        : page.password ? qsTr("8 or more characters") : qsTr("Digits only")
                    color: page.show && page.h.pinProblem !== "" ? Look.tone.bad.ink : page.h.pinProblem === "" && (page.h.pin || "") !== "" ? Look.tone.ok.ink : page.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: "M12 3l7 3v5c0 4.5-3 8.5-7 10c-4-1.5-7-5.5-7-10V6z"
        text: page.strict ? qsTr("Strict also keeps logging in by itself and remote access off.")
                          : qsTr("Every protection that’s always on stays on at both levels.")
        Btn { text: qsTr("Back"); onClicked: page.host.back() }
        Btn { text: qsTr("Continue"); kind: "primary"; pad: 26; onClicked: page.host.next() }
    }
}
