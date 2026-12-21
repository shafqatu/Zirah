import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.PortalApps

// The picker's places, drawn as Files' sidebar: the home folders with
// Zirah's illustrated icons, the folders pinned in Files, the drives (one
// not open yet opens with a click) and the Computer. No Applications, Trash
// or Network: nothing there can be opened or saved by an app; Recent only
// when opening.
Item {
    id: side
    required property var host
    required property string currentPath
    property bool showRecent: true
    signal placeClicked(string path)
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property bool strongSel: Qt.color(t.selBg).a > 0.9 || t.selGrad.length === 2

    component SectionLabel: Text {
        leftPadding: 10; topPadding: 14; bottomPadding: 5
        color: side.t.sideMuted
        font.family: side.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
        font.letterSpacing: 0.2
    }

    component RowFace: Rectangle {
        id: face
        property bool on: false
        property bool hovered: false
        anchors.fill: parent
        radius: side.square ? 0 : 8
        readonly property color flat: on ? side.t.selBg : (hovered ? side.t.sideHover : "transparent")
        gradient: Gradient {
            GradientStop { position: 0; color: face.on && side.t.selGrad.length === 2 ? side.t.selGrad[0] : face.flat }
            GradientStop { position: 1; color: face.on && side.t.selGrad.length === 2 ? side.t.selGrad[1] : face.flat }
        }
    }

    component PlaceIcon: Item {
        property string fx: ""
        property string line: ""
        property string fg: "#475569"
        property string bg: "#E2E8F0"
        width: 20; height: 20
        FxIcon { id: pic; anchors.fill: parent; size: 20; iconId: parent.fx; visible: available }
        IconTile { anchors.fill: parent; visible: !pic.available; size: 20; path: parent.line; fg: parent.fg; bg: parent.bg }
    }

    component PlaceRow: Item {
        id: row
        required property var modelData
        readonly property bool on: side.currentPath === modelData.path
        width: parent ? parent.width : 0
        height: Math.max(32, Theme.fs(13) + 18)
        Accessible.role: Accessible.Button
        Accessible.name: modelData.label
        Accessible.checked: on
        RowFace { on: row.on; hovered: mouse.containsMouse }
        Row {
            x: 9; anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            opacity: row.modelData.missing ? 0.45 : 1
            PlaceIcon {
                anchors.verticalCenter: parent.verticalCenter
                fx: row.modelData.fx || ""; line: row.modelData.icon; fg: row.modelData.fg || "#475569"; bg: row.modelData.bg || "#E2E8F0"
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: row.modelData.label
                color: row.on ? side.t.selText : side.t.sideText
                font.family: side.t.font; font.pixelSize: Theme.fs(13)
                font.weight: row.on ? Font.DemiBold : Font.Normal
            }
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: !row.modelData.missing
            cursorShape: Qt.PointingHandCursor
            onClicked: side.placeClicked(row.modelData.path)
        }
    }

    // A drive: open ones show how full they are; one not open yet opens with a click
    component DriveRow: Item {
        id: drive
        required property var modelData
        readonly property bool open: modelData.state === "open"
        readonly property bool here: open && side.currentPath === modelData.path
        readonly property string busy: modelData.busy || ""
        readonly property string status: busy === "opening" ? qsTr("Opening…")
                                       : open ? qsTr("%1 free").arg(modelData.freeText)
                                       : modelData.state === "blank" ? qsTr("Needs formatting in Files")
                                       : modelData.state === "locked" ? qsTr("Locked: unlock it in Files")
                                       : qsTr("Click to open")
        width: parent ? parent.width : 0
        height: Theme.fs(13) + Theme.fs(11) + 30
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("%1, %2").arg(modelData.name).arg(status)
        RowFace { on: drive.here; hovered: driveMouse.containsMouse }
        FileIcon {
            x: 9 - 24; y: Math.round((parent.height - 56) / 2)
            kind: "drive"
            scale: 0.4
            opacity: drive.open ? 1 : 0.55
        }
        Column {
            x: 39; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 10
            spacing: 4
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: drive.modelData.name
                color: drive.here ? side.t.selText : side.t.sideText
                font.family: side.t.font; font.pixelSize: Theme.fs(13)
                font.weight: drive.here ? Font.DemiBold : Font.Normal
            }
            Rectangle {
                visible: drive.open
                width: parent.width; height: 4
                radius: side.square ? 0 : 2
                color: side.mono ? "transparent" : (side.t.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1))
                border.width: side.mono ? 1 : 0
                border.color: side.t.sideText
                Rectangle {
                    width: Math.max(parent.height, parent.width * Math.min(1, drive.modelData.used || 0)); height: parent.height
                    radius: parent.radius
                    color: side.mono || (drive.here && side.strongSel) ? (drive.here ? side.t.selText : side.t.sideText) : ((drive.modelData.used || 0) > 0.9 ? side.t.warnDot : side.t.accent)
                }
            }
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: drive.status
                color: drive.here && side.strongSel ? side.t.selText : side.t.sideMuted
                font.family: side.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        MouseArea {
            id: driveMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                if (drive.busy !== "") return
                if (drive.open) side.placeClicked(drive.modelData.path)
                else if (drive.modelData.state === "blank" || drive.modelData.state === "locked") side.host.toast(drive.status)
                else { const why = FileOps.openDrive(drive.modelData.key); if (why) side.host.toast(why) }
            }
        }
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        anchors.bottomMargin: 6
        clip: true
        contentHeight: column.height + 16
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height

        Column {
            id: column
            x: 10; y: 4
            width: scroller.width - 20
            spacing: 2

            SectionLabel { text: qsTr("Places") }
            Repeater {
                model: FileOps.places.filter(p => p.section === "places" && p.path !== "applications:" && (side.showRecent || p.path !== "recent:"))
                delegate: PlaceRow {}
            }
            SectionLabel { visible: FileOps.pins.length > 0; text: qsTr("Pinned") }
            Repeater { model: FileOps.pins; delegate: PlaceRow {} }
            SectionLabel { visible: FileOps.drives.length > 0; text: qsTr("Drives") }
            Repeater { model: FileOps.drives; delegate: DriveRow {} }
            SectionLabel { text: qsTr("Other") }
            Repeater { model: FileOps.places.filter(p => p.path === "/"); delegate: PlaceRow {} }
        }
    }
    ScrollBar {
        flickable: scroller
        anchors.right: parent.right; anchors.rightMargin: 1
        y: scroller.y + 2; height: scroller.height - 4
    }
}
