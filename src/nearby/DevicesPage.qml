import QtQuick
import Zirah.Ui
import Zirah.Nearby
import "Glyphs.js" as G

// Devices you know: kept by their key, not their name. Accept without asking
// is per device and off until turned on. Devices that sent with the code but
// weren't kept are listed below for 30 days.
Item {
    id: page
    readonly property var t: win.t
    readonly property var c: win.c
    property string renaming: ""
    // Device › Rename Device › a device: its name becomes a field
    function startRename(fingerprint) { renaming = fingerprint }

    Item {
        id: header
        width: parent.width; height: 44
        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text { text: qsTr("Devices you know"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
            Text { text: qsTr("Recognised by their key, not their name · this computer’s key: %1").arg(win.st.key || ""); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
        }
    }

    Flickable {
        y: header.height + 12
        width: parent.width; height: parent.height - y
        contentHeight: col.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            width: parent.width
            spacing: 12
            Text {
                visible: Nearby.known.length === 0
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("None yet. When a phone sends you something, choose “Always accept” on the card, or Keep it on the Received page.")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(13)
            }
            Grid {
                columns: 2; columnSpacing: 12; rowSpacing: 12
                Repeater {
                    model: Nearby.known
                    delegate: Rectangle {
                        id: dev
                        required property var modelData
                        readonly property var d: modelData
                        readonly property color hue: G.hueOf(d.type, d.type === "mobile" ? "phone" : "computer")
                        width: (col.width - 12) / 2; height: 148
                        z: plink.picking ? 5 : 0
                        radius: win.c.square ? 0 : 10
                        color: page.c.card; border.width: 1; border.color: page.c.cardBorder
                        Rectangle {
                            x: 14; y: 12; width: 46; height: 46; radius: win.c.square ? 0 : 12
                            gradient: Gradient {
                                GradientStop { position: 0; color: win.mono ? "#FFFFFF" : Qt.lighter(dev.hue, 1.2) }
                                GradientStop { position: 1; color: win.mono ? "#FFFFFF" : Qt.darker(dev.hue, 1.15) }
                            }
                            border.width: win.mono ? 1.5 : 0; border.color: page.c.text
                            PathIcon { anchors.centerIn: parent; size: 24; path: G.device(dev.d.type, dev.d.type === "mobile" ? "phone" : "computer"); color: win.mono ? page.c.text : "#FFFFFF" }
                        }
                        Column {
                            x: 72; y: 14; width: parent.width - x - pill.width - 22
                            spacing: 2
                            Text { visible: page.renaming !== dev.d.fingerprint; width: parent.width; elide: Text.ElideRight; text: win.deviceName(dev.d)
                                   color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                            Field {
                                visible: page.renaming === dev.d.fingerprint
                                width: parent.width; text: win.deviceName(dev.d)
                                onAccepted: { Nearby.rename(dev.d.fingerprint, text); page.renaming = "" }
                            }
                            Text { width: parent.width; elide: Text.ElideRight; text: [dev.d.model, "LocalSend", dev.d.lastSeen ? qsTr("seen %1").arg(win.ago(dev.d.lastSeen)) : ""].filter(x => x).join(" · ")
                                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                            // Whose it is, from Contacts (by the device's key; PersonLink.qml)
                            PersonLink {
                                id: plink
                                width: dev.width - 86
                                key: dev.d.fingerprint || ""
                                device: dev.d.alias || ""
                                Rectangle { visible: plink.picking; z: -1; anchors.fill: parent; anchors.margins: -6; radius: win.c.square ? 0 : 8; color: page.c.card; border.width: 1; border.color: page.c.cardBorder }
                            }
                        }
                        Rectangle {
                            id: pill
                            anchors.right: parent.right; anchors.rightMargin: 14; y: 16
                            readonly property bool auto: !!dev.d.autoAccept
                            width: pillText.implicitWidth + 16; height: 20; radius: win.c.square ? 0 : 10
                            color: win.soft(auto ? "ok" : "accent"); border.width: win.mono ? 1 : 0; border.color: page.c.text
                            Text { id: pillText; anchors.centerIn: parent; text: parent.auto ? qsTr("Accepts") : qsTr("Asks")
                                   color: win.tone(parent.auto ? "ok" : "accent"); font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        }
                        Row {
                            x: 14; y: 90; spacing: 8
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; path: G.key; color: page.c.muted }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: (dev.d.fingerprint || "").slice(0, 16).replace(/(.{4})/g, "$1 ").trim()
                                   color: page.c.text; font.family: page.t.mono || "monospace"; font.pixelSize: Theme.fs(11.5) }
                        }
                        // Bytes each day, last 12 days
                        Row {
                            anchors.right: parent.right; anchors.rightMargin: 14; y: 88; height: 20
                            spacing: 2
                            readonly property var vals: {
                                const out = [], days = dev.d.days || {}
                                for (let i = 11; i >= 0; i--) { const x = new Date(); x.setDate(x.getDate() - i); out.push(days[Qt.formatDate(x, "yyyy-MM-dd")] || 0) }
                                return out
                            }
                            readonly property real peak: Math.max(1, ...vals)
                            Repeater {
                                model: parent.vals
                                delegate: Rectangle { required property real modelData; width: 4; anchors.bottom: parent.bottom
                                                      height: 2 + 16 * modelData / parent.peak; color: win.mono ? page.c.text : Qt.alpha("#0D9488", 0.6) }
                            }
                        }
                        Rectangle { x: 14; y: 114; width: parent.width - 28; height: 1; color: page.c.divider }
                        Row {
                            x: 14; y: 120; height: 24; spacing: 10
                            Toggle {
                                readonly property string command: "auto:" + dev.d.fingerprint
                                name: qsTr("Accept without asking")
                                anchors.verticalCenter: parent.verticalCenter; checked: !!dev.d.autoAccept
                                onToggled: (on) => { if (on !== !!dev.d.autoAccept) win.run(command) }
                            }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Accept without asking"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        }
                        Row {
                            anchors.right: parent.right; anchors.rightMargin: 10; y: 118
                            spacing: 2
                            FButton { text: qsTr("Rename"); padding: 8; onClicked: page.renaming = page.renaming === dev.d.fingerprint ? "" : dev.d.fingerprint }
                            FButton { property string command: "forget:" + dev.d.fingerprint; text: qsTr("Forget"); padding: 8; onClicked: win.run(command) }
                        }
                    }
                }
            }
            // Sent with the code, not kept
            Repeater {
                model: Nearby.notKept
                delegate: Rectangle {
                    required property var modelData
                    width: col.width; height: 56
                    radius: win.c.square ? 0 : 10
                    color: "transparent"; border.width: 1.5; border.color: Qt.alpha(page.c.text, 0.22)
                    PathIcon { x: 16; anchors.verticalCenter: parent.verticalCenter; size: 20; path: G.device(modelData.type, modelData.type === "mobile" ? "phone" : "computer"); color: page.c.text }
                    Column {
                        x: 48; anchors.verticalCenter: parent.verticalCenter; width: parent.width - x - 100
                        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("%1 · not kept").arg(win.deviceName(modelData)); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Sent you something with a code, %1. Forgotten after 30 days unless you keep it.").arg(win.ago(modelData.lastSeen))
                               color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    FButton { property string command: "keep:" + modelData.fingerprint
                              anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Keep"); onClicked: win.run(command) }
                }
            }
            // Why the key, not the name
            Rectangle {
                width: col.width; height: why.implicitHeight + 24
                radius: win.c.square ? 0 : 12
                readonly property color hue: win.mono ? page.c.text : "#0D9488"
                color: win.mono ? "transparent" : Qt.alpha(hue, win.dark ? 0.14 : 0.08)
                border.width: 1; border.color: win.mono ? page.c.text : Qt.alpha(hue, 0.3)
                Column {
                    id: why
                    x: 16; y: 12; width: parent.width - 32
                    spacing: 6
                    Text { text: qsTr("A NAME CAN BE COPIED, A KEY CAN’T"); color: win.tone("ok"); font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6 }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Each LocalSend app has its own key, and shows it when it connects. A device calling itself “%1” with a different key is shown as a new device: it is asked about, and never accepted without asking.").arg(Nearby.known.length > 0 ? win.deviceName(Nearby.known[0]) : qsTr("Sam’s phone"))
                        color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.15
                    }
                }
            }
        }
    }
}
