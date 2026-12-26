import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Console

// Crash reports: the list on the left, the chosen report on the right, in
// plain words first and the details for developers below.
Item {
    id: view
    property var host
    property string selected: ""
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var d: Crashes.details
    // A report is shown with its buttons (the window's Copy Report, Remove from List, Reopen)
    readonly property bool ready: Crashes.list.length > 0 && selected !== "" && !d.loading && !!d.title
    readonly property var row: Crashes.list.find(x => x.key === view.selected) || ({})

    function pick(key) { selected = key; Crashes.open(key) }
    Connections {
        target: Crashes
        function onChanged() {
            if (Crashes.list.length && !Crashes.list.some(x => x.key === view.selected)) view.pick(Crashes.list[0].key)
        }
    }
    Component.onCompleted: if (Crashes.list.length) pick(Crashes.list[0].key)

    // Nothing crashed
    Column {
        visible: Crashes.list.length === 0
        anchors.centerIn: parent
        width: Math.min(420, parent.width - 60)
        spacing: 8
        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 40; lineWidth: 1.6; path: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M9 12l2 2 4-4"; color: view.c.ok }
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            text: Crashes.loading ? qsTr("Looking for crash reports…")
                                  : (Crashes.available ? qsTr("Nothing crashed in the last 7 days") : qsTr("Crash reports aren't set up"))
            color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        }
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            visible: !Crashes.loading
            text: Crashes.available ? qsTr("When a program crashes, Zirah keeps a report here for two weeks: what happened, in plain words, and the details a developer needs.")
                                    : qsTr("Crash reports need systemd-coredump, which isn't installed.")
            color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(13)
        }
    }

    ListView {
        id: list
        visible: Crashes.list.length > 0
        width: 300; height: parent.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: Crashes.list
        delegate: Rectangle {
            id: item
            required property var modelData
            readonly property bool on: modelData.key === view.selected
            width: list.width
            height: texts.implicitHeight + 22
            color: on ? view.c.selBg : (mouse.containsMouse ? view.c.hover : "transparent")
            Column {
                id: texts
                x: 16; y: 11
                width: parent.width - 32
                spacing: 2
                Item {
                    width: parent.width; height: appName.implicitHeight
                    Text { id: appName; width: parent.width - when.width - 8; elide: Text.ElideRight; text: item.modelData.app; color: item.on ? view.c.selText : view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { id: when; anchors.right: parent.right; text: item.modelData.when; color: item.on ? view.c.selText : view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12) }
                }
                Text { width: parent.width; wrapMode: Text.Wrap; text: item.modelData.summary; color: item.on ? view.c.selText : view.c.text; opacity: 0.85; font.family: view.t.font; font.pixelSize: Theme.fs(12) }
                Text { visible: item.modelData.times > 1; text: qsTr("Happened %1 times this week").arg(item.modelData.times); color: item.on ? view.c.selText : view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.c.divider; opacity: 0.6 }
            MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: view.pick(item.modelData.key) }
            Accessible.role: Accessible.ListItem
            Accessible.name: modelData.app + ", " + modelData.when + ", " + modelData.summary
        }
    }
    Rectangle { visible: list.visible; x: list.width; width: 1; height: parent.height; color: view.c.divider }

    Flickable {
        id: flick
        visible: Crashes.list.length > 0
        anchors.left: list.right; anchors.leftMargin: 1; anchors.right: parent.right
        height: parent.height
        clip: true
        contentHeight: detail.height + 44
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
            }
        }
        Column {
            id: detail
            x: 26; y: 22
            width: flick.width - 52
            spacing: 14
            Text { visible: !!view.d.loading; text: qsTr("Reading the report…"); color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(13) }
            Column {
                visible: !view.d.loading && !!view.d.title
                width: parent.width
                spacing: 4
                Text { text: view.d.version || ""; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12) }
                Text { width: parent.width; wrapMode: Text.Wrap; text: view.d.title || ""; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.25; text: view.d.plain || ""; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13) }
            }
            Flow {
                visible: !view.d.loading && !!view.d.title
                width: parent.width
                spacing: 8
                PushButton {
                    property string command: "reopen"
                    visible: !!view.row.appId
                    text: qsTr("Reopen %1").arg(view.row.app || "")
                    primary: true
                    onClicked: view.host.run(command)
                }
                PushButton {
                    property string command: "copyReport"
                    text: qsTr("Copy report")
                    onClicked: view.host.run(command)
                }
                PushButton {
                    readonly property var row: Crashes.list.find(x => x.key === view.selected) || ({})
                    property string command: "sendReport"
                    visible: Crashes.reports && (row.kind === "crash" || row.kind === "oom")
                    text: qsTr("Send a report…")
                    onClicked: view.host.run(command)
                }
                PushButton {
                    property string command: "removeReport"
                    text: qsTr("Remove from list")
                    onClicked: view.host.run(command)
                }
            }
            Grid {
                id: facts
                visible: !view.d.loading && !!view.d.facts
                width: parent.width
                columns: width > 560 ? 3 : 2
                spacing: 10
                Repeater {
                    model: view.d.facts || []
                    delegate: Card {
                        required property var modelData
                        width: (facts.width - (facts.columns - 1) * facts.spacing) / facts.columns
                        padding: 10
                        spacing: 2
                        Text { text: modelData.label; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11) }
                        Text { width: parent.width; elide: Text.ElideMiddle; text: modelData.value; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    }
                }
            }
            Repeater {
                model: view.d.loading || !view.d.title ? [] : [
                    { title: qsTr("Where it failed"), note: qsTr("(for developers)"), text: view.d.trace || "" },
                    { title: qsTr("What it logged just before"), note: "", text: view.d.before || "" } ]
                delegate: Card {
                    required property var modelData
                    width: detail.width
                    Item {
                        width: parent.width; height: 38
                        Row {
                            x: 14; anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            Text { text: modelData.title; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text { text: modelData.note; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(13) }
                        }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.c.divider }
                    }
                    TextEdit {
                        x: 14; width: parent.width - 28
                        topPadding: 10; bottomPadding: 12
                        readOnly: true
                        selectByMouse: true
                        // Between words where it can (no full stop alone on a line), anywhere in a long path
                        wrapMode: TextEdit.Wrap
                        text: modelData.text
                        color: view.c.text
                        selectionColor: view.c.accent
                        font.family: view.t.monoFont; font.pixelSize: Theme.fs(12)
                    }
                }
            }
        }
    }
}
