import QtQuick
import Zirah.Ui
import Zirah.Shell

// The sign-in light's card (SignInLight.qml; the board "Doors for Linux
// boxes", step "A link goes out"): which box an app's sign-in can come back
// to, at which address, how long is left, and Close it now. Only programs of
// this computer's own person can use the port (zirah-box-doors checks each
// connection), which it says. One card per open port, newest last.
Item {
    id: panel
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property color green: mono ? "#000000" : ({ Glass: "#4ADE80", Gel: "#1E9E48", "Unix Classic": "#3F6E4C", "Gray Classic": "#008000" })[Theme.name] || "#16A34A"
    width: 380
    height: col.implicitHeight + 32
    focus: true
    onVisibleChanged: if (visible && SignIns.ports.length === 0) Shell.closePanels()
    Connections { target: SignIns; function onChanged() { if (SignIns.ports.length === 0 && Shell.openPanel === "signin") Shell.closePanels() } }

    function esc(s) { return String(s || "").replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }
    function clock(ms) {
        const s = Math.max(0, Math.floor(ms / 1000))
        return Say.digits(Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0"))
    }

    Column {
        id: col
        x: 18; y: 16
        width: parent.width - 36
        spacing: 16
        Repeater {
            model: SignIns.ports
            delegate: Column {
                id: one
                required property var modelData
                required property int index
                readonly property real total: Math.max(1, modelData.until - modelData.opened)
                readonly property real msLeft: Math.max(0, modelData.until - SignIns.now)
                width: col.width
                spacing: 0
                Rectangle { visible: one.index > 0; width: parent.width; height: 1; color: panel.mono ? "#000000" : panel.t.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.1) }
                Item { visible: one.index > 0; width: 1; height: 14 }
                Row {
                    width: parent.width
                    spacing: 12
                    BoxBadge { letter: one.modelData.letter || "?"; hue: one.modelData.hue || "#64748B" }
                    Column {
                        width: parent.width - 46
                        spacing: 3
                        Text {
                            textFormat: Text.PlainText
                            width: parent.width; wrapMode: Text.Wrap
                            text: qsTr("A sign-in can come back to %1").arg(SignIns.title(one.modelData.box))
                            color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            textFormat: Text.StyledText
                            text: (one.modelData.back
                                   ? qsTr("%1 in the Linux box “%2” got its sign-in. This closes in a moment.")
                                   : qsTr("%1 in the Linux box “%2” opened a sign-in page. Your browser can reach it at %3 until it’s back, for 5 minutes at most."))
                                  .arg(panel.esc(one.modelData.app))
                                  .arg(panel.esc(SignIns.title(one.modelData.box)))
                                  .arg("<b>" + panel.esc(one.modelData.host) + ":" + Number(one.modelData.port) + "</b>")
                            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.1
                        }
                    }
                }
                Item { width: 1; height: 14 }
                Rectangle {
                    width: parent.width; height: 8
                    radius: panel.square ? 0 : 4
                    color: panel.mono ? "#FFFFFF" : panel.t.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.08)
                    border.width: panel.mono || panel.square ? 1 : 0; border.color: panel.mono ? "#000000" : panel.t.popBorder
                    clip: true
                    Rectangle {
                        width: parent.width * (one.msLeft / one.total); height: parent.height
                        radius: parent.radius
                        color: panel.mono ? "#000000" : panel.t.accent
                        Behavior on width { enabled: !Theme.reduceMotion; NumberAnimation { duration: 900 } }
                    }
                }
                Item { width: 1; height: 6 }
                Item {
                    width: parent.width; height: opened.implicitHeight
                    Text { textFormat: Text.PlainText; id: opened; text: qsTr("Opened %1").arg(Say.date(new Date(one.modelData.opened), "HH:mm")); color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5) }
                    Text { textFormat: Text.PlainText; anchors.right: parent.right; text: qsTr("%1 left").arg(panel.clock(one.msLeft)); color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Item { width: 1; height: 12 }
                Rectangle { width: parent.width; height: 1; color: panel.mono ? "#000000" : panel.t.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.1) }
                Item { width: 1; height: 12 }
                Row {
                    width: parent.width
                    spacing: 8
                    PathIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 16; lineWidth: 2
                        path: "M12 3l8 3v6c0 4.5-3.4 8-8 9-4.6-1-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5"
                        color: panel.green
                    }
                    Text {
                        textFormat: Text.PlainText
                        width: parent.width - 24; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap
                        text: qsTr("Only your own programs can use it, nothing from other computers.")
                        color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Item { width: 1; height: 12 }
                Item {
                    width: parent.width; height: closeNow.implicitHeight
                    PushButton { id: closeNow; anchors.right: parent.right; text: qsTr("Close it now"); fontSize: 12; padding: 12; onClicked: SignIns.closePort(one.modelData.id) }
                }
            }
        }
    }

    Keys.onEscapePressed: Shell.closePanels()
}
