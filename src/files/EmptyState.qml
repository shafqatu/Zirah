import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.Files

// What an empty view says, drawn rather than just written: an empty folder
// (make one, or drop files here), no search results, an empty Trash.
Item {
    id: empty
    required property var host
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property var fm: host.folderModel
    readonly property string mode: fm.filter ? "search" : (fm.isTrash ? "trash" : (fm.isApps ? "apps" : (fm.isRecent ? "recent" : "folder")))
    readonly property color hue: mode === "trash" ? (mono ? t.cText : t.okDot) : (mono ? t.cText : t.accent)

    Column {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -12
        width: Math.min(380, empty.width - 48)
        spacing: 0

        // ---- the drawing ----
        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 168; height: 140
            // Rings of the theme's colour, softly
            Rectangle {
                anchors.centerIn: parent
                width: 136; height: 136; radius: empty.square ? 0 : 68
                color: empty.mono ? "transparent" : empty.host.alpha(empty.hue, empty.t.dark ? 0.08 : 0.07)
                border.width: empty.mono ? 1 : 0
                border.color: empty.t.cText
                rotation: empty.square ? 45 : 0
                scale: empty.square ? 0.78 : 1
            }
            Rectangle {
                anchors.centerIn: parent
                width: 100; height: 100; radius: empty.square ? 0 : 50
                visible: !empty.mono
                color: empty.host.alpha(empty.hue, empty.t.dark ? 0.1 : 0.08)
                rotation: empty.square ? 45 : 0
                scale: empty.square ? 0.78 : 1
            }
            // A few dots around it, like dust in the light
            Repeater {
                model: empty.mono ? 0 : [[22, 30, 6], [142, 40, 4], [30, 112, 4], [136, 104, 7], [84, 8, 3]]
                delegate: Rectangle {
                    required property var modelData
                    x: modelData[0]; y: modelData[1]; width: modelData[2]; height: width
                    radius: empty.square ? 0 : width / 2
                    color: empty.host.alpha(empty.hue, 0.35)
                }
            }

            // An empty folder, waiting
            Item {
                visible: empty.mode === "folder" || empty.mode === "recent"
                anchors.centerIn: parent
                width: 100; height: 84
                FileIcon { anchors.centerIn: parent; kind: "folder"; scale: 1.42 }
                // A dashed outline of a page that isn't there yet
                Shape {
                    preferredRendererType: Shape.CurveRenderer
                    anchors.centerIn: parent
                    anchors.verticalCenterOffset: 6
                    width: 44; height: 34
                    ShapePath {
                        strokeColor: empty.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.95)
                        strokeWidth: 2
                        strokeStyle: ShapePath.DashLine
                        dashPattern: [2.5, 2]
                        fillColor: "transparent"
                        capStyle: ShapePath.RoundCap
                        PathSvg { path: "M6 2h26l8 8v22a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2z" }
                    }
                }
            }
            // Searched and found nothing
            Item {
                visible: empty.mode === "search"
                anchors.centerIn: parent
                width: 80; height: 80
                Rectangle {
                    x: 8; y: 8; width: 50; height: 50; radius: empty.square ? 0 : 25
                    color: empty.mono ? empty.t.cBg : (empty.t.dark ? Qt.rgba(1, 1, 1, 0.08) : "#FFFFFF")
                    border.width: 5
                    border.color: empty.hue
                }
                Rectangle {
                    x: 48; y: 46; width: 12; height: 32; radius: empty.square ? 0 : 6
                    rotation: -45
                    color: empty.hue
                }
                PathIcon {
                    x: 21; y: 21; size: 24; lineWidth: 3
                    path: "M7 7l10 10 M17 7L7 17"
                    color: empty.mono ? empty.t.cText : empty.host.alpha(empty.hue, 0.7)
                }
            }
            // The Trash, emptied
            Item {
                visible: empty.mode === "trash"
                anchors.centerIn: parent
                width: 92; height: 92
                FxIcon { id: trashFx; anchors.centerIn: parent; size: 84; iconId: "trash"; visible: available }
                FileIcon { anchors.centerIn: parent; visible: !trashFx.available; kind: "trash"; scale: 1.5 }
                Rectangle {
                    x: 64; y: 62; width: 28; height: 28; radius: empty.square ? 0 : 14
                    color: empty.mono ? empty.t.cText : empty.t.okDot
                    border.width: 2.5
                    border.color: empty.mono ? empty.t.cBg : (Qt.color(empty.t.cBg).a > 0.99 ? empty.t.cBg : empty.t.cSolid)
                    PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 3; path: "M5 12.5l4.5 4.5L19 7.5"; color: empty.mono ? empty.t.cBg : "#FFFFFF" }
                }
            }
            // No apps
            IconTile {
                visible: empty.mode === "apps"
                anchors.centerIn: parent
                size: 76
                path: "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M13 13h7v7h-7z"
                fg: "#4F46E5"; bg: "#E0E7FF"
            }
        }

        Item { width: 1; height: 14 }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: empty.mode === "search" ? qsTr("Nothing called “%1”").arg(empty.fm.filter)
                : empty.mode === "trash" ? qsTr("The Trash is empty")
                : empty.mode === "recent" ? qsTr("Nothing opened lately")
                : empty.mode === "apps" ? qsTr("No apps are installed")
                : qsTr("This folder is empty")
            color: empty.c.text
            font.family: empty.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Item { width: 1; height: 6 }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            lineHeight: 1.15
            text: empty.mode === "search" ? qsTr("Nothing in %1 or the folders inside it has a name with that in it. Check the spelling, or search somewhere else.").arg(empty.fm.title)
                : empty.mode === "trash" ? qsTr("Things you move to the Trash wait here until you empty it, so you can still put them back.")
                : empty.mode === "recent" ? qsTr("Files you open show up here, newest first. Only this computer keeps the list.")
                : empty.mode === "apps" ? qsTr("Drop a software package here to install it.")
                : qsTr("Make a folder, or drag files here from another window.")
            color: empty.c.muted
            font.family: empty.t.font; font.pixelSize: Theme.fs(13)
        }
        Item { width: 1; height: buttons.visible ? 18 : 0 }
        Row {
            id: buttons
            anchors.horizontalCenter: parent.horizontalCenter
            visible: empty.mode === "folder" || empty.mode === "search"
            spacing: 8
            PushButton {
                id: newFolderButton
                visible: empty.mode === "folder"
                primary: true
                text: qsTr("New Folder")
                onClicked: empty.host.run("newFolder")
                HoverHandler { id: newFolderHover }
                HoverTip { target: newFolderButton; hovered: newFolderHover.hovered; command: "newFolder"; text: newFolderButton.text + " (Ctrl+Shift+N)" }
            }
            PushButton {
                id: pasteButton
                visible: empty.mode === "folder" && FileOps.canPaste
                text: qsTr("Paste")
                enabled: !FileOps.busy
                onClicked: empty.host.run("paste")
                HoverHandler { id: pasteHover }
                HoverTip { target: pasteButton; hovered: pasteHover.hovered; command: "paste"; text: pasteButton.text + " (Ctrl+V)" }
            }
            PushButton {
                visible: empty.mode === "search"
                text: qsTr("Clear Search")
                onClicked: { toolbarClear(); empty.host.focusView() }
                function toolbarClear() { empty.host.folderModel.filter = ""; empty.host.clearSearchField() }
            }
        }
    }
}
