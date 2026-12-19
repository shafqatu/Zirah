import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.Installer

// A locked package: Downloads found its checksum didn't match what its site
// published, and took every permission away. Drawn like the package's
// window (the app, an arrow, Applications), with the way in crossed off;
// why, where it came from, and Downloads, where the person decides.
FocusScope {
    id: view
    required property var info
    signal closeRequested()
    signal downloadsRequested()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var o: Installer.origin
    readonly property string name: info.name || ""
    readonly property string site: o.site || ""
    implicitHeight: col.implicitHeight + 22 + 18
    focus: true
    Keys.onEscapePressed: view.closeRequested()
    Keys.onReturnPressed: view.downloadsRequested()
    Keys.onEnterPressed: view.downloadsRequested()

    Column {
        id: col
        x: 26; y: 22
        width: parent.width - 52
        spacing: 12

        // The app, the way in crossed off, and Applications
        Item {
            width: parent.width; height: 118
            Row {
                anchors.centerIn: parent
                spacing: 8
                Column {
                    spacing: 8
                    Item {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 80; height: 80
                        PackageIcon { anchors.fill: parent; size: 80; source: view.info.icon || ""; opacity: 0.5 }
                        // The lock Downloads put on it
                        Rectangle {
                            x: parent.width - 26; y: parent.height - 26
                            width: 30; height: 30
                            radius: view.c.square ? 0 : 15
                            color: Look.mono ? view.c.text : Look.bad
                            border.width: 2; border.color: Look.mono ? view.c.bg : view.t.popSolid
                            PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2.2; path: Look.icons.lock; color: Look.mono ? view.c.bg : "#FFFFFF" }
                        }
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(implicitWidth, 150)
                        elide: Text.ElideRight
                        text: view.name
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
                    // Crossed off
                    Rectangle {
                        anchors.centerIn: parent
                        width: 28; height: 28
                        radius: view.c.square ? 0 : 14
                        color: view.t.popSolid
                        border.width: 2; border.color: Look.bad
                        PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.6; path: Look.icons.cross; color: Look.bad }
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

        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("%1 is locked, so it isn’t installed").arg(view.name)
            color: view.c.text
            font.family: view.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }

        // Why, in plain words
        Rectangle {
            width: parent.width
            height: whyCol.implicitHeight + 22
            radius: view.c.square ? 0 : 8
            color: Look.mono ? view.c.bg : Look.alpha(Look.bad, Look.dark ? 0.12 : 0.07)
            border.width: Look.mono ? 2 : 1
            border.color: Look.mono ? Look.ink : Look.alpha(Look.bad, 0.4)
            PathIcon { x: 12; y: 12; size: 17; lineWidth: 2; path: Look.icons.shield; color: Look.bad }
            Column {
                id: whyCol
                x: 38; y: 11
                width: parent.width - 50
                spacing: 4
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Its checksum didn’t match")
                    color: Look.mono ? view.c.text : Look.bad
                    font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    lineHeight: 1.12
                    text: view.site !== ""
                          ? qsTr("What arrived isn’t the file %1 published: it may have been damaged on the way, or changed by someone. Downloads locked it, and Ferrix doesn’t install a locked package.").arg(view.site)
                          : qsTr("What arrived isn’t the file its site published: it may have been damaged on the way, or changed by someone. Downloads locked it, and Ferrix doesn’t install a locked package.")
                    color: view.c.text
                    font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
        OriginLine { visible: view.o.known === true }
        TickRow {
            path: Look.icons.down; ink: view.c.muted; fontSize: 11.5
            text: qsTr("In Downloads you can download it again, delete it, or keep it anyway if you know why it’s different.")
        }
        Text {
            visible: Installer.error !== ""
            width: parent.width; wrapMode: Text.Wrap
            text: Installer.error
            color: view.c.bad
            font.family: view.t.font; font.pixelSize: Theme.fs(12)
        }
        Item {
            width: parent.width; height: 32
            Row {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                spacing: 8
                PushButton { text: qsTr("Close"); onClicked: view.closeRequested() }
                PushButton { text: qsTr("Open Downloads"); primary: true; onClicked: view.downloadsRequested() }
            }
        }
    }
}
