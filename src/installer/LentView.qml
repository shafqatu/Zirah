import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Installer

// While this computer is lent to a child, or lent without installing apps
// (src/lend): drawn like the package's window (the app, an arrow,
// Applications), with the way in held by the lending's key; why, and Close.
// unchecked: any borrower and a package Zirah can't check (it would need an
// administrator); the app's checked copy in the Store, if it has one.
FocusScope {
    id: view
    required property var info
    property bool unchecked: false
    readonly property bool inStore: unchecked && (Installer.store.id || "") !== ""
    signal closeRequested()
    signal storeRequested()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    // The lending's brass, as Security Center › Lending draws it
    readonly property var brass: Look.hue("#B7791F")
    implicitHeight: col.implicitHeight + 22 + 18
    focus: true
    Keys.onEscapePressed: view.closeRequested()
    Keys.onReturnPressed: view.inStore ? view.storeRequested() : view.closeRequested()
    Keys.onEnterPressed: view.inStore ? view.storeRequested() : view.closeRequested()

    Column {
        id: col
        x: 26; y: 22
        width: parent.width - 52
        spacing: 14

        Item {
            width: parent.width; height: 118
            Row {
                anchors.centerIn: parent
                spacing: 8
                Column {
                    spacing: 8
                    PackageIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 80; height: 80; size: 80; source: view.info.icon || ""; opacity: 0.5 }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(implicitWidth, 150)
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: view.info.name || ""
                        color: view.c.muted
                        font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                }
                Item {
                    width: 150; height: 80
                    Shape {
                        preferredRendererType: Shape.CurveRenderer
                        x: 30; y: 40 - 12
                        width: 90; height: 24
                        ShapePath {
                            strokeColor: view.c.muted
                            strokeWidth: 3
                            fillColor: "transparent"
                            strokeStyle: ShapePath.DashLine
                            dashPattern: [2, 2.33]
                            capStyle: ShapePath.RoundCap
                            joinStyle: ShapePath.RoundJoin
                            PathSvg { path: "M4 12h78 M72 4l10 8l-10 8" }
                        }
                    }
                    // The lending's key holds it
                    Rectangle {
                        anchors.centerIn: parent
                        width: 32; height: 32
                        radius: view.c.square ? 0 : 16
                        color: Look.mono ? view.c.bg : view.brass.bg
                        border.width: 2; border.color: Look.mono ? Look.ink : view.brass.border
                        PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 2.2; color: view.brass.ink
                                   path: "M15 3.5a5.5 5.5 0 1 0 0.01 0 M11.2 12.8L3.5 20.5 M5.5 18.5l2.2 2.2 M8 16l2.2 2.2 M15 7.2h.01" }
                    }
                }
                Column {
                    spacing: 8
                    Item {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 80; height: 80
                        opacity: 0.45
                        Shape {
                            preferredRendererType: Shape.CurveRenderer
                            anchors.centerIn: parent
                            width: 84; height: 70
                            scale: 0.92
                            ShapePath {
                                strokeColor: view.t.folderStroke; strokeWidth: 1; fillColor: view.t.folderC1
                                PathSvg { path: "M4 12a6 6 0 0 1 6-6h20l6 7h38a6 6 0 0 1 6 6v41a6 6 0 0 1-6 6H10a6 6 0 0 1-6-6z" }
                            }
                            ShapePath {
                                strokeColor: view.t.folderStroke; strokeWidth: 1; fillColor: view.t.folderC2
                                PathSvg { path: "M4 22h76v38a6 6 0 0 1-6 6H10a6 6 0 0 1-6-6z" }
                            }
                            ShapePath {
                                strokeColor: view.c.mono ? Look.ink : "transparent"; strokeWidth: 1
                                fillColor: view.c.mono ? view.c.bg : Qt.rgba(1, 1, 1, 0.9)
                                PathSvg { path: "M30 34h8v8h-8z M46 34h8v8h-8z M30 48h8v8h-8z M46 48h8v8h-8z" }
                            }
                        }
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: qsTr("Applications")
                        color: view.c.muted
                        font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                }
            }
        }

        // Why, in the lending's colour
        Rectangle {
            width: parent.width
            height: whyCol.implicitHeight + 22
            radius: view.c.square ? 0 : 8
            color: Look.mono ? view.c.bg : view.brass.bg
            border.width: Look.mono ? 2 : 1
            border.color: Look.mono ? Look.ink : view.brass.border
            PathIcon { x: 12; y: 12; size: 17; lineWidth: 2.1; color: view.brass.ink
                       path: "M15 3.5a5.5 5.5 0 1 0 0.01 0 M11.2 12.8L3.5 20.5 M5.5 18.5l2.2 2.2 M8 16l2.2 2.2 M15 7.2h.01" }
            Column {
                id: whyCol
                x: 38; y: 11
                width: parent.width - 50
                spacing: 4
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: view.unchecked ? qsTr("Only checked apps while this computer is lent.") : qsTr("Installing isn’t part of this lending")
                    color: view.c.text
                    font.family: view.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: view.unchecked ? qsTr("%1 lent this computer to %2. Apps from checked publishers come from the Store.").arg(Lend.ownerFirst).arg(Lend.name)
                                         : qsTr("%1 lent this computer to %2 without new apps.").arg(Lend.ownerFirst).arg(Lend.name)
                    color: view.c.text
                    font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
        Item {
            width: parent.width; height: 32
            Row {
                anchors.right: parent.right; anchors.bottom: parent.bottom
                spacing: 8
                PushButton { text: qsTr("Close"); primary: !view.inStore; onClicked: view.closeRequested() }
                // Its checked copy: into the borrower's own space, from the Store
                PushButton { visible: view.inStore; text: qsTr("Get it there"); primary: true; onClicked: view.storeRequested() }
            }
        }
    }
}
