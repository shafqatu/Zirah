import QtQuick
import Zirah.Ui
import Zirah.Camera
import "CamIcons.js" as Icons

// Beside the picture: this camera, today's shots, where they go, how they're
// saved (rows that open small choices), "Open in Zirah Pictures", and the
// walls note at the bottom.
Item {
    id: sp
    property string prefOpen: ""
    signal prefClicked(string which)
    readonly property var cam: CameraApp.current

    WallNote {
        id: wall
        x: 12; width: parent.width - 24
        anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        text: qsTr("No network, no other files. Zirah Camera sees the camera, the microphone while filming, and these two folders.")
    }
    Flickable {
        x: 12; y: 12
        width: parent.width - 24
        height: wall.y - 12 - 10
        contentHeight: col.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            width: parent.width
            spacing: 10

            Label { text: qsTr("This camera") }
            Rectangle {
                width: parent.width; height: 52
                radius: Tokens.r
                color: Tokens.card
                border.width: 1; border.color: Tokens.cardBorder
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 10; spacing: 10
                    width: parent.width - 20
                    CamIcon { anchors.verticalCenter: parent.verticalCenter; size: 34 }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 34 - 10 - stateChip.width - 10
                        Text { width: parent.width; elide: Text.ElideRight; text: sp.cam.label || qsTr("No camera"); color: Tokens.sideInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: CameraApp.state === "off" ? qsTr("Turned off in Privacy")
                                  : [({ front: qsTr("Front"), back: qsTr("Back", "the camera on the back"), usb: qsTr("USB") })[sp.cam.place] || "", CameraApp.sizeText].filter(s => s).join(" · ")
                            color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    Rectangle {
                        id: stateChip
                        anchors.verticalCenter: parent.verticalCenter
                        readonly property bool live: CameraApp.state === "live"
                        width: chipText.implicitWidth + 20; height: 20; radius: Tokens.square ? 0 : 10
                        color: live ? Tokens.onSoft : Tokens.card
                        border.width: Tokens.mono || !live ? 1 : 0; border.color: Tokens.cardBorder
                        Rectangle { x: 6; anchors.verticalCenter: parent.verticalCenter; width: 5; height: 5; radius: 3; color: stateChip.live ? Tokens.on : Tokens.sideMuted }
                        Text { id: chipText; x: 14; anchors.verticalCenter: parent.verticalCenter; text: stateChip.live ? qsTr("On") : qsTr("Off"); color: stateChip.live ? Tokens.on : Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
                    }
                }
            }

            Item {
                width: parent.width; height: countText.implicitHeight
                Label { text: qsTr("Today") }
                Text {
                    id: countText
                    anchors.right: parent.right
                    text: {
                        const p = CameraApp.shots.photosToday, v = CameraApp.shots.filmsToday
                        return [p ? (p === 1 ? qsTr("1 photo") : qsTr("%1 photos").arg(p)) : "", v ? (v === 1 ? qsTr("1 video") : qsTr("%1 videos").arg(v)) : ""].filter(s => s).join(" · ") || qsTr("Nothing yet")
                    }
                    color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                }
            }
            Grid {
                columns: 2
                spacing: 8
                readonly property real cell: (col.width - 8) / 2
                Repeater {
                    model: CameraApp.shots.today.slice(0, 6)
                    delegate: Rectangle {
                        id: shotTile
                        required property var modelData
                        required property int index
                        width: parent.cell; height: Math.round(width * 9 / 16)
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Open")
                        radius: Tokens.smallR; clip: true
                        color: "#000000"
                        border.width: modelData.fresh ? 2 : 0; border.color: Tokens.accent
                        Image { anchors.fill: parent; anchors.margins: parent.border.width; fillMode: Image.PreserveAspectCrop; source: modelData.url; sourceSize.width: 240; asynchronous: true }
                        Rectangle {
                            visible: modelData.video === true
                            anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 4
                            height: 16; width: lenText.implicitWidth + 18; radius: Tokens.square ? 0 : 8
                            color: Tokens.ovBg
                            PathIcon { x: 4; anchors.verticalCenter: parent.verticalCenter; size: 9; lineWidth: 2.4; path: "M8 5l11 7-11 7z"; color: Tokens.ovInk }
                            Text { id: lenText; x: 14; anchors.verticalCenter: parent.verticalCenter; text: modelData.length; color: Tokens.ovInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold }
                        }
                        MouseArea { id: shotMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: CameraApp.openShot(modelData.path) }
                        HoverTip { target: shotTile; hovered: shotMouse.containsMouse; text: qsTr("Open") }
                    }
                }
            }

            Column {
                width: parent.width
                spacing: 6
                Repeater {
                    model: [{ icon: "pictures", title: qsTr("Pictures › Camera"), sub: qsTr("Photos, as JPEG"), ink: "#2563EB" },
                            { icon: "videoplayer", title: qsTr("Videos › Camera"), sub: qsTr("Films, as WebM"), ink: "#DC2626" }]
                    delegate: Row {
                        required property var modelData
                        spacing: 8
                        FxIcon { id: fx; anchors.verticalCenter: parent.verticalCenter; size: 22; iconId: modelData.icon }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            Text { text: modelData.title; color: Tokens.sideInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold }
                            Text { text: modelData.sub; color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                    }
                }
            }

            Rectangle {
                width: parent.width; height: prefCol.implicitHeight
                radius: Tokens.r; clip: true
                color: Tokens.card
                border.width: 1; border.color: Tokens.cardBorder
                Column {
                    id: prefCol
                    width: parent.width
                    // (the names' column as wide as the longest name, Finnish's "Valokuvat")
                    FontMetrics { id: prefMetrics; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                    readonly property real keyW: Math.min(96, Math.max(44, Math.ceil(Math.max(prefMetrics.advanceWidth(qsTr("Photos")),
                                                  prefMetrics.advanceWidth(qsTr("Films")), prefMetrics.advanceWidth(qsTr("Sound")))) + 1))
                    Repeater {
                        model: [{ id: "photos", k: qsTr("Photos"), v: CameraApp.photoText }, { id: "films", k: qsTr("Films"), v: CameraApp.filmText },
                                { id: "sound", k: qsTr("Sound"), v: CameraApp.soundText }]
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            width: prefCol.width; height: 30
                            color: sp.prefOpen === modelData.id ? Tokens.hover : (prefMouse.containsMouse ? Tokens.hover : "transparent")
                            Rectangle { visible: index > 0; width: parent.width; height: 1; color: Tokens.line }
                            Text { x: 10; width: prefCol.keyW; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: modelData.k; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                            Text { x: 12 + prefCol.keyW; width: parent.width - 12 - prefCol.keyW - 22; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: modelData.v; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                            PathIcon { anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.4; path: Icons.chevron; color: Theme.c.muted }
                            MouseArea { id: prefMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sp.prefClicked(modelData.id) }
                        }
                    }
                }
            }
            FButton {
                width: parent.width
                text: qsTr("Open in Zirah Pictures")
                onClicked: CameraApp.openShot(CameraApp.shots.last.path || "")
                enabled: CameraApp.shots.last.path !== undefined && !CameraApp.shots.last.video
            }
        }
    }

    component Label: Text {
        color: Tokens.sideMuted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
    }
}
