import QtQuick
import Zirah.Ui
import Zirah.Welcome

// Step 1, Welcome: the mark, "Welcome to Zirah" in the board's words, hello
// in a few languages, and what the next steps set up. Installed from the USB
// stick: "Zirah is installed", and the language, keyboard, time zone and
// Wi-Fi that came with it (Welcome.carried); what's left is the rest.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property color hueColor: Look.installHue
    readonly property var h: Look.hero(hueColor)
    readonly property bool fromStick: !!host && host.fromStick
    // A hello in the hero clear of every line of the words beside it
    function greetingClear(x, y, w, h) {
        for (let i = 0; i < heroWords.children.length; ++i) {
            const c = heroWords.children[i]
            if (!c.visible || c.width <= 1 || c.height <= 1) continue
            const cx = heroWords.x + c.x, cy = heroWords.y + c.y
            if (x < cx + c.width + 6 && x + w > cx - 6 && y < cy + c.height && y + h > cy) return false
        }
        return true
    }

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        Column {
            width: parent.width
            spacing: 16

            Hero {
                id: hero
                width: parent.width
                height: 300
                hue: page.hueColor
                clip: true

                // Hello, in the languages Zirah's fonts write
                Repeater {
                    model: [["Hello", 0.70, 0.16, 26, 0.9], ["Bonjour", 0.81, 0.36, 19, 0.55], ["Hallo", 0.66, 0.42, 16, 0.5],
                            ["Hola", 0.90, 0.13, 15, 0.45], ["Ciao", 0.74, 0.62, 17, 0.5], ["Olá", 0.92, 0.56, 18, 0.5],
                            ["Привет", 0.63, 0.78, 15, 0.42], ["Γεια σου", 0.80, 0.81, 16, 0.45], ["Hej", 0.95, 0.80, 15, 0.4],
                            ["Merhaba", 0.84, 0.05, 13, 0.35], ["Cześć", 0.62, 0.04, 13, 0.35], ["Ahoj", 0.69, 0.92, 12, 0.3]]
                    delegate: Text {
                        required property var modelData
                        x: hero.width * modelData[1]
                        y: hero.height * modelData[2]
                        text: modelData[0]
                        // (one that would lie under the words beside it stays away: a narrow window, a long language name)
                        visible: page.greetingClear(x, y, implicitWidth, implicitHeight)
                        opacity: Look.mono ? (modelData[4] > 0.6 ? 1 : 0.0) : modelData[4]
                        color: page.h.ink
                        font.family: Theme.t.brandFont || Theme.t.font
                        font.pixelSize: Theme.fs(modelData[3])
                        font.weight: modelData[4] > 0.6 ? Font.DemiBold : Font.Medium
                    }
                }
                MarkPic {
                    x: 30; anchors.verticalCenter: parent.verticalCenter
                    size: 104
                }
                Column {
                    id: heroWords
                    x: 30 + 104 + 26
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(360, hero.width * 0.6 - x)
                    spacing: 7
                    Text {
                        text: (Welcome.facts.version ? qsTr("ZIRAH %1 · ").arg(Welcome.facts.version) : qsTr("ZIRAH · ")) + qsTr("FIRST START")
                        color: page.h.ink
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                    }
                    Text {
                        text: page.fromStick ? qsTr("Zirah is installed") : qsTr("Welcome to Zirah")
                        color: page.k.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(29); font.weight: Font.DemiBold; font.letterSpacing: -0.3
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        lineHeight: 1.3
                        text: !page.fromStick ? qsTr("Let’s set up a few things. It takes about a minute, and you can change all of it later.")
                            : Welcome.carried.wifi ? qsTr("A few things to finish, about a minute. The language, keyboard, time zone and Wi-Fi came with you from the stick.")
                            : qsTr("A few things to finish, about a minute. The language, keyboard and time zone came with you from the stick.")
                        color: page.k.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                    }
                    Item { width: 1; height: 4 }
                    // The language and keyboard now: a way straight to them
                    Row {
                    spacing: 10
                    Rectangle {
                        id: langChip
                        width: langRow.implicitWidth + 26; height: 30
                        radius: Look.square ? 0 : 15
                        color: langMouse.containsMouse ? Look.alpha(page.h.chip, 1) : page.h.chip
                        border.width: 1; border.color: page.h.chipBorder
                        Row {
                            id: langRow
                            anchors.centerIn: parent
                            spacing: 8
                            PathIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                size: 15; lineWidth: 1.9
                                path: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.4 2.5 3.6 5.5 3.6 9s-1.2 6.5-3.6 9 M12 3c-2.4 2.5-3.6 5.5-3.6 9s1.2 6.5 3.6 9"
                                color: page.h.ink
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: page.host ? qsTr("%1 · %2 keyboard").arg(page.host.languageName).arg(page.host.keyboard.toUpperCase()) : ""
                                color: page.k.text
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                            }
                        }
                        MouseArea {
                            id: langMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { page.host.reached = Math.max(page.host.reached, 2); page.host.step = "region" }
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Change the language and keyboard")
                        HoverTip { target: langChip; hovered: langMouse.containsMouse; text: qsTr("Change the language and keyboard") }
                    }
                    Text {
                        visible: page.fromStick
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Change")
                        color: page.k.acc
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor
                                    onClicked: { page.host.reached = Math.max(page.host.reached, 2); page.host.step = "region" } }
                    }
                    }
                }
            }

            Row {
                spacing: 10
                Text { id: nextTitle; text: page.fromStick ? qsTr("What’s left") : qsTr("What you’ll set up"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text {
                    anchors.baseline: nextTitle.baseline
                    text: qsTr("All of it can be changed later, in Control Panel.")
                    color: page.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            Row {
                id: tiles
                width: parent.width
                spacing: 10
                readonly property real cell: (width - 30) / 4
                Repeater {
                    model: (page.fromStick ? [] : [
                        { icon: "language", hue: "#22C55E", d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.4 2.5 3.6 5.5 3.6 9s-1.2 6.5-3.6 9",
                          title: qsTr("Language & region"), text: qsTr("The language, keyboard and clock this computer uses.") }]).concat([
                        { icon: "users", hue: "#6366F1", d: "M12 12a4 4 0 1 0 0-8a4 4 0 1 0 0 8z M4 21c1-4 4.5-6 8-6s7 2 8 6",
                          title: qsTr("Your account"), text: qsTr("Your name, picture and password. You look after this computer.") },
                        { icon: "security", hue: "#16A34A", d: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z",
                          title: qsTr("Security"), text: page.fromStick ? qsTr("How careful it is: Standard, or Strict.") : page.host && page.host.needsPassword ? qsTr("How careful it is, your start-up password and its recovery key.")
                              : page.host && page.host.encrypted ? qsTr("How careful it is, and the key that opens the disk if the chip can’t.")
                                                                                        : qsTr("How careful it is: Standard, or Strict.") },
                        ].concat(page.fromStick ? [
                        { icon: "passwords", hue: "#3B82F6", d: "M15 7a4 4 0 1 0-3.7 5.5L4 19.8V21h3v-2h2v-2h2l1.5-1.5A4 4 0 0 0 15 7z",
                          title: qsTr("Recovery key"), text: qsTr("Kept by you, for the disk.") }] : []).concat([
                        { icon: "appearance", hue: "#EC4899", d: "M12 3a9 9 0 0 0 0 18c1.1 0 2-.9 2-2 0-.5-.2-1-.5-1.3-.3-.4-.5-.8-.5-1.3 0-1.1.9-2 2-2h2.4A4.6 4.6 0 0 0 22 9.8C22 6 17.5 3 12 3z",
                          title: qsTr("Your look"), text: qsTr("Six looks, light or dark. The screen changes as you choose.") }
                    ]))
                    delegate: Tile {
                        id: tile
                        required property var modelData
                        readonly property var hue: Look.hue(modelData.hue)
                        width: tiles.cell
                        height: 178
                        Column {
                            x: 14; y: 14
                            width: parent.width - 28
                            spacing: 7
                            Item {
                                width: 44; height: 44
                                FxIcon { id: fx; size: 44; iconId: tile.modelData.icon }
                                IconBox {
                                    visible: !fx.available
                                    width: 40; height: 40
                                    path: tile.modelData.d
                                    color: Look.mono ? Look.paper : Look.dk ? Look.alpha(tile.modelData.hue, 0.2) : tile.hue.soft
                                    ink: tile.hue.ink
                                }
                            }
                            Text {
                                // one long word in some languages ("Wiederherstellungsschlüssel"): smaller, not cut
                                width: parent.width
                                text: tile.modelData.title
                                color: page.k.text
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                                fontSizeMode: Text.HorizontalFit; minimumPixelSize: Theme.fs(10)
                                elide: Text.ElideRight
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                lineHeight: 1.2
                                text: tile.modelData.text
                                color: page.k.muted
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                    }
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z"
        text: qsTr("You can go back to any step before the last. Nothing leaves this computer.")
        Btn {
            text: qsTr("Get started")
            kind: "primary"
            pad: 26
            onClicked: page.host.next()
        }
    }
}
