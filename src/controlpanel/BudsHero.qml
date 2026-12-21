import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// The earbuds at the top of their page: where they are, what plays on them,
// Connect or Disconnect, and a battery drawn round each bud and the case.
PageHero {
    id: hero
    property var page
    readonly property var pr: page.pr
    deep: true
    hue: page.hueColor
    padding: 18

    readonly property string where: {
        if (!pr.connected) return pr.lidOpen ? qsTr("RIGHT HERE, WITH THE CASE OPEN") : qsTr("NOT CONNECTED")
        if (!page.can.ears || !pr.ready) return qsTr("CONNECTED")
        if (page.can.headset) return pr.worn > 0 ? qsTr("CONNECTED · ON YOUR EARS") : qsTr("CONNECTED · TAKEN OFF")
        if (pr.worn === 2) return qsTr("CONNECTED · IN BOTH EARS")
        if (pr.worn === 1) return pr.atLeft === "ear" ? qsTr("CONNECTED · IN YOUR LEFT EAR") : qsTr("CONNECTED · IN YOUR RIGHT EAR")
        return pr.atLeft === "case" && pr.atRight === "case" ? qsTr("CONNECTED · IN THE CASE") : qsTr("CONNECTED · NOT IN YOUR EARS")
    }
    readonly property string plays: {
        if (!pr.connected) return page.lastHere !== "" ? qsTr("Last connected here %1", "a date").arg(page.lastHere) : qsTr("Paired with this computer")
        if (pr.elsewhere && pr.elsewhere.name) return pr.elsewhere.call ? qsTr("In a call on %1").arg(pr.elsewhere.name) : qsTr("Playing on %1").arg(pr.elsewhere.name)
        const s = page.out ? qsTr("Sound plays here") : Audio.output.desc ? qsTr("Sound plays on %1").arg(Audio.output.desc) : ""
        const m = !page.can.headsetMic && !page.can.stereoMic ? "" : pr.mic === "running" ? qsTr("the microphone is on") : qsTr("the microphone waits until an app needs it")
        return s !== "" && m !== "" ? qsTr("%1 · %2").arg(s).arg(m) : s + m
    }

    component White: Rectangle {
        id: wb
        property string text
        property bool enabled: true
        signal clicked()
        width: wbText.implicitWidth + 26; height: 28
        radius: Math.min(Theme.t.pRadius, 7)
        color: Theme.c.mono ? Theme.c.bg : "#FFFFFF"
        opacity: enabled ? 1 : 0.7
        activeFocusOnTab: enabled
        Accessible.role: Accessible.Button; Accessible.name: text
        Keys.onSpacePressed: clicked()
        Keys.onReturnPressed: clicked()
        Rectangle { anchors.fill: parent; radius: parent.radius; color: wbMouse.pressed ? Qt.rgba(0, 0, 0, 0.16) : wbMouse.containsMouse && wb.enabled ? Qt.rgba(0, 0, 0, 0.07) : "transparent" }
        Rectangle { visible: wb.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3; color: "transparent"; border.width: 2; border.color: hero.text }
        Text { id: wbText; anchors.centerIn: parent; text: wb.text; color: Theme.c.mono ? Theme.c.text : Paint.mix(hero.hue, "#0F172A", 0.5); font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
        MouseArea { id: wbMouse; anchors.fill: parent; hoverEnabled: true; enabled: wb.enabled; onClicked: wb.clicked() }
    }

    Item {
        width: parent.width
        height: Math.max(words.implicitHeight, rings.implicitHeight)
        Column {
            id: words
            width: parent.width - rings.width - 20
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Text { width: parent.width; elide: Text.ElideRight; text: hero.where; color: hero.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
            Text { width: parent.width; elide: Text.ElideRight; text: hero.pr.name || ""; color: hero.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(23); font.weight: Font.DemiBold; font.letterSpacing: -0.3
                   Accessible.role: Accessible.Heading; Accessible.name: text }
            Text { width: parent.width; wrapMode: Text.Wrap; text: hero.plays; color: hero.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
            Row {
                topPadding: 6
                spacing: 8
                White {
                    enabled: !hero.pr.busy
                    text: hero.pr.busy === "connecting" ? qsTr("Connecting…") : hero.pr.busy === "disconnecting" ? qsTr("Disconnecting…") : hero.pr.connected ? qsTr("Disconnect") : qsTr("Connect")
                    onClicked: hero.pr.connected ? Earbuds.disconnectPair(hero.pr.address) : Earbuds.connectPair(hero.pr.address)
                }
                White {
                    visible: hero.pr.connected === true && !hero.page.out && hero.page.sinkId >= 0
                    text: qsTr("Play here")
                    onClicked: Audio.setDefault(hero.page.sinkId)
                }
            }
        }
        Row {
            id: rings
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 20
            readonly property bool single: hero.page.can.headset === true || hero.pr.brand === "other"
            EarbudBattery {
                visible: !rings.single
                part: "left"; shape: hero.pr.shape; deep: true; label: qsTr("Left"); what: qsTr("Left")
                level: hero.pr.left ? hero.pr.left.level : -1; charging: hero.pr.left ? hero.pr.left.charging : false
            }
            EarbudBattery {
                visible: !rings.single
                part: "right"; shape: hero.pr.shape; deep: true; label: qsTr("Right"); what: qsTr("Right")
                level: hero.pr.right ? hero.pr.right.level : -1; charging: hero.pr.right ? hero.pr.right.charging : false
            }
            EarbudBattery {
                visible: rings.single
                part: "one"; shape: hero.pr.shape; deep: true; label: level >= 0 ? qsTr("Battery") : ""; what: qsTr("Battery")
                level: hero.pr.one ? hero.pr.one.level : -1; charging: hero.pr.one ? hero.pr.one.charging : false
            }
            EarbudBattery {
                visible: hero.page.can.caseBattery === true
                part: "box"; shape: hero.pr.shape; deep: true
                readonly property bool past: (hero.pr.boxAt || 0) > 0
                label: past ? qsTr("Case, last seen") : qsTr("Case"); what: label
                level: hero.pr.box ? hero.pr.box.level : -1; charging: hero.pr.box ? hero.pr.box.charging : false
            }
        }
    }
}
