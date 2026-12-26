import QtQuick
import Zirah.Ui
import Zirah.Shell

// Sticky keys in the top bar (Control Panel › Accessibility › Typing help):
// an amber capsule for each modifier held for the next key ("⇧ Shift"), and
// an amber outline with a lock for one locked on ("Ctrl" pressed twice).
// Nothing shows while sticky keys are off or nothing is held. Drawn like the
// status area's capsules (CaptureLight.qml), in the theme's amber.
Row {
    id: light
    property var sz: ({ cap: 26, font: 13 })     // the status area's sizes (barmodel.js)
    property var pal: ({ warn: "#D97706" })      // and its colours, for the theme's amber
    spacing: 4
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray"
    readonly property bool night: t.night === true
    readonly property color amber: mono ? (night ? "#FFFFFF" : "#000000") : (pal.warn || "#D97706")
    readonly property color edge: mono ? (night ? "#FFFFFF" : "#000000")
                                : square ? (night ? (t.style === "gray" ? "#000000" : "#0E1014") : (t.style === "gray" ? "#808080" : "#6E7280"))
                                : "transparent"
    function onHue(hex) {
        const h = String(hex)
        if (h.length !== 7 || h[0] !== "#") return "#FFFFFF"
        const r = parseInt(h.substr(1, 2), 16) / 255, g = parseInt(h.substr(3, 2), 16) / 255, b = parseInt(h.substr(5, 2), 16) / 255
        return 0.2126 * r + 0.7152 * g + 0.0722 * b > 0.6 ? "#111827" : "#FFFFFF"
    }
    readonly property var keys: {
        const out = []
        for (const name of A11yKeys.latched) out.push({ name: name, locked: false })
        for (const name of A11yKeys.locked) out.push({ name: name, locked: true })
        return out
    }
    readonly property string shiftIcon: "M12 4l8 8h-4.5v7h-7v-7H4z"
    readonly property string lockIcon: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z"

    Repeater {
        model: light.keys
        delegate: Item {
            id: cap
            required property var modelData
            readonly property color ink: modelData.locked ? (light.mono ? light.amber : light.amber) : light.onHue(String(light.amber))
            width: row.implicitWidth + 16
            height: light.sz.cap
            Accessible.role: Accessible.StaticText
            Accessible.name: modelData.locked ? qsTr("%1 is locked on; press it again to let go").arg(modelData.name)
                                              : qsTr("%1 applies to the next key").arg(modelData.name)
            // What it means, after a short hover (in the strip under the bar)
            HoverHandler { id: capHover }
            HoverTip { target: cap; hovered: capHover.hovered; text: cap.Accessible.name }

            Rectangle {
                anchors.fill: parent
                radius: light.square ? 0 : light.mono ? 3 : height / 2
                color: cap.modelData.locked ? "transparent" : light.amber
                border.width: cap.modelData.locked ? 1.5 : (light.mono || light.square ? 1 : 0)
                border.color: cap.modelData.locked ? light.amber : light.edge
                // Gel's capsules are glossy: lighter at the top
                Rectangle {
                    visible: light.t.style === "gel" && !cap.modelData.locked
                    anchors.fill: parent; anchors.margins: 1
                    radius: Math.max(0, parent.radius - 1)
                    gradient: Gradient {
                        GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 0.45) }
                        GradientStop { position: 0.55; color: Qt.rgba(1, 1, 1, 0) }
                    }
                }
            }
            Row {
                id: row
                anchors.centerIn: parent
                spacing: 4
                PathIcon {
                    visible: cap.modelData.locked || cap.modelData.name === "Shift"
                    anchors.verticalCenter: parent.verticalCenter
                    size: Math.round(light.sz.font * 0.9)
                    lineWidth: 2.4
                    path: cap.modelData.locked ? light.lockIcon : light.shiftIcon
                    color: cap.ink
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: cap.modelData.name === "Ctrl" ? qsTr("Ctrl") : cap.modelData.name === "Alt" ? qsTr("Alt")
                          : cap.modelData.name === "Super" ? qsTr("Super") : cap.modelData.name === "Shift" ? qsTr("Shift") : cap.modelData.name
                    color: cap.ink
                    font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 1.5); font.weight: Font.DemiBold
                }
            }
        }
    }
}
