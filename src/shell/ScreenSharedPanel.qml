import QtQuick
import Zirah.Ui
import Zirah.Shell

// "Screen shared" in the top bar, opened (the canvas board "Remote access"):
// who sees the screen through remote desktop, since when, and Stop. A session
// whose line dropped is kept for its app to come back ("Coming back for…",
// the board "Coming back on its own"), with End.
Item {
    id: panel
    readonly property var t: Theme.t
    readonly property bool square: t.popRadius === 0
    width: 340
    height: col.implicitHeight + 32
    focus: true

    function since(secs) { return Say.date(new Date(secs * 1000), "hh:mm") }

    // The last one stopped (here or from the other side): the pill it hangs from is gone too
    Connections { target: RemoteDesktop; function onChanged() { if (RemoteDesktop.sessions.length === 0 && Shell.openPanel === "screenshared") Shell.closePanels() } }

    Column {
        id: col
        x: 16; y: 16
        width: parent.width - 32
        spacing: 12
        Repeater {
            model: RemoteDesktop.sessions
            delegate: Row {
                required property var modelData
                width: col.width
                spacing: 12
                Rectangle {
                    readonly property color tone: modelData.away ? panel.t.muted : panel.t.danger
                    width: 38; height: 38
                    radius: panel.square ? 0 : 9
                    color: Qt.alpha(tone, panel.t.style === "mono" ? 0 : 0.14)
                    border.width: panel.t.style === "mono" ? 1 : 0
                    border.color: tone
                    PathIcon { anchors.centerIn: parent; size: 22; color: parent.tone; path: "M3 4h18v12H3z M8 20h8 M12 16v4" }
                }
                Column {
                    width: parent.width - 38 - stopOne.width - 24
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: modelData.away ? qsTr("Coming back for %1…").arg(modelData.name)
                              : modelData.can === "see" ? qsTr("%1 sees your screen").arg(modelData.address) : qsTr("%1 is using your screen").arg(modelData.address)
                        color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: modelData.away ? qsTr("Its line dropped · kept until %1").arg(panel.since(modelData.until))
                                             : qsTr("Remote desktop · since %1").arg(panel.since(modelData.since))
                        color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                PushButton {
                    id: stopOne
                    anchors.verticalCenter: parent.verticalCenter
                    fontSize: 12; padding: 12
                    text: modelData.away ? qsTr("End", "verb") : qsTr("Stop")
                    onClicked: RemoteDesktop.stop(modelData.id)
                }
            }
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
            text: RemoteDesktop.sessions.length > 0
                  ? qsTr("Stop ends it at once. Remote desktop stays on for the apps you paired; turn it off in Sharing.")
                  : qsTr("Nobody is connected now.")
            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            PushButton {
                fontSize: 12; padding: 14
                text: qsTr("Sharing settings")
                onClicked: { Shell.closePanels(); Shell.openSettingsPage("sharing") }
            }
            PushButton {
                visible: RemoteDesktop.sessions.length > 1
                danger: true
                fontSize: 12; padding: 14
                text: qsTr("Stop all")
                onClicked: { RemoteDesktop.stopAll(); Shell.closePanels() }
            }
        }
    }
}
