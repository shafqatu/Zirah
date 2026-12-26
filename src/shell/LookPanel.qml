import QtQuick
import Zirah.Ui
import Zirah.Shell

// The look, from Quick settings: theme, accent, effects, dark, motion and
// where the dock sits. Its own panel, so Quick settings stays short.
Item {
    id: panel
    readonly property var t: Theme.t
    width: 340
    height: col.implicitHeight + 28
    focus: true
    // The accents' names (Theme.accents), for their tips and the screen reader (as in Control Panel)
    readonly property var accentNames: ({ "#2563EB": qsTr("Blue"), "#7C3AED": qsTr("Purple"), "#DB2777": qsTr("Pink"), "#DC2626": qsTr("Red"),
                                          "#EA580C": qsTr("Orange"), "#16A34A": qsTr("Green"), "#0D9488": qsTr("Teal"), "#475569": qsTr("Grey", "colour") })

    Column {
        id: col
        x: 14; y: 14
        width: parent.width - 28
        spacing: 12

        // Back to Quick settings
        Item {
            width: back.implicitWidth; height: back.implicitHeight
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Back to Quick settings")
            Row {
                id: back
                spacing: 6
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; color: panel.t.muted; path: "M15 5l-7 7 7 7" }
                Text { text: qsTr("Quick settings"); color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12) }
            }
            MouseArea { anchors.fill: parent; anchors.margins: -4; onClicked: Shell.togglePanel("quick") }
        }
        Text { text: qsTr("Look"); color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }

        Grid {
            width: parent.width
            columns: 3; columnSpacing: 6; rowSpacing: 6
            Repeater {
                model: Theme.themeList
                delegate: Rectangle {
                    required property var modelData
                    width: (col.width - 12) / 3; height: 44
                    radius: panel.t.popRadius > 0 ? 7 : 0
                    color: Shell.themeName === modelData.name ? panel.t.press : (themeMouse.containsMouse ? panel.t.hover : "transparent")
                    border.width: Shell.themeName === modelData.name ? 1 : 0
                    border.color: panel.t.accent
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.name
                    Accessible.checked: Shell.themeName === modelData.name
                    Text { anchors.centerIn: parent; text: modelData.name; color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
                    MouseArea { id: themeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: Shell.themeName = modelData.name }
                }
            }
        }
        // Accent colours: only Frosted takes one. The row keeps its place in the
        // other themes so the panel never changes height while it is open.
        Row {
            readonly property bool shown: Shell.themeName === "Frosted"
            opacity: shown ? 1 : 0
            enabled: shown
            spacing: 8
            Repeater {
                model: Theme.accents
                delegate: Rectangle {
                    id: swatch
                    required property var modelData
                    width: 22; height: 22; radius: 11
                    color: modelData
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: panel.accentNames[String(modelData).toUpperCase()] || modelData
                    Accessible.checked: Shell.accent === modelData
                    border.width: Shell.accent === modelData ? 3 : 0
                    border.color: panel.t.popSolid
                    Rectangle { visible: Shell.accent === modelData; anchors.fill: parent; anchors.margins: -2; radius: width / 2; color: "transparent"; border.width: 1; border.color: modelData }
                    MouseArea { id: swatchMouse; anchors.fill: parent; hoverEnabled: true; onClicked: Shell.accent = modelData }
                    HoverTip { target: swatch; hovered: swatchMouse.containsMouse; text: swatch.Accessible.name }
                }
            }
        }
        // Effects level: Auto follows the hardware probe.
        Rectangle {
            width: parent.width; height: 30
            radius: panel.t.popRadius > 0 ? 7 : 0
            color: panel.t.segBg; border.width: panel.t.segBorder === "transparent" ? 0 : 1; border.color: panel.t.segBorder
            Row {
                anchors.fill: parent; anchors.margins: 2
                Repeater {
                    model: ["Auto", "Full", "Balanced", "Basic"]
                    delegate: Rectangle {
                        required property var modelData
                        width: parent.width / 4; height: parent.height
                        radius: panel.t.popRadius > 0 ? 6 : 0
                        color: Shell.effects === modelData ? panel.t.segSelBg : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: modelData + (modelData === "Auto" ? " (" + Shell.level + ")" : "")
                            color: Shell.effects === modelData ? panel.t.segSelText : panel.t.segText
                            font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium
                        }
                        MouseArea { anchors.fill: parent; onClicked: Shell.effects = modelData }
                    }
                }
            }
        }
        Row {
            width: parent.width
            Text { width: parent.width - 40; anchors.verticalCenter: parent.verticalCenter
                   text: Shell.dark ? qsTr("Dark: %1").arg(Theme.displayName(Shell.themeName, true)) : qsTr("Dark version")
                   color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13); elide: Text.ElideRight }
            FSwitch { checked: Shell.dark; Accessible.name: qsTr("Dark version"); onToggled: (on) => Shell.dark = on }
        }
        Row {
            width: parent.width
            Text { width: parent.width - 40; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Reduce motion"); color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13) }
            FSwitch { checked: Shell.reduceMotion; Accessible.name: qsTr("Reduce motion"); onToggled: (on) => Shell.reduceMotion = on }
        }
        // Where the dock sits
        Row {
            width: parent.width
            spacing: 8
            Text { width: 52; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Dock"); color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13) }
            Rectangle {
                width: parent.width - 60; height: 30
                radius: panel.t.popRadius > 0 ? 7 : 0
                color: panel.t.segBg; border.width: panel.t.segBorder === "transparent" ? 0 : 1; border.color: panel.t.segBorder
                Accessible.role: Accessible.PageTabList
                Accessible.name: qsTr("Dock position")
                Row {
                    property bool upright: true      // (the dock keeps its side in every language)
                    anchors.fill: parent; anchors.margins: 2
                    Repeater {
                        model: [{ id: "left", name: qsTr("Left") }, { id: "bottom", name: qsTr("Bottom") }, { id: "right", name: qsTr("Right") }]
                        delegate: Rectangle {
                            required property var modelData
                            readonly property bool on: Shell.dockPosition === modelData.id
                            width: parent.width / 3; height: parent.height
                            radius: panel.t.popRadius > 0 ? 6 : 0
                            color: on ? panel.t.segSelBg : "transparent"
                            Accessible.role: Accessible.PageTab
                            Accessible.name: modelData.name
                            Accessible.checked: on
                            Text {
                                anchors.centerIn: parent
                                text: modelData.name
                                color: parent.on ? panel.t.segSelText : panel.t.segText
                                font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium
                            }
                            MouseArea { anchors.fill: parent; onClicked: Shell.dockPosition = modelData.id }
                        }
                    }
                }
            }
        }

        FButton { text: qsTr("More in Control Panel…"); onClicked: Shell.openSettingsPage("appearance") }
    }
}
