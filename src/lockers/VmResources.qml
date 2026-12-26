import QtQuick
import Zirah.Ui
import Zirah.Lockers

// What a VM may use, shown as the thing itself: the computer's cores as
// squares (the ones given filled), its memory as a bar with what's left for
// Zirah, and how big its disk may grow.
Row {
    id: res
    property int cores: 2
    property int memoryGB: 4
    property int diskGB: 40
    property bool showDisk: true
    property string note: ""
    signal coresPicked(int n)
    signal memoryPicked(int gb)
    signal diskPicked(int gb)
    readonly property int hostCores: Machines.hostCores
    readonly property int hostGB: Math.max(1, Math.round(Machines.hostMemory / 1073741824))
    spacing: 10
    height: 92

    component Box: Rectangle {
        id: box
        default property alias content: inner.data
        property string title: ""
        width: (res.width - (res.showDisk ? 20 : 10)) / (res.showDisk ? 3 : 2); height: res.height
        radius: Look.ir + 2
        color: Look.card; border.width: 1; border.color: Look.cardBorder
        Text { x: 12; y: 10; text: box.title; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8 }
        Item { id: inner; x: 12; y: 30; width: parent.width - 24; height: parent.height - 38 }
    }
    component Step: Rectangle {
        id: step
        property string sign: "+"
        property string name: sign === "+" ? qsTr("More") : qsTr("Less")   // what a click gives it ("More memory")
        signal pressed()
        width: 24; height: 24; radius: Look.square ? 0 : 6
        color: stepMouse.containsMouse ? Theme.c.hover : Look.iconBg
        border.width: Look.mono ? 1 : 0; border.color: Look.ink
        PathIcon { anchors.centerIn: parent; path: parent.sign === "+" ? Look.icons.plus : "M5 12h14"; size: 13; lineWidth: 2.4; color: Look.ink }
        MouseArea { id: stepMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: parent.pressed() }
        HoverTip { target: step; hovered: stepMouse.containsMouse; text: step.name }
        Accessible.role: Accessible.Button; Accessible.name: name
    }

    Box {
        title: qsTr("PROCESSOR")
        Row {
            spacing: 4
            Repeater {
                model: Math.min(16, res.hostCores)
                delegate: Rectangle {
                    id: core
                    required property int index
                    readonly property bool on: index < res.cores
                    width: Math.min(20, (parent.parent.width - 4 * 15) / Math.min(16, res.hostCores)); height: 16
                    radius: Look.square ? 0 : 3
                    color: on ? Look.accentFill : Look.track
                    border.width: Look.mono ? 1 : 0; border.color: Look.ink
                    MouseArea { id: coreMouse; anchors.fill: parent; anchors.margins: -2; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: res.coresPicked(index + 1) }
                    HoverTip { target: core; hovered: coreMouse.containsMouse; text: core.Accessible.name }
                    Accessible.role: Accessible.Button; Accessible.name: ((index + 1) === 1 ? qsTr("1 core") : qsTr("%1 cores").arg(index + 1))
                }
            }
        }
        Text {
            y: 26
            text: qsTr("%1 of %2 cores").arg(res.cores).arg(res.hostCores)
            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        }
    }
    Box {
        title: qsTr("MEMORY")
        Item {
            width: parent.width - 60; height: 16
            Rectangle {
                anchors.fill: parent; radius: Look.square ? 0 : 4
                color: Look.track
                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                Rectangle {
                    width: Math.min(1, res.memoryGB / res.hostGB) * parent.width; height: parent.height
                    radius: parent.radius; color: Look.accentFill
                }
            }
        }
        Row {
            anchors.right: parent.right; y: -4
            spacing: 4
            Step { sign: "-"; name: qsTr("Less memory"); onPressed: res.memoryPicked(Math.max(1, res.memoryGB - (res.memoryGB > 8 ? 2 : 1))) }
            Step { sign: "+"; name: qsTr("More memory"); onPressed: res.memoryPicked(Math.min(Math.max(1, Math.floor(Machines.hostMemory / 1073741824 - 1.5)), res.memoryGB + (res.memoryGB >= 8 ? 2 : 1))) }
        }
        Text {
            y: 26; width: parent.width; elide: Text.ElideRight
            text: qsTr("%1 GB of %2 GB").arg(res.memoryGB).arg(res.hostGB) + " · " + qsTr("leaves %1 GB for Zirah").arg(res.hostGB - res.memoryGB)
            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        }
    }
    Box {
        visible: res.showDisk
        title: qsTr("DISK, UP TO")
        Text { text: qsTr("%1 GB").arg(res.diskGB); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold; y: -6 }
        Row {
            anchors.right: parent.right; y: -4
            spacing: 4
            Step { sign: "-"; name: qsTr("Less space"); onPressed: res.diskPicked(Math.max(8, res.diskGB - (res.diskGB > 64 ? 16 : 8))) }
            Step { sign: "+"; name: qsTr("More space"); onPressed: res.diskPicked(Math.min(2048, res.diskGB + (res.diskGB >= 64 ? 16 : 8))) }
        }
        Text {
            y: 26; width: parent.width; elide: Text.ElideRight
            text: res.note !== "" ? res.note : qsTr("Grows as it fills · in your home, on the encrypted disk")
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
}
