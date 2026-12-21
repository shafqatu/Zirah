import QtQuick
import Zirah.Ui
import Zirah.Clouds
import "CloudParts.js" as P

// The sidebar's Cloud drives (the canvas board "Cloud drives in Files"):
// each signed-in drive with how full it is and what it's doing (fetching,
// uploading, needs you, up to date). "All" opens the All drives page; a
// right-click offers Recently deleted, pausing and the Accounts page.
// Nothing shows until a drive is added (Control Panel › Accounts).
Column {
    id: section
    required property var host
    required property string currentPath
    signal driveClicked(string path)
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property bool strongSel: Qt.color(t.selBg).a > 0.9 || t.selGrad.length === 2
    readonly property var drives: Clouds.drives
    visible: drives.length > 0
    spacing: 2

    Item {
        width: parent.width
        height: label.implicitHeight
        Text {
            id: label
            leftPadding: 10; topPadding: 14; bottomPadding: 5
            text: qsTr("Cloud drives")
            color: section.t.sideMuted
            font.family: section.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            font.letterSpacing: 0.2
        }
        Text {
            anchors.right: parent.right; anchors.rightMargin: 8
            anchors.baseline: label.baseline
            text: qsTr("All")
            color: allMouse.containsMouse || section.host.cloudPage === "all" ? section.t.sideText : section.t.sideMuted
            font.family: section.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            font.underline: allMouse.containsMouse
            MouseArea { id: allMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: section.host.showCloudPage("all") }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("All cloud drives")
        }
    }

    Repeater {
        model: section.drives
        delegate: Item {
            id: row
            required property var modelData
            readonly property var d: modelData
            readonly property bool here: section.host.cloudPage === "" && section.currentPath === d.mount
            readonly property bool inside: section.host.cloudPage === "" && (section.currentPath === d.mount || section.currentPath.startsWith(d.mount + "/"))
            readonly property bool inked: here && section.strongSel
            readonly property string line: P.statusLine(d, Clouds.state)
            readonly property bool warn: d.status === "error" || d.status === "needs" || (d.conflicts && d.conflicts.length > 0) || P.almostFull(d)
            width: parent ? parent.width : 0
            height: Theme.fs(13) + Theme.fs(11) + 30
            opacity: d.on ? 1 : 0.55
            Accessible.role: Accessible.Button
            Accessible.name: d.name + ", " + line

            Rectangle {
                id: face
                anchors.fill: parent
                radius: section.square ? 0 : 8
                readonly property color flat: row.here ? section.t.selBg : (mouse.containsMouse ? section.t.sideHover : "transparent")
                gradient: Gradient {
                    GradientStop { position: 0; color: row.here && section.t.selGrad.length === 2 ? section.t.selGrad[0] : face.flat }
                    GradientStop { position: 1; color: row.here && section.t.selGrad.length === 2 ? section.t.selGrad[1] : face.flat }
                }
            }
            IconTile {
                x: 9; anchors.verticalCenter: parent.verticalCenter
                size: 22
                path: P.icon.folderCloud
                fg: P.hue(row.d.kind)
                bg: P.pastel(row.d.kind)
            }
            Column {
                x: 39; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 10
                spacing: 4
                Row {
                    width: parent.width
                    spacing: 5
                    Text {
                        width: Math.min(implicitWidth, parent.width - (exp.visible ? exp.width + 5 : 0))
                        elide: Text.ElideRight
                        text: row.d.name
                        color: row.here ? section.t.selText : section.t.sideText
                        font.family: section.t.font; font.pixelSize: Theme.fs(13)
                        font.weight: row.inside ? Font.DemiBold : Font.Normal
                    }
                    Text {
                        id: exp
                        visible: row.d.experimental === true
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("beta")
                        color: row.inked ? section.t.selText : section.t.sideMuted
                        font.family: section.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.DemiBold
                    }
                }
                // How full (amber when nearly so; the board's thin bar)
                Rectangle {
                    visible: (row.d.quota && row.d.quota.total > 0) === true
                    width: parent.width; height: 4
                    radius: section.square ? 0 : 2
                    readonly property color ink: row.inked ? section.t.selText : section.t.sideText
                    color: section.mono ? "transparent" : (row.inked ? Qt.rgba(Qt.color(ink).r, Qt.color(ink).g, Qt.color(ink).b, 0.3)
                                                                      : (section.t.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1)))
                    border.width: section.mono ? 1 : 0
                    border.color: ink
                    Rectangle {
                        width: Math.max(parent.height, parent.width * P.used(row.d)); height: parent.height
                        radius: parent.radius
                        color: section.mono || row.inked ? parent.ink : (P.almostFull(row.d) ? (section.t.danger || "#DC2626") : P.used(row.d) > 0.8 ? section.t.warnDot : section.t.accent)
                    }
                }
                Row {
                    width: parent.width
                    spacing: 4
                    PathIcon {
                        visible: P.queuedCount(row.d) > 0 || P.fetching(row.d) !== null
                        anchors.verticalCenter: parent.verticalCenter
                        size: 11; lineWidth: 2.2
                        path: P.fetching(row.d) !== null ? P.icon.down : P.icon.up
                        color: row.inked ? section.t.selText : section.t.accent
                    }
                    Text {
                        width: parent.width - 15
                        elide: Text.ElideRight
                        text: row.line
                        color: row.inked ? section.t.selText : row.warn && !section.mono ? (row.d.status === "error" || P.almostFull(row.d) ? (section.t.danger || "#DC2626") : (section.t.dark ? "#FBBF24" : "#B45309"))
                                                                                       : section.t.sideMuted
                        opacity: row.inked ? 0.85 : 1
                        font.family: section.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
            }
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: (e) => {
                    if (e.button === Qt.RightButton) {
                        const p = mapToItem(section.host.popupMenu, e.x, e.y)
                        section.host.cloudMenu(p.x, p.y, row.d)
                    } else if (row.d.on && row.d.mounted) section.driveClicked(row.d.mount)
                    else section.host.showCloudPage("all")
                }
            }
            DropArea {
                anchors.fill: parent
                keys: ["text/uri-list"]
                onEntered: (drag) => { if (!row.d.mounted) drag.accepted = false }
                onDropped: (drop) => { if (section.host.dropInto(drop.urls, row.d.mount)) drop.accept(Qt.CopyAction) }
            }
        }
    }
}
