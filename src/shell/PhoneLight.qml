import QtQuick
import Zirah.Ui
import Zirah.Shell

// The phone in the top bar (canvas board PhoneDesktop, step "Top bar"): a
// teal capsule while a linked phone is here, with its battery and a count of
// new texts and notifications. A click opens its panel (PhonePanel.qml).
// With an iPhone: no battery, just the count; out of reach it goes faint.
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
    readonly property var phones: PhoneLink.phones
    readonly property var here: phones.filter(p => p.kind === "iphone" ? (p.iphone && (p.iphone.map || p.iphone.ancs)) : p.here)
    readonly property var main: here.length ? here[0] : (phones.length ? phones[0] : null)
    readonly property int count: PhoneLink.cards.filter(c => c.kind === "text" || c.kind === "note" || c.kind === "missed").length
    readonly property bool shown: main !== null
    readonly property color teal: mono ? (night ? "#FFFFFF" : "#000000") : t.style === "glass" || night ? "#2DD4BF" : t.style === "unix" ? "#2F6B62" : t.style === "gray" ? "#008080" : "#0D9488"
    readonly property color ink: t.barText
    // In full, also while compact: the bar fits its items by it, and mustn't feed that
    // back on itself, so it's made of what never changes with the bar's level
    readonly property real fullWidth: !shown ? 0 : phone.width + 14
        + (main.battery >= 0 ? battery.implicitWidth + inner.spacing : 0) + (count > 0 ? badge.width + inner.spacing : 0)
    // (and without the battery, as the bar's level 2 and tighter show it)
    readonly property real compactWidth: !shown ? 0 : phone.width + 14 + (count > 0 ? badge.width + inner.spacing : 0)

    Item {
        id: cap
        visible: light.shown
        width: visible ? inner.implicitWidth + 14 : 0
        height: light.sz.cap
        opacity: light.here.length ? 1 : 0.55
        Accessible.role: Accessible.Button
        Accessible.name: !light.main ? "" : light.main.battery >= 0 ? qsTr("%1, battery %2%, %n new", "", light.count).arg(light.main.name).arg(light.main.battery)
                                                                    : qsTr("%1, %n new", "", light.count).arg(light.main.name)
        Rectangle {
            anchors.fill: parent
            radius: light.square ? 0 : light.mono ? 3 : height / 2
            color: light.mono ? "transparent" : Qt.alpha(light.teal, open.containsMouse ? 0.26 : 0.16)
            border.width: light.mono || light.square ? 1 : 0
            border.color: light.mono ? (light.night ? "#FFFFFF" : "#000000") : Qt.alpha(light.teal, 0.6)
        }
        MouseArea { id: open; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: light.act("phone") }
        HoverTip { target: open; hovered: open.containsMouse; text: cap.Accessible.name }
        Row {
            id: inner
            x: 7
            anchors.verticalCenter: parent.verticalCenter
            spacing: 5
            PathIcon {
                id: phone
                anchors.verticalCenter: parent.verticalCenter
                size: 14; lineWidth: 2.1; color: light.mono ? light.ink : light.teal
                path: "M8 2.5h8a2 2 0 0 1 2 2v15a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2v-15a2 2 0 0 1 2-2z M11 18.5h2"
            }
            Text {
                id: battery
                visible: !!light.main && light.main.battery >= 0 && !light.compact
                anchors.verticalCenter: parent.verticalCenter
                text: light.main ? Say.digits(light.main.battery + "%") : ""
                color: light.ink
                font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 1); font.weight: Font.DemiBold
            }
            Rectangle {
                id: badge
                visible: light.count > 0
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(16, n.implicitWidth + 8); height: 16; radius: light.square ? 0 : 8
                color: light.mono ? (light.night ? "#FFFFFF" : "#000000") : light.teal
                Text { id: n; anchors.centerIn: parent; text: Say.digits(String(light.count)); color: light.mono ? (light.night ? "#000000" : "#FFFFFF") : "#FFFFFF"
                       font.family: light.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold }
            }
        }
    }
}
