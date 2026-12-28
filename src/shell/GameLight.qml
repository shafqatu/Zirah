import QtQuick
import Zirah.Ui
import Zirah.Shell

// Controllers and game mode in the top bar (the Gaming board, step 5): a
// violet capsule while a controller is here, with its battery (the lowest of
// them, amber at 15% or less), and "Game mode" while a game plays. A click
// opens Control Panel › Games. Never on the lock screen's bar.
Row {
    id: light
    property var sz: ({ cap: 26, font: 13 })
    property bool compact: false
    signal act(string action)
    spacing: 5
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray"
    readonly property bool night: t.night === true
    readonly property var pads: GameMode.pads
    readonly property bool playing: GameMode.playing
    // The pad that says its battery and has the least
    readonly property var weakest: {
        let best = null
        for (const p of pads) if (p.battery >= 0 && (!best || p.battery < best.battery)) best = p
        return best
    }
    readonly property bool low: GameMode.lowPad
    readonly property bool shown: pads.length > 0 || playing
    readonly property color violet: mono ? (night ? "#FFFFFF" : "#000000") : t.style === "glass" || night ? "#A78BFA" : t.style === "unix" ? "#5B4B8A" : t.style === "gray" ? "#5B3E96" : "#7C3AED"
    readonly property color amber: mono ? violet : night || t.style === "glass" ? "#FBBF24" : "#B45309"
    readonly property color ink: t.barText
    // As PhoneLight: in full, also while compact, from what never changes with the bar's level
    readonly property real fullWidth: !shown ? 0 : pad.width + 14
        + (weakest ? battery.implicitWidth + inner.spacing : 0) + (pads.length > 1 ? count.implicitWidth + inner.spacing : 0)
        + (playing ? pill.implicitWidth + 16 + inner.spacing : 0)
    readonly property real compactWidth: !shown ? 0 : pad.width + 14 + (playing ? 8 + inner.spacing : 0)

    Item {
        id: cap
        visible: light.shown
        width: visible ? inner.implicitWidth + 14 : 0
        height: light.sz.cap
        Accessible.role: Accessible.Button
        Accessible.name: {
            const what = light.playing ? (GameMode.game !== "" ? qsTr("Game mode: %1").arg(GameMode.game) : qsTr("Game mode")) : ""
            const pads = light.pads.length === 0 ? "" : light.weakest ? qsTr("%n controllers, lowest battery %1%", "", light.pads.length).arg(light.weakest.battery)
                                                                    : qsTr("%n controllers", "", light.pads.length)
            return [what, pads].filter(s => s !== "").join(" · ")
        }
        Rectangle {
            anchors.fill: parent
            radius: light.square ? 0 : light.mono ? 3 : height / 2
            color: light.mono ? "transparent" : Qt.alpha(light.low ? light.amber : light.violet, open.containsMouse ? 0.26 : 0.16)
            border.width: light.mono || light.square ? 1 : 0
            border.color: light.mono ? (light.night ? "#FFFFFF" : "#000000") : Qt.alpha(light.violet, 0.6)
        }
        MouseArea { id: open; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: GameMode.openGames("") }
        HoverTip { target: open; hovered: open.containsMouse; text: cap.Accessible.name }
        Row {
            id: inner
            x: 7
            anchors.verticalCenter: parent.verticalCenter
            spacing: 5
            PathIcon {
                id: pad
                anchors.verticalCenter: parent.verticalCenter
                size: 15; lineWidth: 2.0; color: light.mono ? light.ink : light.low ? light.amber : light.violet
                // A controller of nobody's make
                path: "M7 8h10a4.5 4.5 0 0 1 4.4 5.4l-.6 3a2.4 2.4 0 0 1-4.2 1L15 15.5H9l-1.6 1.9a2.4 2.4 0 0 1-4.2-1l-.6-3A4.5 4.5 0 0 1 7 8z M7.5 10.5v3 M6 12h3 M15.5 11h.01 M17.5 13h.01"
            }
            Text {
                id: count
                visible: light.pads.length > 1 && !light.compact
                anchors.verticalCenter: parent.verticalCenter
                text: Say.digits("×" + light.pads.length)
                color: light.ink
                font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 2); font.weight: Font.DemiBold
            }
            Text {
                id: battery
                visible: !!light.weakest && !light.compact
                anchors.verticalCenter: parent.verticalCenter
                text: light.weakest ? Say.digits(light.weakest.battery + "%") : ""
                color: light.low && !light.mono ? light.amber : light.ink
                font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 1); font.weight: Font.DemiBold
            }
            Rectangle {
                id: pillBox
                visible: light.playing
                anchors.verticalCenter: parent.verticalCenter
                width: light.compact ? 8 : pill.implicitWidth + 16
                height: light.compact ? 8 : 18
                radius: light.square ? 0 : height / 2
                color: light.mono ? (light.night ? "#FFFFFF" : "#000000") : light.violet
                Text {
                    id: pill
                    visible: !light.compact
                    anchors.centerIn: parent
                    text: qsTr("Game mode")
                    color: light.mono ? (light.night ? "#000000" : "#FFFFFF") : "#FFFFFF"
                    font.family: light.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold
                }
            }
        }
    }
}
