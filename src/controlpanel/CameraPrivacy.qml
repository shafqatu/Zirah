import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// Privacy › Camera (canvas board "Camera in Privacy"): every app that asked
// for the camera, with Yes / Ask / No; Zirah's own parts and Linux boxes as
// they work; what Strict changes. The off switch above is still the one that
// unloads the camera's driver.
Card {
    id: cam
    property var host
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool strict: Security.level === "strict"
    readonly property var apps: CameraAccess.apps
    readonly property int allowed: apps.filter(a => a.answer === "allow").length
    readonly property int asking: apps.filter(a => a.answer === "ask").length
    readonly property int refused: apps.filter(a => a.answer === "deny").length
    padding: 14
    spacing: 10
    Component.onCompleted: CameraAccess.refresh()

    Item {
        width: parent.width; height: 44
        Rectangle {
            id: badge
            width: 44; height: 44; radius: cam.c.square ? 0 : 12
            color: cam.c.mono ? cam.c.bg : Paint.mix("#0EA5E9", cam.c.card, 0.82)
            border.width: cam.c.mono ? 1 : 0; border.color: cam.c.text
            FxIcon { id: fx; anchors.centerIn: parent; size: 34; iconId: "webcam" }
            PathIcon { visible: !fx.available; anchors.centerIn: parent; size: 22; lineWidth: 2; color: cam.c.mono ? cam.c.text : "#0369A1"
                       path: "M3 7a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z M16 10l5-3v10l-5-3" }
        }
        // (the words stop before the counts, and show whole in a tip when cut short)
        Column {
            anchors.left: badge.right; anchors.leftMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, parent.width - badge.width - 12 - camCounts.width - 16)
            Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Camera: who may use it"); color: cam.c.text; font.family: cam.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
            Text {
                id: camSub
                width: parent.width; elide: Text.ElideRight
                text: qsTr("Who may use it, and who did. Nothing here leaves this computer."); color: cam.c.muted; font.family: cam.t.font; font.pixelSize: Theme.fs(11.5)
                HoverHandler { id: camSubHover }
                HoverTip { target: camSub; hovered: camSubHover.hovered && camSub.truncated; text: camSub.text }
            }
        }
        Row {
            id: camCounts
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 14
            Repeater {
                model: [{ n: cam.allowed, l: qsTr("allowed"), k: "#16A34A" }, { n: cam.asking, l: qsTr("ask first"), k: "#D97706" }, { n: cam.refused, l: qsTr("not allowed"), k: "#DC2626" }]
                delegate: Column {
                    required property var modelData
                    Text { text: modelData.n; color: cam.c.mono ? cam.c.text : modelData.k; font.family: cam.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold }
                    Text { text: modelData.l; color: cam.c.muted; font.family: cam.t.font; font.pixelSize: Theme.fs(10.5) }
                }
            }
        }
    }

    Rectangle {
        width: parent.width; height: levelText.implicitHeight + 16
        radius: cam.c.square ? 0 : 8
        color: cam.c.mono ? cam.c.bg : cam.strict ? Paint.mix("#D97706", cam.c.card, 0.88) : Paint.mix("#16A34A", cam.c.card, 0.9)
        border.width: 1; border.color: cam.c.cardBorder
        Text {
            id: levelText
            x: 10; y: 8; width: parent.width - 20; wrapMode: Text.Wrap
            text: cam.strict ? qsTr("Strict: every camera use asks, Zirah's own included. Programs must ask through Zirah: one that opens the camera itself is refused, and so are Linux boxes.")
                             : qsTr("Standard: Zirah's own camera parts don't ask; Firefox and programs ask once; Store apps ask through the camera portal. Programs that open the camera themselves work, and the top bar's light names them.")
            color: cam.c.text; font.family: cam.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    Repeater {
        model: cam.apps
        delegate: Item {
            required property var modelData
            required property int index
            width: cam.width - 2 * cam.padding; height: 44
            Rectangle { visible: index > 0; width: parent.width; height: 1; color: cam.c.divider }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 200
                Text { width: parent.width; elide: Text.ElideRight; text: modelData.name; color: cam.c.text; font.family: cam.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text { width: parent.width; elide: Text.ElideRight; text: modelData.sub; color: cam.c.muted; font.family: cam.t.font; font.pixelSize: Theme.fs(11) }
            }
            Segmented {
                visible: modelData.kind === "program" || modelData.kind === "store"
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                options: [{ label: qsTr("Yes"), value: "allow" }, { label: qsTr("Ask"), value: "ask" }, { label: qsTr("No"), value: "deny" }]
                current: modelData.answer
                fontSize: 11.5
                onPicked: (v) => CameraAccess.setAnswer(modelData.key, modelData.kind, v)
            }
            Rectangle {
                visible: modelData.kind === "zirah" || modelData.kind === "box"
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                height: 22; width: chip.implicitWidth + 18; radius: cam.c.square ? 0 : 11
                color: cam.c.mono ? cam.c.bg : modelData.kind === "zirah" ? Paint.mix("#16A34A", cam.c.card, 0.85) : Paint.mix("#2563EB", cam.c.card, 0.88)
                border.width: cam.c.mono ? 1 : 0; border.color: cam.c.text
                Text {
                    id: chip
                    anchors.centerIn: parent
                    text: modelData.kind === "zirah" ? (cam.strict ? qsTr("Asks every time") : qsTr("Came with Zirah")) : (cam.strict ? qsTr("Refused at Strict") : qsTr("Lockers decides"))
                    color: cam.c.mono ? cam.c.text : modelData.kind === "zirah" ? "#15803D" : "#1D4ED8"
                    font.family: cam.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                }
            }
        }
    }
}
