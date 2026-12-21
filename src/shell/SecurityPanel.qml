import QtQuick
import Zirah.Ui
import Zirah.Shell

// The top bar's security panel: what protects this computer right now, read
// from the system (Shell.security, which follows Zirah's security service).
// Security Center (Control Panel) has the switches; Network Monitor shows
// where apps connect.
Item {
    id: panel
    readonly property var t: Theme.t
    readonly property var s: Shell.security
    width: 340
    height: col.implicitHeight + 28

    readonly property var rows: [
        { label: qsTr("Firewall"), ok: s.firewall === true, hint: s.firewall ? qsTr("Connections from outside are blocked") : qsTr("Not running") },
        { label: qsTr("App firewall"), ok: s.appFirewall === true,
          hint: s.appFirewall ? (s.level === "strict" ? qsTr("Every app asks before going online") : qsTr("Apps you install ask before going online")) : qsTr("Not running") },
        { label: qsTr("USB devices"), ok: s.usbGuard === true,
          hint: s.usbGuard ? (s.level === "strict" ? qsTr("Every new device asks first") : qsTr("New keyboards and network adapters ask first")) : qsTr("Not running") },
        { label: qsTr("Disk encryption"), ok: (s.diskEncrypted === true && s.diskOpen !== true) || s.fileVault === true,
          hint: s.diskOpen ? qsTr("It opens without a password: set one in Security Center")
              : s.diskEncrypted ? qsTr("Your files are encrypted on the disk")
              : s.fileVault ? qsTr("Locked by FileVault on your Mac")
              : s.onMac ? qsTr("Turn on FileVault on your Mac")
              : qsTr("Set up when Zirah is installed on a disk") },
        { label: qsTr("Verified system"), ok: s.verifiedBoot === true, hint: s.verifiedBoot ? qsTr("Every file checked at start") : qsTr("Arrives with automatic updates") },
        { label: qsTr("No X11"), ok: s.x11 === false, hint: qsTr("Apps can't read each other's windows or keystrokes") }
    ]

    Column {
        id: col
        x: 14; y: 14
        width: parent.width - 28
        spacing: 8
        Row {
            width: parent.width
            Text { width: parent.width - level.width; text: qsTr("Security"); color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
            Text { id: level; visible: s.level !== undefined && s.level !== ""; text: s.level === "strict" ? qsTr("Strict") : qsTr("Standard")
                   color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12); anchors.verticalCenter: parent.verticalCenter }
        }
        Rectangle {
            visible: s.developmentBuild === true
            width: parent.width; height: devText.implicitHeight + 20
            radius: panel.t.popRadius > 0 ? 7 : 0
            color: panel.t.pillBg
            Text {
                id: devText
                x: 10; width: parent.width - 20; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Development build. It has a test account with a known password. Never use it with real data.")
                color: panel.t.pillText; font.family: panel.t.font; font.pixelSize: Theme.fs(11); wrapMode: Text.Wrap
            }
        }
        Repeater {
            model: panel.rows
            delegate: Row {
                required property var modelData
                width: col.width
                spacing: 10
                Rectangle { y: 6; width: 8; height: 8; radius: panel.t.popRadius > 0 ? 4 : 0; color: modelData.ok ? panel.t.okDot : panel.t.warnDot }
                Column {
                    width: parent.width - 18
                    Text { text: modelData.label; color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                    Text { width: parent.width; text: modelData.hint; color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11); wrapMode: Text.Wrap }
                }
            }
        }
        Rectangle { width: parent.width; height: 1; color: Qt.alpha(panel.t.text, 0.12) }
        Repeater {
            model: [{ label: qsTr("Security Center…"), act: "center" }, { label: qsTr("Network Monitor…"), act: "monitor" }]
            delegate: Item {
                required property var modelData
                width: col.width; height: 28
                Rectangle { anchors.fill: parent; radius: panel.t.popRadius > 0 ? 6 : 0; color: linkMouse.containsMouse ? panel.t.hover : "transparent" }
                Text { x: 6; anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: panel.t.accent; font.family: panel.t.font; font.pixelSize: Theme.fs(13) }
                MouseArea {
                    id: linkMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    Accessible.role: Accessible.Link
                    Accessible.name: modelData.label
                    onClicked: {
                        Shell.closePanels()
                        if (modelData.act === "center") Shell.openSettingsPage("security")
                        else Security.openNetworkMonitor()
                    }
                }
            }
        }
    }
}
