import QtQuick
import Zirah.Ui
import Zirah.TaskManager

// The Services tab: the system's services and yours, what they do, whether
// they run, and when they start. Failed ones come first.
Item {
    id: view
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property real wUnit: Math.min(260, width * 0.26)
    readonly property real wState: 120
    readonly property real wStarts: 150

    // (on the panel, no fill of its own)
    Item {
        id: header
        width: parent.width; height: 34
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.c.divider }
        Repeater {
            model: [[qsTr("Service"), 20], [qsTr("What it does"), 20 + view.wUnit + 12], [qsTr("Status"), view.width - 20 - view.wStarts - view.wState], [qsTr("Starts"), view.width - 20 - view.wStarts]]
            delegate: Text {
                required property var modelData
                x: modelData[1]; anchors.verticalCenter: parent.verticalCenter
                text: modelData[0]
                color: view.c.muted
                font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
        }
    }
    ListView {
        id: list
        anchors.top: header.bottom; anchors.bottom: parent.bottom
        width: parent.width
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: Monitor.services
        delegate: Item {
            id: row
            required property var modelData
            required property int index
            readonly property bool firstOfYours: modelData.user && (index === 0 || !Monitor.services[index - 1].user)
            width: list.width
            height: 36 + (firstOfYours ? 30 : 0)
            Text {
                visible: row.firstOfYours
                x: 20; y: 10
                text: qsTr("Yours: started for your login")
                color: view.c.muted
                font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Item {
                y: row.firstOfYours ? 30 : 0
                width: parent.width; height: 36
                Text {
                    x: 20; width: view.wUnit; anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    text: row.modelData.unit.replace(/\.service$/, "")
                    color: view.c.text
                    font.family: view.t.monoFont; font.pixelSize: Theme.fs(12)
                }
                Text {
                    x: 20 + view.wUnit + 12; width: parent.width - x - view.wState - view.wStarts - 20
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    text: row.modelData.description
                    color: view.c.text
                    font.family: view.t.font; font.pixelSize: Theme.fs(13)
                }
                // The state, as a coloured pill
                Rectangle {
                    id: pill
                    readonly property string kind: row.modelData.kind
                    readonly property color ink: kind === "ok" ? view.c.ok : kind === "bad" ? view.c.bad : kind === "warn" ? view.c.warn : view.c.muted
                    x: parent.width - 20 - view.wStarts - view.wState; anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(view.wState - 10, stateRow.implicitWidth + 18); height: 22
                    radius: view.c.chipRadius
                    color: view.c.mono ? view.c.bg : (kind === "none" ? view.c.segBg : Qt.rgba(ink.r, ink.g, ink.b, view.t.dark ? 0.2 : 0.13))
                    border.width: view.c.mono ? 1 : 0
                    border.color: view.c.text
                    clip: true
                    Row {
                        id: stateRow
                        x: 9; anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 7; height: 7; radius: view.c.square ? 0 : 3.5
                            color: pill.kind === "none" ? "transparent" : (view.c.mono ? view.c.text : pill.ink)
                            border.width: pill.kind === "none" ? 1 : 0
                            border.color: view.c.muted
                        }
                        Text { text: row.modelData.state; color: pill.kind === "bad" && !view.c.mono ? view.c.bad : view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
                    }
                }
                Text {
                    x: parent.width - 20 - view.wStarts; anchors.verticalCenter: parent.verticalCenter
                    width: view.wStarts; elide: Text.ElideRight
                    text: row.modelData.starts
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(13)
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.c.divider; opacity: 0.6 }
            }
        }
        footer: Text {
            x: 20; width: list.width - 40
            topPadding: 12; bottomPadding: 16
            wrapMode: Text.Wrap
            text: qsTr("Starting and stopping system services needs an administrator and arrives later; until then use “systemctl” in Terminal. Apps you opened are on the Processes tab.")
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    ScrollBar { flickable: list; anchors.right: parent.right; anchors.rightMargin: 2; y: list.y + 2; height: list.height - 4 }
}
