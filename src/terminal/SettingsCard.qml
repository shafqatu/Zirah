import QtQuick
import Zirah.Ui
import Zirah.Terminal

// Terminal's Settings, a card under its button: font, size, cursor shape and
// blink, lines of scrollback, and what the bell does. Changes apply at once
// to every Terminal window (terminal.conf).
Glass {
    id: card
    kind: "menu"
    property ContextMenu menu: null       // for the drop-down lists
    property string themeFont: ""         // the desktop's monospace font
    property int themeSize: 13            // the theme's size, before zoom
    property string themeCursor: "block"
    signal closeRequested()
    readonly property var t: Theme.t
    width: 360
    height: col.height + 26

    Keys.onEscapePressed: closeRequested()
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Terminal Settings")

    // A label on the left, its control on the right
    component Line: Item {
        id: line
        property string label: ""
        default property alias control: slot.data
        width: parent ? parent.width : 0
        height: 34
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: line.label
            color: card.t.text
            font.family: card.t.font; font.pixelSize: Theme.fs(13)
        }
        Item {
            id: slot
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: childrenRect.width; height: childrenRect.height
        }
    }

    Column {
        id: col
        x: 16; y: 12
        width: parent.width - 32
        spacing: 4

        Text {
            bottomPadding: 6
            text: qsTr("Settings")
            color: card.t.text
            font.family: card.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        }

        Line {
            label: qsTr("Font")
            Dropdown {
                width: 200; height: 28
                menu: card.menu
                options: [{ value: "", label: qsTr("The desktop’s (%1)").arg(card.themeFont) }]
                         .concat(TerminalApp.monoFonts().filter(f => f !== card.themeFont).map(f => ({ value: f, label: f })))
                current: TerminalApp.fontFamily
                onPicked: (v) => TerminalApp.fontFamily = v
            }
        }
        Line {
            label: qsTr("Size")
            Dropdown {
                width: 200; height: 28
                menu: card.menu
                options: [{ value: 0, label: qsTr("The theme’s (%1 px)").arg(card.themeSize) }]
                         .concat([10, 11, 12, 13, 14, 15, 16, 18, 20, 22, 24, 28].map(n => ({ value: n, label: qsTr("%1 px").arg(n) })))
                current: TerminalApp.fontSize
                onPicked: (v) => TerminalApp.fontSize = v
            }
        }
        Line {
            label: qsTr("Cursor")
            Segmented {
                options: [{ label: qsTr("Block", "cursor"), value: "block" }, { label: qsTr("Bar"), value: "beam" }, { label: qsTr("Line"), value: "underline" }]
                current: TerminalApp.cursorShape !== "" ? TerminalApp.cursorShape : card.themeCursor
                onPicked: (v) => TerminalApp.cursorShape = v
            }
        }
        Line {
            label: qsTr("Blinking cursor")
            Toggle {
                name: qsTr("Blinking cursor")
                checked: TerminalApp.cursorBlink
                onToggled: (on) => TerminalApp.cursorBlink = on
            }
        }
        Line {
            label: qsTr("Scrollback")
            Dropdown {
                width: 200; height: 28
                menu: card.menu
                options: [1000, 5000, 10000, 50000, 100000].map(n => ({ value: n, label: qsTr("%1 lines").arg(Number(n).toLocaleString(Qt.locale(), "f", 0)) }))
                current: TerminalApp.scrollbackLines
                onPicked: (v) => TerminalApp.scrollbackLines = v
            }
        }
        Line {
            label: qsTr("Bell")
            Segmented {
                options: [{ label: qsTr("Flash"), value: "flash" }, { label: qsTr("Sound"), value: "sound" }, { label: qsTr("Off"), value: "off" }]
                current: TerminalApp.bell
                onPicked: (v) => TerminalApp.bell = v
            }
        }
    }
}
