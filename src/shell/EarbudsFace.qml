import QtQuick
import Zirah.Ui
import Zirah.Shell

// The connected earbuds at the top of Quick settings' Bluetooth page (canvas
// board AirPodsDesktop, step "Quick settings"): each one's battery, noise
// control and Conversation Awareness. Only what this model can do.
Column {
    id: face
    property var buds: ({})
    property bool lined: true
    readonly property var t: Theme.t
    readonly property var can: buds.can || ({})
    readonly property var set: buds.set || ({})
    readonly property bool single: can.headset === true
    readonly property bool mono: t.style === "mono"
    readonly property bool dark: t.dark === true
    spacing: 11
    bottomPadding: 6

    PageHero {
        width: parent.width
        hue: "#4F46E5"; deep: true; padding: 13
        Column {
            width: face.width - 26
            spacing: 8
            Item {
                width: parent.width; height: Math.max(name.implicitHeight, where.implicitHeight)
                Text { id: name; width: parent.width - where.width - 10; elide: Text.ElideRight; textFormat: Text.PlainText; text: face.buds.name || ""
                       color: hero.text; font.family: face.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold }
                Text { id: where; anchors.right: parent.right; anchors.verticalCenter: name.verticalCenter; color: hero.muted; font.family: face.t.font; font.pixelSize: Theme.fs(12)
                       text: !face.can.ears ? qsTr("Connected") : face.single ? (face.buds.worn > 0 ? qsTr("On your head") : qsTr("Not worn"))
                           : face.buds.worn === 2 ? qsTr("In both ears") : face.buds.atLeft === "ear" ? qsTr("Left one in") : face.buds.atRight === "ear" ? qsTr("Right one in") : qsTr("Not worn") }
            }
            Row {
                id: rings
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 26
                EarbudBattery { visible: !face.single; width: 78; across: 72; part: "left"; shape: face.buds.shape || "stem"; deep: true; label: qsTr("Left"); level: face.buds.left ? face.buds.left.level : -1; charging: !!face.buds.left && face.buds.left.charging }
                EarbudBattery { visible: !face.single; width: 78; across: 72; part: "right"; shape: face.buds.shape || "stem"; deep: true; label: qsTr("Right"); level: face.buds.right ? face.buds.right.level : -1; charging: !!face.buds.right && face.buds.right.charging }
                EarbudBattery { visible: face.single; width: 78; across: 72; part: "one"; shape: face.buds.shape || "headset"; deep: true; label: level >= 0 ? qsTr("Battery") : ""; what: qsTr("Battery"); level: face.buds.one ? face.buds.one.level : -1; charging: !!face.buds.one && face.buds.one.charging }
                EarbudBattery { visible: face.can.caseBattery === true; width: 78; across: 72; part: "box"; shape: face.buds.shape || "stem"; deep: true; label: (face.buds.boxAt || 0) > 0 ? qsTr("Case, last seen") : qsTr("Case"); level: face.buds.box ? face.buds.box.level : -1; charging: !!face.buds.box && face.buds.box.charging }
            }
        }
        id: hero
    }

    Row {
        id: modes
        visible: face.can.noise === true
        width: parent.width
        spacing: 6
        readonly property var list: [{ v: 0, mode: "off", label: qsTr("Off", "noise control"), long: qsTr("Off", "noise control"), has: true },
                                     { v: 1, mode: "cancel", label: qsTr("Cancel noise"), long: qsTr("Noise Cancellation"), has: face.can.cancel === true },
                                     { v: 3, mode: "adaptive", label: qsTr("Adaptive"), long: qsTr("Adaptive"), has: face.can.adaptive === true },
                                     { v: 2, mode: "open", label: qsTr("Let it in"), long: face.buds.brand === "apple" ? qsTr("Transparency") : qsTr("Ambient sound"), has: face.can.open === true }].filter(m => m.has)
        Repeater {
            model: modes.list
            delegate: Rectangle {
                id: tile
                required property var modelData
                readonly property bool on: face.set.noise === modelData.v
                width: (modes.width - (modes.list.length - 1) * modes.spacing) / modes.list.length; height: Math.max(68, 46 + word.implicitHeight)
                radius: face.t.popRadius > 0 ? 8 : 0
                color: on ? (face.mono ? "transparent" : Qt.alpha(face.t.accent, face.dark ? 0.22 : 0.1)) : mouse.containsMouse ? face.t.hover : "transparent"
                border.width: on ? 2 : 1
                border.color: on ? (face.mono ? face.t.text : face.t.accent) : face.t.divider
                opacity: face.buds.ready === false ? 0.5 : 1
                activeFocusOnTab: true
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.long
                Accessible.checked: on
                Keys.onSpacePressed: pick()
                Keys.onReturnPressed: pick()
                function pick() { if (face.buds.ready !== false) Earbuds.set(face.buds.address, "noise", modelData.v) }
                EarbudNoise { x: 5; y: 10; width: parent.width - 10; height: 30; plain: true; mode: tile.modelData.mode
                              outside: face.mono ? Qt.alpha(face.t.text, 0.5) : face.dark ? "#94A3B8" : "#94A3B8"; inside: tile.on && !face.mono ? face.t.accent : face.t.text }
                Text { id: word; x: 3; width: parent.width - 6; y: 43; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                       text: tile.modelData.label; color: face.t.text; font.family: face.t.font; font.pixelSize: Theme.fs(11.5); font.weight: tile.on ? Font.DemiBold : Font.Medium }
                MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: tile.pick() }
                // The mode's own name where the tile says it shorter ("Let it in": Transparency)
                HoverTip { target: tile; hovered: mouse.containsMouse; text: tile.modelData.long !== tile.modelData.label ? tile.modelData.long : "" }
            }
        }
    }

    Item {
        visible: face.can.conversation === true
        width: parent.width; height: 26
        Text { id: talk; x: 2; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 52; elide: Text.ElideRight; text: qsTr("Conversation Awareness"); color: face.t.text; font.family: face.t.font; font.pixelSize: Theme.fs(13) }
        Toggle { anchors.right: parent.right; anchors.rightMargin: 2; anchors.verticalCenter: parent.verticalCenter; name: talk.text; enabled: face.buds.ready !== false
                 checked: face.set.conversation === 1; onToggled: Earbuds.set(face.buds.address, "conversation", checked ? 0 : 1) }
    }
    Rectangle { visible: face.lined; width: parent.width; height: 1; color: face.t.divider }
}
