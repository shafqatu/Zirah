import QtQuick
import Zirah.Ui
import Zirah.Terminal
import "Looks.js" as Looks

// Terminal's Colours sheet, along the right of the page: Match the desktop,
// then Zirah's seven dark and seven light schemes as small swatches.
// Pointing at a swatch tries it on the terminal (tried), a click keeps it.
// With "light by day, dark at night" on, a light swatch picks the day scheme
// and a dark one the night scheme, and the desktop's dark mode switches them.
Glass {
    id: sheet
    kind: "menu"
    property string themeName: ""
    signal tried(var name)            // a scheme's name, or undefined when the pointer leaves
    signal closeRequested()
    readonly property var t: Theme.t
    readonly property bool square: t.appRadius === 0
    readonly property var dark: Looks.SCHEMES.filter(s => s.kind === "dark")
    readonly property var light: Looks.SCHEMES.filter(s => s.kind === "light")

    function pick(s) {
        if (TerminalApp.pairOn) {
            if (s.kind === "light") TerminalApp.dayScheme = s.name
            else TerminalApp.nightScheme = s.name
            tried(undefined)          // show what the desktop's light or dark picks now
        } else {
            TerminalApp.scheme = s.name
        }
    }
    function togglePair() {
        const on = !TerminalApp.pairOn
        if (on) {
            // The scheme in use becomes its half of the pair
            const cur = Looks.scheme(TerminalApp.scheme)
            if (cur && cur.kind === "dark") TerminalApp.nightScheme = cur.name
            if (cur && cur.kind === "light") TerminalApp.dayScheme = cur.name
        }
        TerminalApp.pairOn = on
    }

    Keys.onEscapePressed: closeRequested()
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Colours")

    // A box to tick, with a bold line and a muted one
    component CheckLine: Item {
        id: line
        property bool checked: false
        property string text: ""
        property string detail: ""
        signal clicked()
        width: parent ? parent.width : 0
        height: Math.max(20, texts.height) + 12
        Rectangle {
            id: box
            y: 8
            width: 16; height: 16
            radius: sheet.square ? 0 : 4
            color: line.checked ? sheet.t.accent : "transparent"
            border.width: line.checked ? 0 : 1.5
            border.color: sheet.t.muted
            PathIcon { anchors.centerIn: parent; visible: line.checked; size: 12; lineWidth: 3.2; path: "M5 12.5l4.5 4.5L19 7.5"; color: "white" }
        }
        Column {
            id: texts
            x: 26; y: 6
            width: parent.width - 26
            spacing: 1
            Text {
                width: parent.width
                text: line.text
                textFormat: Text.StyledText
                wrapMode: Text.Wrap
                color: sheet.t.text
                font.family: sheet.t.font; font.pixelSize: Theme.fs(13)
            }
            Text {
                width: parent.width
                visible: text !== ""
                text: line.detail
                wrapMode: Text.Wrap
                color: sheet.t.muted
                font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: line.clicked() }
        Accessible.role: Accessible.CheckBox
        Accessible.name: line.text.replace(/<[^>]+>/g, "")
        Accessible.checked: checked
    }

    // One scheme: its page with "Aa" in its text colour and six of its colours
    component Swatch: Item {
        id: chip
        required property var modelData
        readonly property bool on: TerminalApp.pairOn
                                   ? (modelData.name === TerminalApp.dayScheme || modelData.name === TerminalApp.nightScheme)
                                   : modelData.name === TerminalApp.scheme
        width: (grid.width - 2 * grid.spacing) / 3
        height: page.height + name.height + 5
        Rectangle {
            id: page
            width: parent.width; height: 46
            radius: sheet.square ? 0 : 7
            color: chip.modelData.bg
            border.width: chip.on ? 2 : 1
            border.color: chip.on ? sheet.t.accent : (mouse.containsMouse ? sheet.t.muted : Qt.rgba(0.5, 0.55, 0.6, 0.35))
            Text {
                x: 8; y: 5
                text: "Aa"
                color: chip.modelData.fg
                font.family: sheet.t.monoFont; font.pixelSize: 15; font.bold: true
            }
            Row {
                x: 8
                anchors.bottom: parent.bottom; anchors.bottomMargin: 7
                spacing: 3
                Repeater {
                    model: [1, 2, 3, 4, 5, 6]
                    Rectangle {
                        required property int modelData
                        width: 7; height: 7; radius: sheet.square ? 0 : 3.5
                        color: chip.modelData.palette[modelData]
                    }
                }
            }
        }
        Text {
            id: name
            anchors.top: page.bottom; anchors.topMargin: 4
            width: parent.width
            elide: Text.ElideRight
            // Under its Dark or Light heading, "High Contrast Dark" needs no "Dark"
            text: chip.modelData.name.replace(/ (Dark|Light)$/, "")
            color: sheet.t.text
            font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
            font.weight: chip.on ? Font.DemiBold : Font.Normal
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onEntered: sheet.tried(chip.modelData.name)
            onExited: sheet.tried(undefined)
            onClicked: sheet.pick(chip.modelData)
        }
        Accessible.role: Accessible.RadioButton
        Accessible.name: modelData.name
        Accessible.checked: on
    }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: 1
        clip: true
        contentHeight: col.height + 30
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: col
            x: 16; y: 12
            width: flick.width - 32
            spacing: 8

            Item {
                width: parent.width; height: 28
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Colours")
                    color: sheet.t.text
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                }
                Rectangle {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    width: 24; height: 24
                    radius: sheet.square ? 0 : 6
                    color: closeMouse.containsMouse ? sheet.t.hover : "transparent"
                    PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.6; path: "M6 6L18 18 M18 6L6 18"; color: sheet.t.text }
                    MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: sheet.closeRequested() }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Close")
                }
            }

            CheckLine {
                checked: TerminalApp.scheme === "" && !TerminalApp.pairOn
                text: "<b>" + qsTr("Match the desktop") + "</b>"
                detail: qsTr("%1 now; changes with your theme").arg(sheet.themeName)
                onClicked: { TerminalApp.pairOn = false; TerminalApp.scheme = "" }
            }

            Text {
                topPadding: 4
                text: qsTr("Dark")
                color: sheet.t.muted
                font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Flow {
                id: grid
                width: parent.width
                spacing: 8
                Repeater { model: sheet.dark; delegate: Swatch {} }
            }

            Text {
                topPadding: 4
                text: qsTr("Light")
                color: sheet.t.muted
                font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Flow {
                width: parent.width
                spacing: 8
                Repeater { model: sheet.light; delegate: Swatch {} }
            }

            Rectangle { width: parent.width; height: 1; color: sheet.t.divider }

            CheckLine {
                checked: TerminalApp.pairOn
                text: qsTr("Light by day, dark at night: <b>%1</b> and <b>%2</b>, following the desktop’s dark mode")
                          .arg(TerminalApp.dayScheme || qsTr("the desktop’s"))
                          .arg(TerminalApp.nightScheme || qsTr("the desktop’s"))
                detail: TerminalApp.pairOn ? qsTr("Click a light swatch for the day, a dark one for the night.") : ""
                onClicked: sheet.togglePair()
            }
        }
    }
}
