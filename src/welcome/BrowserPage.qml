import QtQuick
import Zirah.Ui
import Zirah.Welcome

// Step 7, Your web browser (new in 0.9.2): Firefox, built in and picked, or
// Chrome, Edge, Brave or Chromium, downloaded from Flathub after setup
// (Firefox stays). Edge isn't made for ARM computers. Whether web apps open
// in it too. Welcome's finish writes the choice into the new account's
// ~/.config/zirah/browser.conf, which the rest of Zirah reads.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var h: host || ({})
    readonly property var list: host ? host.browserList : []
    readonly property var picked: {
        for (const b of page.list) if (b.value === page.h.browser) return b
        return page.list.length ? page.list[0] : ({})
    }

    component Card: Tile {
        id: card
        required property var b
        readonly property bool on: page.h.browser === b.value
        readonly property bool off: b.value === "edge" && page.h.arm
        big: true
        height: 70
        edge: on && !Look.classic ? page.k.acc : Look.k.cardBorder
        edgeWidth: on && !Look.classic ? 2 : 1
        opacity: off ? 0.5 : 1
        BrowserTile {
            x: 14; anchors.verticalCenter: parent.verticalCenter
            letter: card.b.letter
            hue: card.b.color
        }
        Column {
            x: 14 + 40 + 10; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - (card.off ? 12 : 40)
            spacing: 2
            Row {
                spacing: 8
                Text { anchors.verticalCenter: parent.verticalCenter; text: card.b.label; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                Pill { anchors.verticalCenter: parent.verticalCenter; visible: !!card.b.tag; text: card.b.tag || ""; kind: "ok" }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                text: card.off ? qsTr("Not made for ARM computers") : card.b.line
                color: page.k.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
        Radio {
            visible: !card.off
            anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            on: card.on
        }
        MouseArea {
            anchors.fill: parent
            enabled: !card.off
            cursorShape: Qt.PointingHandCursor
            onClicked: page.host.browser = card.b.value
        }
        Accessible.role: Accessible.RadioButton
        Accessible.name: card.b.label
        Accessible.checked: card.on
    }

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        Column {
            width: parent.width
            spacing: 16

            StepHeader {
                width: parent.width
                eyebrow: page.host ? page.host.stepText("browser") + qsTr(" · NEW") : ""
                title: qsTr("Your web browser")
                sub: qsTr("Links open in it, and so do your web apps. Firefox is built in; the others are downloaded when you pick them, and kept up to date by Zirah Store.")
            }

            Column {
                width: parent.width
                spacing: 10
                Row {
                    id: row1
                    width: parent.width
                    spacing: 10
                    Repeater {
                        model: page.list.slice(0, 2)
                        delegate: Card { required property var modelData; b: modelData; width: (row1.width - 10) / 2 }
                    }
                }
                Row {
                    id: row2
                    width: parent.width
                    spacing: 10
                    Repeater {
                        model: page.list.slice(2)
                        delegate: Card { required property var modelData; b: modelData; width: (row2.width - 20) / 3 }
                    }
                }
            }

            // What happens with the one picked
            Rectangle {
                width: parent.width
                height: noteText.implicitHeight + 22
                radius: page.k.r
                readonly property bool download: page.h.browser !== "firefox"
                readonly property var tone: download ? Look.tone.info : Look.tone.none
                visible: download || page.h.arm
                color: tone.soft
                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                PathIcon {
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    size: 18; lineWidth: 2
                    path: parent.download ? "M12 4v11 M7.5 10.5L12 15l4.5-4.5 M5 19h14" : "M7 7h10v10H7z M10 3v4 M14 3v4 M10 17v4 M14 17v4 M3 10h4 M3 14h4 M17 10h4 M17 14h4"
                    color: parent.download ? parent.tone.ink : page.k.muted
                }
                Text {
                    id: noteText
                    x: 44; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 14
                    wrapMode: Text.Wrap
                    textFormat: Text.StyledText
                    text: parent.download ? qsTr("%1 is downloaded after setup, in the background: <b>%2 MB</b> from Flathub. Firefox stays, in case you switch back.").arg(page.picked.label).arg(page.picked.mb)
                                          : qsTr("Edge isn’t made for this computer’s kind of chip (ARM). Chrome, Brave and Chromium are.")
                    color: page.k.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                }
            }

            // Web apps go with it
            Tile {
                big: true
                width: parent.width
                height: webCol.implicitHeight + 24
                Column {
                    id: webCol
                    x: 16; y: 12
                    width: parent.width - 32 - 38 - 14
                    spacing: 2
                    Text { text: qsTr("Web apps open in %1 too").arg(page.picked.label || ""); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: qsTr("Each still has its own window, Zirah’s title bar and its own sign-in. One app can be moved to another browser later.")
                        color: page.k.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                Toggle {
                    anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                    name: qsTr("Web apps open in %1 too").arg(page.picked.label || "")
                    checked: page.h.webApps !== false
                    onToggled: (on) => page.host.webApps = on
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v5 M12 8h.01"
        text: qsTr("All come from Flathub; Chrome and Edge are packaged there by volunteers.")
        Btn { text: qsTr("Back"); onClicked: page.host.back() }
        Btn { text: qsTr("Continue"); kind: "primary"; pad: 26; onClicked: page.host.next() }
    }
}
