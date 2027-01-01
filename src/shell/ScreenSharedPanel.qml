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
            delegate: Column {
                id: one
                required property var modelData
                width: col.width
                spacing: 8
              Row {
                width: parent.width
                spacing: 12
                Rectangle {
                    readonly property color tone: one.modelData.away ? panel.t.muted : panel.t.danger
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
                        text: one.modelData.away ? qsTr("Coming back for %1…").arg(one.modelData.name)
                              : one.modelData.can === "see" ? qsTr("%1 sees your screen").arg(one.modelData.address) : qsTr("%1 is using your screen").arg(one.modelData.address)
                        color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: one.modelData.away ? qsTr("Its line dropped · kept until %1").arg(panel.since(one.modelData.until))
                                                 : qsTr("Remote desktop · since %1").arg(panel.since(one.modelData.since))
                        color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                PushButton {
                    id: stopOne
                    anchors.verticalCenter: parent.verticalCenter
                    fontSize: 12; padding: 12
                    text: one.modelData.away ? qsTr("End", "verb") : qsTr("Stop")
                    onClicked: RemoteDesktop.stop(one.modelData.id)
                }
              }
                // Their microphone, open here (they asked for it from their computer):
                // a line of its own under theirs, so its button never sits on Stop
                Item {
                    visible: one.modelData.mic === true
                    x: 50
                    width: parent.width - 50
                    height: turnOff.height
                    PathIcon { id: micIcon; anchors.verticalCenter: parent.verticalCenter; size: 14; color: panel.t.danger
                               path: "M12 3.5a3 3 0 0 1 3 3v4.5a3 3 0 0 1-6 0V6.5a3 3 0 0 1 3-3z M6 11a6 6 0 0 0 12 0 M12 17v3.5" }
                    Text {
                        anchors.left: micIcon.right; anchors.leftMargin: 6
                        anchors.right: turnOff.left; anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideRight
                        text: qsTr("Their microphone is on here")
                        color: panel.t.danger; font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                    PushButton {
                        id: turnOff
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        fontSize: 11; padding: 10
                        text: qsTr("Turn off")
                        onClicked: RemoteDesktop.micOff(one.modelData.id)
                    }
                }
            }
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
            text: RemoteDesktop.sessions.length > 0
                  ? qsTr("Stop ends it at once. Remote desktop stays on for the apps you paired; turn it off in Remote access.")
                  : qsTr("Nobody is connected now.")
            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            PushButton {
                fontSize: 12; padding: 14
                text: qsTr("Remote desktop settings")
                onClicked: { Shell.closePanels(); Shell.openSettingsPage("remote/desktop") }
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
