import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Welcome

// Step 6, Look: the six themes as small desktops (Appearance's list and its
// tokens), light or dark, and the accent where the theme takes one (Frosted).
// Everything on the screen changes as you choose, Welcome included.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var h: host || ({})
    readonly property var swatches: [{ label: qsTr("Theme default"), value: "" }, { label: qsTr("Blue"), value: "#2563EB" },
                                     { label: qsTr("Teal"), value: "#0D9488" }, { label: qsTr("Violet"), value: "#7C3AED" },
                                     { label: qsTr("Coral"), value: "#EA580C" }, { label: qsTr("Graphite"), value: "#475569" }]

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        StepHeader {
            id: header
            width: parent.width
            eyebrow: page.host ? page.host.stepText("look") : ""
            title: qsTr("Make it yours")
            sub: qsTr("Pick a look. Everything behind this window changes as you choose.")
        }

        // Two lines of the descriptions as they're drawn, in the person's letters
        // (Nastaliq's lines are far taller than the font's own): all six run
        // together, which always takes two lines
        Text {
            id: twoLines
            visible: false
            width: grid.cell - 42
            wrapMode: Text.Wrap
            maximumLineCount: 2
            text: Theme.themeList.map((x) => x.desc).join(" ")
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }

        Grid {
            id: grid
            y: header.height + 16
            width: parent.width
            columns: 3
            spacing: 10
            readonly property real cell: (width - 20) / 3
            Accessible.role: Accessible.Grouping
            Accessible.name: qsTr("Theme")
            Repeater {
                model: Theme.themeList
                delegate: Rectangle {
                    id: card
                    required property var modelData
                    readonly property bool on: page.h.theme === modelData.name
                    width: grid.cell
                    // Room for the name and two lines of the description, the same
                    // in every card (translated, one line cut most of it off)
                    height: pic.height + 7 + Math.ceil(Theme.fs(13) * 1.35) + 1 + Math.ceil(twoLines.implicitHeight) + 9
                    radius: page.k.r
                    color: on ? (Look.mono ? Look.paper : page.k.accSoft) : page.k.card
                    border.width: on ? 2 : 1
                    border.color: on ? page.k.acc : page.k.cardBorder
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.name
                    Accessible.checked: on
                    ThemePic {
                        id: pic
                        x: 6; y: 6
                        width: parent.width - 12; height: Math.round(width * 0.58)
                        themeName: card.modelData.name
                        dark: page.h.dark === true
                        accent: page.h.accent || ""
                        Rectangle {   // a thin edge, so light pictures don't melt into the card
                            anchors.fill: parent
                            color: "transparent"
                            border.width: 1; border.color: Qt.rgba(0, 0, 0, 0.08)
                        }
                    }
                    Column {
                        x: 10; y: pic.y + pic.height + 7
                        width: parent.width - 20 - 22
                        spacing: 1
                        Text {
                            text: Theme.displayName(card.modelData.name, page.h.dark === true)
                            color: page.k.text
                            font.family: Theme.build(card.modelData.name, "Full", "", "", "", false).font
                            font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            text: card.modelData.desc
                            color: page.k.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    Radio { anchors.right: parent.right; anchors.rightMargin: 10; y: pic.y + pic.height + 10; on: card.on }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: page.host.theme = card.modelData.name
                    }
                }
            }
        }

        // Light or dark, and the accent
        Row {
            y: grid.y + grid.height + 16
            width: parent.width
            spacing: 22
            Row {
                spacing: 10
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Light or dark")
                    color: page.k.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Segmented {
                    anchors.verticalCenter: parent.verticalCenter
                    itemHeight: 28
                    fontSize: 12.5
                    options: [{ label: "☀  " + qsTr("Light", "colour schemes: light, not dark"), value: false }, { label: "☾  " + qsTr("Dark"), value: true }]
                    current: page.h.dark === true
                    onPicked: (v) => page.host.dark = v
                }
            }
            Rectangle { width: 1; height: 28; color: page.k.line; anchors.verticalCenter: parent.verticalCenter }
            Row {
                spacing: 10
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Accent")
                    color: page.k.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Repeater {
                    model: page.h.theme === "Frosted" ? page.swatches : []
                    delegate: Rectangle {
                        id: swatch
                        required property var modelData
                        readonly property bool on: (page.h.accent || "") === modelData.value
                        anchors.verticalCenter: parent.verticalCenter
                        width: 28; height: 28; radius: 14
                        color: "transparent"
                        border.width: 2; border.color: on ? page.k.text : "transparent"
                        Rectangle {
                            anchors.centerIn: parent
                            width: 20; height: 20; radius: 10
                            color: parent.modelData.value || Theme.build("Frosted", "Full", "", "", "", page.h.dark === true).accent
                        }
                        MouseArea { id: swatchMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.host.accent = parent.modelData.value }
                        HoverTip { target: swatch; hovered: swatchMouse.containsMouse; text: swatch.modelData.label }
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.label
                        Accessible.checked: on
                    }
                }
                Text {
                    visible: page.h.theme !== "Frosted"
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("%1 keeps its own colours; Frosted takes an accent.").arg(page.h.theme || "")
                    color: page.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: "M12 3a9 9 0 0 0 0 18c1.1 0 2-.9 2-2 0-.5-.2-1-.5-1.3-.3-.4-.5-.8-.5-1.3 0-1.1.9-2 2-2h2.4A4.6 4.6 0 0 0 22 9.8C22 6 17.5 3 12 3z"
        text: qsTr("Wallpapers, fonts and the dock are in Control Panel › Appearance.")
        Btn { text: qsTr("Back"); onClicked: page.host.back() }
        Btn { text: qsTr("Continue"); kind: "primary"; pad: 26; onClicked: page.host.next() }
    }
}
