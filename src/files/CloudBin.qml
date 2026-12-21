import QtQuick
import Zirah.Ui
import Zirah.Clouds
import Zirah.Files
import "CloudParts.js" as P

// Recently deleted (the board's "Deleted" step): deleting in a cloud drive
// goes to that service's bin, not this computer's Trash. This lists a
// drive's bin and puts things back where the service allows; for the
// others it says where their bin is and opens it on the web.
Item {
    id: page
    required property var host
    property string driveId: ""
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    readonly property var drives: Clouds.drives
    readonly property var drive: { for (const d of drives) if (d.id === driveId) return d; return drives.length ? drives[0] : ({}) }
    property var bin: ({})
    property bool loading: false

    function load() {
        if (!drive.id) return
        loading = true
        const id = drive.id
        Clouds.ask("bin", { drive: id }, (r) => { if (drive.id !== id) return; loading = false; bin = r })
    }
    onDriveChanged: { bin = ({}); if (visible) load() }
    onVisibleChanged: if (visible) load()

    Flickable {
        id: scroller
        anchors.fill: parent
        contentHeight: col.implicitHeight + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            x: 20; y: 18
            width: scroller.width - 40
            spacing: 14

            Row {
                spacing: 10
                Text { text: qsTr("Recently deleted"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                Repeater {
                    model: page.drives
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool on: modelData.id === page.drive.id
                        anchors.verticalCenter: parent.verticalCenter
                        width: chipText.implicitWidth + 20; height: chipText.implicitHeight + 8
                        radius: page.c.chipRadius
                        color: on ? (page.mono ? page.c.text : Qt.rgba(Qt.color(P.hue(modelData.kind)).r, Qt.color(P.hue(modelData.kind)).g, Qt.color(P.hue(modelData.kind)).b, 0.18)) : "transparent"
                        border.width: 1; border.color: page.mono ? page.c.text : (on ? P.hue(modelData.kind) : page.c.cardBorder)
                        Text { id: chipText; anchors.centerIn: parent; text: modelData.name; color: on && page.mono ? page.c.bg : page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: on ? Font.DemiBold : Font.Normal }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.driveId = modelData.id }
                    }
                }
            }

            // What this service's bin does
            Rectangle {
                width: parent.width; height: about.implicitHeight + 24
                radius: page.c.radius
                readonly property color hue: P.hue(page.drive.kind)
                color: page.mono ? page.c.bg : Qt.rgba(Qt.color(hue).r, Qt.color(hue).g, Qt.color(hue).b, page.t.dark ? 0.14 : 0.07)
                border.width: 1; border.color: page.mono ? page.c.text : Qt.rgba(Qt.color(hue).r, Qt.color(hue).g, Qt.color(hue).b, 0.35)
                Row {
                    id: about
                    x: 14; y: 12; width: parent.width - 28; spacing: 12
                    PathIcon { size: 22; lineWidth: 2; path: P.icon.bin; color: page.c.text; anchors.verticalCenter: parent.verticalCenter }
                    Column {
                        width: parent.width - 34 - binButtons.width - 12; spacing: 3
                        anchors.verticalCenter: parent.verticalCenter
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: page.drive.kind === "webdav" ? qsTr("Deleted from %1 is gone at once").arg(page.drive.name) : qsTr("Deleted from %1 goes to its bin, not this computer’s Trash").arg(page.drive.name)
                            color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: P.binWords(page.drive.kind); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    Row {
                        id: binButtons
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        PushButton {
                            visible: page.bin.web !== undefined
                            fontSize: 12; text: qsTr("Open its bin on the web")
                            onClicked: { const why = Clouds.openUrl(page.bin.web); if (why) page.host.toast(why) }
                        }
                        PushButton {
                            visible: page.bin.canRestore === true && (page.bin.items || []).length > 0
                            danger: true; fontSize: 12; text: qsTr("Empty the bin…")
                            onClicked: page.host.askConfirm(qsTr("Empty %1’s bin?").arg(page.drive.name),
                                                              qsTr("Everything in it is deleted for good, on every device."), qsTr("Empty", "button: empty the bin"),
                                                              () => Clouds.ask("emptyBin", { drive: page.drive.id }, (r) => { if (r.error) page.host.toast(r.error); page.load() }))
                        }
                    }
                }
            }

            // The list
            Rectangle {
                visible: page.bin.canRestore === true
                width: parent.width
                height: list.implicitHeight + 2
                radius: page.c.radius
                color: page.mono ? page.c.bg : page.c.card
                border.width: 1; border.color: page.mono ? page.c.text : page.c.cardBorder
                Column {
                    id: list
                    x: 1; y: 1; width: parent.width - 2
                    Item {
                        width: parent.width; height: 30
                        Text { x: 14; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Name"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        Text { x: parent.width * 0.45; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Deleted"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        Text { x: parent.width * 0.64; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Gone for good in"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
                    }
                    Text {
                        visible: (page.bin.items || []).length === 0
                        x: 14; height: 44; verticalAlignment: Text.AlignVCenter
                        text: page.loading ? qsTr("Looking…") : qsTr("The bin is empty.")
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Repeater {
                        model: (page.bin.items || []).slice().sort((a, b) => (b.deleted || 0) - (a.deleted || 0))
                        delegate: Item {
                            required property var modelData
                            readonly property real daysLeft: Math.max(0, 30 - (Date.now() / 1000 - (modelData.deleted || 0)) / 86400)
                            width: list.width; height: 46
                            ItemIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; width: 30; height: 26; kind: "doc"; path: modelData.name || "" }
                            Column {
                                x: 50; anchors.verticalCenter: parent.verticalCenter; width: parent.width * 0.45 - 56
                                Text { width: parent.width; elide: Text.ElideMiddle; text: modelData.name || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text {
                                    width: parent.width; elide: Text.ElideMiddle
                                    readonly property string from: String(modelData.original || "").split("/").slice(0, -1).join("/")
                                    text: from ? qsTr("from %1").arg(from) : qsTr("from the top folder")
                                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                                }
                            }
                            Text {
                                x: parent.width * 0.45; anchors.verticalCenter: parent.verticalCenter
                                text: P.ago(modelData.deleted)
                                color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                            }
                            Row {
                                x: parent.width * 0.64; anchors.verticalCenter: parent.verticalCenter; spacing: 8
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 70; height: 5; radius: page.c.square ? 0 : 2.5
                                    color: page.mono ? "transparent" : Qt.rgba(0.5, 0.5, 0.5, 0.2)
                                    border.width: page.mono ? 1 : 0; border.color: page.c.text
                                    Rectangle { width: Math.max(3, parent.width * daysLeft / 30); height: parent.height; radius: parent.radius; color: page.mono ? page.c.text : (daysLeft < 5 ? page.t.danger : page.c.accent) }
                                }
                                Text { text: daysLeft < 1 ? qsTr("today") : qsTr("%1 days").arg(Math.round(daysLeft)); color: daysLeft < 5 && !page.mono ? page.t.danger : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                            }
                            PushButton {
                                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                                fontSize: 12; text: qsTr("Put back")
                                onClicked: Clouds.ask("restore", { drive: page.drive.id, item: modelData.id }, (r) => {
                                    if (r.error) { page.host.toast(r.error); return }
                                    page.host.toast(qsTr("“%1” is back where it was.").arg(modelData.name))
                                    page.load()
                                })
                            }
                            Rectangle { anchors.bottom: parent.bottom; x: 12; width: parent.width - 24; height: 1; color: page.c.divider; opacity: 0.6 }
                        }
                    }
                }
            }

            // What each service allows
            Rectangle {
                width: parent.width; height: table.implicitHeight + 24
                radius: page.c.radius
                color: page.mono ? page.c.bg : page.c.card
                border.width: 1; border.color: page.mono ? page.c.text : page.c.cardBorder
                Grid {
                    id: table
                    x: 14; y: 12
                    columns: 4
                    columnSpacing: 22; rowSpacing: 6
                    Repeater {
                        model: [qsTr("What each service allows"), qsTr("See its bin here"), qsTr("Put back here"), qsTr("Keeps for"),
                                "Google Drive", qsTr("Yes"), qsTr("Yes"), qsTr("30 days"),
                                "OneDrive", qsTr("On the web"), qsTr("On the web"), qsTr("30 days (personal), 93 days (work)"),
                                "Dropbox", qsTr("On the web"), qsTr("On the web"), qsTr("depends on the plan"),
                                "Nextcloud", qsTr("Yes"), qsTr("Yes"), qsTr("at least 30 days"),
                                "iCloud Drive", qsTr("On the web"), qsTr("On the web"), qsTr("30 days"),
                                qsTr("Other WebDAV"), qsTr("No bin"), qsTr("No"), qsTr("gone at once")]
                        delegate: Text {
                            required property var modelData
                            required property int index
                            text: modelData
                            color: index < 4 || index % 4 === 0 ? page.c.text : page.c.muted
                            font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: index < 4 || index % 4 === 0 ? Font.DemiBold : Font.Normal
                        }
                    }
                }
            }
        }
    }
}
